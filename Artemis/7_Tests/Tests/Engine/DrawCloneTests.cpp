#include <gtest/gtest.h>

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Engine.Render.State;
import Services.Layer;
import std;

#pragma comment(lib, "d3d11.lib")

// The clone of RE-G2b (D423): the pure decisions (palette candidate, translation, near, TranslatePalette, the fresh / stale mark, the caps, the state), the
// store, the vtable indices of the hooked methods and the service on a software device with fake originals. The hooks of the real game have no test without MCC.

namespace
{
    template <typename T>
    using ComPtr = Microsoft::WRL::ComPtr<T>;

    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Engine::Base::Puppet::State::PuppetRequestStore;
    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Render::DrawCapture::State::DrawCaptureStore;
    using Engine::Render::DrawCapture::State::DrawCloneStore;
    using Engine::Render::DrawCapture::System::AddPaletteShadow;
    using Engine::Render::DrawCapture::System::ClampCloneCount;
    using Engine::Render::DrawCapture::System::ClearPaletteMarks;
    using Engine::Render::DrawCapture::System::ClassifyMapWrite;
    using Engine::Render::DrawCapture::System::ClassifyUpdate;
    using Engine::Render::DrawCapture::System::CloneOffset;
    using Engine::Render::DrawCapture::System::CountAllowedClones;
    using Engine::Render::DrawCapture::System::DecideCloneState;
    using Engine::Render::DrawCapture::System::DecidePaletteDraw;
    using Engine::Render::DrawCapture::System::DescribeCloneState;
    using Engine::Render::DrawCapture::System::DrawCloneService;
    using Engine::Render::DrawCapture::System::FindPaletteShadow;
    using Engine::Render::DrawCapture::System::IsNearPoint;
    using Engine::Render::DrawCapture::System::IsPaletteCandidate;
    using Engine::Render::DrawCapture::System::MarkPaletteWrite;
    using Engine::Render::DrawCapture::System::NeedsRangedBind;
    using Engine::Render::DrawCapture::System::ReadPaletteTranslation;
    using Engine::Render::DrawCapture::System::SummarizeCloneFrames;
    using Engine::Render::DrawCapture::System::TallyPass;
    using Engine::Render::DrawCapture::System::TranslatePalette;
    using Engine::Render::DrawCapture::Type::CloneCalls;
    using Engine::Render::DrawCapture::Type::CloneFrameCounts;
    using Engine::Render::DrawCapture::Type::CloneInput;
    using Engine::Render::DrawCapture::Type::CloneState;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::PaletteDraw;
    using Engine::Render::DrawCapture::Type::PaletteMark;
    using Engine::Render::DrawCapture::Type::PaletteShadow;
    using Engine::Render::DrawCapture::Type::PaletteShadows;
    using Engine::Render::DrawCapture::Type::WriteKind;
    using Engine::Render::DrawCapture::Type::k_MaxCloneDraws;
    using Engine::Render::DrawCapture::Type::k_MaxClones;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBuffers;
    using Engine::Render::DrawCapture::Type::k_PassTallies;
    using Engine::Render::State::RenderStore;

    // A palette of count matrices: the translation of matrix i is (base.X + i, base.Y, base.Z) and the rest of each matrix is a pattern.
    auto MakePalette(std::size_t count, const Vec3& base) -> std::vector<std::byte>
    {
        std::vector<std::byte> bytes(count * 48);
        for (std::size_t matrix{ 0 }; matrix < count; ++matrix)
        {
            std::array<float, 12> floats{};
            for (std::size_t i{ 0 }; i < floats.size(); ++i) floats[i] = static_cast<float>(matrix * 100 + i) + 0.5f;
            floats[3] = base.X + static_cast<float>(matrix);
            floats[7] = base.Y;
            floats[11] = base.Z;
            std::memcpy(bytes.data() + matrix * 48, floats.data(), 48);
        }
        return bytes;
    }

    // return: The slot of a virtual method, read from the thunk that MSVC makes for a pointer to it ("mov rax,[rcx]; jmp [rax+disp]").
    template <typename Method>
    auto VirtualSlot(Method method) -> std::optional<std::size_t>
    {
        static_assert(sizeof(Method) == sizeof(void*));
        const std::uint8_t* code{ nullptr };
        std::memcpy(&code, &method, sizeof(code));

        // A jump of the incremental linker goes first.
        if (code[0] == 0xE9)
        {
            std::int32_t relative{};
            std::memcpy(&relative, code + 1, sizeof(relative));
            code += 5 + relative;
        }

        if (code[0] != 0x48 || code[1] != 0x8B || code[2] != 0x01 || code[3] != 0xFF) return std::nullopt;
        if (code[4] == 0x20) return 0;
        if (code[4] == 0x60) return code[5] / 8;
        if (code[4] == 0xA0)
        {
            std::uint32_t displacement{};
            std::memcpy(&displacement, code + 5, sizeof(displacement));
            return displacement / 8;
        }
        return std::nullopt;
    }

    // The software device of the tests and the render store that holds it, with the calling thread as the thread of Present.
    struct Warp
    {
        ComPtr<ID3D11Device> Device{};
        ComPtr<ID3D11DeviceContext> Context{};
        RenderStore Store{};

        auto Create() -> bool
        {
            if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0, D3D11_SDK_VERSION, Device.GetAddressOf(), nullptr, Context.GetAddressOf())))
            {
                return false;
            }

            Store.SetDevice(Device, Context, nullptr, nullptr);
            Store.SetPresentThread(GetCurrentThreadId());
            return true;
        }
    };

    // The fake originals of the clone: they count and call the real methods of the context, and the draw records what the palette slot holds when it runs.
    struct Spy
    {
        ID3D11DeviceContext* Context{ nullptr };
        ComPtr<ID3D11Buffer> Staging{};
        std::uint32_t Maps{ 0 };
        std::uint32_t Unmaps{ 0 };
        std::uint32_t Draws{ 0 };
        std::vector<ID3D11Buffer*> BoundBuffers{};
        std::vector<Vec3> FirstTranslations{};
    };

    Spy* s_Spy{ nullptr };

    auto __stdcall SpyMap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, UINT mapFlags, D3D11_MAPPED_SUBRESOURCE* mapped) -> HRESULT
    {
        ++s_Spy->Maps;
        return context->Map(resource, subresource, mapType, mapFlags, mapped);
    }

    auto __stdcall SpyUnmap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) -> void
    {
        ++s_Spy->Unmaps;
        context->Unmap(resource, subresource);
    }

    auto SpyDraw(ID3D11DeviceContext* context) -> void
    {
        ++s_Spy->Draws;
        ComPtr<ID3D11Buffer> bound{};
        context->VSGetConstantBuffers(12, 1, bound.GetAddressOf());
        s_Spy->BoundBuffers.push_back(bound.Get());
        if (bound == nullptr || s_Spy->Staging == nullptr) return;

        D3D11_BUFFER_DESC desc{};
        bound->GetDesc(&desc);
        D3D11_BUFFER_DESC stagingDesc{};
        s_Spy->Staging->GetDesc(&stagingDesc);
        if (desc.ByteWidth != stagingDesc.ByteWidth) return;

        context->CopyResource(s_Spy->Staging.Get(), bound.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(s_Spy->Staging.Get(), 0, D3D11_MAP_READ, 0, &mapped))) return;

        std::array<float, 12> first{};
        std::memcpy(first.data(), mapped.pData, sizeof(first));
        context->Unmap(s_Spy->Staging.Get(), 0);
        s_Spy->FirstTranslations.push_back(Vec3{ .X = first[3], .Y = first[7], .Z = first[11] });
    }

    auto __stdcall SpyDrawIndexed(ID3D11DeviceContext* context, UINT, UINT, INT) -> void
    {
        SpyDraw(context);
    }

    auto __stdcall SpyDrawIndexedInstanced(ID3D11DeviceContext* context, UINT, UINT, UINT, INT, UINT) -> void
    {
        SpyDraw(context);
    }

    constexpr CloneCalls k_SpyCalls{ .Map = &SpyMap, .Unmap = &SpyUnmap, .DrawIndexed = &SpyDrawIndexed, .DrawIndexedInstanced = &SpyDrawIndexedInstanced };
}

TEST(DrawCloneTests, AConstantBufferOfAtLeastOneMatrixInWholeConstantsThatIsNotTooBigIsAPalette)
{
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 48));
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 3360));
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER | D3D11_BIND_SHADER_RESOURCE, 96));
    EXPECT_FALSE(IsPaletteCandidate(D3D11_BIND_VERTEX_BUFFER, 96));
    EXPECT_FALSE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 0));
    EXPECT_FALSE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 32));
    EXPECT_FALSE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 56));
    EXPECT_FALSE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 4096 + 16));

    // The padded sizes the engine uses (REG2a capture): 2048 = 42 matrices + 32, 256 = 5 + 16, 64 = 1 + 16, and the largest that fits.
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 2048));
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 256));
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 64));
    EXPECT_TRUE(IsPaletteCandidate(D3D11_BIND_CONSTANT_BUFFER, 4096));
}

TEST(DrawCloneTests, ThePaddingAfterTheLastWholeMatrixIsCopiedAsItIs)
{
    std::vector<std::byte> palette{ MakePalette(1, Vec3{ .X = 1.0f, .Y = 2.0f, .Z = 3.0f }) };
    palette.resize(64, std::byte{ 0x7C });
    std::vector<std::byte> output(palette.size());

    ASSERT_TRUE(TranslatePalette(palette, Vec3{ .X = 1.0f, .Y = 1.0f, .Z = 1.0f }, output));
    const Vec3 moved{ ReadPaletteTranslation(output) };
    EXPECT_FLOAT_EQ(moved.X, 2.0f);
    EXPECT_FLOAT_EQ(moved.Z, 4.0f);
    for (std::size_t at{ 48 }; at < 64; ++at) EXPECT_EQ(output[at], std::byte{ 0x7C }) << "byte " << at;
}

TEST(DrawCloneTests, TheTranslationOfAFloat3x4IsItsFourthColumnAndNearUsesTheRadius)
{
    const std::vector<std::byte> palette{ MakePalette(2, Vec3{ .X = 1.0f, .Y = 2.0f, .Z = 3.0f }) };
    const Vec3 first{ ReadPaletteTranslation(palette) };
    EXPECT_FLOAT_EQ(first.X, 1.0f);
    EXPECT_FLOAT_EQ(first.Y, 2.0f);
    EXPECT_FLOAT_EQ(first.Z, 3.0f);

    const Vec3 second{ ReadPaletteTranslation(std::span<const std::byte>{ palette }.subspan(48)) };
    EXPECT_FLOAT_EQ(second.X, 2.0f);

    // Fewer than 48 bytes: nothing.
    const Vec3 none{ ReadPaletteTranslation(std::span<const std::byte>{ palette }.first(47)) };
    EXPECT_FLOAT_EQ(none.X, 0.0f);

    const Vec3 reference{ .X = 10.0f, .Y = 10.0f, .Z = 10.0f };
    EXPECT_TRUE(IsNearPoint(Vec3{ .X = 10.0f, .Y = 10.0f, .Z = 11.5f }, reference, 1.5f));
    EXPECT_FALSE(IsNearPoint(Vec3{ .X = 10.0f, .Y = 10.0f, .Z = 11.51f }, reference, 1.5f));
    EXPECT_TRUE(IsNearPoint(reference, reference, 0.0f));
    EXPECT_FALSE(IsNearPoint(Vec3{ .X = 11.0f, .Y = 11.0f, .Z = 11.0f }, reference, 1.5f));
}

TEST(DrawCloneTests, TranslatingAPaletteChangesOnlyTheTwelveBytesOfTranslationOfEachMatrix)
{
    const std::vector<std::byte> palette{ MakePalette(5, Vec3{ .X = 1.0f, .Y = 2.0f, .Z = 3.0f }) };
    std::vector<std::byte> output(palette.size());

    ASSERT_TRUE(TranslatePalette(palette, Vec3{ .X = 0.5f, .Y = -1.0f, .Z = 2.0f }, output));
    for (std::size_t matrix{ 0 }; matrix < 5; ++matrix)
    {
        for (std::size_t byte{ 0 }; byte < 48; ++byte)
        {
            const bool isTranslation{ (byte >= 12 && byte < 16) || (byte >= 28 && byte < 32) || (byte >= 44 && byte < 48) };
            const std::size_t at{ matrix * 48 + byte };
            if (!isTranslation) EXPECT_EQ(output[at], palette[at]) << "matrix " << matrix << " byte " << byte;
        }

        const Vec3 moved{ ReadPaletteTranslation(std::span<const std::byte>{ output }.subspan(matrix * 48)) };
        const Vec3 original{ ReadPaletteTranslation(std::span<const std::byte>{ palette }.subspan(matrix * 48)) };
        EXPECT_FLOAT_EQ(moved.X, original.X + 0.5f);
        EXPECT_FLOAT_EQ(moved.Y, original.Y - 1.0f);
        EXPECT_FLOAT_EQ(moved.Z, original.Z + 2.0f);
    }

    // Empty, smaller than one matrix, or an output that is too small: false and nothing written.
    std::vector<std::byte> untouched(palette.size(), std::byte{ 0x5A });
    EXPECT_FALSE(TranslatePalette(std::span<const std::byte>{}, Vec3{}, untouched));
    EXPECT_FALSE(TranslatePalette(std::span<const std::byte>{ palette }.first(47), Vec3{}, untouched));
    EXPECT_FALSE(TranslatePalette(palette, Vec3{}, std::span<std::byte>{ untouched }.first(palette.size() - 1)));
    EXPECT_EQ(untouched, std::vector<std::byte>(palette.size(), std::byte{ 0x5A }));
}

TEST(DrawCloneTests, TheOffsetOfCloneIIsITimesTheOffsetAndTheCountIsClamped)
{
    const Vec3 third{ CloneOffset(Vec3{ .X = 1.0f, .Y = 0.0f, .Z = -0.5f }, 3) };
    EXPECT_FLOAT_EQ(third.X, 3.0f);
    EXPECT_FLOAT_EQ(third.Y, 0.0f);
    EXPECT_FLOAT_EQ(third.Z, -1.5f);

    EXPECT_EQ(ClampCloneCount(0), 1u);
    EXPECT_EQ(ClampCloneCount(7), 7u);
    EXPECT_EQ(ClampCloneCount(1000), k_MaxClones);
    EXPECT_EQ(k_MaxClones, 64u);
}

TEST(DrawCloneTests, OnlyAWholeWriteOfSubresourceZeroIsFollowedAndTheOthersAreUnknown)
{
    EXPECT_EQ(ClassifyMapWrite(0, D3D11_MAP_WRITE_DISCARD, true), WriteKind::Track);
    EXPECT_EQ(ClassifyMapWrite(0, D3D11_MAP_WRITE_NO_OVERWRITE, true), WriteKind::Unknown);
    EXPECT_EQ(ClassifyMapWrite(0, D3D11_MAP_WRITE, true), WriteKind::Unknown);
    EXPECT_EQ(ClassifyMapWrite(0, D3D11_MAP_READ_WRITE, true), WriteKind::Unknown);
    EXPECT_EQ(ClassifyMapWrite(1, D3D11_MAP_WRITE_DISCARD, true), WriteKind::Unknown);
    EXPECT_EQ(ClassifyMapWrite(0, D3D11_MAP_WRITE_DISCARD, false), WriteKind::Ignore);

    const D3D11_BOX whole{ .left = 0, .top = 0, .front = 0, .right = 192, .bottom = 1, .back = 1 };
    const D3D11_BOX part{ .left = 48, .top = 0, .front = 0, .right = 192, .bottom = 1, .back = 1 };
    EXPECT_EQ(ClassifyUpdate(0, nullptr, 192), WriteKind::Track);
    EXPECT_EQ(ClassifyUpdate(0, &whole, 192), WriteKind::Track);
    EXPECT_EQ(ClassifyUpdate(0, &part, 192), WriteKind::Unknown);
    EXPECT_EQ(ClassifyUpdate(0, &whole, 240), WriteKind::Unknown);
    EXPECT_EQ(ClassifyUpdate(2, nullptr, 192), WriteKind::Unknown);
}

TEST(DrawCloneTests, AWriteIsFreshForTheNextDrawOnlyAndStaleAfterThat)
{
    PaletteShadows shadows{};
    ID3D11Buffer* buffer{ reinterpret_cast<ID3D11Buffer*>(0x1000) };
    PaletteShadow* shadow{ AddPaletteShadow(shadows, buffer, 192) };
    ASSERT_NE(shadow, nullptr);
    EXPECT_EQ(shadow->Bytes.size(), 192u);
    EXPECT_EQ(FindPaletteShadow(shadows, buffer), shadow);
    EXPECT_EQ(FindPaletteShadow(shadows, reinterpret_cast<void*>(0x2000)), nullptr);

    // Never written: nothing to do.
    EXPECT_EQ(DecidePaletteDraw(*shadow, 5), PaletteDraw::None);

    // Written near after 5 draws: the draw number 5 clones it, the draw number 6 sees it stale.
    MarkPaletteWrite(*shadow, PaletteMark::Near, 5);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 5), PaletteDraw::Clone);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 6), PaletteDraw::StaleNear);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 9), PaletteDraw::StaleNear);

    // Written again, far or unknown: nothing, fresh or not.
    MarkPaletteWrite(*shadow, PaletteMark::Far, 6);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 6), PaletteDraw::None);
    MarkPaletteWrite(*shadow, PaletteMark::Unknown, 7);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 7), PaletteDraw::None);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 8), PaletteDraw::None);
}

TEST(DrawCloneTests, ClearingTheMarksLeavesNoWriteFreshOrStale)
{
    PaletteShadows shadows{};
    PaletteShadow* shadow{ AddPaletteShadow(shadows, reinterpret_cast<ID3D11Buffer*>(0x1000), 48) };
    ASSERT_NE(shadow, nullptr);
    MarkPaletteWrite(*shadow, PaletteMark::Near, 4);
    EXPECT_EQ(DecidePaletteDraw(*shadow, 4), PaletteDraw::Clone);
    ClearPaletteMarks(shadows);
    EXPECT_EQ(DecidePaletteDraw(shadows[0], 4), PaletteDraw::None);
    EXPECT_EQ(DecidePaletteDraw(shadows[0], 9), PaletteDraw::None);
    EXPECT_EQ(shadows.size(), 1u);
}

TEST(DrawCloneTests, TheSetOfKnownBuffersHasACapAndTheDrawsOfAFrameHaveOne)
{
    PaletteShadows shadows{};
    for (std::size_t i{ 0 }; i < k_MaxPaletteBuffers; ++i)
    {
        EXPECT_NE(AddPaletteShadow(shadows, reinterpret_cast<ID3D11Buffer*>(0x1000 + i * 0x10), 48), nullptr);
    }
    EXPECT_EQ(AddPaletteShadow(shadows, reinterpret_cast<ID3D11Buffer*>(0x90000), 48), nullptr);
    EXPECT_EQ(shadows.size(), 64u);

    EXPECT_EQ(CountAllowedClones(0, 64), 64u);
    EXPECT_EQ(CountAllowedClones(k_MaxCloneDraws - 10, 64), 10u);
    EXPECT_EQ(CountAllowedClones(k_MaxCloneDraws, 1), 0u);
    EXPECT_EQ(CountAllowedClones(k_MaxCloneDraws + 5, 1), 0u);
    EXPECT_EQ(k_MaxCloneDraws, 20000u);
}

TEST(DrawCloneTests, OnlyABindingWithAnOffsetOrFewerConstantsIsRestoredWithTheRangedMethod)
{
    EXPECT_FALSE(NeedsRangedBind(0, 12, 192));
    EXPECT_FALSE(NeedsRangedBind(0, 4096, 192));
    EXPECT_FALSE(NeedsRangedBind(0, 0, 192));
    EXPECT_TRUE(NeedsRangedBind(16, 16, 960));
    EXPECT_TRUE(NeedsRangedBind(0, 4, 192));
}

TEST(DrawCloneTests, TheStateSaysWhyTheCloneDoesNothingAndTurnsItselfOffWhenTheSourceIsGone)
{
    const CloneInput running{ .IsEnabled = true, .HasSource = true, .HadSource = true, .IsRead = true };
    EXPECT_EQ(DecideCloneState(running).State, CloneState::Running);

    CloneInput input{ running };
    input.IsCaptureRunning = true;
    EXPECT_EQ(DecideCloneState(input).State, CloneState::Paused);

    input = running;
    input.IsRead = false;
    EXPECT_EQ(DecideCloneState(input).State, CloneState::NoReading);
    EXPECT_FALSE(DecideCloneState(input).IsTurnedOff);

    // Without a source it waits when it never had one and turns itself off when it had one.
    input = CloneInput{ .IsEnabled = true };
    EXPECT_EQ(DecideCloneState(input).State, CloneState::NoSource);
    EXPECT_FALSE(DecideCloneState(input).IsTurnedOff);
    input.HadSource = true;
    EXPECT_EQ(DecideCloneState(input).State, CloneState::SourceLost);
    EXPECT_TRUE(DecideCloneState(input).IsTurnedOff);

    // Off shows its reason.
    input = CloneInput{ .OffReason = CloneState::Failed };
    EXPECT_EQ(DecideCloneState(input).State, CloneState::Failed);
    EXPECT_FALSE(DescribeCloneState(CloneState::Paused).empty());
}

TEST(DrawCloneTests, TheCountsOfAFrameAreTalliedByPassAndAveragedOverTheFrames)
{
    CloneFrameCounts frame{};
    TallyPass(frame, 0x26E500);
    TallyPass(frame, 0x26E500);
    TallyPass(frame, 0x26ED8C);
    EXPECT_EQ(frame.Passes[0].Count, 2u);
    EXPECT_EQ(frame.Passes[1].Count, 1u);

    // A pass past the sixteenth different one is not told apart.
    for (std::int32_t mark{ 1 }; mark <= static_cast<std::int32_t>(k_PassTallies) + 3; ++mark) TallyPass(frame, mark);
    EXPECT_EQ(frame.Passes[k_PassTallies - 1].Count, 1u);

    CloneFrameCounts a{ .WritesNear = 118, .Cloned = 118, .Emitted = 236, .StaleNear = 2, .KnownBuffers = 7, .CloneMicroseconds = 400.0, .PresentMilliseconds = 10.0 };
    CloneFrameCounts b{ .WritesNear = 120, .Cloned = 118, .Emitted = 236, .StaleNear = 0, .KnownBuffers = 9, .CloneMicroseconds = 600.0, .PresentMilliseconds = 20.0 };
    TallyPass(a, 5);
    TallyPass(b, 5);
    TallyPass(b, 6);

    const DrawCloneStatus status{ SummarizeCloneFrames({ a, b }, CloneState::Running) };
    EXPECT_EQ(status.State, CloneState::Running);
    EXPECT_EQ(status.KnownBuffers, 9u);
    EXPECT_FLOAT_EQ(status.WritesNear, 119.0f);
    EXPECT_FLOAT_EQ(status.Cloned, 118.0f);
    EXPECT_FLOAT_EQ(status.Emitted, 236.0f);
    EXPECT_FLOAT_EQ(status.StaleNear, 1.0f);
    EXPECT_FLOAT_EQ(status.CloneMicroseconds, 500.0f);
    EXPECT_NEAR(status.MicrosecondsPerClone, 1000.0f / 472.0f, 1.0e-4f);
    EXPECT_FLOAT_EQ(status.PresentMilliseconds, 15.0f);
    ASSERT_EQ(status.Passes.size(), 2u);
    EXPECT_EQ(status.Passes[0].Mark, 5);
    EXPECT_FLOAT_EQ(status.Passes[0].Draws, 1.0f);
    EXPECT_FLOAT_EQ(status.Passes[1].Draws, 0.5f);

    EXPECT_EQ(SummarizeCloneFrames({}, CloneState::Off).Passes.size(), 0u);
}

TEST(DrawCloneTests, TheStoreKeepsTheRequestClampedAndNothingElse)
{
    DrawCloneStore store{};
    EXPECT_FALSE(store.IsEnabled());
    EXPECT_EQ(store.GetCount(), 1u);
    EXPECT_FLOAT_EQ(store.GetOffset().X, 1.0f);
    EXPECT_FLOAT_EQ(store.GetOffset().Y, 0.0f);

    store.SetEnabled(true);
    store.SetCount(500);
    store.SetOffset(Vec3{ .X = 0.5f, .Y = 2.0f, .Z = -1.0f });
    EXPECT_TRUE(store.IsEnabled());
    EXPECT_EQ(store.GetCount(), 64u);
    store.SetCount(0);
    EXPECT_EQ(store.GetCount(), 1u);
    EXPECT_FLOAT_EQ(store.GetOffset().Z, -1.0f);

    store.PublishStatus(DrawCloneStatus{ .State = CloneState::Running, .KnownBuffers = 3 });
    EXPECT_EQ(store.GetStatus().KnownBuffers, 3u);

    DrawCaptureStore capture{};
    EXPECT_FALSE(capture.IsRunning());
    capture.SetRunning(true);
    EXPECT_TRUE(capture.IsRunning());
}

TEST(DrawCloneTests, TheSlotsOfTheHookedMethodsAreTheOnesOfTheInterfaces)
{
    const std::optional<std::size_t> map{ VirtualSlot(&ID3D11DeviceContext::Map) };
    const std::optional<std::size_t> unmap{ VirtualSlot(&ID3D11DeviceContext::Unmap) };
    const std::optional<std::size_t> update{ VirtualSlot(&ID3D11DeviceContext::UpdateSubresource) };
    const std::optional<std::size_t> update1{ VirtualSlot(&ID3D11DeviceContext1::UpdateSubresource1) };
    const std::optional<std::size_t> drawIndexed{ VirtualSlot(&ID3D11DeviceContext::DrawIndexed) };
    if (!map || !unmap || !update || !update1 || !drawIndexed) GTEST_SKIP() << "The thunk of a virtual method does not have the expected code.";

    EXPECT_EQ(*drawIndexed, Engine::Render::DrawCapture::Type::k_DrawIndexedSlot);
    EXPECT_EQ(*map, Engine::Render::DrawCapture::Type::k_MapSlot);
    EXPECT_EQ(*unmap, Engine::Render::DrawCapture::Type::k_UnmapSlot);
    EXPECT_EQ(*update, Engine::Render::DrawCapture::Type::k_UpdateSubresourceSlot);
    EXPECT_EQ(*update1, Engine::Render::DrawCapture::Type::k_UpdateSubresource1Slot);
    std::cout << "[ vtable   ] DrawIndexed " << *drawIndexed << ", Map " << *map << ", Unmap " << *unmap << ", UpdateSubresource " << *update << ", UpdateSubresource1 "
              << *update1 << "\n";
}

namespace
{
    // The service on the software device, with the reader of the reference faked.
    struct CloneRig
    {
        Warp Device{};
        Services::Layer Service{};
        DrawCaptureStore Capture{};
        DrawCloneStore Clone{};
        PuppetRequestStore Puppet{};
        bool IsRead{ true };
        Vec3 Reference{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f };
        std::unique_ptr<DrawCloneService> Clones{};
        Spy Spied{};
        ComPtr<ID3D11Buffer> Palette{};

        auto Create(std::uint32_t paletteBytes, D3D11_USAGE usage) -> bool
        {
            if (!Device.Create()) return false;

            Clones = std::make_unique<DrawCloneService>(Service.m_Log, Device.Store, Capture, Clone, Puppet, [this](std::uint32_t) {
                return NodeTranslations{ .IsRead = IsRead, .Nodes = 1, .First = Reference };
            });

            const D3D11_BUFFER_DESC desc{ .ByteWidth = paletteBytes, .Usage = usage, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                .CPUAccessFlags = usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0u };
            if (FAILED(Device.Device->CreateBuffer(&desc, nullptr, Palette.GetAddressOf()))) return false;

            const D3D11_BUFFER_DESC stagingDesc{ .ByteWidth = 4096, .Usage = D3D11_USAGE_STAGING, .CPUAccessFlags = D3D11_CPU_ACCESS_READ };
            if (FAILED(Device.Device->CreateBuffer(&stagingDesc, nullptr, Spied.Staging.GetAddressOf()))) return false;

            Spied.Context = Device.Context.Get();
            s_Spy = &Spied;
            Puppet.SetSourceBiped(0x10005);
            Clone.SetEnabled(true);
            Clone.SetCount(3);
            Clone.SetOffset(Vec3{ .X = 1.0f, .Y = 2.0f, .Z = 3.0f });
            Clones->OnPresent();
            return true;
        }

        ~CloneRig()
        {
            s_Spy = nullptr;
        }

        auto Context() -> ID3D11DeviceContext*
        {
            return Device.Context.Get();
        }

        // One write of the palette as the game does it (Map, fill, Unmap) with the hooks on both sides of the original, then the draw: the original, then the hook.
        auto WriteByMap(const std::vector<std::byte>& palette) -> void
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            ASSERT_TRUE(SUCCEEDED(Context()->Map(Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
            Clones->OnMap(Context(), Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, S_OK, &mapped);
            std::memcpy(mapped.pData, palette.data(), palette.size());
            Clones->OnUnmap(Context(), Palette.Get(), 0);
            Context()->Unmap(Palette.Get(), 0);
        }

        auto Draw() -> void
        {
            SpyDraw(Context());
            Clones->OnIndexedDraw(Context(), k_SpyCalls, DrawArguments{ .Kind = DrawKind::DrawIndexed, .Count = 6 });
        }
    };

    auto Bind(ID3D11DeviceContext* context, ID3D11Buffer* buffer) -> void
    {
        ID3D11Buffer* buffers[1]{ buffer };
        context->VSSetConstantBuffers(12, 1, buffers);
    }
}

TEST(DrawCloneTests, ADrawWithAFreshPaletteNearTheTargetIsDrawnNPlusOneTimesAndTheBindingComesBackExact)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";
    Bind(rig.Context(), rig.Palette.Get());

    // The first draw only learns the buffer.
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, 1u);

    const std::vector<std::byte> palette{ MakePalette(4, Vec3{ .X = 10.5f, .Y = 20.0f, .Z = 30.0f }) };
    rig.WriteByMap(palette);

    rig.Spied.BoundBuffers.clear();
    rig.Spied.FirstTranslations.clear();
    rig.Draw();

    // The original and then the three clones, each with our buffer and the palette moved by i times (1, 2, 3).
    ASSERT_EQ(rig.Spied.BoundBuffers.size(), 4u);
    EXPECT_EQ(rig.Spied.BoundBuffers[0], rig.Palette.Get());
    for (std::size_t i{ 1 }; i < 4; ++i) EXPECT_NE(rig.Spied.BoundBuffers[i], rig.Palette.Get());
    EXPECT_EQ(rig.Spied.BoundBuffers[1], rig.Spied.BoundBuffers[2]);
    ASSERT_EQ(rig.Spied.FirstTranslations.size(), 3u);
    EXPECT_EQ(rig.Spied.Maps, 3u);
    EXPECT_EQ(rig.Spied.Unmaps, 3u);
    for (std::size_t i{ 1 }; i <= 3; ++i)
    {
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].X, 10.5f + static_cast<float>(i));
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].Y, 20.0f + 2.0f * static_cast<float>(i));
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].Z, 30.0f + 3.0f * static_cast<float>(i));
    }

    // The slot has the palette of the game again.
    ComPtr<ID3D11Buffer> after{};
    rig.Context()->VSGetConstantBuffers(12, 1, after.GetAddressOf());
    EXPECT_EQ(after.Get(), rig.Palette.Get());

    // Our map and unmap went to the originals: the shadow saw one write, not four, and the buffer of the clone is not a known one.
    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_EQ(status.State, CloneState::Running);
    EXPECT_EQ(status.KnownBuffers, 1u);
    EXPECT_FLOAT_EQ(status.WritesNear, 1.0f);
    EXPECT_FLOAT_EQ(status.Cloned, 1.0f);
    EXPECT_FLOAT_EQ(status.Emitted, 3.0f);
}

TEST(DrawCloneTests, AStaleFarOrUnknownPaletteIsNotClonedAndNothingChangesInTheBinding)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";
    Bind(rig.Context(), rig.Palette.Get());
    rig.Draw();

    // Near, but a draw went by before the next one: the second draw of the same write is stale.
    rig.WriteByMap(MakePalette(4, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f }));
    rig.Draw();
    const std::uint32_t afterFirst{ rig.Spied.Draws };
    EXPECT_EQ(afterFirst, 2u + 3u);
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, afterFirst + 1);

    // Far from the target.
    rig.WriteByMap(MakePalette(4, Vec3{ .X = 50.0f, .Y = 20.0f, .Z = 30.0f }));
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, afterFirst + 2);

    // A write that cannot be followed (mapped for WRITE, not WRITE_DISCARD or WRITE_NO_OVERWRITE).
    D3D11_MAPPED_SUBRESOURCE mapped{};
    ASSERT_TRUE(SUCCEEDED(rig.Context()->Map(rig.Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
    rig.Clones->OnMap(rig.Context(), rig.Palette.Get(), 0, D3D11_MAP_WRITE, S_OK, &mapped);
    rig.Context()->Unmap(rig.Palette.Get(), 0);
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, afterFirst + 3);

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_GT(status.StaleNear, 0.0f);
    EXPECT_GT(status.WritesFar, 0.0f);
    EXPECT_GT(status.WritesUnknown, 0.0f);

    ComPtr<ID3D11Buffer> after{};
    rig.Context()->VSGetConstantBuffers(12, 1, after.GetAddressOf());
    EXPECT_EQ(after.Get(), rig.Palette.Get());
}

TEST(DrawCloneTests, AnUpdateOfAWholeDefaultBufferIsFollowedAndAPartialOneIsUnknown)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DEFAULT)) GTEST_SKIP() << "No software D3D11 device.";
    Bind(rig.Context(), rig.Palette.Get());
    rig.Draw();

    const std::vector<std::byte> palette{ MakePalette(4, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.5f }) };
    rig.Context()->UpdateSubresource(rig.Palette.Get(), 0, nullptr, palette.data(), 0, 0);
    rig.Clones->OnUpdateSubresource(rig.Context(), rig.Palette.Get(), 0, nullptr, palette.data());
    rig.Spied.FirstTranslations.clear();
    rig.Draw();

    // Only the clones are read back (the staging buffer has the size of our buffer).
    ASSERT_EQ(rig.Spied.FirstTranslations.size(), 3u);
    EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[0].X, 11.0f);
    EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[0].Y, 22.0f);
    EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[0].Z, 33.5f);
}

TEST(DrawCloneTests, ABindingWithAnOffsetIsRestoredWithTheSameOffsetAndConstants)
{
    CloneRig rig{};
    if (!rig.Create(960, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";

    ComPtr<ID3D11DeviceContext1> context1{};
    if (FAILED(rig.Context()->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf())))) GTEST_SKIP() << "No ID3D11DeviceContext1.";

    ID3D11Buffer* buffers[1]{ rig.Palette.Get() };
    const UINT first{ 16 };
    const UINT count{ 16 };
    context1->VSSetConstantBuffers1(12, 1, buffers, &first, &count);
    rig.Draw();
    rig.WriteByMap(MakePalette(20, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f }));
    rig.Spied.BoundBuffers.clear();
    rig.Draw();
    EXPECT_EQ(rig.Spied.BoundBuffers.size(), 4u);

    ComPtr<ID3D11Buffer> after{};
    UINT afterFirst{ 99 };
    UINT afterCount{ 99 };
    context1->VSGetConstantBuffers1(12, 1, after.GetAddressOf(), &afterFirst, &afterCount);
    EXPECT_EQ(after.Get(), rig.Palette.Get());
    EXPECT_EQ(afterFirst, first);
    EXPECT_EQ(afterCount, count);

    // And a binding made with the plain method comes back as the plain method reports it.
    context1->VSSetConstantBuffers(12, 1, buffers);
    UINT plainFirst{ 99 };
    UINT plainCount{ 99 };
    ComPtr<ID3D11Buffer> plain{};
    context1->VSGetConstantBuffers1(12, 1, plain.GetAddressOf(), &plainFirst, &plainCount);
    rig.WriteByMap(MakePalette(20, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f }));
    rig.Draw();

    ComPtr<ID3D11Buffer> plainAfter{};
    UINT plainAfterFirst{ 77 };
    UINT plainAfterCount{ 77 };
    context1->VSGetConstantBuffers1(12, 1, plainAfter.GetAddressOf(), &plainAfterFirst, &plainAfterCount);
    EXPECT_EQ(plainAfter.Get(), rig.Palette.Get());
    EXPECT_EQ(plainAfterFirst, plainFirst);
    EXPECT_EQ(plainAfterCount, plainCount);
    std::cout << "[ binding  ] plain Set reads back first " << plainFirst << ", constants " << plainCount << "\n";
}

TEST(DrawCloneTests, TheReferencePausesAndStopsTheClone)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Running);

    // A capture in progress pauses it and a source that is not read says so.
    rig.Capture.SetRunning(true);
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Paused);
    rig.Capture.SetRunning(false);
    rig.IsRead = false;
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::NoReading);
    rig.IsRead = true;
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Running);

    // The source goes away: it turns itself off and says why.
    rig.Puppet.SetSourceBiped(k_NoHandle);
    rig.Clones->OnPresent();
    EXPECT_FALSE(rig.Clone.IsEnabled());
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::SourceLost);

    // Turned on again it runs, and a Stop turns it off and nothing runs after it.
    rig.Puppet.SetSourceBiped(0x10005);
    rig.Clone.SetEnabled(true);
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Running);
    rig.Clones->Stop();
    EXPECT_FALSE(rig.Clone.IsEnabled());
    rig.Clone.SetEnabled(true);
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Off);
    rig.Clones->Resume();
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Running);
}

TEST(DrawCloneTests, AWriteMadeBeforeAPauseIsNotFreshWhenTheCloneRunsAgain)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";
    Bind(rig.Context(), rig.Palette.Get());
    rig.Draw();
    rig.WriteByMap(MakePalette(4, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f }));

    // The capture runs and ends with no draw of the context in between (the counter did not advance): the write must not look fresh.
    rig.Capture.SetRunning(true);
    rig.Clones->OnPresent();
    rig.Capture.SetRunning(false);
    rig.Clones->OnPresent();
    EXPECT_EQ(rig.Clone.GetStatus().State, CloneState::Running);

    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1);
}

TEST(DrawCloneTests, AMapForNoOverwriteIsUnknownAndNotShadowed)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";
    Bind(rig.Context(), rig.Palette.Get());
    rig.Draw();

    D3D11_MAPPED_SUBRESOURCE mapped{};
    ASSERT_TRUE(SUCCEEDED(rig.Context()->Map(rig.Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
    const std::vector<std::byte> palette{ MakePalette(4, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f }) };
    std::memcpy(mapped.pData, palette.data(), palette.size());
    rig.Clones->OnMap(rig.Context(), rig.Palette.Get(), 0, D3D11_MAP_WRITE_NO_OVERWRITE, S_OK, &mapped);
    rig.Clones->OnUnmap(rig.Context(), rig.Palette.Get(), 0);
    rig.Context()->Unmap(rig.Palette.Get(), 0);

    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1);
    rig.Clones->OnPresent();
    EXPECT_GT(rig.Clone.GetStatus().WritesUnknown, 0.0f);
    EXPECT_FLOAT_EQ(rig.Clone.GetStatus().WritesNear, 0.0f);
}

TEST(DrawCloneTests, AnotherThreadOrAnotherContextIsNotFollowed)
{
    CloneRig rig{};
    if (!rig.Create(192, D3D11_USAGE_DYNAMIC)) GTEST_SKIP() << "No software D3D11 device.";
    Bind(rig.Context(), rig.Palette.Get());
    rig.Draw();

    // A write from another thread does not touch the shadow, so the draw after it clones nothing.
    const std::vector<std::byte> palette{ MakePalette(4, Vec3{ .X = 10.0f, .Y = 20.0f, .Z = 30.0f }) };
    D3D11_MAPPED_SUBRESOURCE mapped{};
    ASSERT_TRUE(SUCCEEDED(rig.Context()->Map(rig.Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)));
    std::memcpy(mapped.pData, palette.data(), palette.size());
    std::thread other{ [&] {
        rig.Clones->OnMap(rig.Context(), rig.Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, S_OK, &mapped);
        rig.Clones->OnUnmap(rig.Context(), rig.Palette.Get(), 0);
    } };
    other.join();
    rig.Context()->Unmap(rig.Palette.Get(), 0);

    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1);

    // The overlay does not count either.
    {
        const DrawCaptureStore::OverlayScope overlay{};
        rig.Clones->OnMap(rig.Context(), rig.Palette.Get(), 0, D3D11_MAP_WRITE_DISCARD, S_OK, &mapped);
    }
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 2);
}
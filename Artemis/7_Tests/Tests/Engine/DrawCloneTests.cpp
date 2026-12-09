#include <gtest/gtest.h>

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Puppet.State;
import Engine.Base.Puppet.Type;
import Blam.Layout.Object.Type;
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
    using Engine::Base::Puppet::Type::MirrorMatrices;
    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Render::DrawCapture::State::DrawCaptureStore;
    using Engine::Render::DrawCapture::State::DrawCloneStore;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Engine::Render::DrawCapture::System::AddPaletteShadow;
    using Engine::Render::DrawCapture::System::BuildMirrorPalette;
    using Engine::Render::DrawCapture::System::BuildPaletteLists;
    using Engine::Render::DrawCapture::System::ComputeSkin;
    using Engine::Render::DrawCapture::System::ComputeSkins;
    using Engine::Render::DrawCapture::System::DescribeModeStatus;
    using Engine::Render::DrawCapture::System::FindNearestSkin;
    using Engine::Render::DrawCapture::System::FormatPaletteDump;
    using Engine::Render::DrawCapture::System::CollectSetObjects;
    using Engine::Render::DrawCapture::System::ComputeObjectSkins;
    using Engine::Render::DrawCapture::System::IsListCovered;
    using Engine::Render::DrawCapture::System::MatchPaletteSet;
    using Engine::Render::DrawCapture::System::MeasureEntry;
    using Engine::Render::DrawCapture::System::MeasureLateRead;
    using Engine::Render::DrawCapture::System::RecordLateFailed;
    using Engine::Render::DrawCapture::System::RecordLateRead;
    using Engine::Render::DrawCapture::System::OrderPaletteLists;
    using Engine::Render::DrawCapture::System::ReadModeLayout;
    using Engine::Render::DrawCapture::System::RecordMatch;
    using Engine::Render::DrawCapture::System::SummarizeMode;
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
    using Engine::Render::DrawCapture::Type::DumpObject;
    using Engine::Render::DrawCapture::Type::EntryMeasure;
    using Engine::Render::DrawCapture::Type::DumpWrite;
    using Engine::Render::DrawCapture::Type::LateMeasure;
    using Engine::Render::DrawCapture::Type::ReadTrace;
    using Engine::Render::DrawCapture::Type::TargetReadPoint;
    using Engine::Render::DrawCapture::Type::ObjectLinks;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeShape;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteDump;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::PaletteMatch;
    using Engine::Render::DrawCapture::Type::PaletteSource;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetSources;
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
    EXPECT_EQ(k_MaxClones, 256u);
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
    EXPECT_EQ(k_MaxCloneDraws, 32768u);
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
    EXPECT_EQ(store.GetCount(), 256u);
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
        TargetSources Sources{};
        std::unique_ptr<DrawCloneService> Clones{};
        Spy Spied{};
        ComPtr<ID3D11Buffer> Palette{};

        auto Create(std::uint32_t paletteBytes, D3D11_USAGE usage) -> bool
        {
            if (!Device.Create()) return false;

            Clones = std::make_unique<DrawCloneService>(Service.m_Log, Device.Store, Capture, Clone, Puppet, Service.m_SettingsStore, [this](std::uint32_t) {
                return NodeTranslations{ .IsRead = IsRead, .Nodes = 1, .First = Reference };
            }, Sources);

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

// RE-G2c (D424): the palette of the clone from matrices of our own. The skin of a node, the palette lists of a model, the model read from memory, the match of
// a palette by content, the palette built from the skins, the dump, and the service on the software device with a fake mirror and a fake model.
namespace
{
    auto IdentityMatrix(float x, float y, float z) -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { x, y, z } };
    }

    auto Skin(float x, float y, float z) -> SkinMatrix
    {
        return SkinMatrix{ .Values = { 1.0f, 0.0f, 0.0f, x, 0.0f, 1.0f, 0.0f, y, 0.0f, 0.0f, 1.0f, z } };
    }

    // The skins one after the other as the engine writes them, then padding matrices of zeros.
    auto SkinBytes(const std::vector<SkinMatrix>& skins, std::size_t padding = 0) -> std::vector<std::byte>
    {
        std::vector<std::byte> bytes((skins.size() + padding) * 48, std::byte{ 0 });
        for (std::size_t index{ 0 }; index < skins.size(); ++index) std::memcpy(bytes.data() + (index * 48), skins[index].Values.data(), 48);
        return bytes;
    }

    auto MakeMode(std::uint32_t nodes, std::vector<PaletteList> lists) -> ModeLayout
    {
        ModeLayout mode{ .Status = ModeStatus::Ok, .Tag = 1, .NodeCount = nodes, .Lists = std::move(lists) };
        mode.MatchOrder = OrderPaletteLists(mode.Lists);
        return mode;
    }

    // An object of the set that has only the skins of its mirror (no slot) and the model.
    auto MirrorObject(const ModeLayout& mode, const std::vector<SkinMatrix>& skins) -> SetObject
    {
        return SetObject{ .Handle = 0x10005, .Mode = &mode, .IsSkinned = true, .Skins = skins };
    }

    // return: The match of a palette against one object with the skins of the mirror.
    auto MatchPalette(const ModeLayout& mode, const std::vector<SkinMatrix>& skins, std::span<const std::byte> palette) -> PaletteMatch
    {
        const SetObject object{ MirrorObject(mode, skins) };
        return MatchPaletteSet(std::span<const SetObject>{ &object, 1 }, palette);
    }

    // The model of a target in memory as the engine keeps it: the header, the nodes with their inverse matrices, the meshes, the node maps and their lists of nodes.
    // The dirs are in units of 4 bytes from the start of the memory, which is what the fake functions of the sources resolve.
    struct FakeMode
    {
        std::vector<std::byte> Memory{ std::vector<std::byte>(0x4000) };
        std::size_t Next{ 0x100 };
        std::uint32_t Tag{ 0x1234 };

        template <typename T>
        auto PutValue(std::size_t offset, T value) -> void
        {
            std::memcpy(Memory.data() + offset, &value, sizeof(T));
        }

        auto Allocate(std::size_t bytes) -> std::size_t
        {
            const std::size_t at{ Next };
            Next += (bytes + 3) & ~static_cast<std::size_t>(3);
            return at;
        }

        auto PutBlock(std::size_t offset, std::size_t count, std::size_t elements) -> void
        {
            this->PutValue<std::int32_t>(offset, static_cast<std::int32_t>(count));
            this->PutValue<std::uint32_t>(offset + 4, static_cast<std::uint32_t>(elements / 4));
        }

        // param inverseStep: The inverse matrix of node n has its translation x at n times this.
        FakeMode(std::uint16_t flags, std::uint32_t nodes, const std::vector<std::int8_t>& rigid, const std::vector<std::vector<std::uint8_t>>& maps, float inverseStep = 0.0f)
        {
            this->PutValue<std::uint16_t>(0x04, flags);

            const std::size_t nodeAt{ this->Allocate(nodes * 0x60) };
            for (std::uint32_t node{ 0 }; node < nodes; ++node)
            {
                const BoneMatrix inverse{ IdentityMatrix(static_cast<float>(node) * inverseStep, 0.0f, 0.0f) };
                std::memcpy(Memory.data() + nodeAt + (node * 0x60) + 0x28, &inverse, sizeof(inverse));
            }
            this->PutBlock(0x30, nodes, nodeAt);

            const std::size_t meshAt{ this->Allocate(rigid.size() * 0x5C) };
            for (std::size_t mesh{ 0 }; mesh < rigid.size(); ++mesh) this->PutValue<std::int8_t>(meshAt + (mesh * 0x5C) + 0x2E, rigid[mesh]);
            this->PutBlock(0x68, rigid.size(), meshAt);

            const std::size_t mapAt{ this->Allocate(maps.size() * 0x0C) };
            for (std::size_t map{ 0 }; map < maps.size(); ++map)
            {
                const std::size_t listAt{ this->Allocate(maps[map].size()) };
                if (!maps[map].empty()) std::memcpy(Memory.data() + listAt, maps[map].data(), maps[map].size());
                this->PutBlock(mapAt + (map * 0x0C), maps[map].size(), listAt);
            }
            this->PutBlock(0xB0, maps.size(), mapAt);
        }

        FakeMode(const FakeMode&) = delete;
        auto operator=(const FakeMode&) -> FakeMode& = delete;

        auto Sources() -> TargetSources
        {
            TargetSources sources{};
            sources.ResolveTag = [this](std::uint32_t tag) -> std::uintptr_t { return tag == Tag ? reinterpret_cast<std::uintptr_t>(Memory.data()) : 0; };
            sources.ResolveData = [this](std::uint32_t dir) -> std::uintptr_t { return reinterpret_cast<std::uintptr_t>(Memory.data()) + (static_cast<std::size_t>(dir) * 4); };
            sources.Read = [this](std::uintptr_t address, void* destination, std::size_t bytes)
            {
                const std::uintptr_t base{ reinterpret_cast<std::uintptr_t>(Memory.data()) };
                if (address < base || address + bytes > base + Memory.size()) return false;
                std::memcpy(destination, reinterpret_cast<const void*>(address), bytes);
                return true;
            };
            return sources;
        }
    };
}

TEST(DrawCloneTests, TheSkinOfANodeIsTheProductOfItsMatrixAndItsInverseWrittenByRows)
{
    EXPECT_EQ(ComputeSkin(IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f)).Values, Skin(0.0f, 0.0f, 0.0f).Values);
    EXPECT_EQ(ComputeSkin(IdentityMatrix(5.0f, 6.0f, 7.0f), IdentityMatrix(0.0f, 0.0f, 0.0f)).Values, Skin(5.0f, 6.0f, 7.0f).Values);

    // By hand: the node has scale 2, a quarter turn (forward (0, 1, 0), left (-1, 0, 0), up (0, 0, 1)) and position (10, 0, 0). The inverse has scale 0.25, no
    // rotation and position (1, 2, 3). Scale 2 * 0.25 = 0.5. Translation = 2 * ((1, 2, 3) times the rotation = (-2, 1, 3)) + (10, 0, 0) = (6, 2, 6).
    const BoneMatrix node{ .Scale = 2.0f, .Rotation = { 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { 10.0f, 0.0f, 0.0f } };
    BoneMatrix inverse{ IdentityMatrix(1.0f, 2.0f, 3.0f) };
    inverse.Scale = 0.25f;

    const std::array<float, 12> expected{ 0.0f, -0.5f, 0.0f, 6.0f, 0.5f, 0.0f, 0.0f, 2.0f, 0.0f, 0.0f, 0.5f, 6.0f };
    const SkinMatrix skin{ ComputeSkin(node, inverse) };
    for (std::size_t element{ 0 }; element < expected.size(); ++element) EXPECT_NEAR(skin.Values[element], expected[element], 1.0e-5f) << element;

    // Two quarter turns make a half turn: the rotation of the inverse is applied first.
    const BoneMatrix turn{ .Scale = 1.0f, .Rotation = { 0.0f, 1.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f }, .Translation = { 0.0f, 0.0f, 0.0f } };
    const SkinMatrix half{ ComputeSkin(turn, turn) };
    const std::array<float, 12> halfExpected{ -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f };
    for (std::size_t element{ 0 }; element < halfExpected.size(); ++element) EXPECT_NEAR(half.Values[element], halfExpected[element], 1.0e-5f) << element;
}

TEST(DrawCloneTests, TheSkinsNeedAMirrorWithTheNodesOfTheModel)
{
    ModeLayout mode{ MakeMode(3, { PaletteList{ .Mesh = -1, .Nodes = { 0 } } }) };
    mode.Inverses = { IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f) };

    std::vector<SkinMatrix> skins{};
    const std::vector<BoneMatrix> three{ IdentityMatrix(1.0f, 0.0f, 0.0f), IdentityMatrix(2.0f, 0.0f, 0.0f), IdentityMatrix(3.0f, 0.0f, 0.0f) };
    ASSERT_TRUE(ComputeSkins(three, mode, skins));
    ASSERT_EQ(skins.size(), 3u);
    EXPECT_FLOAT_EQ(skins[2].Values[3], 3.0f);

    // A mirror of another size: no skins, and the summary says so.
    const std::vector<BoneMatrix> four{ three[0], three[1], three[2], three[2] };
    EXPECT_FALSE(ComputeSkins(four, mode, skins));
    EXPECT_TRUE(skins.empty());
    EXPECT_EQ(SummarizeMode(mode, 4).Status, ModeStatus::NodeMismatch);
    EXPECT_EQ(SummarizeMode(mode, 3).Status, ModeStatus::Ok);
    EXPECT_EQ(SummarizeMode(mode, 3).Lists.size(), 1u);

    // A model that was not read gives no skins.
    mode.Status = ModeStatus::BadMode;
    EXPECT_FALSE(ComputeSkins(three, mode, skins));
}

TEST(DrawCloneTests, ThePaletteListsOfAModelAreTheRigidNodeAllTheNodesOrTheNodeMapOfEachMesh)
{
    // No node maps: a rigid mesh is its node alone, the others have all the nodes, a rigid node out of range gives no list. The list of node 0 is always first.
    const std::vector<PaletteList> plain{ BuildPaletteLists(ModeShape{ .NodeCount = 3, .RigidNodes = { -1, 2, 9 } }) };
    ASSERT_EQ(plain.size(), 3u);
    EXPECT_EQ(plain[0].Mesh, -1);
    EXPECT_EQ(plain[0].Nodes, (std::vector<std::uint8_t>{ 0 }));
    EXPECT_EQ(plain[1].Mesh, 0);
    EXPECT_EQ(plain[1].Nodes, (std::vector<std::uint8_t>{ 0, 1, 2 }));
    EXPECT_EQ(plain[2].Mesh, 1);
    EXPECT_EQ(plain[2].Nodes, (std::vector<std::uint8_t>{ 2 }));

    // With node maps: the map of each mesh, in order, and the meshes without nodes give nothing.
    const std::vector<PaletteList> mapped{ BuildPaletteLists(ModeShape{ .NodeCount = 8, .RigidNodes = { -1, -1, -1 }, .NodeMaps = { { 0, 4, 5 }, {}, { 7 } } }) };
    ASSERT_EQ(mapped.size(), 3u);
    EXPECT_EQ(mapped[1].Mesh, 0);
    EXPECT_EQ(mapped[1].Nodes, (std::vector<std::uint8_t>{ 0, 4, 5 }));
    EXPECT_EQ(mapped[2].Mesh, 2);

    // The order to try: most matrices first, the repeated lists out.
    const std::vector<PaletteList> lists{ PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } }, PaletteList{ .Mesh = 1, .Nodes = { 0 } },
        PaletteList{ .Mesh = 2, .Nodes = { 3, 4, 5 } }, PaletteList{ .Mesh = 3, .Nodes = { 1, 2 } } };
    EXPECT_EQ(OrderPaletteLists(lists), (std::vector<std::uint32_t>{ 3, 1, 0 }));
}

TEST(DrawCloneTests, TheModelIsReadFromMemoryWithItsListsAndInverses)
{
    FakeMode plain{ 0x0000, 3, { -1, 2 }, {}, 0.25f };
    const ModeLayout mode{ ReadModeLayout(plain.Sources(), plain.Tag) };
    ASSERT_EQ(mode.Status, ModeStatus::Ok);
    EXPECT_EQ(mode.NodeCount, 3u);
    EXPECT_EQ(mode.MeshCount, 2u);
    EXPECT_FALSE(mode.HasNodeMaps);
    ASSERT_EQ(mode.Inverses.size(), 3u);
    EXPECT_FLOAT_EQ(mode.Inverses[2].Translation[0], 0.5f);
    EXPECT_FLOAT_EQ(mode.Inverses[2].Scale, 1.0f);
    ASSERT_EQ(mode.Lists.size(), 3u);
    EXPECT_EQ(mode.Lists[1].Nodes, (std::vector<std::uint8_t>{ 0, 1, 2 }));
    EXPECT_EQ(mode.Lists[2].Nodes, (std::vector<std::uint8_t>{ 2 }));

    FakeMode mapped{ 0x0004, 3, { -1, -1 }, { { 1, 2 }, { 0 } } };
    const ModeLayout withMaps{ ReadModeLayout(mapped.Sources(), mapped.Tag) };
    ASSERT_EQ(withMaps.Status, ModeStatus::Ok);
    EXPECT_TRUE(withMaps.HasNodeMaps);
    EXPECT_EQ(withMaps.Flags, 0x0004u);
    ASSERT_EQ(withMaps.Lists.size(), 3u);
    EXPECT_EQ(withMaps.Lists[1].Nodes, (std::vector<std::uint8_t>{ 1, 2 }));
    EXPECT_EQ(withMaps.MatchOrder, (std::vector<std::uint32_t>{ 1, 0 }));

    // What does not read: no tag, a tag without address, no functions, a node of a map out of range, a model without nodes.
    EXPECT_EQ(ReadModeLayout(mapped.Sources(), 0).Status, ModeStatus::NoTag);
    EXPECT_EQ(ReadModeLayout(mapped.Sources(), 0x4321).Status, ModeStatus::Unresolved);
    EXPECT_EQ(ReadModeLayout(TargetSources{}, mapped.Tag).Status, ModeStatus::Unresolved);
    FakeMode outOfRange{ 0x0004, 3, { -1 }, { { 1, 3 } } };
    EXPECT_EQ(ReadModeLayout(outOfRange.Sources(), outOfRange.Tag).Status, ModeStatus::BadMode);
    FakeMode empty{ 0x0000, 0, {}, {} };
    EXPECT_EQ(ReadModeLayout(empty.Sources(), empty.Tag).Status, ModeStatus::BadMode);
    EXPECT_NE(DescribeModeStatus(ModeStatus::Ok), DescribeModeStatus(ModeStatus::BadMode));
}

TEST(DrawCloneTests, APaletteMatchesTheLongestListWhoseEntriesAreTheSkinsAndTheTolerancesAreThoseOfTheTask)
{
    // Skins of nodes 0..3 along x, and node 4 almost where node 1 is.
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 0.0f, 0.0f), Skin(2.0f, 0.0f, 0.0f), Skin(3.0f, 0.0f, 0.0f), Skin(1.1f, 0.0f, 0.0f) };
    const ModeLayout mode{ MakeMode(5, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2, 3 } }, PaletteList{ .Mesh = 1, .Nodes = { 1, 2 } },
        PaletteList{ .Mesh = 2, .Nodes = { 4, 2 } } }) };

    // Exact, with padding after the three matrices: the list of three, with no error.
    PaletteMatch match{ MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2], skins[3] }, 2)) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.List, 1);
    EXPECT_EQ(match.Count, 3u);
    EXPECT_FLOAT_EQ(match.TranslationError, 0.0f);
    EXPECT_FLOAT_EQ(match.RotationError, 0.0f);

    // Inside the tolerance (0.2 wu, 0.05 in an element): still the list of three, and the errors are the largest ones.
    SkinMatrix inside{ skins[2] };
    inside.Values[3] += 0.2f;
    inside.Values[1] += 0.05f;
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], inside, skins[3] }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 3u);
    EXPECT_NEAR(match.TranslationError, 0.2f, 1.0e-4f);
    EXPECT_NEAR(match.RotationError, 0.05f, 1.0e-4f);

    // One entry out of the translation tolerance (0.4) or of the rotation one (0.1): the list of three fails and the one of two wins.
    SkinMatrix outside{ skins[3] };
    outside.Values[3] += 0.4f;
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2], outside }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 2u);
    SkinMatrix turned{ skins[3] };
    turned.Values[5] += 0.1f;
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2], turned }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 2u);

    // A palette of two matrices cannot match the list of three (k < c is not tried).
    match = MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2] }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Count, 2u);

    // Nothing in common with the lists, and a palette smaller than one matrix.
    EXPECT_FALSE(MatchPalette(mode, skins, SkinBytes({ Skin(9.0f, 9.0f, 9.0f), Skin(9.0f, 9.0f, 9.0f) })).IsMatch);
    EXPECT_FALSE(MatchPalette(mode, skins, std::span<const std::byte>{}).IsMatch);

    // The same length in two lists: the smaller error wins. Node 4 is 0.1 from node 1.
    EXPECT_EQ(MatchPalette(mode, skins, SkinBytes({ skins[1], skins[2] })).List, 2);
    EXPECT_EQ(MatchPalette(mode, skins, SkinBytes({ skins[4], skins[2] })).List, 3);
}

TEST(DrawCloneTests, ThePaletteOfTheMirrorHasTheSkinsMovedAndTheShadowPaddingUntouched)
{
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 2.0f, 3.0f), Skin(4.0f, 5.0f, 6.0f) };
    const PaletteList list{ .Mesh = 0, .Nodes = { 2, 1 } };

    // A shadow of 2 matrices and 16 bytes of padding, with a pattern.
    std::vector<std::byte> shadow(2 * 48 + 16);
    for (std::size_t i{ 0 }; i < shadow.size(); ++i) shadow[i] = static_cast<std::byte>(0xA0 + (i % 7));

    std::vector<std::byte> output(4096, std::byte{ 0xEE });
    ASSERT_TRUE(BuildMirrorPalette(skins, list, Vec3{ .X = 1.0f, .Y = 10.0f, .Z = 100.0f }, shadow, output));

    std::array<float, 12> first{};
    std::array<float, 12> second{};
    std::memcpy(first.data(), output.data(), 48);
    std::memcpy(second.data(), output.data() + 48, 48);
    EXPECT_FLOAT_EQ(first[3], 5.0f);
    EXPECT_FLOAT_EQ(first[7], 15.0f);
    EXPECT_FLOAT_EQ(first[11], 106.0f);
    EXPECT_FLOAT_EQ(first[0], 1.0f);
    EXPECT_FLOAT_EQ(second[3], 2.0f);
    EXPECT_FLOAT_EQ(second[7], 12.0f);
    EXPECT_FLOAT_EQ(second[11], 103.0f);
    EXPECT_EQ(std::memcmp(output.data() + 96, shadow.data() + 96, 16), 0);
    EXPECT_EQ(output[112], std::byte{ 0xEE });

    // The list does not fit the shadow, the output or the skins: nothing is written.
    std::vector<std::byte> tiny(64, std::byte{ 0 });
    EXPECT_FALSE(BuildMirrorPalette(skins, list, Vec3{}, shadow, tiny));
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{ .Nodes = { 1, 2, 1 } }, Vec3{}, shadow, output));
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{ .Nodes = { 1, 7 } }, Vec3{}, shadow, output));
    EXPECT_FALSE(BuildMirrorPalette(skins, PaletteList{}, Vec3{}, shadow, output));
}

TEST(DrawCloneTests, TheNearestSkinTheMatchHistogramAndTheDumpTellWhereAnEntryDoesNotMatch)
{
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 0.0f, 0.0f), Skin(2.0f, 0.0f, 0.0f) };
    const std::vector<std::byte> entry{ SkinBytes({ Skin(1.9f, 0.0f, 0.0f) }) };
    const ModeLayout nearestMode{ MakeMode(3, { PaletteList{ .Nodes = { 0 } } }) };
    const SetObject nearestObject{ MirrorObject(nearestMode, skins) };
    const auto nearest{ FindNearestSkin(std::span<const SetObject>{ &nearestObject, 1 }, entry) };
    EXPECT_EQ(nearest.Object, 0);
    EXPECT_EQ(nearest.Node, 2);
    EXPECT_NEAR(nearest.Error, 0.1f / 0.30f, 1.0e-3f);
    EXPECT_EQ(FindNearestSkin(std::span<const SetObject>{}, entry).Node, -1);

    // The histogram counts sizes and the errors.
    CloneFrameCounts counts{};
    RecordMatch(counts, PaletteMatch{ .IsMatch = true, .List = 1, .Count = 70, .TranslationError = 0.1f, .RotationError = 0.02f });
    RecordMatch(counts, PaletteMatch{ .IsMatch = true, .List = 2, .Count = 42, .TranslationError = 0.2f, .RotationError = 0.01f });
    RecordMatch(counts, PaletteMatch{ .IsMatch = true, .List = 1, .Count = 70, .TranslationError = 0.05f, .RotationError = 0.03f });
    EXPECT_EQ(counts.MatchedWrites, 3u);
    EXPECT_EQ(counts.Matched[0].Count, 70u);
    EXPECT_EQ(counts.Matched[0].Times, 2u);
    EXPECT_EQ(counts.Matched[1].Count, 42u);
    EXPECT_FLOAT_EQ(counts.MaxTranslationError, 0.2f);
    EXPECT_FLOAT_EQ(counts.MaxRotationError, 0.03f);
    EXPECT_NEAR(counts.SumTranslationError, 0.35, 1.0e-6);

    CloneFrameCounts other{ .MatchedWrites = 4 };
    other.Matched[0] = Engine::Render::DrawCapture::Type::MatchTally{ .Count = 42, .Times = 4 };
    const DrawCloneStatus status{ SummarizeCloneFrames({ counts, other }, CloneState::Running) };
    EXPECT_FLOAT_EQ(status.MatchedWrites, 3.5f);
    ASSERT_GE(status.Matches.size(), 2u);
    EXPECT_EQ(status.Matches[0].Count, 42u);
    EXPECT_FLOAT_EQ(status.Matches[0].Times, 2.5f);
    EXPECT_FLOAT_EQ(status.MaxTranslationError, 0.2f);

    // The dump: a write that matches the list, with its second entry being the nearest to another node, and a write that matches nothing.
    PaletteDump dump{};
    dump.Objects.push_back(DumpObject{ .Handle = 0x10005, .Mode = MakeMode(3, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } } }),
        .Matrices = { IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(1.0f, 0.0f, 0.0f), IdentityMatrix(2.0f, 0.0f, 0.0f) }, .Skins = skins, .HasSlot = true,
        .SlotCurrent = skins, .SlotPrevious = skins });
    dump.Writes.push_back(DumpWrite{ .Buffer = 0x1000, .ByteWidth = 192, .Matrices = 4, .Pass = 0x26E500,
        .Match = PaletteMatch{ .IsMatch = true, .List = 1, .Count = 2, .TranslationError = 0.1f, .RotationError = 0.0f, .Object = 0, .HasSlot = true },
        .Bytes = SkinBytes({ skins[1], skins[1] }, 2) });
    dump.Writes.push_back(DumpWrite{ .Buffer = 0x2000, .ByteWidth = 96, .Matrices = 2, .Bytes = SkinBytes({ skins[0], Skin(9.0f, 0.0f, 0.0f) }) });

    const std::string text{ FormatPaletteDump(dump) };
    EXPECT_NE(text.find("writes near the set in the frame: 2"), std::string::npos);
    EXPECT_NE(text.find("object 0 list 1 (mesh 0) c 2"), std::string::npos);
    EXPECT_NE(text.find("list node 2 t 0.000 translation 1.0000 rotation 0.0000 DIFFERENT"), std::string::npos);
    EXPECT_NE(text.find("list node 1 t 0.000 translation 0.0000 rotation 0.0000\n"), std::string::npos);
    EXPECT_NE(text.find("Sa[n] of the slot, current frame (3)"), std::string::npos);
    EXPECT_NE(text.find("(padding)"), std::string::npos);
    EXPECT_NE(text.find("list none"), std::string::npos);
    EXPECT_NE(text.find("S[n] = M[n] x Inv[n]"), std::string::npos);
}

TEST(DrawCloneTests, TheStoreKeepsTheMatchSwitchTheSourceAndTheDumpRequest)
{
    DrawCloneStore store{};
    EXPECT_TRUE(store.IsMatchByContent());
    EXPECT_EQ(store.GetPaletteSource(), PaletteSource::Engine);
    EXPECT_FALSE(store.TakeDumpRequest());

    store.SetMatchByContent(false);
    store.SetPaletteSource(PaletteSource::Mirror);
    store.RequestDump();
    EXPECT_FALSE(store.IsMatchByContent());
    EXPECT_EQ(store.GetPaletteSource(), PaletteSource::Mirror);
    EXPECT_TRUE(store.TakeDumpRequest());
    EXPECT_FALSE(store.TakeDumpRequest());
}

namespace
{
    // A rig with a fake model (3 nodes, node maps { 1, 2 } and { 0 }) and a fake mirror whose node n is at (10 + n / 2, 20, 30), 0.0 .. 1.0 wu from the reference.
    struct MatchRig
    {
        CloneRig Rig{};
        FakeMode Mode{ 0x0004, 3, { -1, -1 }, { { 1, 2 }, { 0 } } };
        std::uint32_t MirrorNodes{ 3 };

        // With a child (a weapon): the target has it as its child, it has the same model, hangs 0.8 wu away in y and has a slot whose previous frame is 0.1 wu
        // behind in x.
        bool Child{ false };

        static auto NodeSkin(std::uint32_t node) -> SkinMatrix
        {
            return Skin(10.0f + static_cast<float>(node) * 0.5f, 20.0f, 30.0f);
        }

        // param paletteBytes: The size of the palette buffer. The default is 3 matrices, the 2 of the list of the first mesh and 1 of padding.
        auto Create(PaletteSource source, bool isMatching, std::uint32_t paletteBytes = 144) -> bool
        {
            Rig.Sources = Mode.Sources();
            Rig.Sources.ReadMatrices = [this](std::uint32_t handle, MirrorMatrices& output)
            {
                const bool isChild{ handle == 0x10006 };
                output = MirrorMatrices{};
                if (isChild && !Child) return false;

                output.IsRead = true;
                output.ModelTag = Mode.Tag;
                const float y{ isChild ? 20.8f : 20.0f };
                for (std::uint32_t node{ 0 }; node < MirrorNodes; ++node) output.Matrices.push_back(IdentityMatrix(10.0f + static_cast<float>(node) * 0.5f, y, 30.0f));
                if (!isChild && Child) output.ChildHandle = 0x10006;
                if (isChild)
                {
                    output.HasSlot = true;
                    output.SlotCurrent = output.Matrices;
                    output.SlotPrevious = output.Matrices;
                    for (BoneMatrix& matrix : output.SlotPrevious) matrix.Translation[0] -= 0.1f;
                }
                return true;
            };
            Rig.Clone.SetPaletteSource(source);
            Rig.Clone.SetMatchByContent(isMatching);
            if (!Rig.Create(paletteBytes, D3D11_USAGE_DYNAMIC)) return false;

            Bind(Rig.Context(), Rig.Palette.Get());
            Rig.Draw();
            return true;
        }
    };
}

TEST(DrawCloneTests, AWriteThatMatchesAListOfTheModelIsClonedAndOneThatMatchesNothingIsNot)
{
    MatchRig match{};
    if (!match.Create(PaletteSource::Engine, true)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ match.Rig };

    // The palette of the first mesh of the map: nodes 1 and 2, then two matrices of padding.
    rig.WriteByMap(SkinBytes({ MatchRig::NodeSkin(1), MatchRig::NodeSkin(2) }, 1));
    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1 + 3);

    // The same distance from the target but the entries are no skin of the model (a vehicle, a block): it is near and it is not cloned.
    rig.WriteByMap(SkinBytes({ Skin(10.0f, 20.8f, 30.0f), Skin(10.5f, 20.8f, 30.0f) }, 1));
    const std::uint32_t afterMatch{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, afterMatch + 1);

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_EQ(status.Mode.Status, ModeStatus::Ok);
    EXPECT_TRUE(status.Mode.HasNodeMaps);
    EXPECT_EQ(status.Mode.NodeCount, 3u);
    EXPECT_EQ(status.Mode.MirrorNodes, 3u);
    EXPECT_FLOAT_EQ(status.WritesNear, 2.0f);
    EXPECT_FLOAT_EQ(status.MatchedWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.FallbackWrites, 0.0f);
    EXPECT_FLOAT_EQ(status.Cloned, 1.0f);
    ASSERT_EQ(status.Matches.size(), 1u);
    EXPECT_EQ(status.Matches[0].Count, 2u);
    EXPECT_FLOAT_EQ(status.Matches[0].Times, 1.0f);
    EXPECT_NEAR(status.MaxTranslationError, 0.0f, 1.0e-5f);
}

TEST(DrawCloneTests, WithTheMatchOffTheCloneIsTheOneOfRE_G2bAndAnyPaletteNearTheTargetIsCloned)
{
    MatchRig match{};
    if (!match.Create(PaletteSource::Engine, false)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ match.Rig };

    rig.WriteByMap(SkinBytes({ Skin(10.0f, 20.8f, 30.0f), Skin(10.5f, 20.8f, 30.0f) }, 1));
    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1 + 3);

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.WritesNear, 1.0f);
    EXPECT_FLOAT_EQ(status.MatchedWrites, 0.0f);
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 0.0f);
    EXPECT_FLOAT_EQ(status.FallbackWrites, 0.0f);
}

TEST(DrawCloneTests, FromTheMirrorTheClonesAreTheSkinsMovedAndNotTheBytesTheEngineWrote)
{
    MatchRig match{};
    if (!match.Create(PaletteSource::Mirror, true)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ match.Rig };

    // The engine's entry 0 is 0.1 wu from the skin of node 1: it matches, and the clones are made from the skin.
    SkinMatrix engine{ MatchRig::NodeSkin(1) };
    engine.Values[3] += 0.1f;
    rig.WriteByMap(SkinBytes({ engine, MatchRig::NodeSkin(2) }, 1));
    rig.Spied.FirstTranslations.clear();
    rig.Draw();

    ASSERT_EQ(rig.Spied.FirstTranslations.size(), 3u);
    for (std::size_t i{ 1 }; i <= 3; ++i)
    {
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].X, 10.5f + static_cast<float>(i));
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].Y, 20.0f + 2.0f * static_cast<float>(i));
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].Z, 30.0f + 3.0f * static_cast<float>(i));
    }

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.NoListDraws, 0.0f);
    EXPECT_FLOAT_EQ(status.Emitted, 3.0f);
    EXPECT_NEAR(status.MaxTranslationError, 0.1f, 1.0e-4f);
}

TEST(DrawCloneTests, FromTheMirrorADrawWithoutAListIsNotClonedAndIsCounted)
{
    // A mirror with other nodes than the model: no skins, so no identification and no list. With the engine as source the position alone decides (RE-G2b).
    MatchRig match{};
    match.MirrorNodes = 4;
    if (!match.Create(PaletteSource::Mirror, true)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ match.Rig };

    rig.WriteByMap(SkinBytes({ MatchRig::NodeSkin(1), MatchRig::NodeSkin(2) }, 1));
    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1);

    rig.Clones->OnPresent();
    DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_EQ(status.Mode.Status, ModeStatus::NodeMismatch);
    EXPECT_EQ(status.Mode.MirrorNodes, 4u);
    EXPECT_FLOAT_EQ(status.NoListDraws, 1.0f);
    EXPECT_FLOAT_EQ(status.FallbackWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.Cloned, 0.0f);

    rig.Clone.SetPaletteSource(PaletteSource::Engine);
    rig.WriteByMap(SkinBytes({ MatchRig::NodeSkin(1), MatchRig::NodeSkin(2) }, 1));
    const std::uint32_t second{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, second + 1 + 3);
}

// RE-G2c.2: the match against the segment of the slot, the coverage of the lists, the set of the target and its children, and the clone from the object that matched.
TEST(DrawCloneTests, AnEntryIsMeasuredAgainstTheSegmentBetweenTwoSkinsWithItsFractionClampedAndAZeroLengthSegmentIsAPoint)
{
    const SkinMatrix first{ Skin(0.0f, 0.0f, 0.0f) };
    const SkinMatrix second{ Skin(10.0f, 0.0f, 0.0f) };

    // Inside: t is the projection and the distance is the one to that point.
    EntryMeasure inside{ MeasureEntry(SkinBytes({ Skin(4.0f, 0.5f, 0.0f) }), 0, first, second) };
    EXPECT_NEAR(inside.T, 0.4f, 1.0e-5f);
    EXPECT_NEAR(inside.Translation, 0.5f, 1.0e-5f);
    EXPECT_NEAR(inside.Rotation, 0.0f, 1.0e-6f);

    // Before the first end and past the second: t is clamped and the distance is to the end.
    const EntryMeasure before{ MeasureEntry(SkinBytes({ Skin(-5.0f, 0.0f, 0.0f) }), 0, first, second) };
    EXPECT_FLOAT_EQ(before.T, 0.0f);
    EXPECT_NEAR(before.Translation, 5.0f, 1.0e-5f);
    const EntryMeasure past{ MeasureEntry(SkinBytes({ Skin(15.0f, 0.0f, 0.0f) }), 0, first, second) };
    EXPECT_FLOAT_EQ(past.T, 1.0f);
    EXPECT_NEAR(past.Translation, 5.0f, 1.0e-5f);

    // An entry other than the first of the palette, and an element of the rotation that is off.
    SkinMatrix turned{ Skin(6.0f, 0.0f, 0.0f) };
    turned.Values[5] += 0.02f;
    const EntryMeasure second_entry{ MeasureEntry(SkinBytes({ Skin(9.0f, 9.0f, 9.0f), turned }), 1, first, second) };
    EXPECT_NEAR(second_entry.T, 0.6f, 1.0e-5f);
    EXPECT_NEAR(second_entry.Translation, 0.0f, 1.0e-5f);
    EXPECT_NEAR(second_entry.Rotation, 0.02f, 1.0e-5f);

    // A segment of zero length is a point: t is 0 and the distance is the one to the point.
    const EntryMeasure point{ MeasureEntry(SkinBytes({ Skin(3.0f, 4.0f, 0.0f) }), 0, first, first) };
    EXPECT_FLOAT_EQ(point.T, 0.0f);
    EXPECT_NEAR(point.Translation, 5.0f, 1.0e-5f);
}

TEST(DrawCloneTests, AListOnlyCoversAPaletteWhenItHasMoreThanHalfOfItsBytes)
{
    // 3360 bytes (70 matrices) take lists of 36 to 70, 2048 (42) take 22 to 42, and the 64 of a single matrix take the list of one.
    EXPECT_FALSE(IsListCovered(35, 3360));
    EXPECT_TRUE(IsListCovered(36, 3360));
    EXPECT_TRUE(IsListCovered(70, 3360));
    EXPECT_FALSE(IsListCovered(1, 2048));
    EXPECT_FALSE(IsListCovered(21, 2048));
    EXPECT_TRUE(IsListCovered(22, 2048));
    EXPECT_TRUE(IsListCovered(1, 64));
    EXPECT_TRUE(IsListCovered(5, 256));
    EXPECT_FALSE(IsListCovered(2, 256));
}

TEST(DrawCloneTests, AShortListThatWouldMatchIsRejectedAndToldApartFromNothingMatching)
{
    const std::vector<SkinMatrix> skins{ Skin(0.0f, 0.0f, 0.0f), Skin(1.0f, 0.0f, 0.0f), Skin(2.0f, 0.0f, 0.0f), Skin(3.0f, 0.0f, 0.0f) };
    const ModeLayout mode{ MakeMode(4, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2, 3 } } }) };

    // The skin of node 0 followed by five matrices of padding: the list of one node fits its first entry but covers a sixth of the palette.
    PaletteMatch match{ MatchPalette(mode, skins, SkinBytes({ skins[0] }, 5)) };
    EXPECT_FALSE(match.IsMatch);
    EXPECT_TRUE(match.IsShortRejected);

    // Nothing in common with any list: no match and nothing was rejected.
    match = MatchPalette(mode, skins, SkinBytes({ Skin(9.0f, 9.0f, 9.0f) }, 5));
    EXPECT_FALSE(match.IsMatch);
    EXPECT_FALSE(match.IsShortRejected);

    // A palette of one matrix is covered by the list of one.
    match = MatchPalette(mode, skins, SkinBytes({ skins[0] }));
    EXPECT_TRUE(match.IsMatch);
    EXPECT_FALSE(match.IsShortRejected);
}

TEST(DrawCloneTests, APaletteMatchesTheListOfAnyObjectOfTheSetAndAnObjectWithoutSkinsIsNotTried)
{
    // Two objects with their own skins: A along x at y 0, B along x at y 5.
    std::vector<SkinMatrix> a{};
    std::vector<SkinMatrix> b{};
    for (std::size_t node{ 0 }; node < 5; ++node)
    {
        a.push_back(Skin(static_cast<float>(node), 0.0f, 0.0f));
        b.push_back(Skin(static_cast<float>(node), 5.0f, 0.0f));
    }
    const ModeLayout modeA{ MakeMode(5, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } } }) };
    const ModeLayout modeB{ MakeMode(5, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 1, .Nodes = { 3, 4 } } }) };
    std::vector<SetObject> set{ MirrorObject(modeA, a), MirrorObject(modeB, b) };

    PaletteMatch match{ MatchPaletteSet(set, SkinBytes({ b[3], b[4] })) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Object, 1);
    EXPECT_EQ(match.List, 1);
    EXPECT_EQ(match.Count, 2u);
    EXPECT_FALSE(match.HasSlot);

    match = MatchPaletteSet(set, SkinBytes({ a[1], a[2] }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_EQ(match.Object, 0);

    // The first entry of one object and the second of another is the palette of none.
    EXPECT_FALSE(MatchPaletteSet(set, SkinBytes({ b[3], a[2] })).IsMatch);

    // An object that is not skinned (its model did not read) is skipped, and its list does not match.
    set[0].IsSkinned = false;
    EXPECT_FALSE(MatchPaletteSet(set, SkinBytes({ a[1], a[2] })).IsMatch);
    set[0].IsSkinned = true;
    set[0].Mode = nullptr;
    EXPECT_FALSE(MatchPaletteSet(set, SkinBytes({ a[1], a[2] })).IsMatch);
}

TEST(DrawCloneTests, WithASlotTheTolerancesAreNarrowAndTheEntryMayBeAnywhereOnTheSegmentWithoutOneTheyAreWide)
{
    std::vector<SkinMatrix> current{};
    std::vector<SkinMatrix> previous{};
    std::vector<SkinMatrix> mirror{};
    for (std::size_t node{ 0 }; node < 3; ++node)
    {
        current.push_back(Skin(static_cast<float>(node) + 1.0f, 0.0f, 0.0f));
        previous.push_back(Skin(static_cast<float>(node), 0.0f, 0.0f));
        mirror.push_back(Skin(static_cast<float>(node) + 0.5f, 0.0f, 0.0f));
    }
    const ModeLayout mode{ MakeMode(3, { PaletteList{ .Nodes = { 0 } }, PaletteList{ .Mesh = 0, .Nodes = { 1, 2 } } }) };
    SetObject slot{ MirrorObject(mode, mirror) };
    slot.HasSlot = true;
    slot.SlotCurrent = current;
    slot.SlotPrevious = previous;

    // Halfway along the segment of each node: the entries are far from the skins of the ends but on the segment.
    PaletteMatch match{ MatchPaletteSet(std::span<const SetObject>{ &slot, 1 }, SkinBytes({ Skin(1.5f, 0.0f, 0.0f), Skin(2.5f, 0.0f, 0.0f) })) };
    ASSERT_TRUE(match.IsMatch);
    EXPECT_TRUE(match.HasSlot);
    EXPECT_NEAR(match.TranslationError, 0.0f, 1.0e-5f);

    // 0.05 off the segment: out with the narrow tolerance (0.03), in without a slot (0.30).
    const std::vector<std::byte> off{ SkinBytes({ Skin(1.5f, 0.05f, 0.0f), Skin(2.5f, 0.0f, 0.0f) }) };
    EXPECT_FALSE(MatchPaletteSet(std::span<const SetObject>{ &slot, 1 }, off).IsMatch);

    SetObject wide{ MirrorObject(mode, mirror) };
    match = MatchPaletteSet(std::span<const SetObject>{ &wide, 1 }, SkinBytes({ Skin(1.5f, 0.05f, 0.0f), Skin(2.5f, 0.0f, 0.0f) }));
    ASSERT_TRUE(match.IsMatch);
    EXPECT_FALSE(match.HasSlot);
    EXPECT_NEAR(match.TranslationError, 0.05f, 1.0e-5f);

    // Within 0.03 of the segment but not of the mirror (the mirror is at 1.5 and 2.5 here, so the entries at 1.0 and 2.0 are 0.5 away from it): the slot takes them.
    EXPECT_TRUE(MatchPaletteSet(std::span<const SetObject>{ &slot, 1 }, SkinBytes({ Skin(1.0f, 0.02f, 0.0f), Skin(2.0f, 0.0f, 0.0f) })).IsMatch);
    EXPECT_FALSE(MatchPaletteSet(std::span<const SetObject>{ &wide, 1 }, SkinBytes({ Skin(1.0f, 0.02f, 0.0f), Skin(2.0f, 0.0f, 0.0f) })).IsMatch);
}

TEST(DrawCloneTests, TheSetIsTheTargetAndItsChildrenDownToTwoLevelsWithACapAndEachHandleOnce)
{
    std::map<std::uint32_t, ObjectLinks> links{};
    std::vector<std::uint32_t> asked{};
    const auto read = [&](std::uint32_t handle)
    {
        asked.push_back(handle);
        const auto found{ links.find(handle) };
        return found == links.end() ? ObjectLinks{} : found->second;
    };

    // 1 has the children 2 and 3, 3 has the child 4, 4 has 5 (a third level, left out). 2 has a sibling chain that ends.
    links[1] = ObjectLinks{ .IsRead = true, .Child = 2 };
    links[2] = ObjectLinks{ .IsRead = true, .NextSibling = 3 };
    links[3] = ObjectLinks{ .IsRead = true, .Child = 4 };
    links[4] = ObjectLinks{ .IsRead = true, .Child = 5 };
    links[5] = ObjectLinks{ .IsRead = true };
    EXPECT_EQ(CollectSetObjects(1, read), 4u);
    EXPECT_EQ(asked, (std::vector<std::uint32_t>{ 1, 2, 3, 4 }));

    // The target alone, and a target that does not read: its children are not asked.
    links[1].Child = k_NoHandle;
    asked.clear();
    EXPECT_EQ(CollectSetObjects(1, read), 1u);
    links[1] = ObjectLinks{ .IsRead = false, .Child = 2 };
    asked.clear();
    EXPECT_EQ(CollectSetObjects(1, read), 0u);
    EXPECT_EQ(asked, (std::vector<std::uint32_t>{ 1 }));
    EXPECT_EQ(CollectSetObjects(k_NoHandle, read), 0u);

    // A child that does not read ends the chain.
    links[1] = ObjectLinks{ .IsRead = true, .Child = 2 };
    links[2] = ObjectLinks{ .IsRead = false, .NextSibling = 3 };
    EXPECT_EQ(CollectSetObjects(1, read), 1u);

    // Twelve children: the set stops at eight objects. A chain that loops takes each handle once.
    links.clear();
    links[1] = ObjectLinks{ .IsRead = true, .Child = 10 };
    for (std::uint32_t child{ 10 }; child < 22; ++child) links[child] = ObjectLinks{ .IsRead = true, .NextSibling = child + 1 };
    EXPECT_EQ(CollectSetObjects(1, read), 8u);

    links.clear();
    links[1] = ObjectLinks{ .IsRead = true, .Child = 2 };
    links[2] = ObjectLinks{ .IsRead = true, .Child = 1, .NextSibling = 3 };
    links[3] = ObjectLinks{ .IsRead = true, .NextSibling = 2 };
    EXPECT_EQ(CollectSetObjects(1, read), 3u);
}

TEST(DrawCloneTests, TheSkinsOfAnObjectNeedItsModelAndTheSlotNeedsAsManyMatricesAsTheModelHasNodes)
{
    ModeLayout mode{ MakeMode(3, { PaletteList{ .Nodes = { 0 } } }) };
    mode.Inverses = { IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f), IdentityMatrix(0.0f, 0.0f, 0.0f) };

    const std::vector<BoneMatrix> three{ IdentityMatrix(1.0f, 0.0f, 0.0f), IdentityMatrix(2.0f, 0.0f, 0.0f), IdentityMatrix(3.0f, 0.0f, 0.0f) };
    const std::vector<BoneMatrix> moved{ IdentityMatrix(1.5f, 0.0f, 0.0f), IdentityMatrix(2.5f, 0.0f, 0.0f), IdentityMatrix(3.5f, 0.0f, 0.0f) };
    SetObject object{};
    object.Mode = &mode;
    object.Mirror.IsRead = true;
    object.Mirror.Matrices = three;
    object.Mirror.HasSlot = true;
    object.Mirror.SlotCurrent = moved;
    object.Mirror.SlotPrevious = three;

    ComputeObjectSkins(object);
    EXPECT_TRUE(object.IsSkinned);
    EXPECT_TRUE(object.HasSlot);
    ASSERT_EQ(object.SlotCurrent.size(), 3u);
    EXPECT_FLOAT_EQ(object.SlotCurrent[2].Values[3], 3.5f);
    EXPECT_FLOAT_EQ(object.SlotPrevious[2].Values[3], 3.0f);
    EXPECT_FLOAT_EQ(object.Skins[0].Values[3], 1.0f);

    // A slot with other matrices than the model has nodes is no slot, the mirror still gives the skins.
    object.Mirror.SlotPrevious.pop_back();
    ComputeObjectSkins(object);
    EXPECT_TRUE(object.IsSkinned);
    EXPECT_FALSE(object.HasSlot);
    EXPECT_TRUE(object.SlotCurrent.empty());

    // Without the slot, with a mirror of other nodes, a model that was not read, and no model.
    object.Mirror.HasSlot = false;
    ComputeObjectSkins(object);
    EXPECT_TRUE(object.IsSkinned);
    EXPECT_FALSE(object.HasSlot);
    object.Mirror.Matrices.pop_back();
    ComputeObjectSkins(object);
    EXPECT_FALSE(object.IsSkinned);
    EXPECT_TRUE(object.Skins.empty());
    object.Mirror.Matrices = three;
    object.Mode = nullptr;
    ComputeObjectSkins(object);
    EXPECT_FALSE(object.IsSkinned);
}

TEST(DrawCloneTests, TheMatchesAreCountedByObjectAndByWhetherTheyHadASlot)
{
    CloneFrameCounts counts{};
    RecordMatch(counts, PaletteMatch{ .IsMatch = true, .List = 1, .Count = 70, .Object = 0, .HasSlot = true });
    RecordMatch(counts, PaletteMatch{ .IsMatch = true, .List = 1, .Count = 5, .Object = 1, .HasSlot = false });
    RecordMatch(counts, PaletteMatch{ .IsMatch = true, .List = 1, .Count = 5, .Object = 1, .HasSlot = false });
    EXPECT_EQ(counts.MatchedWrites, 3u);
    EXPECT_EQ(counts.MatchedWithoutSlot, 2u);
    EXPECT_EQ(counts.ObjectMatched[0], 1u);
    EXPECT_EQ(counts.ObjectMatched[1], 2u);

    CloneFrameCounts other{ .MatchedWithoutSlot = 4, .ShortListRejected = 6 };
    other.ObjectMatched[1] = 4;
    const DrawCloneStatus status{ SummarizeCloneFrames({ counts, other }, CloneState::Running) };
    EXPECT_FLOAT_EQ(status.MatchedWithoutSlot, 3.0f);
    EXPECT_FLOAT_EQ(status.ShortListRejected, 3.0f);
    EXPECT_FLOAT_EQ(status.ObjectWrites[0], 0.5f);
    EXPECT_FLOAT_EQ(status.ObjectWrites[1], 3.0f);
}

TEST(DrawCloneTests, AWriteThatMatchesTheListOfAChildIsClonedFromTheSkinsOfTheChildAndTheTargetDoesNotTakeIt)
{
    MatchRig match{};
    match.Child = true;
    if (!match.Create(PaletteSource::Mirror, true)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ match.Rig };

    // The weapon (the child) hangs 0.8 wu from the target and moves 0.1 wu in x between its two frames: the engine draws it halfway, which is 0.05 from the
    // skin of the mirror and within 0.03 of the segment of the slot. Nodes 1 and 2 are the list of its first mesh.
    rig.WriteByMap(SkinBytes({ Skin(10.45f, 20.8f, 30.0f), Skin(10.95f, 20.8f, 30.0f) }, 1));
    rig.Spied.FirstTranslations.clear();
    rig.Draw();

    // The clones are made from the skins of the child in the mirror, moved by i times the offset.
    ASSERT_EQ(rig.Spied.FirstTranslations.size(), 3u);
    for (std::size_t i{ 1 }; i <= 3; ++i)
    {
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].X, 10.5f + static_cast<float>(i));
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].Y, 20.8f + 2.0f * static_cast<float>(i));
        EXPECT_FLOAT_EQ(rig.Spied.FirstTranslations[i - 1].Z, 30.0f + 3.0f * static_cast<float>(i));
    }

    // The same palette read against the target alone would be unmatched, so the child is what took it.
    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.MatchedWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 0.0f);
    EXPECT_FLOAT_EQ(status.MatchedWithoutSlot, 0.0f);
    EXPECT_FLOAT_EQ(status.ObjectWrites[0], 0.0f);
    EXPECT_FLOAT_EQ(status.ObjectWrites[1], 1.0f);
    EXPECT_FLOAT_EQ(status.NoListDraws, 0.0f);
    ASSERT_EQ(status.Objects.size(), 2u);
    EXPECT_EQ(status.Objects[0].Handle, 0x10005u);
    EXPECT_FALSE(status.Objects[0].HasSlot);
    EXPECT_EQ(status.Objects[1].Handle, 0x10006u);
    EXPECT_TRUE(status.Objects[1].HasSlot);
    EXPECT_EQ(status.Objects[1].NodeCount, 3u);
    EXPECT_EQ(status.Objects[1].Status, ModeStatus::Ok);
}

TEST(DrawCloneTests, AShortListThatWouldHaveMatchedIsNotClonedAndIsCounted)
{
    MatchRig match{};
    if (!match.Create(PaletteSource::Engine, true, 192)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ match.Rig };

    // The skin of node 0 and three matrices of padding: the list of one node covers a quarter of the palette (2048 bytes of the legs with a list of one node).
    rig.WriteByMap(SkinBytes({ MatchRig::NodeSkin(0) }, 3));
    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1);

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.ShortListRejected, 1.0f);
    EXPECT_FLOAT_EQ(status.MatchedWrites, 0.0f);
}

namespace
{
    // RE-G2c.3: a rig whose mirror of the target is read twice with different contexts. The read of Present sees node n at (10 + n / 2, 20, 30) with table 0xA000
    // and state bytes 3 and 4, the late read sees it LateShift wu further in x with table 0xB000 and state bytes 5 and 6.
    struct LateRig
    {
        CloneRig Rig{};
        FakeMode Mode{ 0x0004, 3, { -1, -1 }, { { 1, 2 }, { 0 } } };
        float LateShift{ 0.9f };
        bool IsContextRead{ true };
        std::uint32_t ContextReads{ 0 };

        auto Fill(MirrorMatrices& output, float shift, std::uint64_t table, std::uint8_t first, std::uint8_t second) -> bool
        {
            output = MirrorMatrices{};
            output.IsRead = true;
            output.ModelTag = Mode.Tag;
            for (std::uint32_t node{ 0 }; node < 3; ++node) output.Matrices.push_back(IdentityMatrix(10.0f + (static_cast<float>(node) * 0.5f) + shift, 20.0f, 30.0f));
            output.ContextTable = table;
            output.ContextState = { first, second, 0 };
            return true;
        }

        // The palette of the first mesh (nodes 1 and 2, one matrix of padding) as the mirror of the read of Present, or of the late one, has it.
        auto Palette(bool isLate) const -> std::vector<std::byte>
        {
            const float shift{ isLate ? LateShift : 0.0f };
            return SkinBytes({ Skin(10.5f + shift, 20.0f, 30.0f), Skin(11.0f + shift, 20.0f, 30.0f) }, 1);
        }

        auto Create(TargetReadPoint point, D3D11_USAGE usage = D3D11_USAGE_DYNAMIC) -> bool
        {
            Rig.Sources = Mode.Sources();
            Rig.Sources.ReadMatrices = [this](std::uint32_t handle, MirrorMatrices& output) { return handle == 0x10005 && this->Fill(output, 0.0f, 0xA000, 3, 4); };
            Rig.Sources.ReadContext = [this]()
            {
                ++ContextReads;
                RenderContextView view{ .IsRead = IsContextRead, .Table = 0xB000 };
                view.State = { 5, 6, 0 };
                return view;
            };
            Rig.Sources.ReadMatricesIn = [this](const RenderContextView& context, std::uint32_t handle, MirrorMatrices& output)
            {
                return context.IsRead && handle == 0x10005 && this->Fill(output, LateShift, context.Table, context.State[0], context.State[1]);
            };
            Rig.Clone.SetReadPoint(point);
            if (!Rig.Create(144, usage)) return false;

            Bind(Rig.Context(), Rig.Palette.Get());
            Rig.Draw();
            return true;
        }
    };
}

TEST(DrawCloneTests, TheFirstWriteOfTheFrameReadsTheSetOnceAndTheWriteMatchesTheMirrorOfThatMoment)
{
    LateRig late{};
    if (!late.Create(TargetReadPoint::FirstWrite)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ late.Rig };
    EXPECT_EQ(late.ContextReads, 0u);

    // The palette is the one of the late mirror: it is 0.9 wu from the mirror of Present, which would not match, and exact against the late one.
    rig.WriteByMap(late.Palette(true));
    EXPECT_EQ(late.ContextReads, 1u);
    const std::uint32_t before{ rig.Spied.Draws };
    rig.Draw();
    EXPECT_EQ(rig.Spied.Draws, before + 1 + 3);

    // The second write of the frame does not read again.
    rig.WriteByMap(late.Palette(true));
    EXPECT_EQ(late.ContextReads, 1u);

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.MatchedWrites, 2.0f);
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 0.0f);
    EXPECT_NEAR(status.MaxTranslationError, 0.0f, 1.0e-5f);

    // The measures: one frame with a late read, node 0 0.9 wu away, the table and the state bytes changed, nothing failed.
    EXPECT_EQ(status.LateFrames, 1u);
    EXPECT_EQ(status.LateFailedFrames, 0u);
    EXPECT_EQ(status.TableChangedFrames, 1u);
    EXPECT_EQ(status.StateChangedFrames, 1u);
    EXPECT_NEAR(status.LateDistanceMean, 0.9f, 1.0e-4f);
    EXPECT_NEAR(status.LateDistanceMax, 0.9f, 1.0e-4f);

    // The next frame reads again: the flag is per frame.
    rig.Clones->OnPresent();
    rig.WriteByMap(late.Palette(true));
    EXPECT_EQ(late.ContextReads, 2u);
}

TEST(DrawCloneTests, WithThePointAtPresentTheWriteMatchesTheOldMirrorAndNothingIsReadLate)
{
    LateRig late{};
    if (!late.Create(TargetReadPoint::Present)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ late.Rig };

    // The palette of the late mirror does not match the mirror of Present.
    rig.WriteByMap(late.Palette(true));
    rig.Draw();
    rig.WriteByMap(late.Palette(false));
    rig.Draw();

    EXPECT_EQ(late.ContextReads, 0u);
    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.MatchedWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 1.0f);
    EXPECT_EQ(status.LateFrames, 0u);
    EXPECT_EQ(status.LateFailedFrames, 0u);
}

TEST(DrawCloneTests, ALateReadThatFailsKeepsTheSetOfPresentAndIsCounted)
{
    LateRig late{};
    late.IsContextRead = false;
    if (!late.Create(TargetReadPoint::FirstWrite)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ late.Rig };

    // The set of Present is still there: its palette matches, the one of the late mirror does not.
    rig.WriteByMap(late.Palette(false));
    rig.Draw();
    rig.WriteByMap(late.Palette(true));
    rig.Draw();

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_EQ(late.ContextReads, 1u);
    EXPECT_FLOAT_EQ(status.MatchedWrites, 1.0f);
    EXPECT_FLOAT_EQ(status.UnmatchedWrites, 1.0f);
    EXPECT_EQ(status.LateFrames, 0u);
    EXPECT_EQ(status.LateFailedFrames, 1u);
    EXPECT_EQ(status.TableChangedFrames, 0u);
    EXPECT_EQ(status.Objects.size(), 1u);
}

TEST(DrawCloneTests, AnUpdateSubresourceIsAWriteLikeAnUnmapForTheLateRead)
{
    LateRig late{};
    if (!late.Create(TargetReadPoint::FirstWrite, D3D11_USAGE_DEFAULT)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ late.Rig };

    const std::vector<std::byte> palette{ late.Palette(true) };
    rig.Context()->UpdateSubresource(rig.Palette.Get(), 0, nullptr, palette.data(), 0, 0);
    rig.Clones->OnUpdateSubresource(rig.Context(), rig.Palette.Get(), 0, nullptr, palette.data());
    EXPECT_EQ(late.ContextReads, 1u);

    rig.Clones->OnUpdateSubresource(rig.Context(), rig.Palette.Get(), 0, nullptr, palette.data());
    EXPECT_EQ(late.ContextReads, 1u);

    rig.Clones->OnPresent();
    const DrawCloneStatus status{ rig.Clone.GetStatus() };
    EXPECT_FLOAT_EQ(status.MatchedWrites, 2.0f);
    EXPECT_EQ(status.LateFrames, 1u);
}

TEST(DrawCloneTests, TheMeasuresOfTheLateReadHaveKnownValues)
{
    const ReadTrace present{ .IsRead = true, .Table = 0xA000, .State = { 1, 2, 0 }, .Node0 = { 1.0f, 2.0f, 3.0f } };
    ReadTrace late{ .IsRead = true, .Table = 0xA000, .State = { 1, 2, 7 }, .Node0 = { 1.0f, 2.0f, 5.0f } };

    // Same table and same bytes 0 and 1 (byte 2 is not compared): only the distance.
    LateMeasure measure{ MeasureLateRead(present, late) };
    EXPECT_FLOAT_EQ(measure.Distance, 2.0f);
    EXPECT_FALSE(measure.IsTableChanged);
    EXPECT_FALSE(measure.IsStateChanged);

    late.Table = 0xB000;
    late.State = { 1, 3, 0 };
    measure = MeasureLateRead(present, late);
    EXPECT_TRUE(measure.IsTableChanged);
    EXPECT_TRUE(measure.IsStateChanged);

    // A read without a table does not count as a change, and a read that failed measures nothing.
    late.Table = 0;
    measure = MeasureLateRead(present, late);
    EXPECT_FALSE(measure.IsTableChanged);
    EXPECT_FALSE(measure.IsStateChanged);
    late.IsRead = false;
    EXPECT_FLOAT_EQ(MeasureLateRead(present, late).Distance, 0.0f);

    // The window: the mean is over the frames with a late read, the maximum over all, the frames are counted once each.
    CloneFrameCounts first{};
    RecordLateRead(first, LateMeasure{ .Distance = 0.1f, .IsTableChanged = true, .IsStateChanged = false });
    RecordLateRead(first, LateMeasure{ .Distance = 0.3f, .IsTableChanged = true, .IsStateChanged = true });
    CloneFrameCounts second{};
    RecordLateFailed(second);
    CloneFrameCounts third{};
    const DrawCloneStatus status{ SummarizeCloneFrames({ first, second, third }, CloneState::Running) };
    EXPECT_EQ(status.LateFrames, 1u);
    EXPECT_EQ(status.LateFailedFrames, 1u);
    EXPECT_EQ(status.TableChangedFrames, 1u);
    EXPECT_EQ(status.StateChangedFrames, 1u);
    EXPECT_NEAR(status.LateDistanceMean, 0.2f, 1.0e-6f);
    EXPECT_NEAR(status.LateDistanceMax, 0.3f, 1.0e-6f);
}

TEST(DrawCloneTests, TheDumpOfAFrameTakesTheSetOfTheLateReadAndWritesBothReads)
{
    const std::filesystem::path folder{ std::filesystem::temp_directory_path() / "ArtemisLateReadDump" };
    std::filesystem::remove_all(folder);
    std::filesystem::create_directories(folder);

    LateRig late{};
    late.Rig.Service.m_SettingsStore.SetAppDataDirectory(folder.string());
    if (!late.Create(TargetReadPoint::FirstWrite)) GTEST_SKIP() << "No software D3D11 device.";
    CloneRig& rig{ late.Rig };

    // The dump is armed at the Present that takes the request, the next frame is the one that is dumped, the following Present writes the file.
    rig.Clone.RequestDump();
    rig.Clones->OnPresent();
    rig.WriteByMap(late.Palette(true));
    rig.Draw();
    rig.Clones->OnPresent();

    std::string text{};
    for (const auto& entry : std::filesystem::directory_iterator(folder / "Captures"))
    {
        std::ifstream stream{ entry.path(), std::ios::binary };
        text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
    }
    EXPECT_NE(text.find("REG2c.3 palette map"), std::string::npos);
    EXPECT_NE(text.find("read point: First palette write"), std::string::npos);
    EXPECT_NE(text.find("Present read: object table 0xa000 state bytes 3 4 0 node 0 of the target 10.0000 20.0000 30.0000"), std::string::npos);
    EXPECT_NE(text.find("Late read: object table 0xb000 state bytes 5 6 0 node 0 of the target 10.9000 20.0000 30.0000"), std::string::npos);
    EXPECT_NE(text.find("set used for the match: the late read"), std::string::npos);

    // The matrices of the target in the file are the late ones (M[0] at x 10.9), and the write matched against them.
    EXPECT_NE(text.find("10.9000"), std::string::npos);
    EXPECT_NE(text.find("object 0 list 1"), std::string::npos);

    std::error_code error{};
    std::filesystem::remove_all(folder, error);
}
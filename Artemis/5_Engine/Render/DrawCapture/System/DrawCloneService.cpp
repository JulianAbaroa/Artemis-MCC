module;

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :CloneService;
import :CloneDecision;
import :PaletteMap;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Time.System;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;
    using Common::Time::System::LocalNow;

    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Render::DrawCapture::Type::CloneCalls;
    using Engine::Render::DrawCapture::Type::CloneDecision;
    using Engine::Render::DrawCapture::Type::CloneFrameCounts;
    using Engine::Render::DrawCapture::Type::CloneInput;
    using Engine::Render::DrawCapture::Type::CloneState;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
    using Engine::Render::DrawCapture::Type::DumpObject;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::DumpWrite;
    using Engine::Render::DrawCapture::Type::ModeEntry;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ObjectLinks;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteDraw;
    using Engine::Render::DrawCapture::Type::PaletteDump;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::PaletteMark;
    using Engine::Render::DrawCapture::Type::PaletteMatch;
    using Engine::Render::DrawCapture::Type::PaletteShadow;
    using Engine::Render::DrawCapture::Type::ObjectSummary;
    using Engine::Render::DrawCapture::Type::PaletteSource;
    using Engine::Render::DrawCapture::Type::ReadTrace;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::TargetReadPoint;
    using Engine::Render::DrawCapture::Type::WriteKind;

    using Engine::Render::DrawCapture::Type::k_CloneWindowFrames;
    using Engine::Render::DrawCapture::Type::k_ConstantBytes;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBytes;
    using Engine::Render::DrawCapture::Type::k_ModeRetryFrames;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_PaletteStride;
    using Engine::Render::DrawCapture::Type::k_TargetRadius;

    // Folder inside the Artemis folder of LOCALAPPDATA and prefix of the file name of the dump (the folder of the draw capture).
    constexpr std::string_view k_PaletteDumpFolder{ "Captures" };
    constexpr std::string_view k_PaletteDumpPrefix{ "REG2c_" };

    // What a read of the set saw of the target and its context.
    auto MakeTrace(const SetObject& object) -> ReadTrace
    {
        ReadTrace trace{ .IsRead = object.Mirror.IsRead, .Table = object.Mirror.ContextTable, .State = object.Mirror.ContextState };
        if (!object.Mirror.Matrices.empty())
        {
            const auto& origin{ object.Mirror.Matrices.front().Translation };
            trace.Node0 = { origin[0], origin[1], origin[2] };
        }
        return trace;
    }

    // The constants our buffer has.
    constexpr UINT k_CloneConstants{ k_MaxPaletteBytes / k_ConstantBytes };

    auto Now() -> std::int64_t
    {
        LARGE_INTEGER ticks{};
        QueryPerformanceCounter(&ticks);
        return ticks.QuadPart;
    }

    // return: Ticks of the performance counter per second.
    auto Frequency() -> double
    {
        static const double s_Frequency{ [] {
            LARGE_INTEGER frequency{};
            QueryPerformanceFrequency(&frequency);
            return static_cast<double>(frequency.QuadPart);
        }() };
        return s_Frequency;
    }

    // The binding of the palette slot of the vertex shader as the game left it, and what puts it back exactly when the scope ends. With a ranged binding
    // (an offset or fewer constants than the buffer) it is read and written with the methods of ID3D11DeviceContext1.
    class PaletteBinding
    {
    public:
        PaletteBinding(ID3D11DeviceContext* context, ID3D11DeviceContext1* context1, std::uint32_t byteWidth) : m_Context(context), m_Context1(context1)
        {
            if (m_Context1 != nullptr)
            {
                m_Context1->VSGetConstantBuffers1(k_PaletteSlot, 1, m_Buffer.GetAddressOf(), &m_First, &m_Count);
                m_IsRanged = Engine::Render::DrawCapture::System::NeedsRangedBind(m_First, m_Count, byteWidth);
            }
            else
            {
                m_Context->VSGetConstantBuffers(k_PaletteSlot, 1, m_Buffer.GetAddressOf());
            }
        }

        ~PaletteBinding()
        {
            this->Set(m_Buffer.Get(), m_Count);
        }

        PaletteBinding(const PaletteBinding&) = delete;
        auto operator=(const PaletteBinding&) -> PaletteBinding& = delete;

        // Binds our buffer in the place of the palette, with the same range when the original had one.
        auto Bind(ID3D11Buffer* clone) -> void
        {
            this->Set(clone, m_First < k_CloneConstants ? (std::min)(m_Count, k_CloneConstants - m_First) : m_Count);
        }

    private:
        ID3D11DeviceContext* m_Context{ nullptr };
        ID3D11DeviceContext1* m_Context1{ nullptr };
        ComPtr<ID3D11Buffer> m_Buffer{};
        UINT m_First{ 0 };
        UINT m_Count{ 0 };
        bool m_IsRanged{ false };

        auto Set(ID3D11Buffer* buffer, UINT count) -> void
        {
            ID3D11Buffer* buffers[1]{ buffer };
            if (m_IsRanged && m_First < k_CloneConstants) m_Context1->VSSetConstantBuffers1(k_PaletteSlot, 1, buffers, &m_First, &count);
            else m_Context->VSSetConstantBuffers(k_PaletteSlot, 1, buffers);
        }
    };
}

namespace Engine::Render::DrawCapture::System
{
    auto DrawCloneService::IsOwnCall(ID3D11DeviceContext* context) const -> bool
    {
        if (m_IsStopped.load(std::memory_order_acquire) || m_DrawCaptureStore.IsOverlay()) return false;
        return context == m_RenderStore.GetContext() && GetCurrentThreadId() == m_RenderStore.GetPresentThread();
    }

    auto DrawCloneService::FindKnown(ID3D11Resource* resource) -> PaletteShadow*
    {
        PaletteShadow* shadow{ FindPaletteShadow(m_Shadows, resource) };
        if (shadow == nullptr) return nullptr;

        D3D11_RESOURCE_DIMENSION dimension{};
        resource->GetType(&dimension);

        D3D11_BUFFER_DESC desc{};
        if (dimension == D3D11_RESOURCE_DIMENSION_BUFFER) static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);

        if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER || desc.ByteWidth != shadow->ByteWidth || !IsPaletteCandidate(desc.BindFlags, desc.ByteWidth))
        {
            m_Shadows.erase(m_Shadows.begin() + (shadow - m_Shadows.data()));
            return nullptr;
        }
        return shadow;
    }

    auto DrawCloneService::RecordPalette(PaletteShadow& shadow, const void* data) -> void
    {
        // The first write of the frame is when the set is read late, before anything of the write is judged.
        this->ReadTargetLate();

        // One read of the first matrix to a local: the memory of a mapped buffer is write combined and slow to read.
        std::array<std::byte, k_PaletteStride> head{};
        std::memcpy(head.data(), data, head.size());

        if (IsNearAnyPoint(ReadPaletteTranslation(head), m_NearPoints, k_TargetRadius))
        {
            ++m_Counts.WritesNear;

            // The bytes are read once from the mapped memory (write combined) into our own buffer, which the match and the dump use.
            const bool isMatching{ m_DrawCloneStore.IsMatchByContent() };
            const bool isIdentified{ isMatching && m_IsSkinned };
            const bool hasCopy{ (isMatching || m_IsDumping) && shadow.ByteWidth <= m_Identify.size() };
            if (hasCopy) std::memcpy(m_Identify.data(), data, shadow.ByteWidth);

            PaletteMatch match{};
            if (isIdentified && hasCopy)
            {
                const std::int64_t start{ Now() };
                match = MatchPaletteSet(std::span<const SetObject>{ m_Set.data(), m_SetCount }, std::span<const std::byte>{ m_Identify.data(), shadow.ByteWidth });
                m_IdentifyTicks += Now() - start;
            }

            if (m_IsDumping && hasCopy)
            {
                const std::uint32_t whole{ shadow.ByteWidth / k_PaletteStride };
                m_Dump.Writes.push_back(DumpWrite{ .Buffer = reinterpret_cast<std::uintptr_t>(shadow.Buffer), .ByteWidth = shadow.ByteWidth, .Matrices = whole,
                    .Pass = m_DrawCaptureStore.GetPass(), .Match = match,
                    .Bytes = std::vector<std::byte>(m_Identify.begin(), m_Identify.begin() + static_cast<std::ptrdiff_t>(whole * k_PaletteStride)) });
            }

            if (isIdentified && hasCopy && !match.IsMatch)
            {
                shadow.List = -1;
                shadow.ListCount = 0;
                shadow.Object = -1;
                MarkPaletteWrite(shadow, PaletteMark::Unmatched, m_DrawSerial);
                ++m_Counts.UnmatchedWrites;
                if (match.IsShortRejected) ++m_Counts.ShortListRejected;
                return;
            }

            // Without own data (or with the match off) the position alone says it is the target's, as in RE-G2b.
            if (isMatching && !isIdentified) ++m_Counts.FallbackWrites;
            std::memcpy(shadow.Bytes.data(), isIdentified && hasCopy ? m_Identify.data() : data, shadow.ByteWidth);
            shadow.List = match.IsMatch ? match.List : -1;
            shadow.ListCount = match.IsMatch ? match.Count : 0;
            shadow.Object = match.IsMatch ? match.Object : -1;
            if (match.IsMatch) RecordMatch(m_Counts, match);
            MarkPaletteWrite(shadow, PaletteMark::Near, m_DrawSerial);
        }
        else
        {
            MarkPaletteWrite(shadow, PaletteMark::Far, m_DrawSerial);
            ++m_Counts.WritesFar;
        }
    }

    auto DrawCloneService::OnMap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, HRESULT result,
        D3D11_MAPPED_SUBRESOURCE* mapped) noexcept -> void
    {
        if (!this->IsOwnCall(context) || (m_State != CloneState::Running && m_State != CloneState::Paused)) return;

        try
        {
            PaletteShadow* shadow{ this->FindKnown(resource) };
            if (shadow == nullptr) return;

            const WriteKind kind{ ClassifyMapWrite(subresource, mapType, SUCCEEDED(result) && mapped != nullptr) };
            if (kind == WriteKind::Ignore) return;

            if (kind == WriteKind::Unknown)
            {
                shadow->Mapped = nullptr;
                MarkPaletteWrite(*shadow, PaletteMark::Unknown, m_DrawSerial);
                ++m_Counts.WritesUnknown;
                return;
            }

            shadow->Mapped = mapped->pData;
        }
        catch (...)
        {
            this->Fail("Following a Map failed.");
        }
    }

    auto DrawCloneService::OnUnmap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) noexcept -> void
    {
        if (!this->IsOwnCall(context) || (m_State != CloneState::Running && m_State != CloneState::Paused)) return;

        try
        {
            PaletteShadow* shadow{ FindPaletteShadow(m_Shadows, resource) };
            if (shadow == nullptr || shadow->Mapped == nullptr || subresource != 0) return;

            void* mapped{ shadow->Mapped };
            shadow->Mapped = nullptr;
            this->RecordPalette(*shadow, mapped);
        }
        catch (...)
        {
            this->Fail("Following an Unmap failed.");
        }
    }

    auto DrawCloneService::OnUpdateSubresource(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
        const void* srcData) noexcept -> void
    {
        if (!this->IsOwnCall(context) || (m_State != CloneState::Running && m_State != CloneState::Paused)) return;

        try
        {
            PaletteShadow* shadow{ this->FindKnown(resource) };
            if (shadow == nullptr) return;

            const WriteKind kind{ srcData == nullptr ? WriteKind::Unknown : ClassifyUpdate(dstSubresource, dstBox, shadow->ByteWidth) };
            if (kind == WriteKind::Track)
            {
                this->RecordPalette(*shadow, srcData);
                return;
            }

            shadow->Mapped = nullptr;
            MarkPaletteWrite(*shadow, PaletteMark::Unknown, m_DrawSerial);
            ++m_Counts.WritesUnknown;
        }
        catch (...)
        {
            this->Fail("Following an UpdateSubresource failed.");
        }
    }

    auto DrawCloneService::OnIndexedDraw(ID3D11DeviceContext* context, const CloneCalls& calls, const DrawArguments& arguments) noexcept -> void
    {
        if (!this->IsOwnCall(context)) return;

        try
        {
            if (m_State == CloneState::Running) this->HandleDraw(context, &calls, arguments);
        }
        catch (...)
        {
            this->Fail("Looking at a draw failed.");
        }

        ++m_DrawSerial;
    }

    auto DrawCloneService::OnOtherDraw(ID3D11DeviceContext* context) noexcept -> void
    {
        if (!this->IsOwnCall(context)) return;

        try
        {
            if (m_State == CloneState::Running) this->HandleDraw(context, nullptr, DrawArguments{ .Kind = DrawKind::Draw });
        }
        catch (...)
        {
            this->Fail("Looking at a draw failed.");
        }

        ++m_DrawSerial;
    }

    auto DrawCloneService::HandleDraw(ID3D11DeviceContext* context, const CloneCalls* calls, const DrawArguments& arguments) -> void
    {
        ComPtr<ID3D11Buffer> palette{};
        context->VSGetConstantBuffers(k_PaletteSlot, 1, palette.GetAddressOf());
        if (palette == nullptr) return;

        PaletteShadow* shadow{ FindPaletteShadow(m_Shadows, palette.Get()) };
        if (shadow == nullptr)
        {
            D3D11_BUFFER_DESC desc{};
            palette->GetDesc(&desc);
            if (IsPaletteCandidate(desc.BindFlags, desc.ByteWidth)) AddPaletteShadow(m_Shadows, palette.Get(), desc.ByteWidth);
            return;
        }

        const PaletteDraw decision{ DecidePaletteDraw(*shadow, m_DrawSerial) };
        if (decision == PaletteDraw::StaleNear) ++m_Counts.StaleNear;
        if (decision != PaletteDraw::Clone) return;

        if (calls == nullptr || (arguments.Kind != DrawKind::DrawIndexed && arguments.Kind != DrawKind::DrawIndexedInstanced))
        {
            ++m_Counts.NonIndexedNear;
            return;
        }

        this->EmitClones(context, *calls, arguments, *shadow);
    }

    auto DrawCloneService::EmitClones(ID3D11DeviceContext* context, const CloneCalls& calls, const DrawArguments& arguments, const PaletteShadow& shadow) -> void
    {
        // From the mirror the palette is built from the list the write matched: a draw without one is not cloned.
        const PaletteList* list{ nullptr };
        const SetObject* owner{ nullptr };
        if (m_DrawCloneStore.GetPaletteSource() == PaletteSource::Mirror)
        {
            if (m_IsSkinned && shadow.Object >= 0 && static_cast<std::size_t>(shadow.Object) < m_SetCount) owner = &m_Set[static_cast<std::size_t>(shadow.Object)];
            if (owner == nullptr || !owner->IsSkinned || shadow.List < 0 || static_cast<std::size_t>(shadow.List) >= owner->Mode->Lists.size())
            {
                ++m_Counts.NoListDraws;
                return;
            }
            list = &owner->Mode->Lists[static_cast<std::size_t>(shadow.List)];
        }

        const std::uint32_t wanted{ ClampCloneCount(m_DrawCloneStore.GetCount()) };
        const std::uint32_t allowed{ CountAllowedClones(m_Counts.Emitted, wanted) };

        ++m_Counts.Cloned;
        TallyPass(m_Counts, m_DrawCaptureStore.GetPass());
        if (allowed < wanted) m_Counts.SkippedByCap += wanted - allowed;
        if (allowed == 0) return;

        if (m_CloneBuffer == nullptr || calls.Map == nullptr || calls.Unmap == nullptr || calls.DrawIndexed == nullptr || calls.DrawIndexedInstanced == nullptr)
        {
            this->Fail("The clone has no buffer or no original method to call.");
            return;
        }

        const std::int64_t start{ Now() };
        const Vec3 step{ m_DrawCloneStore.GetOffset() };
        bool isFailed{ false };

        {
            PaletteBinding binding{ context, m_Context1.Get(), shadow.ByteWidth };
            for (std::uint32_t index{ 1 }; index <= allowed && !isFailed; ++index)
            {
                D3D11_MAPPED_SUBRESOURCE mapped{};
                const bool isBuilt{ list != nullptr ? BuildMirrorPalette(owner->Skins, *list, CloneOffset(step, index), shadow.Bytes, m_Scratch) :
                    TranslatePalette(shadow.Bytes, CloneOffset(step, index), m_Scratch) };
                if (!isBuilt ||
                    FAILED(calls.Map(context, m_CloneBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == nullptr)
                {
                    isFailed = true;
                    break;
                }

                std::memcpy(mapped.pData, m_Scratch.data(), shadow.ByteWidth);
                calls.Unmap(context, m_CloneBuffer.Get(), 0);
                binding.Bind(m_CloneBuffer.Get());

                if (arguments.Kind == DrawKind::DrawIndexed)
                {
                    calls.DrawIndexed(context, arguments.Count, arguments.Start, arguments.BaseVertex);
                }
                else
                {
                    calls.DrawIndexedInstanced(context, arguments.Count, arguments.InstanceCount, arguments.Start, arguments.BaseVertex, arguments.StartInstance);
                }
                ++m_Counts.Emitted;
            }
        }

        m_CloneTicks += Now() - start;
        if (isFailed) this->Fail("Mapping the buffer of the clone failed.");
    }

    auto DrawCloneService::Fail(std::string_view what) noexcept -> void
    {
        const bool isFirst{ m_State != CloneState::Failed };
        m_State = CloneState::Failed;
        m_OffReason = CloneState::Failed;
        m_DrawCloneStore.SetEnabled(false);

        if (!isFirst) return;
        try
        {
            m_Log.Message("[DrawCloneService] ERROR: {} The clone is turned off.", what);
        }
        catch (...)
        {
        }
    }

    auto DrawCloneService::Reset() -> void
    {
        m_DrawCloneStore.PublishStatus(DrawCloneStatus{});
        m_Shadows.clear();
        m_Context1.Reset();
        m_CloneBuffer.Reset();
        m_Counts = CloneFrameCounts{};
        m_CloneTicks = 0;
        m_Window.clear();
        m_WindowNext = 0;
        m_State = CloneState::Off;
        m_OffReason = CloneState::Off;
        m_IsActive = false;
        m_IsSourceSeen = false;
        m_IsContext1Tried = false;
        m_SetCount = 0;
        m_Modes.clear();
        m_NearPoints.clear();
        m_IsSkinned = false;
        m_IdentifyTicks = 0;
        m_IsDumping = false;
        m_Dump = PaletteDump{};
    }

    auto DrawCloneService::CloseFrame() -> void
    {
        const std::int64_t now{ Now() };
        const double frequency{ Frequency() };

        m_Counts.KnownBuffers = static_cast<std::uint32_t>(m_Shadows.size());
        m_Counts.CloneMicroseconds = static_cast<double>(m_CloneTicks) * 1.0e6 / frequency;
        m_Counts.IdentifyMicroseconds = static_cast<double>(m_IdentifyTicks) * 1.0e6 / frequency;
        m_Counts.PresentMilliseconds = m_LastPresentTicks == 0 ? 0.0 : static_cast<double>(now - m_LastPresentTicks) * 1.0e3 / frequency;
        m_LastPresentTicks = now;

        if (m_Window.size() < k_CloneWindowFrames)
        {
            m_Window.push_back(m_Counts);
        }
        else
        {
            m_Window[m_WindowNext] = m_Counts;
            m_WindowNext = (m_WindowNext + 1) % k_CloneWindowFrames;
        }

        m_Counts = CloneFrameCounts{};
        m_CloneTicks = 0;
        m_IdentifyTicks = 0;
    }

    auto DrawCloneService::OnPresent() noexcept -> void
    {
        try
        {
            this->Advance();
        }
        catch (...)
        {
            this->Fail("The frame boundary failed.");
        }
    }

    auto DrawCloneService::Release() -> void
    {
        m_Shadows.clear();
        m_Context1.Reset();
        m_CloneBuffer.Reset();
        m_Context = nullptr;
        m_IsContext1Tried = false;
    }

    auto DrawCloneService::Advance() -> void
    {
        if (m_IsResetPending.exchange(false, std::memory_order_acq_rel)) this->Reset();
        else if (m_IsForgetPending.exchange(false, std::memory_order_acq_rel)) m_Shadows.clear();

        if (m_IsStopped.load(std::memory_order_acquire))
        {
            m_State = CloneState::Off;
            m_IsActive = false;
            return;
        }

        // The buffer and the interface belong to the device and the context they were made for.
        if (ID3D11DeviceContext* current{ m_RenderStore.GetContext() }; current != m_Context)
        {
            m_Shadows.clear();
            m_Context1.Reset();
            m_CloneBuffer.Reset();
            m_IsContext1Tried = false;
            m_Context = current;
        }

        const bool isEnabled{ m_DrawCloneStore.IsEnabled() };
        if (isEnabled && !m_IsActive)
        {
            // A palette written while the clone was off is not known: start from nothing so no old mark looks fresh.
            m_Shadows.clear();
            m_Window.clear();
            m_WindowNext = 0;
            m_Counts = CloneFrameCounts{};
            m_CloneTicks = 0;
            m_IdentifyTicks = 0;
            m_LastPresentTicks = 0;
            m_OffReason = CloneState::Off;
            m_IsSourceSeen = false;
            m_SetCount = 0;
            m_Modes.clear();
            m_IsDumping = false;
            m_Dump = PaletteDump{};
        }

        // The frame that was dumped ends here: the mirror and the skins are still the ones it was drawn with.
        if (m_IsDumping)
        {
            m_IsDumping = false;
            this->WriteDump();
        }

        if (m_IsActive) this->CloseFrame();

        const std::uint32_t source{ isEnabled ? m_PuppetRequestStore.GetSourceBiped() : k_NoHandle };
        NodeTranslations nodes{};
        if (isEnabled && source != k_NoHandle) nodes = m_ReadReference(source);

        const CloneDecision decision{ DecideCloneState(CloneInput{ .IsEnabled = isEnabled, .HasSource = source != k_NoHandle, .HadSource = m_IsSourceSeen,
            .IsRead = nodes.IsRead, .IsCaptureRunning = m_DrawCaptureStore.IsRunning(), .OffReason = m_OffReason }) };

        if (decision.IsTurnedOff)
        {
            m_DrawCloneStore.SetEnabled(false);
            m_OffReason = decision.State;
            m_Log.Message("[DrawCloneService] INFO: The clone is turned off: the source is gone.");
        }

        m_IsSourceSeen = isEnabled && source != k_NoHandle;

        // The draws were not followed while paused (the writes were), so no mark is fresh any more.
        if (m_State == CloneState::Paused && decision.State != CloneState::Paused) ClearPaletteMarks(m_Shadows);
        m_Reference = nodes.First;
        m_IsActive = isEnabled && !decision.IsTurnedOff;

        // note: The set read here is the one of Present. The first palette write of the frame that follows replaces it (ReadTargetLate), and keeps this one if it fails.
        m_IsLateDone = false;
        m_TargetSource = k_NoHandle;
        if (m_IsActive && source != k_NoHandle)
        {
            m_TargetSource = source;
            this->RefreshTarget(source, nullptr);
        }
        else
        {
            m_SetCount = 0;
            m_IsSkinned = false;
        }

        m_PresentTrace = m_SetCount > 0 ? MakeTrace(m_Set.front()) : ReadTrace{};
        this->RebuildNearPoints();

        // note: A failure of the draw path turned the clone off between two Presents: its reason is the OffReason that stays until it is turned on again.
        m_State = decision.State;

        if (m_State == CloneState::Running || m_State == CloneState::Paused)
        {
            if (!m_IsContext1Tried)
            {
                m_IsContext1Tried = true;
                if (ID3D11DeviceContext* context{ m_RenderStore.GetContext() }; context != nullptr) context->QueryInterface(IID_PPV_ARGS(m_Context1.ReleaseAndGetAddressOf()));
            }

            if (m_CloneBuffer == nullptr)
            {
                ID3D11Device* device{ m_RenderStore.GetDevice() };
                const D3D11_BUFFER_DESC desc{ .ByteWidth = k_MaxPaletteBytes, .Usage = D3D11_USAGE_DYNAMIC, .BindFlags = D3D11_BIND_CONSTANT_BUFFER,
                    .CPUAccessFlags = D3D11_CPU_ACCESS_WRITE };
                if (device == nullptr || FAILED(device->CreateBuffer(&desc, nullptr, m_CloneBuffer.GetAddressOf())))
                {
                    this->Fail("The buffer of the clone could not be created.");
                }
                m_Scratch.assign(k_MaxPaletteBytes, std::byte{ 0 });
            }
            if (m_Identify.size() != k_MaxPaletteBytes) m_Identify.assign(k_MaxPaletteBytes, std::byte{ 0 });
        }

        if (m_DrawCloneStore.TakeDumpRequest())
        {
            if (m_State == CloneState::Running)
            {
                m_Dump = PaletteDump{ .ReadPoint = m_DrawCloneStore.GetReadPoint(), .Present = m_PresentTrace };
                this->CaptureDumpObjects();
                m_IsDumping = true;
            }
            else
            {
                m_Log.Message("[DrawCloneService] INFO: The palette dump needs the clone running.");
            }
        }

        if (isEnabled || m_State != CloneState::Off)
        {
            DrawCloneStatus status{ SummarizeCloneFrames(m_Window, m_State) };
            if (m_SetCount > 0 && m_Set.front().Mode != nullptr) status.Mode = SummarizeMode(*m_Set.front().Mode, static_cast<std::uint32_t>(m_Set.front().Mirror.Matrices.size()));
            for (std::size_t object{ 0 }; object < m_SetCount; ++object)
            {
                const SetObject& item{ m_Set[object] };
                ModeStatus objectStatus{ item.Mode != nullptr ? item.Mode->Status : ModeStatus::NotRead };
                if (objectStatus == ModeStatus::Ok && !item.IsSkinned) objectStatus = ModeStatus::NodeMismatch;
                status.Objects.push_back(ObjectSummary{ .Handle = item.Handle, .Tag = item.Mirror.ModelTag, .Status = objectStatus,
                    .NodeCount = static_cast<std::uint32_t>(item.Mirror.Matrices.size()), .HasSlot = item.HasSlot, .Writes = status.ObjectWrites[object] });
            }
            status.DumpPath = m_DumpPath;
            m_DrawCloneStore.PublishStatus(status);
        }
    }

    auto DrawCloneService::RebuildNearPoints() -> void
    {
        m_NearPoints.assign(1, m_Reference);
        for (std::size_t object{ 0 }; object < m_SetCount; ++object)
        {
            if (m_Set[object].Mirror.Matrices.empty()) continue;

            const auto& origin{ m_Set[object].Mirror.Matrices.front().Translation };
            m_NearPoints.push_back(Vec3{ .X = origin[0], .Y = origin[1], .Z = origin[2] });
        }
    }

    auto DrawCloneService::CaptureDumpObjects() -> void
    {
        m_Dump.Objects.clear();
        for (std::size_t object{ 0 }; object < m_SetCount; ++object)
        {
            const SetObject& item{ m_Set[object] };
            DumpObject& dumped{ m_Dump.Objects.emplace_back(DumpObject{ .Handle = item.Handle, .Mode = *item.Mode, .Matrices = item.Mirror.Matrices, .Skins = item.Skins,
                .HasSlot = item.HasSlot }) };
            if (object == 0)
            {
                dumped.SlotCurrent = item.SlotCurrent;
                dumped.SlotPrevious = item.SlotPrevious;
            }
        }
    }

    auto DrawCloneService::ReadTargetLate() -> void
    {
        if (m_IsLateDone) return;
        m_IsLateDone = true;

        if (m_TargetSource == k_NoHandle || m_DrawCloneStore.GetReadPoint() != TargetReadPoint::FirstWrite) return;
        if (!m_Sources.ReadContext || !m_Sources.ReadMatricesIn) return;

        // The set of Present is put aside: the late read fills m_Set again and, if it gets nothing, the set of Present comes back.
        const bool wasSkinned{ m_IsSkinned };
        const std::size_t presentCount{ m_SetCount };
        std::swap(m_Set, m_PresentSet);

        const RenderContextView context{ m_Sources.ReadContext() };
        m_SetCount = 0;
        if (context.IsRead) this->RefreshTarget(m_TargetSource, &context);

        if (m_SetCount == 0)
        {
            std::swap(m_Set, m_PresentSet);
            m_SetCount = presentCount;
            m_IsSkinned = wasSkinned;
            RecordLateFailed(m_Counts);
            return;
        }

        const ReadTrace late{ MakeTrace(m_Set.front()) };
        RecordLateRead(m_Counts, MeasureLateRead(m_PresentTrace, late));
        this->RebuildNearPoints();

        if (m_IsDumping)
        {
            m_Dump.Late = late;
            this->CaptureDumpObjects();
        }
    }

    auto DrawCloneService::ReadSetObject(std::uint32_t handle, const RenderContextView* context) -> ObjectLinks
    {
        if (m_SetCount >= m_Set.size()) m_Set.emplace_back();

        SetObject& object{ m_Set[m_SetCount] };
        object.Handle = handle;
        object.Mode = nullptr;
        object.IsSkinned = false;
        object.HasSlot = false;
        const bool isRead{ context != nullptr ? m_Sources.ReadMatricesIn(*context, handle, object.Mirror) : m_Sources.ReadMatrices(handle, object.Mirror) };
        if (!isRead || !object.Mirror.IsRead) return ObjectLinks{};

        ++m_SetCount;
        return ObjectLinks{ .IsRead = true, .Child = object.Mirror.ChildHandle, .NextSibling = object.Mirror.NextSiblingHandle };
    }

    auto DrawCloneService::AcquireMode(std::uint32_t tag) -> const ModeLayout&
    {
        const auto found{ m_Modes.find(tag) };
        if (found == m_Modes.end()) return m_Modes.emplace(tag, ModeEntry{ .Mode = ReadModeLayout(m_Sources, tag) }).first->second.Mode;

        ModeEntry& entry{ found->second };
        if (entry.Mode.Status != ModeStatus::Ok && ++entry.Age >= k_ModeRetryFrames)
        {
            entry.Mode = ReadModeLayout(m_Sources, tag);
            entry.Age = 0;
        }
        return entry.Mode;
    }

    auto DrawCloneService::RefreshTarget(std::uint32_t source, const RenderContextView* context) -> void
    {
        m_SetCount = 0;
        m_IsSkinned = false;
        if (!m_Sources.ReadMatrices) return;

        CollectSetObjects(source, [this, context](std::uint32_t handle) { return this->ReadSetObject(handle, context); });
        for (std::size_t index{ 0 }; index < m_SetCount; ++index)
        {
            SetObject& object{ m_Set[index] };
            object.Mode = &this->AcquireMode(object.Mirror.ModelTag);
            ComputeObjectSkins(object);
            m_IsSkinned = m_IsSkinned || object.IsSkinned;
        }
    }

    auto DrawCloneService::WriteDump() -> void
    {
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            m_Log.Message("[DrawCloneService] ERROR: There is no Artemis folder in LOCALAPPDATA, the palette dump is not written.");
            m_Dump = PaletteDump{};
            return;
        }

        const std::filesystem::path folder{ std::filesystem::path(storage) / k_PaletteDumpFolder };
        std::error_code error{};
        std::filesystem::create_directories(folder, error);

        const std::filesystem::path file{ folder / std::format("{}{:%Y%m%d_%H%M%S}.txt", k_PaletteDumpPrefix, LocalNow()) };
        std::ofstream stream{ file, std::ios::binary | std::ios::trunc };
        const std::string text{ FormatPaletteDump(m_Dump) };
        if (!error && stream && stream.write(text.data(), static_cast<std::streamsize>(text.size())))
        {
            m_DumpPath = file.string();
            m_Log.Message("[DrawCloneService] INFO: Palette dump of {} writes near the target. File: {}.", m_Dump.Writes.size(), m_DumpPath);
        }
        else
        {
            m_Log.Message("[DrawCloneService] ERROR: The palette dump file {} could not be written.", file.string());
        }
        m_Dump = PaletteDump{};
    }

    auto DrawCloneService::Stop() -> void
    {
        m_IsStopped.store(true, std::memory_order_release);
        m_IsResetPending.store(true, std::memory_order_release);
        m_DrawCloneStore.SetEnabled(false);
    }

    auto DrawCloneService::Resume() -> void
    {
        m_IsStopped.store(false, std::memory_order_release);
    }

    auto DrawCloneService::RequestForget() -> void
    {
        m_IsForgetPending.store(true, std::memory_order_release);
    }
}
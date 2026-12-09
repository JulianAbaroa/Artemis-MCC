module;

#include <windows.h>
#include <d3d11_1.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :CloneService;
import :CloneDecision;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::Vec3;

    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Render::DrawCapture::Type::CloneCalls;
    using Engine::Render::DrawCapture::Type::CloneDecision;
    using Engine::Render::DrawCapture::Type::CloneFrameCounts;
    using Engine::Render::DrawCapture::Type::CloneInput;
    using Engine::Render::DrawCapture::Type::CloneState;
    using Engine::Render::DrawCapture::Type::DrawArguments;
    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
    using Engine::Render::DrawCapture::Type::DrawKind;
    using Engine::Render::DrawCapture::Type::PaletteDraw;
    using Engine::Render::DrawCapture::Type::PaletteMark;
    using Engine::Render::DrawCapture::Type::PaletteShadow;
    using Engine::Render::DrawCapture::Type::WriteKind;

    using Engine::Render::DrawCapture::Type::k_CloneWindowFrames;
    using Engine::Render::DrawCapture::Type::k_ConstantBytes;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_PaletteStride;
    using Engine::Render::DrawCapture::Type::k_TargetRadius;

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
        // One read of the first matrix to a local: the memory of a mapped buffer is write combined and slow to read.
        std::array<std::byte, k_PaletteStride> head{};
        std::memcpy(head.data(), data, head.size());

        if (IsNearPoint(ReadPaletteTranslation(head), m_Reference, k_TargetRadius))
        {
            std::memcpy(shadow.Bytes.data(), data, shadow.ByteWidth);
            MarkPaletteWrite(shadow, PaletteMark::Near, m_DrawSerial);
            ++m_Counts.WritesNear;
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
                if (!TranslatePalette(shadow.Bytes, CloneOffset(step, index), m_Scratch) ||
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
    }

    auto DrawCloneService::CloseFrame() -> void
    {
        const std::int64_t now{ Now() };
        const double frequency{ Frequency() };

        m_Counts.KnownBuffers = static_cast<std::uint32_t>(m_Shadows.size());
        m_Counts.CloneMicroseconds = static_cast<double>(m_CloneTicks) * 1.0e6 / frequency;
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
            m_LastPresentTicks = 0;
            m_OffReason = CloneState::Off;
            m_IsSourceSeen = false;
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
        }

        if (isEnabled || m_State != CloneState::Off) m_DrawCloneStore.PublishStatus(SummarizeCloneFrames(m_Window, m_State));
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
module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:CloneService;

import Common.Log.System;
import Common.Math.Type;
import Services.Settings.State;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-G2b (D423): draws the target (the source of the puppet probe) again after each draw the engine issues for it, N times, with the skinning
    // palette (cb12 of the vertex shader) moved by i times an offset, in every pass. So N spartans copy the animation of the target with the light, the shadows
    // and the visor of the game. The palette is not read from the GPU: the hooks of Map, Unmap and UpdateSubresource keep a CPU shadow of each palette buffer.
    // A palette written near the reference of the target (node 0 of the source in the mirror, read by the function the constructor gets) is the target's, and the next draw of the context that has it
    // bound is cloned. Nothing of the state of the game changes outside our draws: the binding of the slot is restored exactly and our own calls go to the
    // saved originals.
    // note: Render thread only (the one of Present), for a call of the immediate context and outside the overlay. Entry points of the hooks never throw: a
    // failure turns the clone off with an ERROR. Off, the hooks only read an atomic.
    class DrawCloneService
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;
        using Vec3 = Common::Math::Type::Vec3;

        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using MirrorMatrices = Engine::Base::Puppet::Type::MirrorMatrices;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using CloneCalls = Engine::Render::DrawCapture::Type::CloneCalls;
        using CloneFrameCounts = Engine::Render::DrawCapture::Type::CloneFrameCounts;
        using CloneState = Engine::Render::DrawCapture::Type::CloneState;
        using DrawArguments = Engine::Render::DrawCapture::Type::DrawArguments;
        using ModeLayout = Engine::Render::DrawCapture::Type::ModeLayout;
        using PaletteDump = Engine::Render::DrawCapture::Type::PaletteDump;
        using PaletteShadow = Engine::Render::DrawCapture::Type::PaletteShadow;
        using PaletteShadows = Engine::Render::DrawCapture::Type::PaletteShadows;
        using ReadReferenceFunction = Engine::Render::DrawCapture::Type::ReadReferenceFunction;
        using SkinMatrix = Engine::Render::DrawCapture::Type::SkinMatrix;
        using TargetSources = Engine::Render::DrawCapture::Type::TargetSources;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawCloneStore = Engine::Render::DrawCapture::State::DrawCloneStore;
        using RenderStore = Engine::Render::State::RenderStore;

    public:
        // param sources: How the model of the target is read (RE-G2c). Without them the clone works as in RE-G2b: a palette near the target is the target's.
        DrawCloneService(Log& log, RenderStore& renderStore, DrawCaptureStore& drawCaptureStore, DrawCloneStore& drawCloneStore,
            PuppetRequestStore& puppetRequestStore, SettingsStore& settingsStore, ReadReferenceFunction readReference, TargetSources sources = {}) :
            m_Log(log), m_RenderStore(renderStore), m_DrawCaptureStore(drawCaptureStore), m_DrawCloneStore(drawCloneStore),
            m_PuppetRequestStore(puppetRequestStore), m_SettingsStore(settingsStore), m_ReadReference(std::move(readReference)), m_Sources(std::move(sources)) {}
        ~DrawCloneService() = default;

        DrawCloneService(const DrawCloneService&) = delete;
        auto operator=(const DrawCloneService&) -> DrawCloneService& = delete;

        // Marks a frame boundary: closes the counts of the frame and publishes the average, reads the reference of the target once, decides the state of the
        // clone (turning it off by itself when the source is gone) and prepares what it needs (the context and our buffer).
        // note: Call it in the Present hook after the one of the draw capture.
        auto OnPresent() noexcept -> void;

        // A Map of the immediate context, called by the hook after the original returned (result and mapped are what it gave).
        auto OnMap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, HRESULT result,
            D3D11_MAPPED_SUBRESOURCE* mapped) noexcept -> void;

        // An Unmap, called by the hook before the original runs (the memory is still mapped).
        auto OnUnmap(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) noexcept -> void;

        // An UpdateSubresource or UpdateSubresource1 (the copy flags do not matter here), called by the hook before the original runs.
        auto OnUpdateSubresource(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox, const void* srcData) noexcept
            -> void;

        // A DrawIndexed or DrawIndexedInstanced, called by the hook after the original returned. Clones it when it is a draw of the target.
        // param calls: The originals the clone calls, never the hooks.
        auto OnIndexedDraw(ID3D11DeviceContext* context, const CloneCalls& calls, const DrawArguments& arguments) noexcept -> void;

        // A Draw or DrawInstanced, called by the hook after the original returned. Never cloned: counts it when it had a fresh palette near the target.
        auto OnOtherDraw(ID3D11DeviceContext* context) noexcept -> void;

        // Turns the clone off and stops it for good: from now on the hooks do nothing and the next OnPresent forgets everything. For the shutdown, the map
        // change (the unhook of the engine) and the Stop of the service.
        // note: Any thread.
        auto Stop() -> void;

        // Lets the clone be turned on again after a Stop.
        auto Resume() -> void;

        // Lets go of the context and of our buffer and forgets the known buffers at once.
        // note: For the render shutdown, after the render thread and the hooks are gone, before the render store is cleaned up.
        auto Release() -> void;

        // Asks to forget the palette buffers that are known (the buffers of the game may be created again). For a resize of the swap chain.
        // note: Any thread. The render thread does it at its next Present.
        auto RequestForget() -> void;

    private:
        Log& m_Log;
        RenderStore& m_RenderStore;
        DrawCaptureStore& m_DrawCaptureStore;
        DrawCloneStore& m_DrawCloneStore;
        PuppetRequestStore& m_PuppetRequestStore;
        SettingsStore& m_SettingsStore;
        ReadReferenceFunction m_ReadReference;
        TargetSources m_Sources;

        std::atomic<bool> m_IsStopped{ false };
        std::atomic<bool> m_IsResetPending{ false };
        std::atomic<bool> m_IsForgetPending{ false };

        // Render thread only from here.
        CloneState m_State{ CloneState::Off };
        CloneState m_OffReason{ CloneState::Off };
        bool m_IsActive{ false };
        bool m_IsSourceSeen{ false };
        bool m_IsContext1Tried{ false };
        Vec3 m_Reference{};

        // The draws of the context so far: a palette written after draw n is fresh for draw n only.
        std::uint64_t m_DrawSerial{ 0 };
        PaletteShadows m_Shadows{};
        ID3D11DeviceContext* m_Context{ nullptr };
        ComPtr<ID3D11DeviceContext1> m_Context1{};
        ComPtr<ID3D11Buffer> m_CloneBuffer{};
        std::vector<std::byte> m_Scratch{};

        // RE-G2c: the mirror of the target and its model read at each frame boundary, the skins computed from them, and the one frame dump.
        MirrorMatrices m_Mirror{};
        ModeLayout m_Mode{};
        std::vector<SkinMatrix> m_Skins{};
        bool m_IsSkinned{ false };
        std::uint32_t m_ModeAge{ 0 };
        std::vector<std::byte> m_Identify{};
        std::int64_t m_IdentifyTicks{ 0 };
        bool m_IsDumping{ false };
        PaletteDump m_Dump{};
        std::string m_DumpPath{};

        CloneFrameCounts m_Counts{};
        std::int64_t m_CloneTicks{ 0 };
        std::int64_t m_LastPresentTicks{ 0 };
        std::vector<CloneFrameCounts> m_Window{};
        std::size_t m_WindowNext{ 0 };

        // The body of OnPresent, which may throw.
        auto Advance() -> void;

        // return: Whether the call is of the immediate context, from the thread of Present and outside the overlay, and the service is not stopped.
        auto IsOwnCall(ID3D11DeviceContext* context) const -> bool;

        // return: The shadow of a buffer if it is known and still the same kind of buffer (a released one can leave its address to another resource, then
        // it is forgotten), or null.
        auto FindKnown(ID3D11Resource* resource) -> PaletteShadow*;

        // When the first matrix is near the target: identifies the write by content (RE-G2c) or, with that off or without own data, takes it as the target's, keeps
        // its bytes in the shadow when it is, and marks it.
        auto RecordPalette(PaletteShadow& shadow, const void* data) -> void;

        // Reads the mirror of the target, its model when the tag changed (or again, every k_ModeRetryFrames frames, while it does not read) and its skins.
        auto RefreshTarget(std::uint32_t source) -> void;

        // Writes the file of the dump of one frame (RE-G2c) and forgets what it held.
        auto WriteDump() -> void;

        // Looks at the palette bound to a draw: learns a new palette buffer, counts a stale or a not indexed one and clones an indexed one with a fresh near palette.
        auto HandleDraw(ID3D11DeviceContext* context, const CloneCalls* calls, const DrawArguments& arguments) -> void;

        // Issues the draw again for each clone with its own palette, then puts the binding of the slot back.
        auto EmitClones(ID3D11DeviceContext* context, const CloneCalls& calls, const DrawArguments& arguments, const PaletteShadow& shadow) -> void;

        // Turns the clone off with an ERROR (once). Never throws.
        auto Fail(std::string_view what) noexcept -> void;

        // Forgets everything (buffers, our buffer, the counts) at a Stop.
        auto Reset() -> void;

        // Closes the counts of the frame that ended and publishes the average.
        auto CloseFrame() -> void;
    };
}
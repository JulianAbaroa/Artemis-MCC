module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:CloneService;

import Common.Engine.Type;
import Common.Log.System;
import Common.Math.Type;
import Services.Settings.State;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
}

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
        using SettingsStore = Services::Settings::State::SettingsStore;
        using CloneCalls = Engine::Render::DrawCapture::Type::CloneCalls;
        using CloneFrameCounts = Engine::Render::DrawCapture::Type::CloneFrameCounts;
        using CloneState = Engine::Render::DrawCapture::Type::CloneState;
        using DrawArguments = Engine::Render::DrawCapture::Type::DrawArguments;
        using ModeCache = Engine::Render::DrawCapture::Type::ModeCache;
        using ModeLayout = Engine::Render::DrawCapture::Type::ModeLayout;
        using ObjectLinks = Engine::Render::DrawCapture::Type::ObjectLinks;
        using PaletteDump = Engine::Render::DrawCapture::Type::PaletteDump;
        using PaletteShadow = Engine::Render::DrawCapture::Type::PaletteShadow;
        using PaletteShadows = Engine::Render::DrawCapture::Type::PaletteShadows;
        using ReadTrace = Engine::Render::DrawCapture::Type::ReadTrace;
        using RenderContextView = Engine::Base::Puppet::Type::RenderContextView;
        using ReadReferenceFunction = Engine::Render::DrawCapture::Type::ReadReferenceFunction;
        using SetObject = Engine::Render::DrawCapture::Type::SetObject;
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

        // RE-G2c.2: the objects of the set (the target and its children) read at each frame boundary with their slot, model and skins, the models read so far, the
        // points near which a palette write is the set's (the target's reference and node 0 of each object), and whether any object has skins.
        // note: Only the first m_SetCount objects are the frame's, the others keep their vectors to be reused. Each Mode points into m_Modes.
        std::vector<SetObject> m_Set{};
        std::size_t m_SetCount{ 0 };
        ModeCache m_Modes{};
        std::vector<Vec3> m_NearPoints{};
        bool m_IsSkinned{ false };

        // RE-G2c.3: the target of the frame (k_NoHandle when the clone does not follow one), whether the first palette write of the frame already read the set
        // again, and what the set of Present was while the late read tries: its objects and what it saw of the target (kept when the late read fails).
        std::uint32_t m_TargetSource{ k_NoHandle };
        bool m_IsLateDone{ false };
        std::vector<SetObject> m_PresentSet{};
        ReadTrace m_PresentTrace{};

        // RE-G2c: the one frame dump.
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

        // When the first matrix is near the target or one of the objects of its set: identifies the write by content (RE-G2c.2) or, with that off or without own
        // data, takes it as the target's, keeps its bytes in the shadow when it is, and marks it.
        auto RecordPalette(PaletteShadow& shadow, const void* data) -> void;

        // Reads the objects of the set (the target and its children), their models and their skins.
        // param context: The context the set is read with, or null for the one of the last Sample of the probe (Present).
        auto RefreshTarget(std::uint32_t source, const RenderContextView* context) -> void;

        // RE-G2c.3: the first palette write of a frame reads the set again with the context of this thread now (point First palette write). A failure keeps the set of Present.
        auto ReadTargetLate() -> void;
        auto RebuildNearPoints() -> void;
        auto CaptureDumpObjects() -> void;

        // Reads an object of the set into the slot of the set it takes (the next of m_SetCount).
        // return: Its links. Not read when the mirror does not have it.
        auto ReadSetObject(std::uint32_t handle, const RenderContextView* context) -> ObjectLinks;

        // return: The model of a tag. It is read the first time, and again every k_ModeRetryFrames frames while it does not read.
        auto AcquireMode(std::uint32_t tag) -> const ModeLayout&;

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
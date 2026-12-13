module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:RecipeService;

import :GpuTiming;
import :InstanceVariants;
import :WorldCloth;

import Common.Engine.Type;
import Common.Log.System;
import Services.Settings.State;
import Engine.Base.Puppet.State;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;

    using Engine::Render::DrawCapture::Type::k_TargetSlots;
}

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL RE-G2d.B (D425): draws the target again without the engine drawing the original, from a recipe of its draws. The recipe is made from a draw
    // capture of the target while it is still (DrawCaptureService, which hands the capture over): per draw everything the draw binds (references and own
    // copies), grouped by SHAPE (formats and sizes of the targets and the viewport). In each frame, at the first draw of each run of draws with the same targets
    // and viewport (an epoch, which the hooks of OMSetRenderTargets, ...AndUnorderedAccessViews and RSSetViewports know without reading the state) whose shape is
    // one of the recipe and has not been emitted in the frame, it binds the recipe of that shape (but the slots the shape shares live, from the anchor), writes the
    // palette of each ghost from the mirror of the target and draws with the saved originals, and puts everything back exactly.
    // P6 (Diseno/27): while the ghost frame store is active (the theater of the Viewer plays), the ghosts are the recorded poses in place of the copies of the
    // target: one ghost per pose, each object of the recipe drawn with the matrices of the recorded object of the same definition, at its recorded place. The
    // owners of the recipe (with their models) are kept in it, so the theater needs no live target once the recipe is made.
    // note: Render thread only (the one of Present), the immediate context, outside the overlay. Entry points never throw: a failure turns the emission off with
    // an ERROR. Off, the hooks only read an atomic. Read only on the game side: no function of the engine is called.
    class DrawRecipeService
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;

        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using BoundTargets = Engine::Render::DrawCapture::Type::BoundTargets;
        using CloneCalls = Engine::Render::DrawCapture::Type::CloneCalls;
        using DrawRecipeStatus = Engine::Render::DrawCapture::Type::DrawRecipeStatus;
        using GhostSkinTable = Engine::Render::DrawCapture::Type::GhostSkinTable;
        using Recipe = Engine::Render::DrawCapture::Type::Recipe;
        using RecipeFrameCounts = Engine::Render::DrawCapture::Type::RecipeFrameCounts;
        using RecipeState = Engine::Render::DrawCapture::Type::RecipeState;
        using SegmentShape = Engine::Render::DrawCapture::Type::SegmentShape;
        using TargetSet = Engine::Render::DrawCapture::Type::TargetSet;
        using TargetShape = Engine::Render::DrawCapture::Type::TargetShape;
        using TargetSources = Engine::Render::DrawCapture::Type::TargetSources;
        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;
        using DrawRecipeStore = Engine::Render::DrawCapture::State::DrawRecipeStore;
        using ShaderBytecodeStore = Engine::Render::DrawCapture::State::ShaderBytecodeStore;
        using RenderStore = Engine::Render::State::RenderStore;
        using GhostFrameStore = Engine::Render::DrawCapture::State::GhostFrameStore;
        using GhostFrame = Engine::Render::DrawCapture::Type::GhostFrame;
        using SettingsStore = Services::Settings::State::SettingsStore;

    public:
        DrawRecipeService(Log& log, RenderStore& renderStore, DrawCaptureStore& drawCaptureStore, DrawRecipeStore& drawRecipeStore,
            ShaderBytecodeStore& shaderBytecodeStore, SettingsStore& settingsStore, PuppetRequestStore& puppetRequestStore, GhostFrameStore& ghostFrameStore,
            TargetSources sources = {}) :
            m_Log(log), m_RenderStore(renderStore), m_DrawCaptureStore(drawCaptureStore), m_DrawRecipeStore(drawRecipeStore),
            m_ShaderBytecodeStore(shaderBytecodeStore), m_SettingsStore(settingsStore), m_PuppetRequestStore(puppetRequestStore), m_GhostFrameStore(ghostFrameStore),
            m_Sources(std::move(sources)) {}
        ~DrawRecipeService() = default;

        DrawRecipeService(const DrawRecipeService&) = delete;
        auto operator=(const DrawRecipeService&) -> DrawRecipeService& = delete;

        // Marks a frame boundary: takes the capture of a recipe if one arrived and makes the recipe from it, closes the counts of the frame, decides the state,
        // reads the set of the target, asks to hide or show the target and publishes the status.
        // note: Call it in the Present hook after the one of the draw capture.
        auto OnPresent() noexcept -> void;

        // OMSetRenderTargets, called by the hook before the original runs. Notes the views bound and starts a new epoch.
        auto OnSetRenderTargets(ID3D11DeviceContext* context, UINT numViews, ID3D11RenderTargetView* const* renderTargetViews, ID3D11DepthStencilView* depthStencilView)
            noexcept -> void;

        // RSSetViewports, called by the hook before the original runs. Notes the first viewport and starts a new epoch.
        auto OnSetViewports(ID3D11DeviceContext* context, UINT numViewports, const D3D11_VIEWPORT* viewports) noexcept -> void;

        // A draw of the immediate context, called by the hook BEFORE the original runs. At the first draw of an epoch it emits the recipe of the shape if it is one
        // and was not emitted in this frame.
        // param calls: The originals the emission calls, never the hooks.
        auto OnBeforeDraw(ID3D11DeviceContext* context, const CloneCalls& calls) noexcept -> void;

        // Turns the emission off and stops it for good: from now on the hooks do nothing and the next OnPresent forgets the recipe. For the shutdown, the map
        // change (the unhook of the engine) and the Stop of the service.
        // note: Any thread.
        auto Stop() -> void;

        // Lets the emission be turned on again after a Stop.
        auto Resume() -> void;

        // Lets go of the recipe, the buffers and the context at once.
        // note: For the render shutdown, after the render thread and the hooks are gone, before the render store is cleaned up.
        auto Release() -> void;

        // Asks to forget the views the hooks know and the recipe (the buffers of the game may be created again). For a resize of the swap chain.
        // note: Any thread. The render thread does it at its next Present.
        auto RequestForget() -> void;

    private:
        Log& m_Log;
        RenderStore& m_RenderStore;
        DrawCaptureStore& m_DrawCaptureStore;
        DrawRecipeStore& m_DrawRecipeStore;
        ShaderBytecodeStore& m_ShaderBytecodeStore;
        SettingsStore& m_SettingsStore;
        PuppetRequestStore& m_PuppetRequestStore;
        GhostFrameStore& m_GhostFrameStore;
        TargetSources m_Sources;

        std::atomic<bool> m_IsStopped{ false };
        std::atomic<bool> m_IsResetPending{ false };
        std::atomic<bool> m_IsForgetPending{ false };

        // Render thread only from here.
        RecipeState m_State{ RecipeState::Off };
        bool m_IsActive{ false };
        bool m_IsFailed{ false };

        // Whether THIS service asked for the hide of m_HideHandle, so it lets go of that one and no other (the capture and others ask for hides too).
        std::atomic<bool> m_IsHideAsked{ false };
        std::atomic<std::uint32_t> m_HideHandle{ k_NoHandle };
        ID3D11DeviceContext* m_Context{ nullptr };
        ComPtr<ID3D11DeviceContext1> m_Context1{};
        ComPtr<ID3D11Buffer> m_PaletteBuffer{};

        // IN.1 C: the buffer of 4096 float4 the palettes of a batch of ghosts go in, and the patched vertex shaders.
        ComPtr<ID3D11Buffer> m_InstanceBuffer{};
        InstanceVariants m_Variants{};
        WorldClothShaders m_WorldCloth{};
        bool m_IsInstanceBufferFailed{ false };
        std::vector<std::byte> m_Scratch{};

        std::optional<Recipe> m_Recipe{};
        std::vector<SegmentShape> m_ShapeList{};
        std::vector<std::uint32_t> m_ShapeEmissions{};
        TargetSet m_Set{};
        bool m_IsLateDone{ false };

        // P8: whether the log already has the first emission of a plain draw of this recipe (the flag cloth) and a plain draw without a list.
        bool m_IsPlainEmissionLogged{ false };
        bool m_IsPlainListLogged{ false };

        // P6: whether the ghosts of this frame come from the theater, its last frame (by version), the skins of each of its ghosts for each owner of the recipe and
        // the ghosts a draw has skins for.
        bool m_IsTheater{ false };
        GhostFrame m_GhostFrame{};
        std::uint64_t m_GhostVersion{ 0 };
        GhostSkinTable m_GhostSkins{};
        std::vector<std::uint32_t> m_GhostList{};

        // P6, team color: the ghosts of the frame in the order by team, and the dynamic buffer the recolored pixel cb0 goes in.
        std::vector<std::uint32_t> m_GhostOrder{};
        ComPtr<ID3D11Buffer> m_TeamBuffer{};
        bool m_IsTeamBufferFailed{ false };

        // The switches of the panel, copied when their version changes, and the note of the last recipe that was refused.
        Engine::Render::DrawCapture::Type::RecipeSwitches m_Switches{};
        std::uint64_t m_SwitchVersion{ (std::numeric_limits<std::uint64_t>::max)() };
        std::string m_Note{};

        // What the hooks saw bound, the epoch the draws have reached, the shapes of the views read in this frame (by pointer) and the shapes emitted in it.
        BoundTargets m_Bound{};

        // The views the hooks saw bound, with a reference each while the emission is on, so a view the game frees cannot be read through a stale pointer.
        std::array<ComPtr<ID3D11RenderTargetView>, k_TargetSlots> m_BoundViews{};
        ComPtr<ID3D11DepthStencilView> m_BoundDepth{};
        std::uint64_t m_SeenEpoch{ 0 };
        std::int32_t m_SeenPass{ 0 };
        std::map<std::uint64_t, TargetShape> m_TargetShapes{};
        std::map<std::uint64_t, TargetShape> m_DepthShapes{};
        std::uint32_t m_EmittedMask{ 0 };

        // The file of the last dump of the vertex shaders of the recipe (IN.1 B).
        std::string m_ShaderDumpPath{};

        // GPU time of the emissions and of the frame (IN.1), asked at each Present while the emission runs.
        GpuTimer m_GpuTimer{};

        RecipeFrameCounts m_Counts{};
        std::int64_t m_EmitTicks{ 0 };
        std::vector<RecipeFrameCounts> m_Window{};
        std::size_t m_WindowNext{ 0 };

        // The body of OnPresent, which may throw.
        auto Advance() -> void;

        // return: Whether the call is of the immediate context, from the thread of Present and outside the overlay, and the service is not stopped.
        auto IsOwnCall(ID3D11DeviceContext* context) const -> bool;

        // return: The shape of the views bound now (read once per view and frame) and the first viewport.
        auto ReadBoundShape() -> SegmentShape;

        // Notes what is bound at the activation, because the hooks only see the changes.
        auto ReadBoundState(ID3D11DeviceContext* context) -> void;

        // Makes the recipe from a capture, with the set of the target read now.
        auto BuildRecipe(Engine::Render::DrawCapture::Type::RecipeCapture&& capture) -> void;

        // P6: adds a recipe made from another object (a flag, a weapon, a vehicle) to the one there is, one copy of each class of object, or says in the note why
        // nothing was added.
        auto AddObjectToRecipe(Engine::Render::DrawCapture::Type::Recipe&& made) -> void;

        // Reads the set again with the context of this thread now. A failure keeps the set of Present.
        auto ReadTargetLate() -> void;

        // Writes the dump of the vertex shaders the recipe uses (IN.1 B): the bytecode the store has of each, read as a DXBC container, with the reflection and the
        // disassembly of the system compiler when it is there.
        auto WriteShaderDump() -> void;

        // Binds, draws and restores the recipe of one shape.
        auto Emit(ID3D11DeviceContext* context, const CloneCalls& calls, std::size_t shape) -> void;

        // Asks the game thread to hide or show the target according to the request and the state.
        auto UpdateHide() -> void;

        // Lets go of the hide this service asked for, if it is still the one in the request. Any thread.
        auto ReleaseOwnHide() -> void;

        // Lets go of the references to the bound views and forgets what was bound.
        auto DropBoundViews() -> void;

        // Lets go of the recipe, the shapes and the views the hooks know (the references belong to a device and a context).
        auto DropRecipe() -> void;

        // P6: takes the frame of the theater when it is new and makes the skins of its ghosts for the owners of the recipe, or forgets them when the theater is off.
        auto RefreshGhosts() -> void;

        // P6: forgets the frame of the theater and the skins made from it.
        auto DropGhosts() -> void;

        auto Publish() -> void;
        auto CloseFrame() -> void;
        auto Fail(std::string_view what) noexcept -> void;

        // Forgets everything (recipe, set, counts) at a Stop.
        auto Reset() -> void;
    };
}
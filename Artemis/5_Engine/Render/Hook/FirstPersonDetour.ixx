export module Engine.Render.Hook:FirstPerson;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import Engine.Render.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.State;
import Engine.Render.System;
import std;

export namespace Engine::Render::Hook
{
    // Hooks the first person model pass, the game's first person unit test, the first person depth pass (DA0331) and the opaque color pass of the view. The model pass is skipped for user 0 with the render
    // flag HideFirstPerson or while Drive moves the camera. While Drive moves the camera the unit test answers false for user 0, so the
    // game draws the player's own biped and the third person effects. Render only: the pose of the director is never written.
    // The pass 0x26DA08 (void(void* view, int32 pass): first person camera, queue the model, draw the list, normal camera, pop) never changes
    // what is drawn. Its calls with pass 0xB and 0 write the depth of the arms and weapon: at their entry and exit the render service
    // copies the depth for the overlay mask (VW.6.y.2 B, E).
    // The opaque color pass 0x26E500 (void(void* view), once per view) is hooked to draw the overlay in the scene (DA0334): the detour calls the original and
    // then RenderService::OnSceneDraw(Opaque), so the overlay is over the opaque world and under the effects, the blade and the HUD of the game. The
    // transparent pass 0x26ED8C (void(void* view), once per view, after it) is the second point (DA0414): the detour calls the original and then
    // OnSceneDraw(Translucent), so the translucent surfaces of the overlay are over the ocean, the sky and the glass of the game. Without that hook (its
    // prologue does not match, logged as an ERROR) the first point draws every surface.
    // The three passes mark the draws made inside them for the draw capture (RE-G2a): the mark is a thread local of the thread that draws, set at the entry
    // and put back at the exit, so nested passes keep their own.
    // note: The unit test is also called by effects and perhaps from another thread than the render. Both detours read only atomics and the
    // CameraOverrideStore without locking, and do not allocate or log.
    class FirstPersonDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using Signature = Engine::Base::Memory::Type::Signature::Signature;

        using CameraOverrideStore = Engine::Base::Memory::State::CameraOverrideStore;

        using AOBService = Engine::Base::Memory::System::AOBService;

        using FirstPersonModelFunction = Engine::Render::Type::FirstPersonModelFunction;
        using FirstPersonDepthPassFunction = Engine::Render::Type::FirstPersonDepthPassFunction;
        using OpaqueColorPassFunction = Engine::Render::Type::OpaqueColorPassFunction;
        using TransparentPassFunction = Engine::Render::Type::TransparentPassFunction;
        using IsFirstPersonUnitFunction = Engine::Render::Type::IsFirstPersonUnitFunction;

        using RenderStore = Engine::Render::State::RenderStore;

        using RenderService = Engine::Render::System::RenderService;

    public:
        FirstPersonDetour(Log& log, AOBService& aobService, RenderStore& renderStore, RenderService& renderService,
            CameraOverrideStore& overrideStore) :
            m_Log(log), m_AOBService(aobService), m_RenderStore(renderStore), m_RenderService(renderService), m_OverrideStore(overrideStore) {}
        ~FirstPersonDetour() = default;

        // Finds each function by its RVA and prologue and hooks it. One whose prologue does not match is logged as an ERROR and left alone,
        // the others are still hooked. Does nothing if already installed. Can be called again after Uninstall.
        // return: True if at least one of the five is hooked.
        auto Install() -> bool;

        // Waits for the calls in flight to drain, then removes the hooks that were installed. Does nothing if not installed.
        // note: Can be called from two threads (the unhook of the game thread and the shutdown of the main thread), serialized by a mutex.
        auto Uninstall() -> void;

        // return: Whether the model pass is skipped. Only user 0 is ever skipped.
        static auto IsFirstPersonModelSkipped(std::uint32_t user, bool isHidden, bool isDriveActive) -> bool;

        // param original: What the game answered.
        // return: Whether the answer is turned to false: user 0, Drive active and the game said true.
        static auto IsThirdPersonShown(std::uint32_t user, bool isDriveActive, bool original) -> bool;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        RenderStore& m_RenderStore;
        RenderService& m_RenderService;
        CameraOverrideStore& m_OverrideStore;

        static inline std::atomic<FirstPersonDetour*> s_Instance{ nullptr };
        static inline FirstPersonModelFunction s_OriginalModel{ nullptr };
        static inline IsFirstPersonUnitFunction s_OriginalUnit{ nullptr };
        static inline FirstPersonDepthPassFunction s_OriginalDepthPass{ nullptr };
        static inline OpaqueColorPassFunction s_OriginalOpaque{ nullptr };
        static inline TransparentPassFunction s_OriginalTransparent{ nullptr };

        std::atomic<void*> m_ModelAddress{ nullptr };
        std::atomic<void*> m_UnitAddress{ nullptr };
        std::atomic<void*> m_DepthPassAddress{ nullptr };
        std::atomic<void*> m_OpaqueAddress{ nullptr };
        std::atomic<void*> m_TransparentAddress{ nullptr };
        std::atomic<bool> m_IsInstalled{ false };
        std::mutex m_Mutex{};

        // return: True if the function was hooked.
        auto InstallOne(const char* name, const Signature& prologue, std::uint32_t rva, void* hooked, void** original,
            std::atomic<void*>& address) -> bool;

        // Disables the hook at the address. Does nothing for a null address.
        auto Disable(const std::atomic<void*>& address) -> void;

        auto Remove(std::atomic<void*>& address, const char* name) -> void;

        // return: Whether a valid and fresh pose is published, the same rule the observer camera hook applies.
        auto IsDriveActive() const -> bool;

        static auto __fastcall HookedModel(void* camera, std::uint32_t user, std::uint8_t pass) -> void;
        static auto __fastcall HookedDepthPass(void* view, std::int32_t pass) -> void;
        static auto __fastcall HookedOpaque(void* view) -> void;
        static auto __fastcall HookedTransparent(void* view) -> void;
        static auto __fastcall HookedUnit(std::uint32_t user, std::uint32_t objectHandle) -> bool;
    };
}
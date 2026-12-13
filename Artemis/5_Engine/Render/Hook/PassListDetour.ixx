export module Engine.Render.Hook:PassList;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.System;
import Engine.Render.Type;
import Engine.Render.DrawCapture.State;
import Engine.Render.DrawCapture.System;
import Engine.Render.State;
import Engine.Render.System;
import std;

export namespace Engine::Render::Hook
{
    // TEMPORAL RE-H1: hooks the pass list of objects 0x29A600 (void(uint32 pass, uint8 defer, uint8 mask, uint32 flags)), which draws the visible entries of
    // the render entry table in one pass (depth, albedo, opaque color, shadow, ...). The detour calls the original and then hands the pass to
    // EntryInjectionService with the pass mark of the thread (set by FirstPersonDetour), which reads the counters of the tables and, while the test is on, draws its copies with the model render of the engine, in the
    // state the pass set.
    // note: Render thread. The prologue of the function is not pinned yet (MemorySignature): the install logs its first bytes.
    class PassListDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;

        using PassListFunction = Engine::Render::Type::PassListFunction;

        using DrawCaptureStore = Engine::Render::DrawCapture::State::DrawCaptureStore;

        using EntryInjectionService = Engine::Render::DrawCapture::System::EntryInjectionService;

        using RenderStore = Engine::Render::State::RenderStore;

        using RenderService = Engine::Render::System::RenderService;

    public:
        PassListDetour(Log& log, AOBService& aobService, RenderStore& renderStore, RenderService& renderService, DrawCaptureStore& captureStore,
            EntryInjectionService& injectionService) :
            m_Log(log), m_AOBService(aobService), m_RenderStore(renderStore), m_RenderService(renderService), m_CaptureStore(captureStore),
            m_InjectionService(injectionService) {}
        ~PassListDetour() = default;

        PassListDetour(const PassListDetour&) = delete;
        auto operator=(const PassListDetour&) -> PassListDetour& = delete;

        // Finds the pass list by its RVA and hooks it. Does nothing if already installed. Can be called again after Uninstall.
        // return: Whether it is hooked.
        auto Install() -> bool;

        // Waits for the calls in flight to drain, then removes the hook. Does nothing if not installed.
        // note: Can be called from two threads (the unhook of the game thread and the shutdown of the main thread), serialized by a mutex.
        auto Uninstall() -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        RenderStore& m_RenderStore;
        RenderService& m_RenderService;
        DrawCaptureStore& m_CaptureStore;
        EntryInjectionService& m_InjectionService;

        static inline std::atomic<PassListDetour*> s_Instance{ nullptr };
        static inline PassListFunction s_OriginalFunction{ nullptr };

        std::atomic<void*> m_Address{ nullptr };
        std::mutex m_Mutex{};

        static auto __fastcall HookedPassList(std::uint32_t pass, std::uint8_t defer, std::uint8_t mask, std::uint32_t flags) -> void;
    };
}
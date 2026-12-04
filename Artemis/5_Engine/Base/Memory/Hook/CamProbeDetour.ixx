export module Engine.Base.Memory.Hook:CamProbe;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import Engine.Base.Memory.System;
import std;

export namespace Engine::Base::Memory::Hook
{
    // TEMPORAL VW.24 A: hooks the effects of the camera of a user (rva 0xC777C), which the observer update runs after the camera result and before the
    // collision. For user 0 it notes what the effects changed in the result (position, forward and up) in the store, and applies the no clip of the
    // probe: the bit of the flags of the observer that makes the engine skip the collision of the camera, set after the original runs. It never clears a
    // bit the probe did not set. Without a measuring probe and without a no clip it calls the original and leaves.
    // note: Game thread only. Nothing here allocates, logs or waits: the service writes the log. The observer block comes from the store.
    class CamProbeDetour
    {
    private:
        using Log = Common::Log::System::Log;

        using Signature = Engine::Base::Memory::Type::Signature::Signature;

        using CameraEffectsFunction = Engine::Base::Memory::Type::CamProbe::CameraEffectsFunction;

        using CamProbeStore = Engine::Base::Memory::State::CamProbeStore;

        using AOBService = Engine::Base::Memory::System::AOBService;

    public:
        CamProbeDetour(Log& log, AOBService& aobService, CamProbeStore& store) : m_Log(log), m_AOBService(aobService), m_Store(store) {}
        ~CamProbeDetour() = default;

        // Finds the function by its RVA and prologue and hooks it. Not found is logged as an ERROR and nothing is hooked. Does nothing if already
        // installed. Can be called again after Uninstall.
        // return: True if the function is hooked.
        // note: The function is code of the game module, loaded again for every match: install it with the engine, remove it with the unhook.
        auto Install() -> bool;

        // Waits for the calls in flight to drain, then removes the hook. Does nothing if not installed.
        // note: Can be called from two threads (the unhook and the shutdown): one mutex, so the second caller finds the hook gone.
        auto Uninstall() -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        CamProbeStore& m_Store;

        static inline std::atomic<CamProbeDetour*> s_Instance{ nullptr };
        static inline std::atomic<int> s_InFlight{ 0 };
        static inline CameraEffectsFunction s_OriginalFunction{ nullptr };

        std::atomic<void*> m_FunctionAddress{ nullptr };
        std::atomic<bool> m_IsInstalled{ false };
        std::mutex m_Mutex{};

        static auto __fastcall HookedCameraEffects(std::uint64_t user, std::uint64_t second, std::uint64_t third) -> void;
    };
}
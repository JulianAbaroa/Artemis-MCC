export module Engine.Base.Memory.System:OwnCamera;

import :Reader;
import :AOB;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import std;

namespace
{
    using Engine::Base::Memory::Type::OwnCamera::k_NoDirectorType;
}

export namespace Engine::Base::Memory::System
{
    // The own camera of the Viewer (DA0399, A21 sec. 10): puts user 0 on the debug director of the engine, whose camera has its own input, no effects of
    // the player and the biped of the agent visible, and in the mode the Viewer asks for (fly or static). It gives the type back when the request goes
    // off or ends by itself (DA0379), and counts, with a WARNING at most every k_RequestLogPeriod, every time the game takes the director back. The request comes from
    // the OwnCameraStore.
    // note: Game thread only: it calls engine functions. They run inside __try, and the first fault turns the calls off until the next Install.
    class OwnCameraService
    {
    private:
        using Log = Common::Log::System::Log;

        using DebugSetFlyingFunction = Engine::Base::Memory::Type::OwnCamera::DebugSetFlyingFunction;
        using DirectorSetModeFunction = Engine::Base::Memory::Type::OwnCamera::DirectorSetModeFunction;
        using OwnCameraMode = Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;

        using OwnCameraStore = Engine::Base::Memory::State::OwnCameraStore;

    public:
        OwnCameraService(Log& log, AOBService& aobService, MemoryReaderService& reader, OwnCameraStore& store) :
            m_Log(log), m_AOBService(aobService), m_Reader(reader), m_Store(store) {}
        ~OwnCameraService() = default;

        OwnCameraService(const OwnCameraService&) = delete;
        auto operator=(const OwnCameraService&) -> OwnCameraService& = delete;

        // Finds the two engine functions by their RVA and prologue. One that is not found is logged as an ERROR once and that part does nothing.
        // return: True if at least one is found.
        // note: The functions are code of the game module, loaded again for every match: find them with the engine, forget them at the unhook.
        auto Install() -> bool;

        // Forgets the functions and the director type that was saved: a new engine starts with its own director.
        auto Uninstall() -> void;

        // Gives the director type back at the unload, whatever thread it runs on.
        // param timeout: Longest wait for the game thread when this is not the game thread.
        // note: It first makes Update take the request as none. On the game thread it sets the saved type at once and returns. On another thread it
        // waits until an Update that started after that has finished (one that was already running may have set the debug type), then until the type
        // is back, or the timeout passes (WARNING). Call it before the hook of SimulationTicksDetour is removed.
        auto Release(std::chrono::milliseconds timeout) -> void;

        // Applies the request of the store: the director type of user 0 and the mode of its camera.
        // param threadContext: The engine thread context of the game thread, 0 if there is none.
        // note: Game thread only, right after PovService::Update.
        auto Update(std::uintptr_t threadContext) -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        MemoryReaderService& m_Reader;
        OwnCameraStore& m_Store;

        std::atomic<DirectorSetModeFunction> m_SetMode{ nullptr };
        std::atomic<DebugSetFlyingFunction> m_SetFlying{ nullptr };
        std::atomic<std::uintptr_t> m_ImageBase{ 0 };

        // The director type of user 0 before the own camera changed it, k_NoDirectorType when none.
        std::atomic<std::int64_t> m_Original{ k_NoDirectorType };

        // Set by Release: Update takes the request as none.
        std::atomic<bool> m_IsReleased{ false };

        // Set by Install and Uninstall: Update clears its own state first.
        std::atomic<bool> m_IsResetPending{ true };

        std::atomic<std::thread::id> m_GameThread{};

        // Counts the passes of Update that have finished, so Release can tell that none is still running with the old request.
        std::atomic<std::uint64_t> m_Passes{ 0 };

        // From here, the state of Update (game thread only).
        bool m_IsSetDone{ false };
        std::chrono::steady_clock::time_point m_NextReclaimLine{};

        // One pass of Update: reads the request and drives the director.
        auto Apply(std::uintptr_t threadContext) -> void;

        // Forgets the state of Update.
        auto ResetLocal() -> void;

        // The own camera is requested: puts the director in debug and its camera in the mode asked for.
        auto DriveDirector(std::uintptr_t block, std::optional<std::uint32_t> type, OwnCameraMode mode) -> void;

        // Sets the saved director type back, if there is one.
        // note: The saved type is the one the game had before the Viewer first took the director: it is the one given back, even after the game
        // reclaimed the director and the own camera set it again.
        auto RestoreOriginal() -> void;

        // An engine function faulted: logs an ERROR once and turns the calls off until the next Install.
        // param isFlyingFault: The fault was in the flying switch. The saved director type is then given back before the calls go off.
        auto Disable(std::string_view what, bool isFlyingFault) -> void;
    };
}
export module Engine.Base.Memory.System:CamProbe;

import :Reader;
import :AOB;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import std;

namespace
{
    using Engine::Base::Memory::Type::CamProbe::k_NoDirectorType;
}

export namespace Engine::Base::Memory::System
{
    // TEMPORAL VW.24 A: measures the own camera of the Viewer, the debug director of the engine (A21 sec. 10). With Own camera on it puts user 0 on the
    // debug director (type 3) and its camera in the mode asked for (fly or static), gives the type back when the control goes off, and writes to the
    // log, with the prefix "[CamProbe]", what the engine did: a photo of the director and the observer when a field changes, the effects of the camera
    // that the detour saw, and the events. The controls come from the CamProbeStore. Without the probe in use the game behaves as it does today.
    // note: Game thread only: it calls engine functions. They run inside __try, and the first fault turns the calls off until the next Install.
    class CamProbeService
    {
    private:
        using Log = Common::Log::System::Log;

        using DebugSetFlyingFunction = Engine::Base::Memory::Type::CamProbe::DebugSetFlyingFunction;
        using DirectorSetModeFunction = Engine::Base::Memory::Type::CamProbe::DirectorSetModeFunction;

        using CameraOverrideStore = Engine::Base::Memory::State::CameraOverrideStore;
        using CamProbeStore = Engine::Base::Memory::State::CamProbeStore;

        using steady_clock = std::chrono::steady_clock;

    public:
        CamProbeService(Log& log, AOBService& aobService, MemoryReaderService& reader, CamProbeStore& store, const CameraOverrideStore& overrideStore) :
            m_Log(log), m_AOBService(aobService), m_Reader(reader), m_Store(store), m_OverrideStore(overrideStore) {}
        ~CamProbeService() = default;

        CamProbeService(const CamProbeService&) = delete;
        auto operator=(const CamProbeService&) -> CamProbeService& = delete;

        // Finds the two engine functions by their RVA and prologue. One that is not found is logged as an ERROR once and that part does nothing.
        // return: True if at least one is found.
        // note: The functions are code of the game module, loaded again for every match: find them with the engine, forget them at the unhook.
        auto Install() -> bool;

        // Forgets the functions and the director type that was saved: a new engine starts with its own director.
        auto Uninstall() -> void;

        // Gives the director type back at the unload, whatever thread it runs on.
        // param timeout: Longest wait for the game thread when this is not the game thread.
        // note: It first makes Update take the own camera as off and the no clip request off, and clears the no clip bit the probe set (on the game
        // thread at once, on another one it waits for the detour to do it, with a WARNING at the timeout). On the game thread it sets the saved type at once and returns. On another thread it
        // waits until Update has done it or the timeout passes (WARNING). Call it before the hook of SimulationTicksDetour is removed.
        auto Release(std::chrono::milliseconds timeout) -> void;

        // Applies the controls, writes the log and gives the detour the observer block.
        // param threadContext: The engine thread context of the game thread, 0 if there is none.
        // note: Game thread only, right after PovService::Update.
        auto Update(std::uintptr_t threadContext) -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        MemoryReaderService& m_Reader;
        CamProbeStore& m_Store;
        const CameraOverrideStore& m_OverrideStore;

        std::atomic<DirectorSetModeFunction> m_SetMode{ nullptr };
        std::atomic<DebugSetFlyingFunction> m_SetFlying{ nullptr };
        std::atomic<std::uintptr_t> m_ImageBase{ 0 };

        // The director type of user 0 before the probe changed it, k_NoDirectorType when none.
        std::atomic<std::int64_t> m_Original{ k_NoDirectorType };

        // Set by Release: Update takes the own camera as off.
        std::atomic<bool> m_IsReleased{ false };

        // Set by Install and Uninstall: Update clears its own state first.
        std::atomic<bool> m_IsResetPending{ true };

        std::atomic<std::thread::id> m_GameThread{};
        std::atomic<std::uintptr_t> m_GameThreadContext{ 0 };

        // From here, the state of Update (game thread only).
        bool m_IsOwnOn{ false };
        bool m_IsSetDone{ false };
        std::uint32_t m_Sets{ 0 };
        std::uint32_t m_Reclaims{ 0 };
        std::uint32_t m_Flies{ 0 };
        std::uint32_t m_FxFrames{ 0 };
        std::uint32_t m_FxMoved{ 0 };
        std::string m_LastPhoto{};
        std::string m_Stamp{};
        steady_clock::time_point m_FxSecond{};
        steady_clock::time_point m_LineWindow{};
        std::size_t m_Lines{ 0 };
        std::size_t m_Dropped{ 0 };

        // Forgets the state of Update.
        auto ResetLocal() -> void;

        // Writes one line of the probe with the stamp of the update, within the limit of lines per second.
        auto Emit(std::string_view text) -> void;

        // Rolls the window of the limit and says how many lines the last one dropped.
        auto RollWindow(steady_clock::time_point now) -> void;

        // Own camera on: puts the director in debug and its camera in the mode asked for.
        auto DriveDirector(std::uintptr_t block, std::optional<std::uint32_t> type) -> void;

        // Sets the saved director type back, if there is one.
        auto RestoreOriginal() -> void;

        // Sums the effects the detour saw and writes them once a second (and at once when force is set).
        auto FlushFx(steady_clock::time_point now, bool isForced) -> void;

        // Writes the photo of the director and the observer when a field changed.
        auto LogPhoto(std::uintptr_t threadContext, std::uintptr_t directors, std::uintptr_t block, std::uintptr_t observer) -> void;

        // An engine function faulted: logs an ERROR once and turns the calls off until the next Install.
        // param isFlyingFault: The fault was in the flying switch. The saved director type is then given back before the calls go off.
        auto Disable(std::string_view what, bool isFlyingFault) -> void;
    };
}
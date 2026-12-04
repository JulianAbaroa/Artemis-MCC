export module Engine.Base.Audio.System;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Base.Lifecycle.State;
import Engine.Base.Audio.Type;
import Engine.Base.Audio.State;
import std;

export namespace Engine::Base::Audio::System
{
    // Decides whether the announcer gain must be sent to the engine now (RE.1).
    // param requested: The gain asked for, linear 0..1.
    // param lastApplied: The last gain sent to this engine, nothing when none was sent.
    // param isNewEpoch: Whether the game was torn down since the last call (a new map).
    // param sinceLastCall: Time since the last call to the engine command.
    // return: False while the game is untouched: the default gain and nothing ever sent. A gain that differs from the last one sent is sent, and
    // the default is sent once to undo a previous one and then never. A gain that is not the default is sent again at a new epoch and every
    // k_AnnouncerRefreshPeriod, because the engine puts its own gain back at the reset of the audio of the match.
    auto DecideAnnouncerCall(float requested, std::optional<float> lastApplied, bool isNewEpoch, std::chrono::nanoseconds sinceLastCall) -> bool;

    // Sets the gain of the announcer sound class with the command the engine gives HaloScript (RE.1), so the announcer can be turned down
    // without touching the other effects.
    // note: Game thread only: it calls an engine function. Nothing is found or called while the requested gain is the default and was never
    // changed. The function is found again when the base of the game module changes (the next match can load it elsewhere). Not found is one
    // ERROR and the slider does nothing, no crash. A fault in the call turns the service off until the next teardown epoch (the next map load), which tries again, and so does a command
    // that was not found.
    class AnnouncerService
    {
    private:
        using Log = Common::Log::System::Log;
        using steady_clock = std::chrono::steady_clock;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using AnnouncerStore = Engine::Base::Audio::State::AnnouncerStore;
        using SetEventAudioVolumeFunction = Engine::Base::Audio::Type::SetEventAudioVolumeFunction;

    public:
        AnnouncerService(Log& log, AOBService& aobService, LifecycleStore& lifecycleStore, AnnouncerStore& store) :
            m_Log(log), m_AOBService(aobService), m_LifecycleStore(lifecycleStore), m_Store(store) {}
        ~AnnouncerService() = default;

        AnnouncerService(const AnnouncerService&) = delete;
        auto operator=(const AnnouncerService&) -> AnnouncerService& = delete;

        // Sends the requested gain when DecideAnnouncerCall says so. Before each refresh it reads the decibels of the sound class and counts the
        // times the engine had put it back at 0 dB, which tells whether the period is enough.
        // param threadContext: The engine thread context of the game thread, 0 if there is none.
        // note: Game thread only, before the ticks of the frame. Also in a pause.
        auto Update(std::uintptr_t threadContext) -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        LifecycleStore& m_LifecycleStore;
        AnnouncerStore& m_Store;

        SetEventAudioVolumeFunction m_SetEventAudioVolume{ nullptr };
        std::uintptr_t m_Module{ 0 };
        std::uint64_t m_Epoch{ 0 };
        bool m_IsResolveTried{ false };
        bool m_IsDisabled{ false };

        // The index of the announcer in the sound class table, none when it is not found.
        std::optional<std::uint32_t> m_ClassIndex{};

        std::optional<float> m_LastApplied{};
        steady_clock::time_point m_LastCall{};

        // Per epoch: whether the first application was logged, and whether the first reset found was logged.
        bool m_IsAppliedLogged{ false };
        bool m_IsResetLogged{ false };

        // Finds the command and the class index for the current module. Logs once per module.
        // return: Whether the command can be called.
        auto Resolve() -> bool;

        // Forgets everything found or sent: a new module or a fault.
        auto Forget() -> void;

        // return: The decibels of the announcer class in the thread state, nothing when it cannot be read. Guarded.
        auto ReadDecibels(std::uintptr_t threadContext) const -> std::optional<float>;

        // Logs the counts of the epoch that ended and starts the counts over.
        auto EndEpoch() -> void;
    };
}
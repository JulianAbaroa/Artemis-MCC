export module DevTools.Viewer.Theater.State;

export import :Window;

import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Theater::State
{
    // The theater of the Viewer (P6, Diseno/27): the requests of the panel (load, unload, seek), its switches, and the status and playback the player publishes.
    // note: Thread-safe. The panel asks (render thread, at Present), the thread of the player answers (OnFrame only asks HasLoadRequest). One short mutex. Nothing is
    // saved in the settings.
    class TheaterStore
    {
    private:
        using LoadedRuns = DevTools::Viewer::Theater::Type::LoadedRuns;
        using SpeedPlan = DevTools::Viewer::Theater::Type::SpeedPlan;
        using TheaterControls = DevTools::Viewer::Theater::Type::TheaterControls;
        using TheaterHold = DevTools::Viewer::Theater::Type::TheaterHold;
        using TheaterLoadRequest = DevTools::Viewer::Theater::Type::TheaterLoadRequest;
        using TheaterMeasurement = DevTools::Viewer::Theater::Type::TheaterMeasurement;
        using TheaterPlayback = DevTools::Viewer::Theater::Type::TheaterPlayback;
        using TheaterStatus = DevTools::Viewer::Theater::Type::TheaterStatus;

    public:
        TheaterStore() = default;
        ~TheaterStore() = default;

        TheaterStore(const TheaterStore&) = delete;
        auto operator=(const TheaterStore&) -> TheaterStore& = delete;

        // Asks to load the runs of an index. A newer request replaces one that was not taken yet.
        auto RequestLoad(TheaterLoadRequest request) -> void;
        auto TakeLoadRequest() -> std::optional<TheaterLoadRequest>;
        // return: Whether a load was asked and not taken yet.
        auto HasLoadRequest() const -> bool;

        // Asks to forget what was loaded.
        auto RequestUnload() -> void;
        auto TakeUnloadRequest() -> bool;

        // Asks to move the clock to these seconds of the runs.
        auto RequestSeek(double seconds) -> void;
        auto TakeSeekRequest() -> std::optional<double>;

        // Asks to run a measurement of the test of performance (GR0 R0). A newer request replaces one that was not taken yet.
        auto RequestMeasurement(TheaterMeasurement measurement) -> void;
        auto TakeMeasurementRequest() -> std::optional<TheaterMeasurement>;

        // Asks to stop the measurement in progress.
        auto RequestMeasurementStop() -> void;
        auto TakeMeasurementStopRequest() -> bool;

        // Changes the switches in place under the mutex of the store. Change only the fields that were edited, so two threads never undo each other's.
        // note: change must be short and may not call the store.
        auto ChangeControls(const std::function<void(TheaterControls&)>& change) -> void;

        auto GetControls() const -> TheaterControls;

        // The hold of the director on the clock, none while it lets the switches of the panel rule. It stays until it is changed.
        auto SetHold(const std::optional<TheaterHold>& hold) -> void;
        auto GetHold() const -> std::optional<TheaterHold>;

        // The speeds of the video of the film that plays, null without them.
        auto SetSpeedPlan(std::shared_ptr<const SpeedPlan> plan) -> void;
        auto GetSpeedPlan() const -> std::shared_ptr<const SpeedPlan>;

        auto PublishStatus(TheaterStatus status) -> void;
        auto GetStatus() const -> TheaterStatus;

        // The runs of the load that plays, which never change, for whoever reads their poses apart from the player (the tracks of the director).
        auto PublishRuns(LoadedRuns runs) -> void;
        auto GetRuns() const -> LoadedRuns;

        auto PublishPlayback(const TheaterPlayback& playback) -> void;
        auto GetPlayback() const -> TheaterPlayback;

    private:
        mutable std::mutex m_Mutex{};
        std::optional<TheaterLoadRequest> m_LoadRequest{};
        bool m_IsUnloadPending{ false };
        std::optional<double> m_SeekRequest{};
        std::optional<TheaterMeasurement> m_MeasurementRequest{};
        bool m_IsMeasurementStopPending{ false };

        TheaterControls m_Controls{};
        std::optional<TheaterHold> m_Hold{};
        std::shared_ptr<const SpeedPlan> m_SpeedPlan{};
        TheaterStatus m_Status{};
        LoadedRuns m_Runs{};
        TheaterPlayback m_Playback{};
    };
}
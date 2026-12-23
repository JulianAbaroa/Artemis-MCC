export module Engine.Match.State:MatchConfig;

import Engine.Match.Type;
import std;

export namespace Engine::Match::State
{
    // Match configuration the next engine start transplants, the name the next start is recorded under, what the last starts did
    // (DA0123), and the request to launch the match of the lobby (DA0124).
    // note: Thread-safe. Written by the UI thread, taken by the start hook on the MCC thread.
    class MatchConfigStore
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using MatchConfig = Engine::Match::Type::MatchConfig;

    public:
        MatchConfigStore() = default;
        ~MatchConfigStore() = default;

        MatchConfigStore(const MatchConfigStore&) = delete;
        auto operator=(const MatchConfigStore&) -> MatchConfigStore& = delete;

        // Recorded configuration the next engine start transplants, or null to start the match of MCC unchanged.
        auto GetPending() const -> std::shared_ptr<const MatchConfig>;
        auto SetPending(std::shared_ptr<const MatchConfig> config) -> void;

        // Takes the pending configuration, so it applies to one start only.
        // return: The configuration, or null if none is pending.
        auto TakePending() -> std::shared_ptr<const MatchConfig>;

        // Name the next engine start is recorded under. Empty if the next start is not recorded.
        auto GetRecordName() const -> std::string;
        auto SetRecordName(std::string name) -> void;

        // Takes the record name, so one start only is recorded.
        // return: The name, empty if none is set.
        auto TakeRecordName() -> std::string;

        // Name of the configuration the last transplant applied. Empty before the first one.
        auto GetLastApplied() const -> std::string;
        auto SetLastApplied(std::string name) -> void;

        // Name of the configuration the CURRENT engine start transplanted (VW.22). Empty when the start used none: every start sets it, so it never goes
        // stale like GetLastApplied does.
        auto GetStartConfigName() const -> std::string;
        auto SetStartConfigName(std::string name) -> void;

        // File the last record wrote. Empty before the first one.
        auto GetLastRecorded() const -> std::string;
        auto SetLastRecorded(std::string file) -> void;

        // Whether a launch from the lobby is requested and the lifecycle hook did not take it yet (DA0124).
        auto IsLaunchRequested() const -> bool;

        // Requests a launch or drops the request. Requesting one stamps its time, from which the hook waits for the lobby and which names the request.
        // return: The time of the last request.
        auto SetLaunchRequested(bool value) -> steady_clock::time_point;
        auto GetLaunchRequestTime() const -> steady_clock::time_point;

        // Takes the launch request, so it launches one match only.
        // return: Whether a launch was requested.
        auto TakeLaunchRequest() -> bool;

        // Takes the launch request only if it is the one made at that time (what SetLaunchRequested returned), never a later one of somebody else.
        // return: Whether it was still there.
        auto TakeLaunchRequest(steady_clock::time_point requestTime) -> bool;

        // What the lifecycle hook did with the last launch request. Empty before the first one.
        auto GetLastLaunch() const -> std::string;
        auto SetLastLaunch(std::string result) -> void;

    private:
        mutable std::mutex m_Mutex{};
        std::shared_ptr<const MatchConfig> m_Pending{};
        std::string m_RecordName{};
        std::string m_LastApplied{};
        std::string m_StartConfigName{};
        std::string m_LastRecorded{};
        std::string m_LastLaunch{};
        steady_clock::time_point m_LaunchRequestTime{};
        std::atomic<bool> m_IsLaunchRequested{ false };
    };
}
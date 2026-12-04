export module Engine.Base.Audio.State:Announcer;

import std;

export namespace Engine::Base::Audio::State
{
    // What the announcer volume must be (RE.1): two independent requests, the option of the Viewer (always there, default 1) and the key of the bench
    // for one match (optional), so the bench can silence one match and leave the option as the user had it. The bench one wins when it is set.
    // The service that serves them also counts here what it did, for the log and the telemetry.
    // note: Atomics only: the render thread and the AI thread write the requests, the game thread reads them and writes the counts.
    class AnnouncerStore
    {
    public:
        AnnouncerStore() = default;
        ~AnnouncerStore() = default;

        AnnouncerStore(const AnnouncerStore&) = delete;
        auto operator=(const AnnouncerStore&) -> AnnouncerStore& = delete;

        // Sets the request of the Viewer.
        // param gain: Linear amplitude. Clamped to 0..1, a value that is not a number counts as the default 1.
        auto SetViewerGain(float gain) -> void;

        auto GetViewerGain() const -> float;

        // Sets the request of the bench for the current match. Same clamping as the Viewer one.
        auto SetBenchGain(float gain) -> void;

        // Drops the request of the bench.
        auto ClearBenchGain() -> void;

        auto IsBenchGainSet() const -> bool;

        // return: The gain to apply: the bench one when it is set, else the one of the Viewer.
        auto GetRequestedGain() const -> float;

        // Counts a call of the engine command that the service made.
        auto CountCall() -> void;

        // Counts a refresh that found the engine had put the announcer back at its default gain.
        auto CountReset() -> void;

        auto GetCallCount() const -> std::uint32_t;
        auto GetResetCount() const -> std::uint32_t;

        // Zeroes the counts. The requests stay.
        auto ResetCounts() -> void;

    private:
        std::atomic<float> m_ViewerGain{ 1.0f };
        std::atomic<float> m_BenchGain{ 1.0f };
        std::atomic<bool> m_IsBenchSet{ false };
        std::atomic<std::uint32_t> m_CallCount{ 0 };
        std::atomic<std::uint32_t> m_ResetCount{ 0 };
    };
}
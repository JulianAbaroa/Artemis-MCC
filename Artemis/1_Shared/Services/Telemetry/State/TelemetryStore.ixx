export module Services.Telemetry.State;

import Services.Telemetry.Type;
import std;

namespace
{
    using Services::Telemetry::Type::PerfSnapshot;
    using Services::Telemetry::Type::k_MaxStages;
    using Services::Telemetry::Type::k_SweepHistogramSize;
}

export namespace Services::Telemetry::State
{
    // Lock-free counters fed by hooks and threads, plus the rates derived from them.
    // note: TelemetryService::Update resets the window counters and fills the outputs. The cumulative counters (m_Total*, the sweep
    // histogram and the stage times) are never reset: a consumer takes a photo with CopyPerf at the start and another at the end.
    class TelemetryStore
    {
    public:
        TelemetryStore() = default;
        ~TelemetryStore() = default;

        // Ticks skipped since the last update.
        std::atomic<std::uint64_t> m_Dropped{ 0 };
        // Output. Ticks skipped in the last window.
        std::atomic<std::uint32_t> m_DroppedOut{ 0 };

        // Calls to the simulation tick hook since the last update.
        std::atomic<std::uint64_t> m_SimCalls{ 0 };
        // Ticks advanced by those calls.
        std::atomic<std::uint64_t> m_Ticks{ 0 };
        // Engine time spent in those calls, in nanoseconds. Excludes the time waiting for the AI read.
        std::atomic<std::uint64_t> m_SimNs{ 0 };
        // Time the game thread waited for the AI thread to read a tick, in nanoseconds.
        std::atomic<std::uint64_t> m_ReadWaitNs{ 0 };
        // Ticks whose read wait timed out.
        std::atomic<std::uint64_t> m_ReadTimeouts{ 0 };
        // AI sweeps since the last update. A sweep is one full AI thread pass for a tick.
        std::atomic<std::uint64_t> m_Sweeps{ 0 };
        // Total time spent in those sweeps, in nanoseconds.
        std::atomic<std::uint64_t> m_SweepNs{ 0 };
        // Light ticks (sparse mode, Q101) since the last update, and the time spent in them in nanoseconds.
        std::atomic<std::uint64_t> m_LightTicks{ 0 };
        std::atomic<std::uint64_t> m_LightNs{ 0 };
        // Frames presented since the last update.
        std::atomic<std::uint64_t> m_Presents{ 0 };

        // Cumulative counters: same meaning as the window ones above, never reset by Update.
        std::atomic<std::uint64_t> m_TotalTicks{ 0 };
        // note: Includes the Lockstep wait of the bridge, which happens inside the simulation call (it is not subtracted here).
        std::atomic<std::uint64_t> m_TotalEngineNs{ 0 };
        std::atomic<std::uint64_t> m_TotalReadWaitNs{ 0 };
        std::atomic<std::uint64_t> m_TotalReadTimeouts{ 0 };
        std::atomic<std::uint64_t> m_TotalSweeps{ 0 };
        std::atomic<std::uint64_t> m_TotalSweepNs{ 0 };
        // Longest sweep since the last CopyPerf.
        std::atomic<std::uint64_t> m_SweepMaxNs{ 0 };
        // Sweeps by duration: buckets of k_SweepBucketNs and a last overflow bucket.
        std::array<std::atomic<std::uint64_t>, k_SweepHistogramSize> m_SweepHistogram{};
        // Time of each stage of the sweep summed over all sweeps, in nanoseconds.
        std::array<std::atomic<std::uint64_t>, k_MaxStages> m_TotalStageNs{};
        // Light ticks of the sparse mode (Q101): count, total time and longest since the last CopyPerf. Apart from the sweeps above.
        std::atomic<std::uint64_t> m_TotalLightTicks{ 0 };
        std::atomic<std::uint64_t> m_TotalLightNs{ 0 };
        std::atomic<std::uint64_t> m_LightMaxNs{ 0 };
        // Pose recorder (DA0426).
        std::atomic<std::uint64_t> m_PoseSamples{ 0 };
        std::atomic<std::uint64_t> m_PoseDropped{ 0 };
        std::atomic<std::uint64_t> m_PoseSubmitNs{ 0 };
        std::atomic<std::uint64_t> m_PoseWrittenBytes{ 0 };
        std::atomic<std::uint64_t> m_PoseChainOverflows{ 0 };
        // Time the game thread spent copying the game into a Snapshot and waiting for room in the tick queue, summed over all ticks (DA0305).
        // Both are part of the read wait.
        std::atomic<std::uint64_t> m_TotalCaptureNs{ 0 };
        std::atomic<std::uint64_t> m_TotalQueueWaitNs{ 0 };
        // Depth of the tick queue right after each push: the sum, the number of pushes and the highest since the last CopyPerf.
        std::atomic<std::uint64_t> m_TotalQueueDepth{ 0 };
        std::atomic<std::uint64_t> m_TotalQueuePushes{ 0 };
        std::atomic<std::uint64_t> m_QueueDepthMax{ 0 };
        // Highest first-unused slot and highest live count of the engine object table since the last CopyPerf.
        std::atomic<std::uint64_t> m_ObjectSlotsMax{ 0 };
        std::atomic<std::uint64_t> m_ObjectsMax{ 0 };

        // Output. Ticks per second.
        std::atomic<float> m_TickHz{ 0.0f };
        // Output. Frames per second.
        std::atomic<float> m_PresentHz{ 0.0f };
        // Output. Average logic ticks per simulation call (one call per frame).
        std::atomic<float> m_TicksPerCall{ 0.0f };
        // Output. Average engine time per logic tick, in milliseconds.
        // note: Per tick, not per call. A call runs several ticks when the game goes faster than the frame rate.
        std::atomic<float> m_SimMs{ 0.0f };
        // Output. Average time the game thread waited per tick for the AI read, in milliseconds.
        std::atomic<float> m_ReadWaitMs{ 0.0f };
        // Output. Read waits that timed out in the last window.
        std::atomic<std::uint32_t> m_ReadTimeoutsOut{ 0 };
        // Output. Average sweep time, in milliseconds.
        std::atomic<float> m_SweepMs{ 0.0f };
        // Output. Light ticks per second and their average time, in microseconds (Q101).
        std::atomic<float> m_LightHz{ 0.0f };
        std::atomic<float> m_LightUs{ 0.0f };

        // Adds ticks that were skipped without being processed.
        auto RecordDroppedTicks(std::uint64_t dropped) -> void;

        // Records one call of the simulation tick hook.
        // param ticks: Ticks the call ran. A negative value counts as 0.
        // param durationNs: Time spent in the call.
        auto RecordSimTick(int ticks, std::uint64_t durationNs) -> void;

        // Records one wait of the game thread for the AI read of a tick.
        // param isTimedOut: Whether the wait ended by timeout.
        auto RecordReadWait(std::uint64_t waitNs, bool isTimedOut) -> void;

        // Records what the game thread spent on one tick it queued for the AI thread (DA0305). The sum of the two is also what RecordReadWait gets.
        // param depth: Entries in the queue right after the push, 0 if the tick was not queued (nothing is counted for the depth then).
        // note: The game thread is the only writer of the totals and the maximum. CopyPerf restarts the maximum, so a push that races it can
        // lose one sample of the maximum: acceptable for a statistic.
        auto RecordTickQueue(std::uint64_t captureNs, std::uint64_t queueWaitNs, std::size_t depth) -> void;

        // Records one AI sweep: its duration and the time of each of its stages.
        // param stageNs: Time of each stage in the order of the registered names. Entries past k_MaxStages are ignored.
        auto RecordSweep(std::uint64_t durationNs, std::span<const std::uint64_t> stageNs) -> void;

        // Records one light tick of the sparse mode: its duration. Not a sweep: it does not touch the sweep counters or the histogram.
        // note: The AI thread is the only writer.
        auto RecordLightTick(std::uint64_t durationNs) -> void;

        // Records one pose sample handed to the recorder: the time it took the AI thread and whether the writer queue refused it.
        // note: The AI thread is the only writer.
        auto RecordPoseSample(std::uint64_t submitNs, bool isDropped) -> void;

        // Records the siblings the capture of a pose sample left out because the chain of children was nested deeper than the capture follows.
        // note: The game thread is the only writer.
        auto RecordPoseChainOverflow(std::uint64_t siblings) -> void;

        // Records the bytes the writer thread of the pose recorder wrote.
        // note: The writer thread is the only writer.
        auto RecordPoseWritten(std::uint64_t bytes) -> void;

        // Registers the names of the stages RecordSweep receives, once, before the first sweep.
        // note: The names must outlive the store (string literals). Not thread-safe: the writer is the thread that records the sweeps.
        auto SetStageNames(std::span<const std::string_view> names) -> void;

        // Keeps the highest first-unused slot and live count of the object table seen since the last CopyPerf.
        // note: The game thread is the only writer (Capture, DA0305).
        auto RecordObjectTable(std::uint64_t slots, std::uint64_t live) -> void;

        // Names registered with SetStageNames.
        auto GetStageNames() const -> std::span<const std::string_view>;

        // Photo of the cumulative counters.
        // note: Restarts SweepMaxNs, LightMaxNs, QueueDepthMax, ObjectSlotsMax and ObjectsMax, so the maximum of a photo is the one since the previous photo. One consumer at a time.
        auto CopyPerf(PerfSnapshot& out) -> void;

        // Counts one presented frame.
        auto RecordPresent() -> void;

    private:
        std::array<std::string_view, k_MaxStages> m_StageNames{};
        std::size_t m_StageCount{ 0 };
    };
}
export module Services.Telemetry.Type;

import std;

export namespace Services::Telemetry::Type
{
    // Width of one bucket of the sweep duration histogram, in nanoseconds.
    inline constexpr std::uint64_t k_SweepBucketNs{ 25'000 };
    // Buckets that cover [0, k_SweepBucketCount * k_SweepBucketNs), 6.4 ms.
    inline constexpr std::size_t k_SweepBucketCount{ 256 };
    // Buckets plus the overflow bucket (the last one) for sweeps at or above the covered range.
    inline constexpr std::size_t k_SweepHistogramSize{ k_SweepBucketCount + 1 };
    // Capacity of the per-stage arrays. Stage names are registered up to it.
    inline constexpr std::size_t k_MaxStages{ 32 };

    // Photo of the cumulative counters of TelemetryStore. The difference of two photos is what happened between them.
    struct PerfSnapshot
    {
        std::uint64_t Ticks{ 0 };
        // Engine time of the simulation calls, without the wait for the AI read. It still includes the Lockstep wait.
        std::uint64_t EngineNs{ 0 };
        // Time the game thread waited per tick for the AI read: since DA0305 the capture plus the wait for room in the tick queue.
        std::uint64_t ReadWaitNs{ 0 };
        std::uint64_t ReadTimeouts{ 0 };
        std::uint64_t Sweeps{ 0 };
        std::uint64_t SweepNs{ 0 };
        // Longest sweep since the previous photo. It is not a difference: the store restarts it when a photo is taken.
        std::uint64_t SweepMaxNs{ 0 };
        std::array<std::uint64_t, k_SweepHistogramSize> SweepHistogram{};
        // Time of each stage summed over the sweeps, in the order of the registered names.
        std::array<std::uint64_t, k_MaxStages> StageNs{};
        // Light ticks (sparse mode, Q101): the ticks that are not decisions, which only capture the weapons and the flag pass. They are not
        // sweeps: they are not in SweepNs, the histogram or the stages.
        std::uint64_t LightTicks{ 0 };
        std::uint64_t LightNs{ 0 };
        // Longest light tick since the previous photo. It is not a difference: the store restarts it when a photo is taken.
        std::uint64_t LightMaxNs{ 0 };
        // The pose recorder (DA0426): samples the AI thread handed to it, those it dropped because the writer queue was full, the time the AI thread spent
        // building, quantizing and handing over each one, and the bytes the writer thread wrote to disk.
        std::uint64_t PoseSamples{ 0 };
        std::uint64_t PoseDropped{ 0 };
        std::uint64_t PoseSubmitNs{ 0 };
        std::uint64_t PoseWrittenBytes{ 0 };
        // Siblings of the chain of children the capture of a pose sample did not follow (nesting deeper than k_PoseChainDepth, 0 with every real object).
        std::uint64_t PoseChainOverflows{ 0 };
        // The parts of ReadWaitNs (DA0305): the time copying the game into a Snapshot and the time waiting for room in the tick queue.
        std::uint64_t CaptureNs{ 0 };
        std::uint64_t QueueWaitNs{ 0 };
        // Depth of the tick queue right after each push: the sum and the number of pushes (the average is their quotient), and the highest
        // since the previous photo. The maximum is not a difference: the store restarts it when a photo is taken.
        std::uint64_t QueueDepthSum{ 0 };
        std::uint64_t QueuePushes{ 0 };
        std::uint64_t QueueDepthMax{ 0 };
        // Highest first-unused slot (+0x44) and highest live count (+0x48) of the engine object table since the previous photo.
        // They are not differences: the store restarts them when a photo is taken.
        std::uint64_t ObjectSlotsMax{ 0 };
        std::uint64_t ObjectsMax{ 0 };
    };
}
export module Mod.Pose.Type;

import Blam.Layout.Pose.Type;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PoseWriterOptions;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
}

export namespace Mod::Pose::Type
{
    // Bytes of quantized frames the writer queue holds before the recorder starts to drop them (DA0426). A frame is a few KB.
    inline constexpr std::size_t k_DefaultQueueBytes{ 32u * 1024u * 1024u };

    // Size of a .gpose file at which the writer starts another one (DA0426).
    inline constexpr std::uint64_t k_DefaultMaxFileBytes{ 2ull * 1024ull * 1024ull * 1024ull };

    inline constexpr std::uint64_t k_BytesPerGB{ 1024ull * 1024ull * 1024ull };

    // What the AI thread hands to the writer thread: a quantized frame, or the order to close the block being built (the end of a match).
    struct PoseItem
    {
        QuantizedPoseFrame Frame{};
        // Estimate of the memory the frame holds, which the queue counts against its limit.
        std::size_t Bytes{};
        bool IsFlush{};
        // The frame is of a film.
        bool IsFilm{};
    };

    struct PoseRecorderOptions
    {
        // Folder of the .gpose files, created when the first one opens. Empty = the recorder writes nothing.
        std::filesystem::path Directory{};
        std::uint32_t Pid{};
        std::uint64_t MaxFileBytes{ k_DefaultMaxFileBytes };
        PoseWriterOptions Writer{};
        // Called by the writer thread with the file of a film when it starts. It is complete once the film is over.
        std::function<void(const std::filesystem::path& file)> OnFilmFile{};
        // Clock of the names of the files and of the header. Empty = the system clock.
        std::function<std::chrono::system_clock::time_point()> Now{};
    };
}
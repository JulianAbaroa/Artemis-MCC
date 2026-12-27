export module Mod.Match.Type;

import Common.State.Type;
import Blam.Layout.MatchFile.Type;
import std;

namespace
{
    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEnd;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchSample;
    using Blam::Layout::MatchFile::Type::MatchWriterOptions;
}

export namespace Mod::Match::Type
{
    // Items the queue holds before the recorder starts to drop rows. A tick queues one at most, so it is over half a minute of a film at x8.
    inline constexpr std::size_t k_DefaultQueueItems{ 16384 };

    // What the AI thread hands to the writer thread, in this order: the rows of a tick, the META block when it changed, and the end of the recording.
    struct MatchItem
    {
        // The recording starts here: a new file.
        bool IsFirst{ false };
        std::optional<MatchSample> Sample{};
        std::vector<MatchEventRow> Events{};
        std::vector<MatchDamageRow> Damage{};
        std::optional<MatchMeta> Meta{};
        std::optional<MatchEnd> End{};
    };

    // From the AI thread (producer, which never waits) to the writer thread (consumer).
    struct MatchQueue : Common::State::Type::BoundedQueue<MatchItem>
    {
        using BoundedQueue::BoundedQueue;
    };

    // What the recorder needs to know of the match when it starts to record it.
    struct MatchSource
    {
        bool IsFilm{ false };
        std::string Map{};
        std::string MapVariant{};
        std::string GameType{};
    };

    struct MatchRecorderOptions
    {
        // Folder of the .gmatch files, created when the first one opens. Empty = the recorder writes nothing.
        std::filesystem::path Directory{};
        std::uint32_t Pid{};
        MatchWriterOptions Writer{};
        // Clock of the names of the files. Empty = the system clock.
        std::function<std::chrono::system_clock::time_point()> Now{};
        // Called with each file that got its END block and its name, and how the match ended. Writer thread. Empty = nobody.
        std::function<void(const std::filesystem::path& file, bool isComplete, std::string_view reason)> OnSaved{};
    };
}
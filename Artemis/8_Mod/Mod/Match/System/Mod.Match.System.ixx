export module Mod.Match.System;

import Common.Log.System;
import Blam.Layout.MatchFile.Type;
import Bridge.Codec.Match.Type;
import Bridge.Codec.Tick.Type;
import Mod.Match.Type;
import std;

export namespace Mod::Match::System
{
    // Records what the report and the video of a match need to a .gmatch file (BOT1): the AI thread takes the rows of each Tick and queues them, the writer
    // thread writes them.
    // note: Never lets the game or the AI thread wait. A tick whose rows do not fit in the queue counts as lost, with where, in the END block.
    // note: One file per match: <yyyyMMdd_HHmmss>_<pid>.gmatch.part while it is written, .gmatch once it has its END block.
    class MatchRecorderService
    {
    private:
        using Log = Common::Log::System::Log;
        using nanoseconds = std::chrono::nanoseconds;
        using steady_clock = std::chrono::steady_clock;

        using MatchMeta = Blam::Layout::MatchFile::Type::MatchMeta;
        using MatchWriterState = Blam::Layout::MatchFile::Type::MatchWriterState;
        using MatchMemory = Bridge::Codec::Match::Type::MatchMemory;
        using Tick = Bridge::Codec::Tick::Type::Tick;

        using MatchItem = Mod::Match::Type::MatchItem;
        using MatchQueue = Mod::Match::Type::MatchQueue;
        using MatchRecorderOptions = Mod::Match::Type::MatchRecorderOptions;
        using MatchSource = Mod::Match::Type::MatchSource;

    public:
        MatchRecorderService(Log& log, MatchQueue& queue) : m_Log(log), m_Queue(queue) {}
        ~MatchRecorderService() = default;

        MatchRecorderService(const MatchRecorderService&) = delete;
        auto operator=(const MatchRecorderService&) -> MatchRecorderService& = delete;

        // Sets where and how the files are written, and opens the queue. Until it is called nothing is recorded.
        // note: Called by the writer thread before its first Pump. The AI thread reads only the atomic m_IsConfigured, set last.
        auto Configure(MatchRecorderOptions options) -> void;

        // return: Whether Configure gave it a folder.
        auto IsConfigured() const -> bool;

        // return: Whether a match is being recorded. Any thread.
        auto IsRecording() const -> bool;

        // Starts to record a match with its next tick. AI thread.
        auto Begin(MatchSource source) -> void;

        // Takes the rows of the tick and queues them. AI thread.
        // param droppedBefore: Ticks Artemis lost right before this one, or got no Tick from.
        // return: Whether the match moved on: false when the tick repeats or goes back, and when nothing is being recorded.
        auto Record(const Tick& tick, std::uint64_t droppedBefore) -> bool;

        // Closes the recording: the writer writes END and gives the file its name. With nothing being recorded it only tries again an end that waits. AI thread.
        // param isAtEnd: The match reached its end. A match that had its GameOver did too, whatever the reason says.
        // param timeout: How long an end may wait for room in the queue. Without room it stays pending and goes in later.
        auto End(std::string_view reason, bool isAtEnd, std::chrono::milliseconds timeout = std::chrono::milliseconds{ 0 }) -> void;

        // return: Whether a film is being recorded and stood still for k_FilmSettleTime, so it is time to look at whether it is at its end. Any thread.
        auto IsFilmStill(steady_clock::time_point now) const -> bool;

        // Says that the film stands at its last frame: the engine does not end the match there (DA0548). Any thread.
        // note: Forgotten when the film moves on, so a mark that comes late ends nothing.
        auto MarkFilmEnd() -> void;

        // Ends the recording of a film that was marked and did not move since, and tries again an end the queue had no room for. AI thread.
        // return: Whether it ended now.
        auto EndMarkedFilm(steady_clock::time_point now) -> bool;

        // Writer thread: writes the next queued item, waiting up to the timeout for one.
        // return: False when there was none.
        auto Pump(std::chrono::milliseconds timeout) -> bool;

        // Writer thread: leaves the open file, if any, as a .part with everything it got.
        auto Finish() -> void;

    private:
        struct OpenFile;

        Log& m_Log;
        MatchQueue& m_Queue;

        // Time a film stands still before it is looked at. Longer than a slow frame, and nothing is lost by waiting.
        static constexpr std::chrono::milliseconds k_FilmSettleTime{ 500 };

        MatchRecorderOptions m_Options{};
        std::atomic<bool> m_IsConfigured{ false };
        std::atomic<bool> m_IsRecording{ false };
        std::atomic<bool> m_IsFilm{ false };
        std::atomic<bool> m_IsFilmEnd{ false };
        // When the match last moved on.
        std::atomic<steady_clock::time_point> m_LastProgress{};

        // AI thread.
        MatchMemory m_Memory{};
        MatchMeta m_Meta{};
        // The META block has something new for the next item.
        bool m_IsMetaPending{ false };
        // The first item of the recording was not queued yet.
        bool m_IsFirstPending{ false };
        std::uint64_t m_LostItems{};
        // The end of a recording that did not fit in the queue. It goes before anything else.
        std::optional<MatchItem> m_PendingEnd{};
        // Cost of Record, for the log of the end.
        std::uint64_t m_Ticks{};
        nanoseconds m_TotalCost{};
        nanoseconds m_WorstCost{};

        // Writer thread.
        std::shared_ptr<OpenFile> m_File{};

        // return: Whether the writer will get it.
        auto Queue(MatchItem item) -> bool;
        // return: Whether there is no end left to queue.
        auto QueuePendingEnd(std::chrono::milliseconds timeout) -> bool;
        auto Write(const MatchItem& item) -> void;
        auto OpenNewFile() -> void;
        auto CloseFile(const Blam::Layout::MatchFile::Type::MatchEnd& end) -> void;
    };

    // return: Whether these numbers are the ones of a film at its end: everything read and shown, and stopped (DA0548).
    // param frame: Frame shown. param read: Frames read. param required: Frames the film needs read to go on.
    auto IsFilmAtEnd(std::int32_t frame, std::int32_t read, std::int32_t required, float scale) -> bool;
}
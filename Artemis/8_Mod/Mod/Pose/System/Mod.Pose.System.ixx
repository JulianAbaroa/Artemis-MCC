export module Mod.Pose.System;

import Common.Log.System;
import Services.Telemetry.State;
import Blam.Layout.Pose.Type;
import Mod.Pose.Type;
import Mod.Pose.State;
import std;

export namespace Mod::Pose::System
{
    // Records the poses of the players to .gpose files (GRAB.2, DA0426): the AI thread quantizes each sample and queues it, the writer thread writes it.
    // note: Never lets the game or the AI thread wait. A sample that does not fit in the queue is dropped and counted (telemetry, one log per match).
    // One file per session of MCC, a new one when it passes MaxFileBytes. A film has a file of its own, whatever its size, closed when the film is over (BOT7),
    // so the poses of one can be deleted alone. The block being built is closed at the end of every match so a crash loses at
    // most the match in progress, and the footer is written when the writer finishes.
    class PoseRecorderService
    {
    private:
        using Log = Common::Log::System::Log;

        using PoseFrame = Blam::Layout::Pose::Type::PoseFrame;
        using PoseWriterState = Blam::Layout::Pose::Type::PoseWriterState;

        using PoseRecorderOptions = Mod::Pose::Type::PoseRecorderOptions;
        using PoseQueueStore = Mod::Pose::State::PoseQueueStore;

        using TelemetryStore = Services::Telemetry::State::TelemetryStore;

    public:
        PoseRecorderService(Log& log, TelemetryStore& telemetryStore, PoseQueueStore& queueStore) :
            m_Log(log), m_TelemetryStore(telemetryStore), m_QueueStore(queueStore) {}
        ~PoseRecorderService() = default;

        PoseRecorderService(const PoseRecorderService&) = delete;
        auto operator=(const PoseRecorderService&) -> PoseRecorderService& = delete;

        // Sets where and how the files are written. Until it is called Submit drops nothing and queues nothing.
        // note: Called by the writer thread before its first Pump. The AI thread (Submit) reads only the atomic m_IsConfigured, which Configure sets last,
        // after the options are written: a Submit before it queues nothing, one after it sees the options through that atomic. Not thread-safe otherwise.
        auto Configure(PoseRecorderOptions options) -> void;

        // return: Whether Configure gave it a folder.
        auto IsConfigured() const -> bool;

        // Bytes of .gpose files to keep in the folder, 0 = no limit (DA0426). Read when a file opens: the oldest files are deleted until the ones left
        // weigh at most this, and only files of the folder that end in .gpose. A value under PoseRecorderOptions::MaxFileBytes counts as MaxFileBytes. A session
        // never deletes its films, which the queue still has to give, nor its last two files of matches: they may weigh more than this. Any thread.
        auto SetKeepBytes(std::uint64_t bytes) -> void;

        // Quantizes the frame and queues it for the writer. AI thread. A change of MatchId first ends the previous match (EndMatch).
        // param isFilm: The match of the frame is a film.
        // note: Never waits. Costs what Quantize costs (about 4 us per object).
        auto Submit(const PoseFrame& frame, bool isFilm = false) -> void;

        // Ends the match in progress: logs how many samples it dropped, if any, and queues the order to close the block being built. AI thread.
        auto EndMatch() -> void;

        // Refuses new samples. The writer finishes what is queued. Any thread.
        auto Stop() -> void;

        // Writer thread: writes the next queued item, waiting up to the timeout for one.
        // return: False when the queue is closed and empty: the writer is done, call Finish.
        auto Pump(std::chrono::milliseconds timeout) -> bool;

        // Writer thread: closes the open file with its index and footer.
        auto Finish() -> void;

    private:
        struct OpenFile;

        Log& m_Log;
        TelemetryStore& m_TelemetryStore;
        PoseQueueStore& m_QueueStore;

        PoseRecorderOptions m_Options{};
        std::atomic<bool> m_IsConfigured{ false };
        std::atomic<std::uint64_t> m_KeepBytes{ 0 };

        // AI thread.
        bool m_IsInMatch{ false };
        std::uint32_t m_Match{};
        std::uint64_t m_Dropped{};

        // Writer thread.
        std::shared_ptr<OpenFile> m_File{};
        // Files of the session that are not deleted: the ones of films, and the last one of matches with the one before.
        std::vector<std::filesystem::path> m_FilmFiles{};
        std::filesystem::path m_MatchFile{};
        std::filesystem::path m_LastMatchFile{};
        // Match whose file could not be written: its samples are dropped.
        std::optional<std::uint32_t> m_FailedMatch{};

        auto Write(const Mod::Pose::Type::PoseItem& item) -> void;
        auto OpenNewFile(bool isFilm) -> bool;
        auto CloseFile() -> void;
        auto Account(std::uint64_t bytes) -> void;
    };
}
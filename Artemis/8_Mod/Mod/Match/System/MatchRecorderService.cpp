module;

#include <ctime>

module Mod.Match.System;

import Blam.Layout.MatchFile.System;
import Bridge.Codec.Match.System;
import std;

namespace
{
    using Blam::Layout::MatchFile::Type::MatchDamageRow;
    using Blam::Layout::MatchFile::Type::MatchEnd;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchMeta;
    using Blam::Layout::MatchFile::Type::MatchWriterState;
    using Bridge::Codec::Match::Type::MatchMemory;
    using Bridge::Codec::Match::Type::MatchRows;
    using Bridge::Codec::Tick::Type::Tick;
    using Mod::Match::Type::MatchItem;
    using Mod::Match::Type::MatchRecorderOptions;
    using Mod::Match::Type::MatchSource;

    using std::chrono::duration;
    using std::chrono::milliseconds;
    using std::chrono::nanoseconds;
    using std::chrono::steady_clock;

    namespace FileCodec = Blam::Layout::MatchFile::System;
    namespace RowCodec = Bridge::Codec::Match::System;

    constexpr std::string_view k_Source{ "artemis" };
    constexpr std::string_view k_MatchExtension{ ".gmatch" };
    constexpr std::string_view k_PartExtension{ ".gmatch.part" };

    // return: The path without extension of the recording of the time, yyyyMMdd_HHmmss_<pid> in local time, with _2 ... _999 while one of that name exists.
    // Nothing when all of them exist.
    auto NewFileStem(const std::filesystem::path& directory, std::chrono::system_clock::time_point now, std::uint32_t pid) -> std::optional<std::string>
    {
        const std::time_t seconds{ std::chrono::system_clock::to_time_t(now) };
        std::tm local{};
        localtime_s(&local, &seconds);

        std::ostringstream stamp{};
        stamp << std::put_time(&local, "%Y%m%d_%H%M%S") << '_' << pid;

        std::error_code error{};
        for (int copy{ 1 }; copy <= 999; ++copy)
        {
            const std::string stem{ copy == 1 ? stamp.str() : std::format("{}_{}", stamp.str(), copy) };
            if (!std::filesystem::exists(directory / (stem + std::string{ k_MatchExtension }), error) &&
                !std::filesystem::exists(directory / (stem + std::string{ k_PartExtension }), error)) return stem;
        }
        return std::nullopt;
    }
}

namespace Mod::Match::System
{
    struct MatchRecorderService::OpenFile
    {
        std::filesystem::path Part{};
        std::filesystem::path Final{};
        std::ofstream Stream{};
        MatchWriterState State{};
        std::uint64_t Bytes{};
    };

    auto MatchRecorderService::Configure(MatchRecorderOptions options) -> void
    {
        m_Options = std::move(options);
        if (!m_Options.Now) m_Options.Now = [] { return std::chrono::system_clock::now(); };
        m_Queue.SetOpen(!m_Options.Directory.empty());
        m_IsConfigured.store(!m_Options.Directory.empty());
    }

    auto MatchRecorderService::IsConfigured() const -> bool
    {
        return m_IsConfigured.load();
    }

    auto MatchRecorderService::IsRecording() const -> bool
    {
        return m_IsRecording.load();
    }

    auto MatchRecorderService::Begin(MatchSource source) -> void
    {
        if (!m_IsConfigured.load() || m_IsRecording.load()) return;

        m_Memory = MatchMemory{};
        // The rows of the events have no position nor amount because the Tick has none. The name of the film is nowhere in the memory Artemis copies.
        m_Meta = MatchMeta{ .Source = std::string{ k_Source }, .Map = std::move(source.Map), .MapVariant = std::move(source.MapVariant),
            .GameType = std::move(source.GameType), .Missing = { "film" } };
        m_IsMetaPending = true;
        m_IsFirstPending = true;
        m_LostItems = 0;
        m_Ticks = 0;
        m_TotalCost = {};
        m_WorstCost = {};
        m_IsFilm.store(source.IsFilm);
        m_IsFilmEnd.store(false);
        m_LastProgress.store(steady_clock::now());
        m_IsRecording.store(true);
    }

    auto MatchRecorderService::Record(const Tick& tick, std::uint64_t droppedBefore) -> bool
    {
        if (!m_IsRecording.load()) return false;

        const auto start{ steady_clock::now() };
        MatchRows rows{ RowCodec::Advance(tick, droppedBefore, m_Memory) };
        if (rows.IsRosterChanged) m_IsMetaPending = true;
        if (rows.IsNew)
        {
            m_LastProgress.store(start);
            m_IsFilmEnd.store(false);
        }

        if (rows.Sample || !rows.Events.empty() || !rows.Damage.empty())
        {
            MatchItem item{ .Sample = std::move(rows.Sample), .Events = std::move(rows.Events), .Damage = std::move(rows.Damage) };
            if (m_IsMetaPending)
            {
                RowCodec::FillRoster(m_Memory, m_Meta);
                item.Meta = m_Meta;
            }
            if (!this->Queue(std::move(item)))
            {
                ++m_LostItems;
                RowCodec::DropLast(m_Memory);
            }
        }

        const nanoseconds cost{ std::chrono::duration_cast<nanoseconds>(steady_clock::now() - start) };
        ++m_Ticks;
        m_TotalCost += cost;
        m_WorstCost = (std::max)(m_WorstCost, cost);
        return rows.IsNew;
    }

    auto MatchRecorderService::End(std::string_view reason, bool isAtEnd, milliseconds timeout) -> void
    {
        const bool hasRoom{ this->QueuePendingEnd(timeout) };
        if (!m_IsRecording.load()) return;

        // Nothing was recorded, so there is no file to close.
        if (m_Memory.FirstTick)
        {
            const bool isOver{ !isAtEnd && m_Memory.IsGameOver };
            MatchItem item{ .End = RowCodec::MakeEnd(m_Memory, isOver ? "game_over" : reason, isAtEnd || isOver) };
            if (m_LostItems > 0) m_Log.Message("[MatchRecorderService] WARNING: Lost the rows of {} ticks, the writer queue was full.", m_LostItems);
            // The last ticks of the players.
            RowCodec::FillRoster(m_Memory, m_Meta);
            item.Meta = m_Meta;

            m_Log.Message("[MatchRecorderService] INFO: Recorded ticks {} to {} ({}): {} lost, {} jumped, {:.1f} us per tick, {:.2f} ms the slowest.",
                item.End->FirstTick, item.End->LastTick, item.End->Reason, item.End->DroppedTicks, item.End->JumpedTicks,
                duration<double, std::micro>(m_TotalCost).count() / static_cast<double>((std::max)(m_Ticks, std::uint64_t{ 1 })),
                duration<double, std::milli>(m_WorstCost).count());
            // A copy stays until it fits: without it the file would never get its name.
            item.IsFirst = m_IsFirstPending;
            m_IsFirstPending = false;
            // An older end that still waits kept every row of this match out of the queue: this one has no file to close.
            if (hasRoom)
            {
                m_PendingEnd = std::move(item);
                this->QueuePendingEnd(timeout);
            }
        }

        m_Memory = MatchMemory{};
        m_IsRecording.store(false);
    }

    auto MatchRecorderService::IsFilmStill(steady_clock::time_point now) const -> bool
    {
        return m_IsRecording.load() && m_IsFilm.load() && now - m_LastProgress.load() >= k_FilmSettleTime;
    }

    auto MatchRecorderService::MarkFilmEnd() -> void
    {
        m_IsFilmEnd.store(true);
    }

    auto MatchRecorderService::EndMarkedFilm(steady_clock::time_point now) -> bool
    {
        this->QueuePendingEnd(milliseconds{ 0 });
        if (!m_IsFilmEnd.load() || !this->IsFilmStill(now)) return false;

        this->End("film_end", true);
        return true;
    }

    auto MatchRecorderService::QueuePendingEnd(milliseconds timeout) -> bool
    {
        if (!m_PendingEnd) return true;
        if (!m_Queue.Push(*m_PendingEnd, timeout).IsQueued) return false;

        m_PendingEnd.reset();
        return true;
    }

    auto MatchRecorderService::Queue(MatchItem item) -> bool
    {
        if (!this->QueuePendingEnd(milliseconds{ 0 })) return false;

        item.IsFirst = m_IsFirstPending;
        const bool hasMeta{ item.Meta.has_value() };
        // The start of the file and the META block that did not get in go with the next item.
        if (!m_Queue.Push(std::move(item), milliseconds{ 0 }).IsQueued) return false;

        m_IsFirstPending = false;
        if (hasMeta) m_IsMetaPending = false;
        return true;
    }

    auto MatchRecorderService::Pump(milliseconds timeout) -> bool
    {
        const std::optional<MatchItem> item{ m_Queue.WaitPop(timeout) };
        if (!item) return false;

        // A failure of the disk must not take the game down: the rest of the match is lost, the next one tries again.
        try
        {
            this->Write(*item);
        }
        catch (const std::exception& exception)
        {
            m_Log.Message("[MatchRecorderService] ERROR: Failed to write a match ({}).", exception.what());
            m_File.reset();
        }
        return true;
    }

    auto MatchRecorderService::Finish() -> void
    {
        if (!m_File) return;

        try
        {
            FileCodec::Flush(m_File->Stream, m_File->State);
            m_File->Stream.close();
        }
        catch (const std::exception& exception)
        {
            m_Log.Message("[MatchRecorderService] ERROR: Failed to close a match ({}).", exception.what());
        }
        m_File.reset();
    }

    auto MatchRecorderService::Write(const MatchItem& item) -> void
    {
        if (item.IsFirst) this->OpenNewFile();
        // The file could not be opened or written: the rest of the match has nowhere to go.
        if (!m_File) return;

        std::uint64_t bytes{ 0 };
        if (item.Meta) bytes += FileCodec::WriteMeta(m_File->Stream, m_File->State, *item.Meta);
        for (const MatchEventRow& event : item.Events) FileCodec::AddEvent(m_File->State, event);
        for (const MatchDamageRow& damage : item.Damage) FileCodec::AddDamage(m_File->State, damage);
        if (item.Sample) bytes += FileCodec::WriteSample(m_File->Stream, m_File->State, *item.Sample);
        m_File->Bytes += bytes;

        if (item.End)
        {
            this->CloseFile(*item.End);
            return;
        }

        // What is written survives a crash of the game.
        if (bytes > 0) m_File->Stream.flush();
        if (m_File->Stream.good()) return;

        m_Log.Message("[MatchRecorderService] ERROR: Failed to write to {}.", m_File->Part.string());
        m_File.reset();
    }

    auto MatchRecorderService::OpenNewFile() -> void
    {
        // A recording whose END did not fit in the queue stays as a .part.
        this->Finish();

        std::error_code error{};
        std::filesystem::create_directories(m_Options.Directory, error);

        const std::optional<std::string> stem{ NewFileStem(m_Options.Directory, m_Options.Now(), m_Options.Pid) };
        if (!stem)
        {
            m_Log.Message("[MatchRecorderService] WARNING: Failed to name a match file in {}, every name of the second is taken.", m_Options.Directory.string());
            return;
        }

        auto file{ std::make_shared<OpenFile>() };
        file->Part = m_Options.Directory / (*stem + std::string{ k_PartExtension });
        file->Final = m_Options.Directory / (*stem + std::string{ k_MatchExtension });
        file->Stream.open(file->Part, std::ios::binary | std::ios::trunc);
        if (!file->Stream)
        {
            m_Log.Message("[MatchRecorderService] ERROR: Failed to open {}.", file->Part.string());
            return;
        }

        file->Bytes = FileCodec::WriteFileHeader(file->Stream, file->State, m_Options.Writer);
        m_File = file;
        m_Log.Message("[MatchRecorderService] INFO: Recording the match to {}.", file->Part.string());
    }

    auto MatchRecorderService::CloseFile(const MatchEnd& end) -> void
    {
        const std::shared_ptr<OpenFile> file{ std::move(m_File) };
        m_File.reset();

        file->Bytes += FileCodec::WriteEnd(file->Stream, file->State, end);
        file->Stream.close();
        if (file->Stream.fail())
        {
            m_Log.Message("[MatchRecorderService] ERROR: Failed to write the end of {}.", file->Part.string());
            return;
        }

        std::error_code error{};
        std::filesystem::rename(file->Part, file->Final, error);
        if (error)
        {
            m_Log.Message("[MatchRecorderService] ERROR: Failed to rename {} ({}).", file->Part.string(), error.message());
            return;
        }

        m_Log.Message("[MatchRecorderService] INFO: Match saved to {} ({:.1f} MB, {}).", file->Final.string(), static_cast<double>(file->Bytes) / 1e6,
            end.IsComplete ? "complete" : "not complete");

        if (m_Options.OnSaved) m_Options.OnSaved(file->Final, end.IsComplete, end.Reason);
    }

    auto IsFilmAtEnd(std::int32_t frame, std::int32_t read, std::int32_t required, float scale) -> bool
    {
        // note: In the middle of a film the engine reads the whole of it ahead, and what it requires stays a few frames after the one it shows. Only at the end
        // does it require everything (260743 of 260743 at the frame 260742).
        return read > 0 && read == required && frame + 1 >= read && scale == 0.0f;
    }
}
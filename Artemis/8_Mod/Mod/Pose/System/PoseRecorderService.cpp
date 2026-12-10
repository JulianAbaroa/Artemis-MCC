module;

#include <ctime>

module Mod.Pose.System;

import Blam.Layout.Pose.System;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PoseFileInfo;
    using Blam::Layout::Pose::Type::PoseWriterState;
    using Blam::Layout::Pose::Type::QuantizedPoseFrame;
    using Blam::Layout::Pose::Type::k_SampleEveryTicks;
    using Mod::Pose::Type::PoseItem;

    namespace PoseCodec = Blam::Layout::Pose::System;

    constexpr std::string_view k_PoseExtension{ ".gpose" };

    // return: An estimate of the memory a quantized frame holds, which the queue counts.
    auto EstimateBytes(const QuantizedPoseFrame& frame) -> std::size_t
    {
        std::size_t bytes{ sizeof(QuantizedPoseFrame) };
        for (const auto& object : frame.Objects)
        {
            bytes += sizeof(object) + (object.Positions.size() * sizeof(object.Positions[0])) + (object.Rotations.size() * sizeof(object.Rotations[0]))
                + (object.Scales.size() * sizeof(float));
            if (object.Appearance) bytes += object.Appearance->Colors.size() + object.Appearance->Regions.size();
        }
        return bytes;
    }

    // return: The name of the file of the time, yyyyMMdd_HHmmss_<pid>.gpose in local time, with _2 ... _999 before the extension while one of that name exists.
    // Empty when all of them exist: it never returns a path that is already a file.
    auto NewFilePath(const std::filesystem::path& directory, std::chrono::system_clock::time_point now, std::uint32_t pid) -> std::optional<std::filesystem::path>
    {
        const std::time_t seconds{ std::chrono::system_clock::to_time_t(now) };
        std::tm local{};
        localtime_s(&local, &seconds);

        std::ostringstream stamp{};
        stamp << std::put_time(&local, "%Y%m%d_%H%M%S") << '_' << pid;

        std::error_code error{};
        std::filesystem::path path{ directory / (stamp.str() + std::string{ k_PoseExtension }) };
        for (int copy{ 2 }; std::filesystem::exists(path, error); ++copy)
        {
            if (copy > 999) return std::nullopt;
            path = directory / std::format("{}_{}{}", stamp.str(), copy, k_PoseExtension);
        }
        return path;
    }

    // Deletes the oldest .gpose files of the folder (by name, which starts with the date) until the ones left weigh at most keepBytes, never the open one.
    // return: The files it deleted.
    auto DeleteOldest(const std::filesystem::path& directory, const std::filesystem::path& open, std::uint64_t keepBytes) -> std::size_t
    {
        std::error_code error{};
        std::vector<std::pair<std::filesystem::path, std::uint64_t>> files{};
        std::uint64_t total{ 0 };
        std::filesystem::directory_iterator iterator{ directory, error };
        for (; !error && iterator != std::filesystem::directory_iterator{}; iterator.increment(error))
        {
            const auto& entry{ *iterator };
            std::error_code entryError{};
            if (!entry.is_regular_file(entryError) || entryError || entry.path().extension() != k_PoseExtension) continue;

            // A file whose size is unknown is left alone: it counts for nothing and is never deleted.
            const std::uintmax_t size{ entry.file_size(entryError) };
            if (entryError) continue;

            total += size;
            if (entry.path() != open) files.emplace_back(entry.path(), size);
        }

        std::ranges::sort(files);
        std::size_t deleted{ 0 };
        for (const auto& [path, size] : files)
        {
            if (total <= keepBytes) break;
            if (std::filesystem::remove(path, error)) ++deleted;
            total -= size;
        }
        return deleted;
    }
}

namespace Mod::Pose::System
{
    struct PoseRecorderService::OpenFile
    {
        std::filesystem::path Path{};
        std::ofstream Stream{};
        PoseWriterState State{};
        std::uint64_t Bytes{};
    };

    auto PoseRecorderService::Configure(PoseRecorderOptions options) -> void
    {
        m_Options = std::move(options);
        if (!m_Options.Now) m_Options.Now = [] { return std::chrono::system_clock::now(); };
        m_IsConfigured.store(!m_Options.Directory.empty());
    }

    auto PoseRecorderService::IsConfigured() const -> bool
    {
        return m_IsConfigured.load();
    }

    auto PoseRecorderService::SetKeepBytes(std::uint64_t bytes) -> void
    {
        m_KeepBytes.store(bytes);
    }

    auto PoseRecorderService::Submit(const PoseFrame& frame) -> void
    {
        if (!m_IsConfigured.load()) return;

        const auto start{ std::chrono::steady_clock::now() };

        if (m_IsInMatch && frame.MatchId != m_Match) this->EndMatch();
        m_IsInMatch = true;
        m_Match = frame.MatchId;

        PoseItem item{ .Frame = PoseCodec::Quantize(frame) };
        item.Bytes = EstimateBytes(item.Frame);
        const bool isQueued{ m_QueueStore.TryPush(std::move(item)) };
        if (!isQueued) ++m_Dropped;

        m_TelemetryStore.RecordPoseSample(static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start).count()), !isQueued);
    }

    auto PoseRecorderService::EndMatch() -> void
    {
        if (!m_IsInMatch) return;

        if (m_Dropped > 0) m_Log.Message("[PoseRecorderService] WARNING: Dropped {} pose samples of match {}, the writer queue was full.", m_Dropped, m_Match);
        m_Dropped = 0;
        m_IsInMatch = false;

        m_QueueStore.TryPush(PoseItem{ .IsFlush = true });
    }

    auto PoseRecorderService::Stop() -> void
    {
        m_QueueStore.Close();
    }

    auto PoseRecorderService::Pump(std::chrono::milliseconds timeout) -> bool
    {
        const std::optional<PoseItem> item{ m_QueueStore.Pop(timeout) };
        if (!item) return !m_QueueStore.IsDrained();

        // A failure of the disk must not take the game down: the samples of the match are lost, the next match tries again.
        try
        {
            this->Write(*item);
        }
        catch (const std::exception& exception)
        {
            m_Log.Message("[PoseRecorderService] ERROR: Failed to write a pose sample ({}).", exception.what());
            m_File.reset();
            m_FailedMatch = item->Frame.MatchId;
        }
        return true;
    }

    auto PoseRecorderService::Finish() -> void
    {
        try
        {
            this->CloseFile();
        }
        catch (const std::exception& exception)
        {
            m_Log.Message("[PoseRecorderService] ERROR: Failed to close the pose file ({}).", exception.what());
            m_File.reset();
        }
    }

    auto PoseRecorderService::Account(std::uint64_t bytes) -> void
    {
        if (m_File) m_File->Bytes += bytes;
        m_TelemetryStore.RecordPoseWritten(bytes);
    }

    auto PoseRecorderService::Write(const PoseItem& item) -> void
    {
        if (item.IsFlush)
        {
            if (!m_File) return;

            this->Account(PoseCodec::Flush(m_File->Stream, m_File->State));
            m_File->Stream.flush();
            m_FailedMatch.reset();
            return;
        }

        if (m_FailedMatch && *m_FailedMatch == item.Frame.MatchId) return;
        if (!m_File && !this->OpenNewFile())
        {
            m_FailedMatch = item.Frame.MatchId;
            return;
        }

        const std::uint64_t bytes{ PoseCodec::WriteFrame(m_File->Stream, m_File->State, item.Frame) };
        this->Account(bytes);
        if (!m_File->Stream.good())
        {
            m_Log.Message("[PoseRecorderService] ERROR: Failed to write to {}.", m_File->Path.string());
            m_File.reset();
            m_FailedMatch = item.Frame.MatchId;
            return;
        }

        // A file is cut only between blocks.
        if (bytes > 0 && m_File->Bytes >= m_Options.MaxFileBytes) this->CloseFile();
    }

    auto PoseRecorderService::OpenNewFile() -> bool
    {
        std::error_code error{};
        std::filesystem::create_directories(m_Options.Directory, error);

        const auto now{ m_Options.Now() };
        auto file{ std::make_shared<OpenFile>() };
        const std::optional<std::filesystem::path> path{ NewFilePath(m_Options.Directory, now, m_Options.Pid) };
        if (!path)
        {
            m_Log.Message("[PoseRecorderService] WARNING: Failed to name a pose file in {}, every name of the second is taken.", m_Options.Directory.string());
            return false;
        }

        file->Path = *path;
        file->Stream.open(file->Path, std::ios::binary | std::ios::trunc);
        if (!file->Stream)
        {
            m_Log.Message("[PoseRecorderService] ERROR: Failed to open {}.", file->Path.string());
            return false;
        }

        const PoseFileInfo info{ .Pid = m_Options.Pid,
            .StartUnixSeconds = static_cast<std::uint64_t>(std::chrono::duration_cast<std::chrono::seconds>(now.time_since_epoch()).count()),
            .SampleEveryTicks = k_SampleEveryTicks };
        file->Bytes = PoseCodec::WriteFileHeader(file->Stream, file->State, info, m_Options.Writer);
        file->Stream.flush();
        if (!file->Stream.good())
        {
            m_Log.Message("[PoseRecorderService] WARNING: Failed to write the header of {}.", file->Path.string());
            file->Stream.close();
            std::filesystem::remove(file->Path, error);
            return false;
        }

        m_TelemetryStore.RecordPoseWritten(file->Bytes);

        // Cycling comes first and has its own try: a failure listing the folder must not lose the file that is open. A limit under the size of one file
        // would delete the file the session just closed, so the limit is at least MaxFileBytes.
        const std::uint64_t configured{ m_KeepBytes.load() };
        if (configured > 0)
        {
            const std::uint64_t keepBytes{ (std::max)(configured, m_Options.MaxFileBytes) };
            try
            {
                const std::size_t deleted{ DeleteOldest(m_Options.Directory, file->Path, keepBytes) };
                if (deleted > 0) m_Log.Message("[PoseRecorderService] INFO: Deleted {} old pose files to stay under {} bytes.", deleted, keepBytes);
            }
            catch (const std::exception& exception)
            {
                m_Log.Message("[PoseRecorderService] WARNING: Failed to delete old pose files ({}).", exception.what());
            }
        }

        m_File = file;
        m_Log.Message("[PoseRecorderService] INFO: Recording poses to {}.", file->Path.string());
        return true;
    }

    auto PoseRecorderService::CloseFile() -> void
    {
        if (!m_File) return;

        const std::shared_ptr<OpenFile> file{ std::move(m_File) };
        m_File.reset();
        m_TelemetryStore.RecordPoseWritten(PoseCodec::WriteFooter(file->Stream, file->State));
        file->Stream.close();
    }
}
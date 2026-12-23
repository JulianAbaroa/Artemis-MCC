module DevTools.Viewer.Director.System;
import :Reader;
import :Tracks;

import Common.Log.System;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import DevTools.Viewer.Theater.System;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using DevTools::Viewer::Theater::Type::LoadedRuns;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackJob;
    using DevTools::Viewer::Director::Type::TrackResult;

    using DevTools::Viewer::Theater::System::PrepareThread;

    // return: The block decoded, or in its Reason why not.
    auto ReadBlockOf(const TheaterLibrary& runs, const RunBlock& block, std::ifstream& stream, std::optional<std::size_t>& open) -> PoseBlock
    {
        PoseBlock poses{};
        if (block.File >= runs.Files.size() || !runs.Files[block.File].IsOpen)
        {
            poses.Reason = std::format("file {} is not open", block.File);
            return poses;
        }

        if (open != block.File)
        {
            stream = std::ifstream{ runs.Paths[block.File], std::ios::binary };
            open = block.File;
        }
        stream.clear();
        if (stream.is_open()) return Blam::Layout::Pose::System::ReadPoses(stream, runs.Files[block.File], block.Block);

        poses.Reason = std::format("file {} cannot be opened", block.File);
        return poses;
    }
}

namespace DevTools::Viewer::Director::System
{
    auto ReadTracks(const TrackJob& job, const std::function<bool()>& isWanted) -> std::optional<std::vector<TrackResult>>
    {
        std::vector<TrackResult> results(job.Indices.size());
        if (job.Indices.empty()) return results;

        try
        {
            std::vector<SubjectTrack> tracks{};
            for (const std::size_t run : job.Indices) tracks.push_back(MakeTrack(job.Runs->Runs[run].Entry));

            // The runs of a job are in the same blocks.
            std::ifstream stream{};
            std::optional<std::size_t> open{};
            std::string reason{};
            for (const RunBlock& block : job.Runs->Runs[job.Indices.front()].Blocks)
            {
                if (!isWanted()) return std::nullopt;

                const PoseBlock poses{ ReadBlockOf(*job.Runs, block, stream, open) };
                if (!poses.Reason.empty())
                {
                    if (reason.empty()) reason = std::format("block {} of file {}: {}", block.Block, block.File, poses.Reason);
                    continue;
                }
                for (SubjectTrack& track : tracks) AddBlock(track, poses, job.Heads->Nodes);
            }

            for (std::size_t index{ 0 }; index < tracks.size(); ++index)
            {
                results[index].Reason = reason;
                if (tracks[index].Samples.empty())
                {
                    if (reason.empty()) results[index].Reason = "the recording has no pose of the run";
                    continue;
                }

                FinishTrack(tracks[index]);
                results[index].Track = std::make_shared<const SubjectTrack>(std::move(tracks[index]));
            }
        }
        catch (const std::exception& exception)
        {
            for (TrackResult& result : results) result = TrackResult{ .Reason = exception.what() };
        }

        return results;
    }

    auto TrackService::OnFrame() noexcept -> void
    {
        try
        {
            const LoadedRuns loaded{ m_TheaterStore.GetRuns() };
            if (loaded.Load == m_Load) return;

            m_TrackStore.SetRuns(loaded.Runs);
            m_Load = loaded.Load;
            if (loaded.Runs && !m_Reader.joinable()) m_Reader = std::jthread{ [this](std::stop_token stop) { this->Read(stop); } };
        }
        catch (...)
        {
            try
            {
                if (!m_IsFailed) m_Log.Message("[TrackService] ERROR: The runs could not be given to the reader of the tracks.");
                m_IsFailed = true;
            }
            catch (...)
            {
            }
        }
    }

    auto TrackService::Read(std::stop_token stop) -> void
    {
        PrepareThread(false);

        while (std::optional<TrackJob> job{ m_TrackStore.Take(stop) })
        {
            const auto start{ std::chrono::steady_clock::now() };
            std::optional<std::vector<TrackResult>> results{ ReadTracks(*job, [this, &stop, &job]() { return !stop.stop_requested() && m_TrackStore.IsWanted(*job); }) };
            if (!results) continue;

            for (const TrackResult& result : *results)
            {
                if (!result.Reason.empty()) m_Log.Message("[TrackService] WARNING: The track of a ghost {}: {}.", result.Track ? "has a hole" : "could not be read", result.Reason);
            }
            m_TrackStore.Complete(*job, std::move(*results), std::chrono::duration<float, std::milli>(std::chrono::steady_clock::now() - start).count());
        }
    }
}
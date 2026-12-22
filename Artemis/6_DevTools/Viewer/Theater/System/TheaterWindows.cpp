module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

module DevTools.Viewer.Theater.System;
import :Windows;

import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PoseBlockResult;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunBlocksNeeded;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::WindowArrival;
    using DevTools::Viewer::Theater::Type::WindowJob;

    using DevTools::Viewer::Theater::Type::k_PoseBudgetFraction;

    auto Contains(std::span<const RunBlock> blocks, const RunBlock& block) -> bool
    {
        return std::ranges::find(blocks, block) != blocks.end();
    }
}

namespace DevTools::Viewer::Theater::System
{
    auto PoseBudgetBytes() -> std::uint64_t
    {
        MEMORYSTATUSEX memory{ .dwLength = sizeof(MEMORYSTATUSEX) };
        if (GlobalMemoryStatusEx(&memory) == FALSE) return 0;

        return static_cast<std::uint64_t>(static_cast<double>(memory.ullTotalPhys) * k_PoseBudgetFraction);
    }

    auto WorkerCount() -> std::size_t
    {
        return (std::max)(std::size_t{ 2 }, static_cast<std::size_t>(std::thread::hardware_concurrency() / 4));
    }

    TheaterWindows::~TheaterWindows()
    {
        this->End();
    }

    auto TheaterWindows::Begin(std::shared_ptr<const TheaterLibrary> library) -> void
    {
        this->End();
        std::erase_if(m_Retired, [](std::future<void>& done) { return done.wait_for(std::chrono::seconds{ 0 }) == std::future_status::ready; });

        m_Library = std::move(library);
        m_Generation = m_Store.Reset();
        for (const RunLocation& run : m_Library->Runs) m_Windows.push_back(RunRecording{ .Location = run, .IsWindow = true });
        m_Keep.resize(m_Windows.size());
        m_RunBytes.assign(m_Windows.size(), 0);
        m_Bytes = 0;

        for (std::size_t index{ 0 }; index < m_Workers; ++index)
        {
            m_Threads.emplace_back([this, library = m_Library](std::stop_token stop) { this->Work(stop, library); });
        }
    }

    auto TheaterWindows::End() -> void
    {
        if (m_Library == nullptr) return;

        for (std::jthread& thread : m_Threads) thread.request_stop();
        m_Store.Reset();

        // The workers are joined and the windows freed away from the thread of the player.
        m_Retired.push_back(std::async(std::launch::async, [threads = std::move(m_Threads), windows = std::move(m_Windows), library = std::move(m_Library)]() mutable
            {
                threads.clear();
                windows.clear();
            }));
        m_Threads.clear();
        m_Windows.clear();
        m_Library.reset();
        m_Keep.clear();
        m_RunBytes.clear();
        m_Bytes = 0;
        m_Errors.clear();
    }

    auto TheaterWindows::Recount(std::size_t run) -> void
    {
        const std::uint64_t bytes{ Blam::Runtime::Theater::System::WindowBytes(m_Windows[run]) };
        m_Bytes = m_Bytes - m_RunBytes[run] + bytes;
        m_RunBytes[run] = bytes;
    }

    auto TheaterWindows::Plan(std::span<const std::optional<double>> seconds, Blam::Runtime::Theater::Type::Run::PlayDirection direction) -> void
    {
        if (m_Library == nullptr) return;

        std::vector<RunBlock> keep{};
        std::vector<RunBlock> required{};
        std::vector<RunBlock> prefetch{};
        for (std::size_t run{ 0 }; run < m_Windows.size() && run < seconds.size(); ++run)
        {
            RunRecording& window{ m_Windows[run] };
            RunBlocksNeeded needed{};
            if (seconds[run]) needed = Blam::Runtime::Theater::System::NeededBlocks(window.Location, m_Library->Files, *seconds[run], direction);

            keep = needed.Required;
            keep.insert(keep.end(), needed.Prefetch.begin(), needed.Prefetch.end());

            const bool isTrimmed{ std::ranges::any_of(window.Blocks, [&](const RunBlock& block) { return !Contains(keep, block); }) };
            if (isTrimmed)
            {
                Blam::Runtime::Theater::System::TrimWindow(window, m_Library->Files, keep);
                this->Recount(run);
            }

            required.clear();
            prefetch.clear();
            for (const RunBlock& block : needed.Required)
            {
                if (!Contains(window.Blocks, block)) required.push_back(block);
            }
            for (const RunBlock& block : needed.Prefetch)
            {
                if (!Contains(window.Blocks, block)) prefetch.push_back(block);
            }

            // A run that lacks nothing and asked for nothing before has nothing to tell the store.
            const bool isAsking{ !required.empty() || !prefetch.empty() };
            if (isAsking || keep != m_Keep[run]) m_Store.Want(m_Generation, run, required, prefetch);
            m_Keep[run] = keep;
        }
    }

    auto TheaterWindows::Adopt(std::chrono::microseconds budget) -> void
    {
        if (m_Library == nullptr) return;

        const auto start{ std::chrono::steady_clock::now() };
        std::vector<WindowArrival> arrivals{};
        while (true)
        {
            // One at a time: the budget is looked at after each arrival, and the rest stay in the store.
            m_Store.Drain(m_Generation, arrivals, 1);
            if (arrivals.empty()) return;

            WindowArrival& arrival{ arrivals.front() };
            if (arrival.Run < m_Windows.size() && Contains(m_Keep[arrival.Run], arrival.Share.Block))
            {
                if (!arrival.Share.Error.empty() && std::ranges::find(m_Errors, arrival.Share.Error) == m_Errors.end()) m_Errors.push_back(arrival.Share.Error);
                Blam::Runtime::Theater::System::ExtendWindow(m_Windows[arrival.Run], m_Library->Files, std::move(arrival.Share));
                this->Recount(arrival.Run);
            }

            // What the arrival still holds is freed here, inside the time that is measured.
            arrivals.clear();
            if (std::chrono::steady_clock::now() - start >= budget) return;
        }
    }

    auto TheaterWindows::Window(std::size_t run) const -> const RunRecording&
    {
        return m_Windows[run];
    }

    auto TheaterWindows::Bytes() const -> std::uint64_t
    {
        return m_Bytes;
    }

    auto TheaterWindows::GetStats() const -> DevTools::Viewer::Theater::Type::WindowStats
    {
        return m_Store.GetStats();
    }

    auto TheaterWindows::TakeErrors() -> std::vector<std::string>
    {
        return std::exchange(m_Errors, {});
    }

    auto TheaterWindows::Work(std::stop_token stop, std::shared_ptr<const TheaterLibrary> library) -> void
    {
        // A stream is never shared between threads: each worker opens the files it needs.
        std::vector<std::unique_ptr<std::ifstream>> streams(library->Paths.size());
        while (std::optional<WindowJob> job{ m_Store.Take(stop) })
        {
            std::vector<RunShare> shares{};
            try
            {
                std::vector<const RunLocation*> runs{};
                for (const std::size_t run : job->Runs) runs.push_back(&library->Runs[run]);

                PoseBlockResult result{};
                const std::size_t file{ job->Block.File };
                if (file >= streams.size() || !library->Files[file].IsOpen)
                {
                    result.Reason = std::format("file {} is not open", file);
                }
                else
                {
                    if (streams[file] == nullptr) streams[file] = std::make_unique<std::ifstream>(library->Paths[file], std::ios::binary);

                    streams[file]->clear();
                    if (!streams[file]->is_open()) result.Reason = std::format("file {} cannot be opened", file);
                    else result = Blam::Layout::Pose::System::ReadBlock(*streams[file], library->Files[file], job->Block.Block);
                }

                shares = Blam::Runtime::Theater::System::DistributeBlock(result, job->Block, runs);
            }
            catch (const std::exception& exception)
            {
                shares.clear();
                for (std::size_t index{ 0 }; index < job->Runs.size(); ++index)
                {
                    shares.push_back(RunShare{ .Block = job->Block, .Error = std::format("block {} of file {}: {}", job->Block.Block, job->Block.File, exception.what()) });
                }
            }

            m_Store.Complete(*job, std::move(shares));
        }
    }
}
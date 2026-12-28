module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

module DevTools.Viewer.Theater.System;
import :Windows;
import :Bin;
import :Pool;

import Common.Engine.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockInfo;
    using Blam::Runtime::Theater::Type::Run::PlayDirection;
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunBlocksNeeded;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunRecording;
    using Blam::Runtime::Theater::Type::Run::RunSample;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Theater::Type::WindowArrival;
    using DevTools::Viewer::Theater::Type::WindowJob;
    using DevTools::Viewer::Theater::Type::WindowWish;

    using Blam::Runtime::Theater::Type::Run::k_DecodedBytesPerRawByte;
    using Common::Engine::Type::k_TicksPerSecond;
    using DevTools::Viewer::Theater::Type::k_FilmBlocksAhead;
    using DevTools::Viewer::Theater::Type::k_PoseBudgetFraction;

    // The most windows a Plan fills from blocks already decoded: the rest are asked of the store, so a Plan stays short.
    constexpr std::size_t k_SharesPerPlan{ 16 };
    // With fewer processors than this the workers have no helpers: the game needs them.
    constexpr unsigned k_ProcessorsForHelpers{ 12 };

    // return: The seconds of its clock a run takes to leave a block it is in: past its last tick, or before its first when it plays backward.
    auto SecondsToLeave(const RunLocation& run, const TheaterLibrary& library, const RunBlock& block, double seconds, PlayDirection direction) -> double
    {
        const PoseBlockInfo& info{ library.Files[block.File].Blocks[block.Block] };
        const double tick{ static_cast<double>(run.Entry.TickStart) + ((std::max)(seconds, 0.0) * static_cast<double>(k_TicksPerSecond)) };
        const double ticks{ direction == PlayDirection::Forward ? static_cast<double>(info.LastTick) - tick : tick - static_cast<double>(info.FirstTick) };
        return (std::max)(ticks, 0.0) / static_cast<double>(k_TicksPerSecond);
    }

    // return: The seconds of its clock until a run that plays forward reaches the first tick of a block.
    auto SecondsToReach(const RunLocation& run, const TheaterLibrary& library, const RunBlock& block, double seconds) -> double
    {
        const double tick{ static_cast<double>(run.Entry.TickStart) + ((std::max)(seconds, 0.0) * static_cast<double>(k_TicksPerSecond)) };
        return (std::max)(static_cast<double>(library.Files[block.File].Blocks[block.Block].FirstTick) - tick, 0.0) / static_cast<double>(k_TicksPerSecond);
    }

    // return: The most blocks a run reads ahead. Only a film goes so fast that a frame crosses several, and it has few runs.
    auto MostAheadOf(const TheaterLibrary& library) -> std::size_t
    {
        return library.Summary.Film ? k_FilmBlocksAhead : 1;
    }

    // return: About what a block takes decoded, from the index of its file.
    auto EstimateBlockBytes(const TheaterLibrary& library, const RunBlock& block) -> std::uint64_t
    {
        if (block.File >= library.Files.size() || block.Block >= library.Files[block.File].Blocks.size()) return 0;

        return static_cast<std::uint64_t>(static_cast<double>(library.Files[block.File].Blocks[block.Block].RawBytes) * k_DecodedBytesPerRawByte);
    }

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

    auto HelperCount() -> std::size_t
    {
        return std::thread::hardware_concurrency() >= k_ProcessorsForHelpers ? WorkerCount() : 0;
    }

    TheaterWindows::~TheaterWindows()
    {
        this->End();
    }

    auto TheaterWindows::Begin(std::shared_ptr<const TheaterLibrary> library) -> void
    {
        this->End();
        std::erase_if(m_Retired, [](std::future<void>& done) { return done.wait_for(std::chrono::seconds{ 0 }) == std::future_status::ready; });

        m_Bin.Start();
        m_Library = std::move(library);
        m_Generation = m_Store.Reset();
        for (const RunLocation& run : m_Library->Runs) m_Windows.push_back(RunRecording{ .Location = run, .IsWindow = true });
        m_Keep.resize(m_Windows.size());
        m_Ahead.resize(m_Windows.size());
        m_RunBytes.assign(m_Windows.size(), 0);
        m_RunBlocks.assign(m_Windows.size(), {});
        m_Bytes = 0;

        for (std::size_t index{ 0 }; index < m_Workers + m_Helpers; ++index)
        {
            m_Threads.emplace_back([this, library = m_Library, isHelper = index >= m_Workers](std::stop_token stop) { this->Work(stop, library, isHelper); });
        }
    }

    auto TheaterWindows::End() -> void
    {
        if (m_Library == nullptr) return;

        for (std::jthread& thread : m_Threads) thread.request_stop();
        m_Store.Reset();

        // The workers are joined and the windows freed away from the thread of the player.
        m_Retired.push_back(std::async(std::launch::async,
            [threads = std::move(m_Threads), windows = std::move(m_Windows), shared = std::move(m_Shared), library = std::move(m_Library), expected = m_Bin.Expect()]() mutable
            {
                threads.clear();
                windows.clear();
                shared.clear();
                expected.reset();
            }));
        m_Threads.clear();
        m_Windows.clear();
        m_Library.reset();
        m_Keep.clear();
        m_Ahead.clear();
        m_RunBytes.clear();
        m_RunBlocks.clear();
        m_Shared.clear();
        m_Latest.clear();
        m_Bytes = 0;
        m_CutDue.reset();
        m_Errors.clear();
    }

    auto TheaterWindows::Recount(std::size_t run) -> void
    {
        const RunRecording& window{ m_Windows[run] };
        const std::uint64_t bytes{ Blam::Runtime::Theater::System::WindowBytes(window) };
        m_Bytes = m_Bytes - m_RunBytes[run] + bytes;
        m_RunBytes[run] = bytes;

        // The blocks the window holds now, counted before those it held are let go, so one it keeps is never dropped in between.
        std::vector<const PoseBlock*> now{};
        for (std::size_t index{ 0 }; index < window.Parts.size(); ++index)
        {
            if (window.Parts[index] == nullptr) continue;

            const std::shared_ptr<const PoseBlock>& poses{ window.Parts[index]->Poses };
            now.push_back(poses.get());
            const auto [found, isNew]{ m_Shared.try_emplace(poses.get()) };
            SharedBlock& shared{ found->second };
            if (isNew)
            {
                shared = SharedBlock{ .Where = window.Blocks[index], .Poses = poses, .Bytes = Blam::Runtime::Theater::System::BlockBytes(*poses) };
                m_Bytes += shared.Bytes;
                m_Latest[{ shared.Where.File, shared.Where.Block }] = poses.get();
            }
            ++shared.Holders;
        }

        for (const PoseBlock* poses : m_RunBlocks[run])
        {
            const auto found{ m_Shared.find(poses) };
            if (found == m_Shared.end() || --found->second.Holders != 0) continue;

            const auto latest{ m_Latest.find({ found->second.Where.File, found->second.Where.Block }) };
            if (latest != m_Latest.end() && latest->second == poses) m_Latest.erase(latest);
            m_Bytes -= found->second.Bytes;
            m_Shared.erase(found);
        }
        m_RunBlocks[run] = std::move(now);
    }

    auto TheaterWindows::Share(std::size_t run, const RunBlock& block) -> bool
    {
        const auto latest{ m_Latest.find({ block.File, block.Block }) };
        if (latest == m_Latest.end()) return false;

        RunRecording& window{ m_Windows[run] };
        const std::array<const RunLocation*, 1> runs{ &window.Location };
        std::vector<RunShare> shares{ Blam::Runtime::Theater::System::DistributeBlock(m_Shared.at(latest->second).Poses, block, runs) };
        Blam::Runtime::Theater::System::ExtendWindow(window, m_Library->Files, std::move(shares.front()));
        return true;
    }

    auto TheaterWindows::Plan(std::span<const std::optional<double>> seconds, Blam::Runtime::Theater::Type::Run::PlayDirection direction,
        double leadSeconds, std::span<const std::optional<double>> next, double nextIn) -> void
    {
        if (m_Library == nullptr) return;

        std::vector<RunBlock> keep{};
        std::vector<RunBlock> required{};
        std::vector<RunBlock> prefetch{};
        std::vector<double> dues{};
        // What a run cannot play without, and what it reads ahead with how soon it needs it.
        std::vector<RunBlock> now{};
        std::vector<std::pair<RunBlock, double>> ahead{};
        std::vector<WindowWish> wishes{};
        // What the windows let go, freed by the bin.
        std::vector<std::shared_ptr<const void>> dropped{};
        std::uint64_t droppedBytes{ 0 };
        // The start of the loop is kept only while it fits with all the rest: it goes when the runs that play need the room.
        if (!next.empty() && !this->IsLoopFitting(seconds, direction, leadSeconds, next)) next = {};
        const std::size_t mostAhead{ MostAheadOf(*m_Library) };
        std::size_t shares{ 0 };
        for (std::size_t run{ 0 }; run < m_Windows.size() && run < seconds.size(); ++run)
        {
            RunRecording& window{ m_Windows[run] };
            now.clear();
            ahead.clear();
            keep.clear();
            const auto add{ [&](const RunBlock& block, std::optional<double> due)
                {
                    if (Contains(keep, block)) return;

                    keep.push_back(block);
                    if (due) ahead.emplace_back(block, *due);
                    else now.push_back(block);
                } };
            // param jumpIn: In how long the clock is at that place. None: it is there.
            const auto need{ [&](double at, PlayDirection way, std::optional<double> jumpIn)
                {
                    const RunBlocksNeeded needed{ Blam::Runtime::Theater::System::NeededBlocks(window.Location, m_Library->Files, at, way, leadSeconds, mostAhead) };
                    // A run that has not started plays without its blocks yet.
                    const double wait{ jumpIn.value_or(0.0) + (std::max)(-at, 0.0) };
                    const bool isNow{ !jumpIn && at >= 0.0 };
                    for (const RunBlock& block : needed.Required) add(block, isNow ? std::nullopt : std::optional<double>{ wait });
                    if (needed.Prefetch.empty()) return;

                    const double leave{ SecondsToLeave(window.Location, *m_Library, needed.Required.front(), at, way) };
                    for (const RunBlock& block : needed.Prefetch)
                    {
                        // The next one is due when this one is left, the ones after it when they begin.
                        const bool isAfter{ way == PlayDirection::Forward && block != needed.Prefetch.front() };
                        add(block, wait + (isAfter ? (std::max)(leave, SecondsToReach(window.Location, *m_Library, block, at)) : leave));
                    }
                } };
            if (seconds[run]) need(*seconds[run], direction, std::nullopt);
            if (run < next.size() && next[run]) need(*next[run], PlayDirection::Forward, nextIn);

            const bool isTrimmed{ std::ranges::any_of(window.Blocks, [&](const RunBlock& block) { return !Contains(keep, block); }) };
            if (isTrimmed)
            {
                bool isAnyKept{ false };
                for (std::size_t index{ 0 }; index < window.Blocks.size(); ++index)
                {
                    if (Contains(keep, window.Blocks[index])) isAnyKept = true;
                    else if (window.Parts[index] != nullptr) dropped.push_back(window.Parts[index]);
                }
                if (!isAnyKept) dropped.push_back(std::make_shared<const std::vector<RunSample>>(std::exchange(window.Samples, {})));
                const std::uint64_t before{ m_RunBytes[run] };
                Blam::Runtime::Theater::System::TrimWindow(window, m_Library->Files, keep);
                this->Recount(run);
                droppedBytes += before - (std::min)(before, m_RunBytes[run]);
            }

            // A block another run holds is shared at once. One it lacks and is not shared is asked of the store.
            bool isShared{ false };
            const auto isMissing{ [&](const RunBlock& block)
                {
                    if (Contains(window.Blocks, block)) return false;
                    if (shares >= k_SharesPerPlan || !this->Share(run, block)) return true;

                    ++shares;
                    isShared = true;
                    return false;
                } };
            required.clear();
            prefetch.clear();
            dues.clear();
            m_Ahead[run].clear();
            for (const RunBlock& block : now)
            {
                if (isMissing(block)) required.push_back(block);
            }
            for (const auto& [block, due] : ahead)
            {
                if (!isMissing(block)) continue;

                prefetch.push_back(block);
                dues.push_back(due);
            }
            if (isShared) this->Recount(run);

            // A run that lacks nothing and asked for nothing before has nothing to tell the store. One that was given a block may have been waiting for it.
            const bool isAsking{ !required.empty() || !prefetch.empty() };
            if (isAsking || isShared || keep != m_Keep[run])
            {
                wishes.push_back(WindowWish{ .Run = run, .Required = required, .Prefetch = prefetch, .Dues = dues });
            }
            m_Keep[run] = keep;
        }

        m_Bin.Leave(std::move(dropped), droppedBytes);

        this->FitBudget(wishes);
        for (const WindowWish& wish : wishes)
        {
            m_Store.Want(m_Generation, wish.Run, wish.Required, wish.Prefetch, wish.Dues);
            for (std::size_t index{ 0 }; index < wish.Prefetch.size(); ++index) m_Ahead[wish.Run].emplace_back(wish.Prefetch[index], wish.Dues[index]);
        }
    }

    auto TheaterWindows::IsLoopFitting(std::span<const std::optional<double>> seconds, PlayDirection direction, double leadSeconds,
        std::span<const std::optional<double>> next) const -> bool
    {
        if (m_Budget == 0) return true;

        std::set<std::pair<std::size_t, std::size_t>> counted{};
        // The lists of the runs are left out: they grow with the blocks of the start, which would then come and go.
        std::uint64_t bytes{ 0 };
        const auto count{ [&](std::size_t run, double at, PlayDirection way)
            {
                const RunBlocksNeeded needed{ Blam::Runtime::Theater::System::NeededBlocks(m_Windows[run].Location, m_Library->Files, at, way, leadSeconds,
                    MostAheadOf(*m_Library)) };
                for (const auto* blocks : { &needed.Required, &needed.Prefetch })
                {
                    for (const RunBlock& block : *blocks)
                    {
                        if (counted.emplace(block.File, block.Block).second) bytes += EstimateBlockBytes(*m_Library, block);
                    }
                }
            } };
        for (std::size_t run{ 0 }; run < m_Windows.size(); ++run)
        {
            if (run < seconds.size() && seconds[run]) count(run, *seconds[run], direction);
            if (run < next.size() && next[run]) count(run, *next[run], PlayDirection::Forward);
        }
        return bytes <= m_Budget;
    }

    auto TheaterWindows::FitBudget(std::vector<WindowWish>& wishes) -> void
    {
        m_CutDue.reset();
        if (m_Budget == 0) return;

        // Each block counts once, however many runs want it. The ones already decoded and on their way count twice, which only leaves more room.
        std::set<std::pair<std::size_t, std::size_t>> counted{};
        // Asked before the bytes: what is freed in between is seen as room to come.
        const bool isBusy{ m_Bin.IsBusy() };
        std::uint64_t bytes{ this->HeldBytes() };
        const auto count{ [&](const RunBlock& block)
            {
                if (counted.emplace(block.File, block.Block).second) bytes += EstimateBlockBytes(*m_Library, block);
            } };

        std::vector<std::pair<double, RunBlock>> ahead{};
        for (const WindowWish& wish : wishes)
        {
            for (const RunBlock& block : wish.Required) count(block);
            for (std::size_t index{ 0 }; index < wish.Prefetch.size(); ++index) ahead.emplace_back(wish.Dues[index], wish.Prefetch[index]);
        }
        std::ranges::stable_sort(ahead, {}, &std::pair<double, RunBlock>::first);

        std::size_t fitting{ 0 };
        for (; fitting < ahead.size(); ++fitting)
        {
            count(ahead[fitting].second);
            if (bytes > m_Budget) break;
        }
        if (fitting == ahead.size()) return;

        const double last{ ahead[fitting].first };
        if (isBusy) m_CutDue = last;
        for (WindowWish& wish : wishes)
        {
            std::size_t kept{ 0 };
            for (std::size_t index{ 0 }; index < wish.Prefetch.size(); ++index)
            {
                if (wish.Dues[index] >= last) continue;

                wish.Prefetch[kept] = wish.Prefetch[index];
                wish.Dues[kept] = wish.Dues[index];
                ++kept;
            }
            wish.Prefetch.resize(kept);
            wish.Dues.resize(kept);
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

    auto TheaterWindows::IsPlanStale() const -> bool
    {
        return m_CutDue && !m_Bin.IsBusy();
    }

    auto TheaterWindows::SetRush(bool isRush) -> void
    {
        m_Store.SetRush(isRush);
    }

    auto TheaterWindows::HasAhead(double seconds) const -> bool
    {
        if (m_CutDue && *m_CutDue <= seconds) return false;

        for (std::size_t run{ 0 }; run < m_Ahead.size(); ++run)
        {
            for (const auto& [block, due] : m_Ahead[run])
            {
                if (due <= seconds && !Contains(m_Windows[run].Blocks, block)) return false;
            }
        }
        return true;
    }

    auto TheaterWindows::Window(std::size_t run) const -> const RunRecording&
    {
        return m_Windows[run];
    }

    auto TheaterWindows::Bytes() const -> std::uint64_t
    {
        return m_Bytes;
    }

    auto TheaterWindows::HeldBytes() const -> std::uint64_t
    {
        return std::accumulate(m_RunBytes.begin(), m_RunBytes.end(), m_Bin.Bytes());
    }

    auto TheaterWindows::GetStats() const -> DevTools::Viewer::Theater::Type::WindowStats
    {
        return m_Store.GetStats();
    }

    auto TheaterWindows::TakeErrors() -> std::vector<std::string>
    {
        return std::exchange(m_Errors, {});
    }

    auto TheaterWindows::Work(std::stop_token stop, std::shared_ptr<const TheaterLibrary> library, bool isHelper) -> void
    {
        PrepareThread(false);

        // A stream is never shared between threads: each worker opens the files it needs.
        std::vector<std::unique_ptr<std::ifstream>> streams(library->Paths.size());
        while (std::optional<WindowJob> job{ m_Store.Take(stop, isHelper) })
        {
            std::vector<RunShare> shares{};
            try
            {
                std::vector<const RunLocation*> runs{};
                for (const std::size_t run : job->Runs) runs.push_back(&library->Runs[run]);

                PoseBlock poses{};
                const std::size_t file{ job->Block.File };
                if (file >= streams.size() || !library->Files[file].IsOpen)
                {
                    poses.Reason = std::format("file {} is not open", file);
                }
                else
                {
                    if (streams[file] == nullptr) streams[file] = std::make_unique<std::ifstream>(library->Paths[file], std::ios::binary);

                    m_Bin.WaitForRoom(stop, EstimateBlockBytes(*library, job->Block), m_Budget);
                    streams[file]->clear();
                    if (!streams[file]->is_open()) poses.Reason = std::format("file {} cannot be opened", file);
                    else poses = Blam::Layout::Pose::System::ReadPoses(*streams[file], library->Files[file], job->Block.Block);
                }

                shares = Blam::Runtime::Theater::System::DistributeBlock(m_Bin.Hold(std::move(poses)), job->Block, runs);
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
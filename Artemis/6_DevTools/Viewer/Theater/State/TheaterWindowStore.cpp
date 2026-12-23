module DevTools.Viewer.Theater.State;
import :Window;

import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Blam::Runtime::Theater::Type::Run::RunBlock;
    using Blam::Runtime::Theater::Type::Run::RunShare;
    using DevTools::Viewer::Theater::Type::WindowArrival;
    using DevTools::Viewer::Theater::Type::WindowEntry;
    using DevTools::Viewer::Theater::Type::WindowJob;
    using DevTools::Viewer::Theater::Type::WindowQueue;
    using DevTools::Viewer::Theater::Type::WindowStats;
    using DevTools::Viewer::Theater::Type::WindowWait;

    constexpr std::uint32_t k_KeyShift{ 32 };

    auto KeyOf(const RunBlock& block) -> std::uint64_t
    {
        return (static_cast<std::uint64_t>(block.File) << k_KeyShift) | static_cast<std::uint64_t>(block.Block);
    }

    auto BlockOf(std::uint64_t key) -> RunBlock
    {
        return RunBlock{ .File = static_cast<std::size_t>(key >> k_KeyShift), .Block = static_cast<std::size_t>(key & 0xFFFFFFFFu) };
    }

    // A vector of arrivals that grows moves them, never copies them.
    static_assert(std::is_nothrow_move_constructible_v<WindowArrival>);
}

namespace DevTools::Viewer::Theater::State
{
    auto TheaterWindowStore::Reset() -> std::uint64_t
    {
        std::uint64_t generation{ 0 };
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            generation = ++m_Generation;
            m_IsRush = false;
            m_Entries.clear();
            m_Required.clear();
            m_Prefetch.clear();
            m_Outstanding.clear();
            m_Arrived.clear();
            m_Inbox.clear();
            m_Decoded = 0;
        }

        m_Wake.notify_all();
        return generation;
    }

    auto TheaterWindowStore::Want(std::uint64_t generation, std::size_t run, std::span<const RunBlock> required, std::span<const RunBlock> prefetch,
        std::span<const double> dues) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            if (generation != m_Generation) return;

            if (run >= m_Outstanding.size())
            {
                m_Outstanding.resize(run + 1);
                m_Arrived.resize(run + 1);
            }

            // What the run waited for and no worker took is forgotten: the new lists say what it waits for now.
            std::vector<std::uint64_t> kept{};
            for (const std::uint64_t key : m_Outstanding[run])
            {
                const auto found{ m_Entries.find(key) };
                if (found == m_Entries.end()) continue;

                WindowEntry& entry{ found->second };
                std::erase_if(entry.Runs, [run](const WindowWait& wait) { return wait.Run == run; });
                this->Queue(key, entry);
                if (std::ranges::find(entry.InFlightRuns, run) != entry.InFlightRuns.end()) kept.push_back(key);
                else if (entry.Runs.empty() && !entry.IsInFlight) m_Entries.erase(found);
            }
            m_Outstanding[run] = std::move(kept);

            const auto add{ [&](const RunBlock& block, bool isRequired, double due)
                {
                    const std::uint64_t key{ KeyOf(block) };
                    // Looked at before the entry is made: a block that waits in the inbox leaves none behind.
                    if (std::ranges::find(m_Arrived[run], key) != m_Arrived[run].end()) return;

                    WindowEntry& entry{ m_Entries[key] };
                    if (std::ranges::find(entry.InFlightRuns, run) != entry.InFlightRuns.end()) return;

                    entry.Runs.push_back(WindowWait{ .Run = run, .Due = due, .IsRequired = isRequired });
                    m_Outstanding[run].push_back(key);
                    this->Queue(key, entry);
                } };
            for (const RunBlock& block : required) add(block, true, 0.0);
            for (std::size_t index{ 0 }; index < prefetch.size(); ++index) add(prefetch[index], false, index < dues.size() ? dues[index] : 0.0);
        }

        m_Wake.notify_all();
    }

    auto TheaterWindowStore::CleanRequired() -> void
    {
        while (!m_Required.empty())
        {
            const auto found{ m_Entries.find(m_Required.front()) };
            if (found != m_Entries.end() && found->second.Queue == WindowQueue::Required) return;

            m_Required.pop_front();
        }
    }

    auto TheaterWindowStore::Queue(std::uint64_t key, WindowEntry& entry) -> void
    {
        if (entry.Queue == WindowQueue::Prefetch) m_Prefetch.erase({ entry.Due, key });

        const bool isQueued{ entry.Queue == WindowQueue::Required };
        entry.Queue = WindowQueue::None;
        entry.IsRequired = std::ranges::any_of(entry.Runs, &WindowWait::IsRequired);
        if (entry.IsInFlight || entry.Runs.empty()) return;

        if (entry.IsRequired)
        {
            entry.Queue = WindowQueue::Required;
            if (!isQueued) m_Required.push_back(key);
            return;
        }

        entry.Due = std::ranges::min(entry.Runs, {}, &WindowWait::Due).Due;
        entry.Queue = WindowQueue::Prefetch;
        m_Prefetch.emplace(entry.Due, key);
    }

    auto TheaterWindowStore::SetRush(bool isRush) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            if (m_IsRush == isRush) return;

            m_IsRush = isRush;
        }
        m_Wake.notify_all();
    }

    auto TheaterWindowStore::Take(std::stop_token stop, bool isHelper) -> std::optional<WindowJob>
    {
        std::unique_lock<std::mutex> lock{ m_Mutex };
        const bool isWork{ m_Wake.wait(lock, stop, [this, isHelper]()
            {
                if (isHelper && !m_IsRush) return false;

                this->CleanRequired();
                return !m_Required.empty() || !m_Prefetch.empty();
            }) };
        if (!isWork || stop.stop_requested()) return std::nullopt;

        const std::uint64_t key{ m_Required.empty() ? m_Prefetch.begin()->second : m_Required.front() };
        if (!m_Required.empty()) m_Required.pop_front();

        WindowEntry& entry{ m_Entries.at(key) };
        WindowJob job{ .Generation = m_Generation, .Block = BlockOf(key) };
        for (const WindowWait& wait : entry.Runs) job.Runs.push_back(wait.Run);
        entry.InFlightRuns = job.Runs;
        entry.Runs.clear();
        entry.IsInFlight = true;
        this->Queue(key, entry);
        return job;
    }

    auto TheaterWindowStore::Complete(const WindowJob& job, std::vector<RunShare> shares) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            if (job.Generation != m_Generation) return;

            const std::uint64_t key{ KeyOf(job.Block) };
            for (std::size_t index{ 0 }; index < job.Runs.size() && index < shares.size(); ++index)
            {
                const std::size_t run{ job.Runs[index] };
                m_Inbox.push_back(WindowArrival{ .Generation = job.Generation, .Run = run, .Share = std::move(shares[index]) });
                if (run < m_Outstanding.size()) std::erase(m_Outstanding[run], key);
                if (run < m_Arrived.size()) m_Arrived[run].push_back(key);
            }
            ++m_Decoded;

            const auto found{ m_Entries.find(key) };
            if (found == m_Entries.end()) return;

            WindowEntry& entry{ found->second };
            entry.IsInFlight = false;
            entry.InFlightRuns.clear();
            if (entry.Runs.empty())
            {
                m_Entries.erase(found);
                return;
            }

            // A run asked for the block while it was decoded for the others: it goes back to the queue.
            this->Queue(key, entry);
        }

        m_Wake.notify_all();
    }

    auto TheaterWindowStore::Drain(std::uint64_t generation, std::vector<WindowArrival>& out, std::size_t limit) -> void
    {
        // The room is made before the lock, so out never grows with the store locked (DA0491).
        out.reserve(limit);

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (generation != m_Generation) return;

        while (!m_Inbox.empty() && out.size() < limit)
        {
            out.push_back(std::move(m_Inbox.front()));
            m_Inbox.pop_front();

            const WindowArrival& arrival{ out.back() };
            if (arrival.Run >= m_Arrived.size()) continue;

            std::vector<std::uint64_t>& arrived{ m_Arrived[arrival.Run] };
            const auto found{ std::ranges::find(arrived, KeyOf(arrival.Share.Block)) };
            if (found != arrived.end()) arrived.erase(found);
        }
    }

    auto TheaterWindowStore::GetStats() const -> WindowStats
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        WindowStats stats{ .Decoded = m_Decoded };
        for (const auto& [key, entry] : m_Entries)
        {
            if (entry.IsInFlight) ++stats.InFlight;
            if (entry.IsInFlight || entry.Runs.empty()) continue;

            if (entry.IsRequired) ++stats.QueuedRequired;
            else ++stats.QueuedPrefetch;
        }

        return stats;
    }
}
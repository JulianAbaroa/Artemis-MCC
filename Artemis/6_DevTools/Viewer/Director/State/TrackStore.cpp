module DevTools.Viewer.Director.State;
import :Tracks;

import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Director::Type::MapHeads;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectSource;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackEntry;
    using DevTools::Viewer::Director::Type::TrackJob;
    using DevTools::Viewer::Director::Type::TrackPhase;
    using DevTools::Viewer::Director::Type::TrackResult;
    using DevTools::Viewer::Director::Type::TrackStatus;
    using DevTools::Viewer::Director::Type::TrackUser;

    auto IsRunOf(const SubjectKey& key, const RunLocation& run) -> bool
    {
        return key.Source == SubjectSource::Ghost && key.Player == run.Entry.Player && key.Pid == run.Entry.Pid && key.MatchId == run.Entry.MatchId &&
            key.TickStart == run.Entry.TickStart;
    }

    auto MakeEntry(const SubjectKey& key, const TheaterLibrary& runs) -> TrackEntry
    {
        const auto run{ std::ranges::find_if(runs.Runs, [&key](const RunLocation& each) { return IsRunOf(key, each); }) };
        if (run == runs.Runs.end()) return TrackEntry{ .Key = key, .Phase = TrackPhase::Failed, .Reason = "the run is not loaded" };

        return TrackEntry{ .Key = key, .Run = static_cast<std::size_t>(run - runs.Runs.begin()) };
    }
}

namespace DevTools::Viewer::Director::State
{
    auto TrackStore::SetRuns(std::shared_ptr<const TheaterLibrary> runs) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            if (m_Runs == runs) return;

            if (m_Runs) m_Retired.push_back(std::move(m_Runs));
            for (TrackEntry& entry : m_Entries)
            {
                if (entry.Track) m_Retired.push_back(std::move(entry.Track));
            }
            m_Runs = std::move(runs);
            m_Entries.clear();
            for (std::vector<SubjectKey>& wanted : m_Wanted) wanted.clear();
        }
        m_Wake.notify_all();
    }

    auto TrackStore::SetHeads(std::shared_ptr<const MapHeads> heads) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            m_Heads = std::move(heads);
        }
        m_Wake.notify_all();
    }

    auto TrackStore::Want(TrackUser user, std::span<const SubjectKey> keys) -> void
    {
        std::vector<SubjectKey> wanted{};
        for (const SubjectKey& key : keys)
        {
            if (!std::ranges::contains(wanted, key)) wanted.push_back(key);
        }

        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            std::vector<SubjectKey>& mine{ m_Wanted[static_cast<std::size_t>(user)] };
            if (!m_Runs || wanted == mine) return;

            mine = std::move(wanted);
            std::vector<TrackEntry> entries{};
            for (const SubjectKey& key : m_Wanted | std::views::join)
            {
                if (std::ranges::contains(entries, key, &TrackEntry::Key)) continue;

                const auto known{ std::ranges::find(m_Entries, key, &TrackEntry::Key) };
                entries.push_back(known != m_Entries.end() ? *known : MakeEntry(key, *m_Runs));
            }
            for (TrackEntry& entry : m_Entries)
            {
                if (entry.Track && !std::ranges::contains(entries, entry.Key, &TrackEntry::Key)) m_Retired.push_back(std::move(entry.Track));
            }
            m_Entries = std::move(entries);
        }
        m_Wake.notify_all();
    }

    auto TrackStore::Find(const SubjectKey& key) const -> std::shared_ptr<const SubjectTrack>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto entry{ std::ranges::find(m_Entries, key, &TrackEntry::Key) };
        return entry != m_Entries.end() ? entry->Track : nullptr;
    }

    auto TrackStore::HasHeads() const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Heads != nullptr;
    }

    auto TrackStore::GetMapId() const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Heads ? m_Heads->MapId : 0;
    }

    auto TrackStore::GetPhase(const SubjectKey& key) const -> std::optional<TrackPhase>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto entry{ std::ranges::find(m_Entries, key, &TrackEntry::Key) };
        if (entry == m_Entries.end()) return std::nullopt;

        return entry->Phase == TrackPhase::Queued && m_Heads && !this->IsReadable(*entry) ? TrackPhase::Failed : entry->Phase;
    }

    auto TrackStore::GetStatus(TrackUser user) const -> TrackStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const std::vector<SubjectKey>& wanted{ m_Wanted[static_cast<std::size_t>(user)] };
        TrackStatus status{ .Wanted = wanted.size(), .Milliseconds = m_Milliseconds };
        for (const TrackEntry& entry : m_Entries)
        {
            if (!std::ranges::contains(wanted, entry.Key)) continue;

            if (entry.Phase == TrackPhase::Ready) ++status.Ready;
            else if (entry.Phase == TrackPhase::Queued && !this->IsReadable(entry)) ++status.WaitingForMap;
            else if (entry.Phase == TrackPhase::Failed)
            {
                ++status.Failed;
                if (status.Reason.empty()) status.Reason = entry.Reason;
            }
        }
        return status;
    }

    auto TrackStore::Take(std::stop_token stop) -> std::optional<TrackJob>
    {
        while (true)
        {
            // Freed last, with the lock let go.
            std::vector<std::shared_ptr<const void>> retired{};

            std::unique_lock<std::mutex> lock{ m_Mutex };
            const auto first{ [this]() { return std::ranges::find_if(m_Entries, [this](const TrackEntry& entry) { return this->IsReadable(entry); }); } };
            m_Wake.wait(lock, stop, [this, &first]() { return !m_Retired.empty() || first() != m_Entries.end(); });
            if (stop.stop_requested()) return std::nullopt;

            retired.swap(m_Retired);
            const auto entry{ first() };
            if (entry == m_Entries.end())
            {
                lock.unlock();
                continue;
            }

            TrackJob job{ .Runs = m_Runs, .Heads = m_Heads };
            const auto& blocks{ m_Runs->Runs[*entry->Run].Blocks };
            for (TrackEntry& each : m_Entries)
            {
                if (!this->IsReadable(each) || m_Runs->Runs[*each.Run].Blocks != blocks) continue;

                each.Phase = TrackPhase::Reading;
                job.Indices.push_back(*each.Run);
            }
            lock.unlock();
            return job;
        }
    }

    auto TrackStore::IsWanted(const TrackJob& job) const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Runs == job.Runs && std::ranges::any_of(m_Entries, [&job](const TrackEntry& entry) {
            return entry.Phase == TrackPhase::Reading && entry.Run && std::ranges::contains(job.Indices, *entry.Run);
        });
    }

    auto TrackStore::Complete(const TrackJob& job, std::vector<TrackResult> results, float milliseconds) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (m_Runs != job.Runs) return;

        m_Milliseconds = milliseconds;
        for (std::size_t index{ 0 }; index < job.Indices.size(); ++index)
        {
            const auto entry{ std::ranges::find_if(m_Entries, [&job, index](const TrackEntry& each) { return each.Run == job.Indices[index]; }) };
            if (entry == m_Entries.end() || entry->Phase == TrackPhase::Ready) continue;

            TrackResult result{ .Reason = "reading failed" };
            if (index < results.size()) result = std::move(results[index]);
            entry->Phase = result.Track ? TrackPhase::Ready : TrackPhase::Failed;
            entry->Track = std::move(result.Track);
            entry->Reason = std::move(result.Reason);
        }
    }

    auto TrackStore::IsReadable(const TrackEntry& entry) const -> bool
    {
        if (entry.Phase != TrackPhase::Queued || !entry.Run || !m_Runs || !m_Heads) return false;

        const std::uint32_t mapId{ m_Runs->Runs[*entry.Run].MapId };
        return mapId == 0 || mapId == m_Heads->MapId;
    }
}
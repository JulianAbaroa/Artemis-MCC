module Engine.Match.State;
import :FilmQueue;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmQueue::FilmJob;
    using Engine::Match::Type::FilmQueue::FilmJobState;

    using Engine::Match::Type::FilmQueue::k_MaxQueueFilms;
}

namespace Engine::Match::State
{
    auto FilmQueueStore::Request(FilmQueueRequest request) -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.IsWorking || request.Films.empty() || request.Films.size() > k_MaxQueueFilms) return false;

        m_Status = FilmQueueStatus{ .Number = m_Status.Number + 1, .Id = request.Id, .IsWorking = true };
        for (const auto& film : request.Films) m_Status.Jobs.push_back(FilmJob{ .Film = film });
        m_Request = std::move(request);
        m_SavedMatch.reset();
        return true;
    }

    auto FilmQueueStore::Cancel() -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.IsWorking) m_Status.IsCancelled = true;
    }

    auto FilmQueueStore::IsWorking() const -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        return m_Status.IsWorking;
    }

    auto FilmQueueStore::GetRequest() const -> FilmQueueRequest
    {
        const std::scoped_lock lock{ m_Mutex };
        return m_Request;
    }

    auto FilmQueueStore::GetStatus() const -> FilmQueueStatus
    {
        const std::scoped_lock lock{ m_Mutex };
        return m_Status;
    }

    auto FilmQueueStore::SetProgress(FilmJobState state, std::string message) -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        if (!m_Status.IsWorking) return false;

        FilmJob& job{ m_Status.Jobs[m_Status.Current] };
        if (job.State == state && job.Message == message) return false;

        job.State = state;
        job.Message = std::move(message);
        return true;
    }

    auto FilmQueueStore::SetMatch(std::filesystem::path file) -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.IsWorking) m_Status.Jobs[m_Status.Current].Match = std::move(file);
    }

    auto FilmQueueStore::SetPoses(std::filesystem::path file) -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        if (!m_Status.IsWorking) return;

        FilmJob& job{ m_Status.Jobs[m_Status.Current] };
        if (job.State == FilmJobState::Opening || job.State == FilmJobState::Playing || job.State == FilmJobState::Leaving) job.Poses = std::move(file);
    }

    auto FilmQueueStore::Retry(std::string message) -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        if (!m_Status.IsWorking || m_Status.IsCancelled) return false;

        FilmJob& job{ m_Status.Jobs[m_Status.Current] };
        if (!job.FirstTry.empty()) return false;

        job.State = FilmJobState::Waiting;
        job.Message = std::format("It is tried again at the end. {}", message);
        job.FirstTry = std::move(message);
        job.Match.clear();
        job.Poses.clear();
        return true;
    }

    auto FilmQueueStore::FindNext(const FilmQueueStatus& status) -> std::optional<std::size_t>
    {
        const auto findFrom{ [&](std::size_t first) -> std::optional<std::size_t>
        {
            for (std::size_t job{ first }; job < status.Jobs.size(); ++job)
            {
                if (status.Jobs[job].State == FilmJobState::Waiting) return job;
            }
            return std::nullopt;
        } };

        const auto next{ findFrom(status.Current + 1) };
        return next ? next : findFrom(0);
    }

    auto FilmQueueStore::Advance() -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        if (!m_Status.IsWorking) return;

        if (const auto next{ FilmQueueStore::FindNext(m_Status) }; next && !m_Status.IsCancelled)
        {
            m_Status.Current = *next;
            return;
        }

        for (FilmJob& job : m_Status.Jobs)
        {
            if (job.State != FilmJobState::Waiting) continue;

            job.State = job.FirstTry.empty() ? FilmJobState::Cancelled : FilmJobState::Failed;
            job.Message = job.FirstTry;
        }
        m_Status.IsWorking = false;
    }

    auto FilmQueueStore::AddSavedMatch(SavedMatch match) -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.IsWorking) m_SavedMatch = std::move(match);
    }

    auto FilmQueueStore::TakeSavedMatch() -> std::optional<SavedMatch>
    {
        const std::scoped_lock lock{ m_Mutex };
        return std::exchange(m_SavedMatch, std::nullopt);
    }
}
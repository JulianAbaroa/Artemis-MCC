module Engine.Match.State;
import :FilmQueue;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmQueue::FilmJob;
}

namespace Engine::Match::State
{
    auto FilmQueueStore::Request(std::string id, std::filesystem::path film) -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.IsWorking) return false;

        m_Status = FilmQueueStatus{ .Id = std::move(id), .IsWorking = true };
        m_Status.Jobs.push_back(FilmJob{ .Film = std::move(film) });
        return true;
    }

    auto FilmQueueStore::IsWorking() const -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        return m_Status.IsWorking;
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

        FilmJob& job{ m_Status.Jobs.front() };
        if (job.State == state && job.Message == message) return false;

        job.State = state;
        job.Message = std::move(message);
        m_Status.IsWorking = state != FilmJobState::Playing && state != FilmJobState::Failed;
        return true;
    }
}
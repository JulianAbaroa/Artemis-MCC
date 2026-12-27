module Engine.Match.State;
import :LobbyOpen;

import Engine.Match.Type;
import std;

namespace
{
    using std::chrono::steady_clock;
}

namespace Engine::Match::State
{
    auto LobbyOpenStore::Request(std::string id, LobbyOpenTarget target, std::string film) -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.State == LobbyOpenState::Working) return false;

        m_IsCancelAsked.store(false);
        const bool isAvailable{ m_UnavailableReason.empty() };
        m_Request = LobbyOpenRequest{ .Number = m_Request.Number + 1, .Time = steady_clock::now(), .Id = id, .Target = target,
            .Film = std::move(film) };
        m_Status = LobbyOpenStatus{ .Id = std::move(id), .Target = target, .State = isAvailable ? LobbyOpenState::Working : LobbyOpenState::Failed,
            .Message = isAvailable ? "Waiting for MCC to load." : m_UnavailableReason };
        m_IsWorking.store(isAvailable);
        return true;
    }

    auto LobbyOpenStore::IsWorking() const -> bool
    {
        return m_IsWorking.load();
    }

    auto LobbyOpenStore::GetRequest() const -> std::optional<LobbyOpenRequest>
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.State != LobbyOpenState::Working) return std::nullopt;
        return m_Request;
    }

    auto LobbyOpenStore::GetStatus() const -> LobbyOpenStatus
    {
        const std::scoped_lock lock{ m_Mutex };
        return m_Status;
    }

    auto LobbyOpenStore::SetProgress(LobbyOpenState state, std::string message, LobbyOpenProblem problem) -> bool
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.State != LobbyOpenState::Working) return false;
        if (m_Status.State == state && m_Status.Message == message) return false;

        m_Status.State = state;
        m_Status.Message = std::move(message);
        m_Status.Problem = problem;
        m_IsWorking.store(state == LobbyOpenState::Working);
        return true;
    }

    auto LobbyOpenStore::AskCancel() -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        if (m_Status.State == LobbyOpenState::Working) m_IsCancelAsked.store(true);
    }

    auto LobbyOpenStore::IsCancelAsked() const -> bool
    {
        return m_IsCancelAsked.load();
    }

    auto LobbyOpenStore::SetUnavailable(std::string reason) -> void
    {
        const std::scoped_lock lock{ m_Mutex };
        m_UnavailableReason = std::move(reason);
        if (m_Status.State != LobbyOpenState::Working) return;

        m_Status.State = LobbyOpenState::Failed;
        m_Status.Message = m_UnavailableReason;
        m_IsWorking.store(false);
    }
}
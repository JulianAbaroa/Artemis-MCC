module Engine.Match.System;
import :FilmQueue;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmQueue::FilmJob;
    using Engine::Match::Type::FilmQueue::FilmQueueStatus;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenStatus;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
}

namespace Engine::Match::System
{
    auto FilmQueueService::SetFolders(FilmFolders folders) -> void
    {
        m_Folders = std::move(folders);
    }

    auto FilmQueueService::Update() -> void
    {
        const FilmQueueStatus status{ m_FilmQueueStore.GetStatus() };
        if (!status.IsWorking) return;

        const FilmJob& job{ status.Jobs.front() };

        if (job.State != FilmJobState::Opening)
        {
            this->Prepare(status.Id, job.Film);
            return;
        }

        const LobbyOpenStatus open{ m_FilmOpenStore.GetStatus() };
        if (open.State == LobbyOpenState::Ready) m_FilmQueueStore.SetProgress(FilmJobState::Playing, open.Message);
        else if (open.State == LobbyOpenState::Failed) m_FilmQueueStore.SetProgress(FilmJobState::Failed, open.Message);
        else m_FilmQueueStore.SetProgress(FilmJobState::Opening, open.Message);
    }

    auto FilmQueueService::Prepare(const std::string& id, const std::filesystem::path& film) -> void
    {
        // Another request may open the Theater, which deletes films, while they are being looked at.
        if (m_LobbyOpenStore.IsWorking() || m_FilmOpenStore.IsWorking()) return this->Fail("Another request to open the lobby is being served.");

        m_FilmQueueStore.SetProgress(FilmJobState::Preparing, "Copying the film to the folder of MCC.");

        if (!m_Folders) m_Folders = FilmFolderService::FindFolders(m_SettingsStore.GetAppDataDirectory());
        if (!m_Folders) return this->Fail("There is no Artemis folder to keep the films of the user (useAppData=1 in config.ini).");

        const auto name{ m_FilmFolderService.Prepare(*m_Folders, film) };
        if (!name) return this->Fail(std::format("The film was not opened: {}.", name.error()));

        if (!m_FilmOpenStore.Request(id, LobbyOpenTarget::Film, *name)) return this->Fail("Another film is being opened.");
        m_FilmQueueStore.SetProgress(FilmJobState::Opening, "Waiting for MCC.");
    }

    auto FilmQueueService::Fail(std::string message) -> void
    {
        m_Log.Message("[FilmQueueService] WARNING: {}", message);
        m_FilmQueueStore.SetProgress(FilmJobState::Failed, std::move(message));
    }
}
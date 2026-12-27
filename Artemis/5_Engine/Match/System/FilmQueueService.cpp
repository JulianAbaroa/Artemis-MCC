module Engine.Match.System;
import :FilmQueue;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::State::FilmQueueStore;
    using Engine::Match::Type::FilmQueue::SavedMatch;
    using Engine::Match::Type::FilmStall::FilmStallKind;
    using Engine::Match::Type::LobbyOpen::LobbyOpenProblem;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenStatus;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;

    using Engine::Match::Type::FilmProbe::k_ClosingLoaderPhase;
    using Engine::Match::Type::FilmProbe::k_FilmGameMode;
    using Engine::Match::Type::FilmProbe::k_InGameLoaderPhase;
    using Engine::Match::Type::FilmQueue::k_MaxFilmLimit;

    using std::chrono::seconds;
    using std::chrono::steady_clock;

    // How long the .gmatch has to be closed after the film is gone from the game.
    constexpr seconds k_SaveTimeout{ 10 };

    // How long the frame of a film may stay the same. At its end the .gmatch is closed in about a second.
    constexpr seconds k_StillTimeout{ 60 };

    // How long MCC has to close a film that ended by itself before the next one is opened.
    constexpr seconds k_ClosingTimeout{ 60 };

    // Time between two looks at the copies while there is no request.
    constexpr seconds k_CleaningInterval{ 5 };

    // Frames, one second at x1, up to which a film that MCC closes counts as closed at its start.
    constexpr std::int32_t k_FirstFrames{ 60 };

    constexpr std::string_view k_OpenWord{ "open" };
    constexpr std::string_view k_QueueWord{ "queue" };
}

namespace Engine::Match::System
{
    auto FilmQueueService::SetWorld(FilmFolders folders, std::function<FilmSight()> lookAtFilm) -> void
    {
        m_Folders = std::move(folders);
        m_LookAtFilm = std::move(lookAtFilm);
    }

    auto FilmQueueService::ParseRequest(std::span<const std::string> lines) -> std::optional<FilmQueueRequest>
    {
        if (lines.size() < 3 || lines[0].contains(' ')) return std::nullopt;

        FilmQueueRequest request{ .Id = lines[0] };

        if (lines[1] != k_OpenWord)
        {
            std::istringstream input{ lines[1] };
            std::string word{};
            std::int64_t limit{ 0 };
            if (!(input >> word >> request.Speed >> limit) || word != k_QueueWord || !(input >> std::ws).eof()) return std::nullopt;
            if (!(request.Speed >= 0.0f) || limit < 1 || limit > k_MaxFilmLimit.count()) return std::nullopt;

            request.IsRecording = true;
            request.Limit = seconds{ limit };
        }
        else if (lines.size() != 3) return std::nullopt;

        for (const std::string& line : lines.subspan(2)) request.Films.emplace_back(std::u8string{ line.begin(), line.end() });
        return request;
    }

    auto FilmQueueService::Update(steady_clock::time_point now) -> void
    {
        const FilmQueueStatus status{ m_FilmQueueStore.GetStatus() };
        if (!status.IsWorking)
        {
            if (!m_IsCopyLeft || now - m_LastCleaning < k_CleaningInterval) return;

            m_LastCleaning = now;
            return this->RemoveCopies();
        }

        const FilmQueueRequest request{ m_FilmQueueStore.GetRequest() };

        if (m_Progress.Number != status.Number)
        {
            m_Progress = FilmQueueProgress{ .Number = status.Number };
            if (request.Speed > 0.0f)
            {
                m_Progress.SpeedBefore = m_FilmSpeedStore.GetRequestedSpeed();
                m_FilmSpeedStore.SetRequestedSpeed(request.Speed);
                // The store has its own limits.
                m_Progress.Speed = m_FilmSpeedStore.GetRequestedSpeed();
            }
        }

        switch (status.Jobs[status.Current].State)
        {
        case FilmJobState::Opening: return this->FollowOpening(status, request, now);
        case FilmJobState::Playing: return this->FollowFilm(status, request, now);
        case FilmJobState::Leaving: return this->FollowLeaving(status, now);
        default: return this->Start(status, request, now);
        }
    }

    auto FilmQueueService::Start(const FilmQueueStatus& status, const FilmQueueRequest& request, steady_clock::time_point now) -> void
    {
        if (status.IsCancelled) return this->Conclude(FilmJobState::Cancelled, "Cancelled.");

        // MCC clears the mode before the phase.
        const FilmSight sight{ m_LookAtFilm() };
        if (sight.LoaderPhase == k_ClosingLoaderPhase || (sight.LoaderPhase == k_InGameLoaderPhase && sight.GameMode == 0))
        {
            if (!m_Progress.ClosingSince) m_Progress.ClosingSince = now;
            if (now - *m_Progress.ClosingSince < k_ClosingTimeout)
            {
                m_FilmQueueStore.SetProgress(FilmJobState::Preparing, "Waiting for MCC to close the last game.");
                return;
            }
        }
        m_Progress.ClosingSince.reset();

        auto name{ std::exchange(m_Progress.NextName, std::nullopt) };
        if (std::string problem{ this->FindProblem(request) }; !problem.empty()) return this->Conclude(FilmJobState::Failed, problem);

        if (!name)
        {
            m_FilmQueueStore.SetProgress(FilmJobState::Preparing, "Copying the film to the folder of MCC.");
            m_IsCopyLeft = true;
            name = m_FilmFolderService.Prepare(*m_Folders, status.Jobs[status.Current].Film);
        }

        // A copy takes a while.
        if (m_FilmQueueStore.GetStatus().IsCancelled) return this->Conclude(FilmJobState::Cancelled, "Cancelled.");
        if (!*name) return this->Conclude(FilmJobState::Failed, std::format("The film was not opened: {}.", name->error()));

        m_Progress.Name = name->value();
        if (!m_FilmOpenStore.Request(status.Id, LobbyOpenTarget::Film, m_Progress.Name)) return this->Conclude(FilmJobState::Failed, "Another film is being opened.");
        m_FilmQueueStore.SetProgress(FilmJobState::Opening, "Waiting for MCC.");
    }

    auto FilmQueueService::FindProblem(const FilmQueueRequest& request) -> std::string
    {
        // Another request may open the Theater, which deletes films, while they are being looked at.
        if (m_LobbyOpenStore.IsWorking() || m_FilmOpenStore.IsWorking()) return "Another request to open the lobby is being served.";
        if (m_LookAtFilm().LoaderPhase != 0) return "A game is running.";
        if (request.IsRecording && !m_SettingsStore.IsMatchRecordingActive(true)) return "The recording of the .gmatch is off (Workbench, Settings).";

        // Without it Artemis writes no .gmatch, though the folder may still be known.
        if (request.IsRecording && !m_SettingsStore.IsAppDataEnabled()) return "The local storage of Artemis is off (Workbench, Settings).";

        if (!m_Folders) m_Folders = FilmFolderService::FindFolders(m_SettingsStore.GetAppDataDirectory());
        return m_Folders ? std::string{} : std::string{ "There is no Artemis folder to keep the films of the user (useAppData=1 in config.ini)." };
    }

    auto FilmQueueService::FollowOpening(const FilmQueueStatus& status, const FilmQueueRequest& request, steady_clock::time_point now) -> void
    {
        const LobbyOpenStatus open{ m_FilmOpenStore.GetStatus() };

        if (open.State == LobbyOpenState::Failed)
        {
            // Before START nothing is left: a film that runs is one the user opened.
            const bool wasStarted{ open.Problem == LobbyOpenProblem::Closed || open.Problem == LobbyOpenProblem::Started };
            const FilmJobState result{ status.IsCancelled ? FilmJobState::Cancelled : open.Problem == LobbyOpenProblem::NotListed ? FilmJobState::NotListed
                : open.Problem == LobbyOpenProblem::Closed ? FilmJobState::Closed : FilmJobState::Failed };
            return wasStarted ? this->Finish(status, result, open.Message) : this->Conclude(result, open.Message);
        }

        if (status.IsCancelled) m_FilmOpenStore.AskCancel();

        if (open.State != LobbyOpenState::Ready)
        {
            m_FilmQueueStore.SetProgress(FilmJobState::Opening, open.Message);
            return;
        }

        // One that was cancelled too late is left as the ones of a list.
        if (!request.IsRecording && !status.IsCancelled) return this->Conclude(FilmJobState::Playing, open.Message);

        // What was closed until now is of another film.
        m_FilmQueueStore.TakeSavedMatch();

        m_Progress.StartTime = now;
        m_Progress.Frame = 0;
        m_Progress.FrameTime = now;
        m_Progress.GoneSince.reset();
        m_Progress.IsGone = false;
        m_FilmStallService.Begin(now);
        m_FilmQueueStore.SetProgress(FilmJobState::Playing, "Playing the film.");
    }

    auto FilmQueueService::FollowFilm(const FilmQueueStatus& status, const FilmQueueRequest& request, steady_clock::time_point now) -> void
    {
        const FilmSight sight{ m_LookAtFilm() };
        const bool isInGame{ !m_Progress.IsGone && sight.LoaderPhase == k_InGameLoaderPhase && sight.GameMode == k_FilmGameMode };

        if (isInGame) m_Progress.GoneSince.reset();
        else if (!m_Progress.GoneSince) m_Progress.GoneSince = now;
        else m_Progress.IsGone = true;

        if (isInGame && sight.Frame && *sight.Frame != m_Progress.Frame)
        {
            m_Progress.Frame = *sight.Frame;
            m_Progress.FrameTime = now;
        }

        if (isInGame && sight.Frame) m_FilmStallService.Update(*sight.Frame, now);
        else if (m_Progress.IsGone) m_FilmStallService.End(now);

        if (const std::optional<SavedMatch> match{ m_FilmQueueStore.TakeSavedMatch() })
        {
            m_FilmQueueStore.SetMatch(match->File);
            if (match->IsComplete) return this->Finish(status, FilmJobState::Saved, "Its .gmatch is whole.");

            return this->Finish(status, m_Progress.Frame <= k_FirstFrames ? FilmJobState::Closed : FilmJobState::Failed,
                std::format("Its .gmatch is not whole: it ended with {} at frame {} (code {}).", match->Reason, m_Progress.Frame, sight.EndCode));
        }

        if (m_Progress.GoneSince && now - *m_Progress.GoneSince >= k_SaveTimeout)
        {
            return this->Finish(status, m_Progress.Frame <= k_FirstFrames ? FilmJobState::Closed : FilmJobState::Failed,
                std::format("MCC closed the film at frame {} and there is no .gmatch (code {}).", m_Progress.Frame, sight.EndCode));
        }

        if (status.IsCancelled) return this->Finish(status, FilmJobState::Cancelled, "Cancelled.");

        if (now - m_Progress.StartTime >= request.Limit)
        {
            return this->Finish(status, FilmJobState::Failed, std::format("The film did not end in {} s, it was at frame {}.", request.Limit.count(), m_Progress.Frame));
        }

        if (now - m_Progress.FrameTime >= k_StillTimeout)
        {
            const FilmStallKind kind{ m_FilmStallService.GetKind() };
            m_FilmStallService.TellAgain(now);
            m_Progress.IsStill = true;
            return this->Finish(status, FilmJobState::Failed, std::format("The film stopped at frame {} and its .gmatch was not closed{}.", m_Progress.Frame,
                kind == FilmStallKind::NotDrawing ? ": MCC did not draw" : kind == FilmStallKind::Paused ? ": it was paused, MCC went on drawing" : ""));
        }
    }

    auto FilmQueueService::Finish(const FilmQueueStatus& status, FilmJobState result, std::string message) -> void
    {
        // One that closed by itself is not left: MCC may already run something else.
        if (m_Progress.IsGone || m_LookAtFilm().LoaderPhase == 0) return this->Conclude(result, message);

        m_Progress.Result = result;
        m_Progress.Message = std::move(message);
        m_Progress.IsLeaveAsked = false;

        if (const auto next{ FilmQueueStore::FindNext(status) }; next && !status.IsCancelled && m_Folders)
        {
            m_FilmQueueStore.SetProgress(FilmJobState::Leaving, "Copying the next film to the folder of MCC.");
            m_Progress.NextName = m_FilmFolderService.Prepare(*m_Folders, status.Jobs[*next].Film, m_Progress.Name);
        }

        m_FilmQueueStore.SetProgress(FilmJobState::Leaving, "Leaving the film.");
    }

    auto FilmQueueService::FollowLeaving(const FilmQueueStatus& status, steady_clock::time_point now) -> void
    {
        // Only one that already stood still: a film that ended is still until MCC closes it.
        if (m_FilmStallService.GetKind() != FilmStallKind::None)
        {
            const FilmSight sight{ m_LookAtFilm() };
            if (sight.LoaderPhase != k_InGameLoaderPhase || sight.GameMode != k_FilmGameMode) m_FilmStallService.End(now);
            else if (sight.Frame) m_FilmStallService.Update(*sight.Frame, now);
        }

        // The .gmatch of a film that is cut is closed while MCC leaves.
        if (const std::optional<SavedMatch> match{ m_FilmQueueStore.TakeSavedMatch() }; match && status.Jobs[status.Current].Match.empty())
        {
            m_FilmQueueStore.SetMatch(match->File);
        }

        if (!m_Progress.IsLeaveAsked)
        {
            m_Progress.IsLeaveAsked = m_FilmOpenStore.Request(status.Id, LobbyOpenTarget::LeaveFilm, m_Progress.Name);
            return;
        }

        const LobbyOpenStatus open{ m_FilmOpenStore.GetStatus() };
        if (open.State == LobbyOpenState::Ready) this->Conclude(m_Progress.Result, m_Progress.Message);
        else if (open.State == LobbyOpenState::Failed) this->Conclude(m_Progress.Result, std::format("{} {}", m_Progress.Message, open.Message));
    }

    auto FilmQueueService::Conclude(FilmJobState result, const std::string& message) -> void
    {
        const FilmQueueStatus status{ m_FilmQueueStore.GetStatus() };
        const std::string& firstTry{ status.Jobs[status.Current].FirstTry };
        const std::string told{ firstTry.empty() ? message : std::format("Second try: {} First try: {}", message, firstTry) };
        const std::string text{ std::format("Film {} of {}: {}", status.Current + 1, status.Jobs.size(), told) };
        if (result == FilmJobState::Saved || result == FilmJobState::Playing) m_Log.Message("[FilmQueueService] INFO: {}", text);
        else m_Log.Message("[FilmQueueService] WARNING: {}", text);

        m_Progress.IsGone = false;
        if (std::exchange(m_Progress.IsStill, false) && m_FilmQueueStore.Retry(message)) m_Log.Message("[FilmQueueService] INFO: It is tried again at the end.");
        else m_FilmQueueStore.SetProgress(result, told);
        m_FilmQueueStore.Advance();
        if (!m_FilmQueueStore.IsWorking()) this->EndQueue();
    }

    auto FilmQueueService::EndQueue() -> void
    {
        // Unless the user chose another speed meanwhile.
        if (m_Progress.SpeedBefore && m_FilmSpeedStore.GetRequestedSpeed() == m_Progress.Speed)
        {
            m_FilmSpeedStore.SetRequestedSpeed(*m_Progress.SpeedBefore);
        }

        this->RemoveCopies();
    }

    auto FilmQueueService::RemoveCopies() -> void
    {
        if (!m_Folders) m_Folders = FilmFolderService::FindFolders(m_SettingsStore.GetAppDataDirectory());
        if (!m_Folders || m_LookAtFilm().LoaderPhase != 0) return;

        // If it throws it is tried again after the next request.
        m_IsCopyLeft = false;
        m_IsCopyLeft = m_FilmFolderService.RemoveCopies(*m_Folders, {}) != 0;
    }
}
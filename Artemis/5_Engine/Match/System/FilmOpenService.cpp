module Engine.Match.System;
import :FilmOpen;

import Engine.Base.Host.Type;
import Engine.Base.Hook.System;
import Engine.Match.Type;
import std;

namespace
{
    using Engine::Base::Hook::System::ResolveRelative;
    using Engine::Match::Type::FilmOpen::FilmOpenAction;
    using Engine::Match::Type::FilmOpen::GetMenuSessionFunction;
    using Engine::Match::Type::FilmOpen::SetLobbyModeFunction;
    using Engine::Match::Type::FilmProbe::LeaveGameFunction;
    using Engine::Match::Type::FilmProbe::StartFilmFunction;
    using Engine::Match::Type::LobbyOpen::LobbyOpenProblem;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
    using Engine::Match::Type::LobbyProbe::ProbeScreen;

    using Engine::Base::Host::Type::k_HostModuleName;
    using Engine::Match::Type::FilmOpen::k_BackLobbyMode;
    using Engine::Match::Type::FilmOpen::k_GetMenuSessionDisplacementOffset;
    using Engine::Match::Type::FilmOpen::k_GetMenuSessionNextInstructionOffset;
    using Engine::Match::Type::FilmOpen::k_GetMenuSessionRva;
    using Engine::Match::Type::FilmOpen::k_LocalSessionKind;
    using Engine::Match::Type::FilmOpen::k_SetLobbyModeDisplacementOffset;
    using Engine::Match::Type::FilmOpen::k_SetLobbyModeNextInstructionOffset;
    using Engine::Match::Type::FilmOpen::k_SetLobbyModeRva;
    using Engine::Match::Type::FilmOpen::k_TheatreIsBackBlockedOffset;
    using Engine::Match::Type::FilmProbe::k_EndCodeRva;
    using Engine::Match::Type::FilmProbe::k_FilmGameMode;
    using Engine::Match::Type::FilmProbe::k_FilmProbeWindow;
    using Engine::Match::Type::FilmProbe::k_GameModeOffset;
    using Engine::Match::Type::FilmProbe::k_InGameLoaderPhase;
    using Engine::Match::Type::FilmProbe::k_LeaveGamePrologue;
    using Engine::Match::Type::FilmProbe::k_LeaveGameRva;
    using Engine::Match::Type::FilmProbe::k_OpenTheatrePrologue;
    using Engine::Match::Type::FilmProbe::k_OpenTheatreRva;
    using Engine::Match::Type::FilmProbe::k_StartFilmPrologue;
    using Engine::Match::Type::FilmProbe::k_StartFilmRva;
    using Engine::Match::Type::FilmProbe::k_TheatreFilmIdOffset;
    using Engine::Match::Type::FilmProbe::k_TheatreReadyStep;
    using Engine::Match::Type::FilmProbe::k_TheatreStepOffset;
    using Engine::Match::Type::LobbyOpen::k_GameConfigurationRva;
    using Engine::Match::Type::LobbyOpen::k_MainMenuState;
    using Engine::Match::Type::LobbyOpen::k_QuietTime;
    using Engine::Match::Type::LobbyOpen::k_ReachTitle;
    using Engine::Match::Type::LobbyOpen::k_TheatreState;

    using std::chrono::seconds;
    using std::chrono::steady_clock;

    // Time limit to press START, from when the tool made the request. The way to the Theater has its own, shorter.
    constexpr seconds k_RequestTimeout{ 240 };

    // How long MCC has to begin to load after START. Its countdown is of 5 s.
    constexpr seconds k_CountdownTimeout{ 30 };

    // How long the film has to be in the game after START. The game gives up by itself after 90 s, 120 s for the map.
    constexpr seconds k_FilmLoadTimeout{ 180 };

    // How long MCC has to be back in its menus after a film. By hand it took about 5 s.
    constexpr seconds k_BackTimeout{ 60 };

    auto Fail(std::string message, LobbyOpenProblem problem = LobbyOpenProblem::None) -> Engine::Match::Type::FilmOpen::FilmOpenStep
    {
        return { .Action = FilmOpenAction::None, .State = LobbyOpenState::Failed, .Message = std::move(message), .Problem = problem };
    }

    auto Wait(std::string message) -> Engine::Match::Type::FilmOpen::FilmOpenStep
    {
        return { .Action = FilmOpenAction::None, .State = LobbyOpenState::Working, .Message = std::move(message) };
    }
}

namespace Engine::Match::System
{
    auto FilmOpenService::Resolve() -> bool
    {
        if (m_IsResolved.load()) return true;

        const std::uintptr_t openTheatre{ m_AOBService.FindFunctionAtRva(k_OpenTheatrePrologue, k_OpenTheatreRva, k_FilmProbeWindow,
            k_HostModuleName) };
        const std::uintptr_t startFilm{ m_AOBService.FindFunctionAtRva(k_StartFilmPrologue, k_StartFilmRva, k_FilmProbeWindow, k_HostModuleName) };
        const std::uintptr_t leaveGame{ m_AOBService.FindFunctionAtRva(k_LeaveGamePrologue, k_LeaveGameRva, k_FilmProbeWindow, k_HostModuleName) };
        const std::uintptr_t moduleBase{ openTheatre != 0 ? openTheatre - k_OpenTheatreRva : 0 };

        // The two functions of the sessions are the ones the button of the Theater calls, so they are read from it.
        const std::uintptr_t getSession{ openTheatre != 0 ? ResolveRelative(openTheatre, k_GetMenuSessionDisplacementOffset,
            k_GetMenuSessionNextInstructionOffset) : 0 };
        const std::uintptr_t setLobbyMode{ openTheatre != 0 ? ResolveRelative(openTheatre, k_SetLobbyModeDisplacementOffset,
            k_SetLobbyModeNextInstructionOffset) : 0 };

        if (openTheatre == 0 || startFilm == 0 || leaveGame == 0 || getSession != moduleBase + k_GetMenuSessionRva || setLobbyMode != moduleBase + k_SetLobbyModeRva
            || !m_LobbyProbeService.IsExpectedBuild(moduleBase))
        {
            m_Log.Message("[FilmOpenService] ERROR: MCC is not the build Artemis knows, the films have to be opened by hand.");
            m_FilmOpenStore.SetUnavailable("MCC is not the build Artemis knows.");
            return false;
        }

        this->SetFunctions(FilmOpenFunctions{ .ModuleBase = moduleBase, .StartFilm = reinterpret_cast<StartFilmFunction>(startFilm),
            .GetMenuSession = reinterpret_cast<GetMenuSessionFunction>(getSession), .SetLobbyMode = reinterpret_cast<SetLobbyModeFunction>(setLobbyMode),
            .LeaveGame = reinterpret_cast<LeaveGameFunction>(leaveGame) });
        return true;
    }

    auto FilmOpenService::SetFunctions(const FilmOpenFunctions& functions) -> void
    {
        if (m_IsResolved.load()) return;

        m_Functions = functions;

        // Last: from here Update serves the requests on the MCC thread.
        m_IsResolved.store(true);
    }

    auto FilmOpenService::Update() -> void
    {
        // A function of MCC that ran the lifecycle update again would come back here in the middle of a call.
        if (!m_FilmOpenStore.IsWorking() || !m_IsResolved.load() || m_IsCalling) return;

        try
        {
            this->Serve();
        }
        catch (const std::exception& exception)
        {
            m_IsCalling = false;
            m_FilmOpenStore.SetProgress(LobbyOpenState::Failed, exception.what());
            m_Log.Message("[FilmOpenService] ERROR: Failed to open the film ({}).", exception.what());
        }
    }

    auto FilmOpenService::Serve() -> void
    {
        const auto request{ m_FilmOpenStore.GetRequest() };
        if (!request.has_value()) return;

        if (m_Progress.Number != request->Number) m_Progress = FilmOpenProgress{ .Number = request->Number };

        const FilmOpenFacts facts{ this->ReadFacts() };
        const steady_clock::time_point now{ steady_clock::now() };
        const bool isLeaving{ request->Target == LobbyOpenTarget::LeaveFilm };
        const bool isGivenUp{ !isLeaving && !m_Progress.IsStarted && m_FilmOpenStore.IsCancelAsked() };
        FilmOpenStep step{ isGivenUp ? Fail("Cancelled.") : isLeaving ? FilmOpenService::DecideLeave(facts, request->Time, now, m_Progress)
            : FilmOpenService::Decide(facts, request->Time, now, m_Progress) };

        if (step.Action == FilmOpenAction::OpenTheatre)
        {
            m_Progress.IsMenuAsked = true;
            if (!m_LobbyOpenStore.Request(request->Id, LobbyOpenTarget::Theatre)) step = Fail("Another request to open the lobby is being served.");
        }
        else if (step.Action == FilmOpenAction::ChooseFilm)
        {
            if (auto problem{ this->ChooseFilm(*request) }) step = std::move(*problem);
        }
        else if (step.Action == FilmOpenAction::LeaveFilm)
        {
            // The user may have opened another one since the request was made. Not tried in MCC (P6): it may clear the path once the film runs.
            const std::string path{ m_FilmProbeService.ReadLaunchPath(m_Functions.ModuleBase) };
            if (path.empty() || FilmOpenService::IsFileName(path, request->Film)) this->LeaveFilm();
            else step = Fail(std::format("The film that is open is another one (\"{}\"), it was left as it is.", path));
        }

        if (step.State == LobbyOpenState::Working) m_Progress.Waiting = step.Message;

        // The way to the Theater ends with the request that asked for it, or it would press its button later. This is the thread that serves it.
        if (step.State == LobbyOpenState::Failed && m_Progress.IsMenuAsked && m_LobbyOpenStore.GetStatus().Id == request->Id)
        {
            m_LobbyOpenStore.SetProgress(LobbyOpenState::Failed, "The film was given up.");
        }

        if (m_FilmOpenStore.SetProgress(step.State, step.Message, step.Problem))
        {
            if (step.State == LobbyOpenState::Failed) m_Log.Message("[FilmOpenService] WARNING: {}", step.Message);
            else m_Log.Message("[FilmOpenService] INFO: {}", step.Message);
        }
    }

    auto FilmOpenService::Decide(const FilmOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
        FilmOpenProgress& progress) -> FilmOpenStep
    {
        const std::string place{ LobbyOpenService::DescribePlace(facts.Snapshot) };
        const bool isDialogOpen{ LobbyOpenService::IsDialogOpen(facts.Screens) };

        if (progress.IsStarted)
        {
            const auto elapsed{ now - progress.StartTime };
            if (facts.LoaderPhase != 0) progress.IsLoading = true;

            if (facts.LoaderPhase == k_InGameLoaderPhase && facts.GameMode == k_FilmGameMode)
            {
                return { .Action = FilmOpenAction::None, .State = LobbyOpenState::Ready, .Message = "The film is open." };
            }

            if (progress.IsLoading && facts.LoaderPhase == 0)
            {
                return Fail(std::format("MCC closed the film while it loaded (code {}, {}).", facts.EndCode, place), LobbyOpenProblem::Closed);
            }

            if (!progress.IsLoading && isDialogOpen)
            {
                return Fail("MCC shows a dialog and does not start the film. Close it by hand.", LobbyOpenProblem::Started);
            }

            if (elapsed >= k_FilmLoadTimeout || (!progress.IsLoading && elapsed >= k_CountdownTimeout))
            {
                return Fail(std::format("MCC did not have the film in the game {} s after START (loader {}, {}).",
                    std::chrono::duration_cast<seconds>(elapsed).count(), facts.LoaderPhase, place), LobbyOpenProblem::Started);
            }

            return Wait(progress.IsLoading ? "MCC is loading the film." : "START pressed, waiting for MCC to load the film.");
        }

        if (now - requestTime >= k_RequestTimeout)
        {
            return Fail(std::format("MCC did not start the film in {} s. {} ({}).", k_RequestTimeout.count(), progress.Waiting, place));
        }

        if (facts.LoaderPhase == k_InGameLoaderPhase) return Fail("A game is running.");
        if (facts.LoaderPhase != 0) return Wait("Waiting for MCC to close the last game.");

        const bool isInTheatre{ facts.Snapshot.Current.Id == k_TheatreState };

        if (!isInTheatre)
        {
            progress.IsGoingBack = false;
            progress.QuietSince.reset();

            if (!progress.IsMenuAsked)
            {
                return { .Action = FilmOpenAction::OpenTheatre, .State = LobbyOpenState::Working, .Message = "Asking for the Theater." };
            }

            if (facts.Menu.State == LobbyOpenState::Failed) return Fail(facts.Menu.Message);
            return Wait(facts.Menu.State == LobbyOpenState::Working ? facts.Menu.Message : "Waiting for the Theater.");
        }

        if (progress.IsGoingBack) return Wait("Going back to the main menu, so MCC lists the films again.");

        const bool isReady{ LobbyOpenService::IsQuietIn(facts.Snapshot, k_TheatreState) && LobbyOpenService::IsHostInMenus(facts.Snapshot)
            && facts.TheatreStep == k_TheatreReadyStep && !isDialogOpen };

        if (!isReady)
        {
            progress.QuietSince.reset();
            return Wait(isDialogOpen ? "A dialog of MCC is open, close it by hand." : "Waiting for the list of films.");
        }

        if (!progress.QuietSince) progress.QuietSince = now;
        if (now - *progress.QuietSince < k_QuietTime) return Wait("Waiting for the list of films.");

        return { .Action = FilmOpenAction::ChooseFilm, .State = LobbyOpenState::Working, .Message = "The Theater is open, choosing the film." };
    }

    auto FilmOpenService::DecideLeave(const FilmOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
        FilmOpenProgress& progress) -> FilmOpenStep
    {
        if (now - requestTime >= k_BackTimeout)
        {
            return Fail(std::format("MCC was not back in its menus {} s after the film (loader {}, {}).", k_BackTimeout.count(), facts.LoaderPhase,
                LobbyOpenService::DescribePlace(facts.Snapshot)));
        }

        if (facts.LoaderPhase == k_InGameLoaderPhase && facts.GameMode != k_FilmGameMode && !progress.IsLeaveCalled)
        {
            return Fail("The game that is running is not a film.");
        }

        const bool isInMenu{ facts.LoaderPhase == 0
            && (LobbyOpenService::IsQuietIn(facts.Snapshot, k_TheatreState) || LobbyOpenService::IsQuietIn(facts.Snapshot, k_MainMenuState)) };

        if (!isInMenu)
        {
            progress.QuietSince.reset();
            // MCC marks the leave until the next game, so one more call would do nothing.
            if (facts.LoaderPhase != k_InGameLoaderPhase || progress.IsLeaveCalled) return Wait("Waiting for MCC to close the film.");
            return { .Action = FilmOpenAction::LeaveFilm, .State = LobbyOpenState::Working, .Message = "Leaving the film." };
        }

        if (!progress.QuietSince) progress.QuietSince = now;
        if (now - *progress.QuietSince < k_QuietTime) return Wait("Waiting for MCC to be quiet.");

        return { .Action = FilmOpenAction::None, .State = LobbyOpenState::Ready, .Message = std::format("MCC is back from the film (code {}).", facts.EndCode) };
    }

    auto FilmOpenService::IsFileName(std::string_view path, std::string_view name) -> bool
    {
        const std::string_view file{ path.substr(path.find_last_of("\\/") + 1) };
        const auto toLower{ [](char character) { return character >= 'A' && character <= 'Z' ? static_cast<char>(character + ('a' - 'A')) : character; } };
        return !name.empty() && std::ranges::equal(file, name, {}, toLower, toLower);
    }

    auto FilmOpenService::ReadFacts() -> FilmOpenFacts
    {
        const std::vector<ProbeScreen> screens{ m_LobbyProbeService.ListScreens(m_Functions.ModuleBase) };
        m_Theatre = FilmProbeService::FindTheatre(screens);

        // Without the getter the sessions stay unknown: the request of the Theater looks at them, and START does.
        const auto configuration{ m_MemoryReaderService.Read<std::uintptr_t>(m_Functions.ModuleBase, k_GameConfigurationRva) };

        return FilmOpenFacts{ .Snapshot = m_LobbyProbeService.ReadSnapshot(m_Functions.ModuleBase, nullptr),
            .Screens = LobbyProbeService::NameScreens(screens), .LoaderPhase = m_FilmProbeService.ReadLoaderPhase(m_Functions.ModuleBase),
            .GameMode = configuration != 0 ? m_MemoryReaderService.Read<std::int32_t>(configuration, k_GameModeOffset) : 0,
            .EndCode = m_MemoryReaderService.Read<std::int32_t>(m_Functions.ModuleBase, k_EndCodeRva),
            .TheatreStep = m_Theatre != 0 ? m_MemoryReaderService.Read<std::int32_t>(m_Theatre, k_TheatreStepOffset) : 0,
            .Menu = m_LobbyOpenStore.GetStatus() };
    }

    auto FilmOpenService::LookAtFilm() const -> FilmSight
    {
        if (!m_IsResolved.load()) return {};

        const auto configuration{ m_MemoryReaderService.Read<std::uintptr_t>(m_Functions.ModuleBase, k_GameConfigurationRva) };
        const auto progress{ m_FilmProbeService.ReadCurrentProgress() };

        return FilmSight{ .LoaderPhase = m_FilmProbeService.ReadLoaderPhase(m_Functions.ModuleBase),
            .GameMode = configuration != 0 ? m_MemoryReaderService.Read<std::int32_t>(configuration, k_GameModeOffset) : 0,
            .EndCode = m_MemoryReaderService.Read<std::int32_t>(m_Functions.ModuleBase, k_EndCodeRva),
            .Frame = progress ? std::optional{ progress->Frame } : std::nullopt };
    }

    auto FilmOpenService::ChooseFilm(const LobbyOpenRequest& request) -> std::optional<FilmOpenStep>
    {
        const auto films{ m_FilmProbeService.ReadFilms(m_Functions.ModuleBase) };
        const auto film{ std::ranges::find_if(films, [&](const ProbeFilm& item) {
            return item.Game == k_ReachTitle && FilmOpenService::IsFileName(item.Path, request.Film);
        }) };

        if (film != films.end())
        {
            if (film->IsCorrupt != 0) return Fail(std::format("MCC says that {} is damaged or of another version.", request.Film));
            return this->StartFilm(*film, request.Film);
        }

        // MCC made its list before the film was in its folder.
        if (m_Progress.HasGoneBack)
        {
            return Fail(std::format("MCC does not list {} among its {} films.", request.Film, films.size()), LobbyOpenProblem::NotListed);
        }

        if (m_MemoryReaderService.Read<std::uint8_t>(m_Theatre, k_TheatreIsBackBlockedOffset) != 0)
        {
            return Fail(std::format("MCC does not list {} and the Theater cannot be closed now.", request.Film), LobbyOpenProblem::NotListed);
        }

        this->GoBack();
        return std::nullopt;
    }

    auto FilmOpenService::StartFilm(const ProbeFilm& film, std::string_view name) -> std::optional<FilmOpenStep>
    {
        m_Progress.IsStarted = true;
        m_Progress.StartTime = steady_clock::now();

        // The Theater is open and this is its thread, so the screen is there.
        std::memcpy(reinterpret_cast<void*>(m_Theatre + k_TheatreFilmIdOffset), film.Id.Bytes.data(), film.Id.Bytes.size());

        m_IsCalling = true;
        m_Functions.StartFilm(reinterpret_cast<void*>(m_Theatre));
        m_IsCalling = false;

        // START refuses in silence, or with a dialog of its own when there is someone else in the session or the map is not installed.
        const std::string path{ m_FilmProbeService.ReadLaunchPath(m_Functions.ModuleBase) };
        if (!FilmOpenService::IsFileName(path, name)) return Fail(std::format("MCC did not take {}, it has \"{}\".", name, path), LobbyOpenProblem::Started);

        m_Log.Message("[FilmOpenService] INFO: START of {} pressed ({} s long).", name, film.Seconds);
        return std::nullopt;
    }

    auto FilmOpenService::GoBack() -> void
    {
        m_Progress.HasGoneBack = true;
        m_Progress.IsGoingBack = true;
        m_Progress.IsMenuAsked = false;

        m_IsCalling = true;
        void* session{ m_Functions.GetMenuSession(k_LocalSessionKind) };
        if (session != nullptr) m_Functions.SetLobbyMode(session, k_BackLobbyMode);
        m_IsCalling = false;

        m_Log.Message("[FilmOpenService] INFO: The film is not in the list, going back to the main menu to list again.");
    }

    auto FilmOpenService::LeaveFilm() -> void
    {
        m_Progress.IsLeaveCalled = true;

        m_IsCalling = true;
        m_Functions.LeaveGame();
        m_IsCalling = false;
    }
}
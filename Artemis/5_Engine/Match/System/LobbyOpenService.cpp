module Engine.Match.System;
import :LobbyOpen;

import Engine.Base.Host.Type;
import Engine.Base.Hook.System;
import Engine.Match.Type;
import std;

namespace
{
    using Engine::Base::Hook::System::ResolveRelative;
    using Engine::Match::Type::FilmProbe::OpenTheatreFunction;
    using Engine::Match::Type::LobbyOpen::CountSquadFunction;
    using Engine::Match::Type::LobbyOpen::FindDefaultMapsFunction;
    using Engine::Match::Type::LobbyOpen::GetMenuSessionFunction;
    using Engine::Match::Type::LobbyOpen::IsCountingDownFunction;
    using Engine::Match::Type::LobbyOpen::IsGameInstalledFunction;
    using Engine::Match::Type::LobbyOpen::LobbyBackFunctions;
    using Engine::Match::Type::LobbyOpen::LobbyOpenAction;
    using Engine::Match::Type::LobbyOpen::LobbyOpenFacts;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenStep;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
    using Engine::Match::Type::LobbyOpen::MapRange;
    using Engine::Match::Type::LobbyOpen::SetLobbyModeFunction;
    using Engine::Match::Type::LobbyProbe::GetSessionMapFunction;
    using Engine::Match::Type::LobbyProbe::OpenCustomGamesFunction;
    using Engine::Match::Type::LobbyProbe::ProbeScreen;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
    using Engine::Match::Type::LobbyProbe::ProbeState;
    using Engine::Match::Type::LobbyProbe::StartSignInFunction;

    using Engine::Base::Host::Type::k_HostModuleName;
    using Engine::Match::Type::k_PreGameLifecycleState;
    using Engine::Match::Type::FilmProbe::k_OpenTheatrePrologue;
    using Engine::Match::Type::FilmProbe::k_GameModeOffset;
    using Engine::Match::Type::FilmProbe::k_InGameLoaderPhase;
    using Engine::Match::Type::FilmProbe::k_OpenTheatreRva;
    using Engine::Match::Type::FilmProbe::k_TheatreReadyStep;
    using Engine::Match::Type::FilmProbe::k_TheatreStepOffset;
    using Engine::Match::Type::LobbyOpen::k_ActivePhase;
    using Engine::Match::Type::LobbyOpen::k_ActiveUser;
    using Engine::Match::Type::LobbyOpen::k_BackLobbyMode;
    using Engine::Match::Type::LobbyOpen::k_ControllerSize;
    using Engine::Match::Type::LobbyOpen::k_CountSquadPrologue;
    using Engine::Match::Type::LobbyOpen::k_CountSquadRva;
    using Engine::Match::Type::LobbyOpen::k_CustomGamesMode;
    using Engine::Match::Type::LobbyOpen::k_CustomGamesScreenName;
    using Engine::Match::Type::LobbyOpen::k_CustomGamesState;
    using Engine::Match::Type::LobbyOpen::k_DefaultMapKind;
    using Engine::Match::Type::LobbyOpen::k_DialogScreenSuffix;
    using Engine::Match::Type::LobbyOpen::k_FindDefaultMapsPrologue;
    using Engine::Match::Type::LobbyOpen::k_FindDefaultMapsRva;
    using Engine::Match::Type::LobbyOpen::k_GameConfigurationRva;
    using Engine::Match::Type::LobbyOpen::k_GetMenuSessionDisplacementOffset;
    using Engine::Match::Type::LobbyOpen::k_GetMenuSessionNextInstructionOffset;
    using Engine::Match::Type::LobbyOpen::k_GetMenuSessionRva;
    using Engine::Match::Type::LobbyOpen::k_InstalledGamesRva;
    using Engine::Match::Type::LobbyOpen::k_InstallerCheckOffset;
    using Engine::Match::Type::LobbyOpen::k_InstallerRva;
    using Engine::Match::Type::LobbyOpen::k_IsCountingDownPrologue;
    using Engine::Match::Type::LobbyOpen::k_IsCountingDownRva;
    using Engine::Match::Type::LobbyOpen::k_IsGameInstalledPrologue;
    using Engine::Match::Type::LobbyOpen::k_IsGameInstalledRva;
    using Engine::Match::Type::LobbyOpen::k_IsUserWaitingRva;
    using Engine::Match::Type::LobbyOpen::k_LobbyScreenIsBlockedOffset;
    using Engine::Match::Type::LobbyOpen::k_LobbyScreenIsLoadedOffset;
    using Engine::Match::Type::LobbyOpen::k_LobbyScreenReadyState;
    using Engine::Match::Type::LobbyOpen::k_LobbyScreenStateOffset;
    using Engine::Match::Type::LobbyOpen::k_LocalSessionKind;
    using Engine::Match::Type::LobbyOpen::k_MainMenuMode;
    using Engine::Match::Type::LobbyOpen::k_MainMenuScreen;
    using Engine::Match::Type::LobbyOpen::k_MainMenuState;
    using Engine::Match::Type::LobbyOpen::k_MapCatalogRva;
    using Engine::Match::Type::LobbyOpen::k_MultiplayerPart;
    using Engine::Match::Type::LobbyOpen::k_NoWaitingUser;
    using Engine::Match::Type::LobbyOpen::k_PressStartScreen;
    using Engine::Match::Type::LobbyOpen::k_PressStartState;
    using Engine::Match::Type::LobbyOpen::k_QuietTime;
    using Engine::Match::Type::LobbyOpen::k_ReachInstallId;
    using Engine::Match::Type::LobbyOpen::k_ReachTitle;
    using Engine::Match::Type::LobbyOpen::k_SetLobbyModeDisplacementOffset;
    using Engine::Match::Type::LobbyOpen::k_SetLobbyModeNextInstructionOffset;
    using Engine::Match::Type::LobbyOpen::k_SetLobbyModeRva;
    using Engine::Match::Type::LobbyOpen::k_SquadHostStates;
    using Engine::Match::Type::LobbyOpen::k_SquadSessionKind;
    using Engine::Match::Type::LobbyOpen::k_TheatreIsBackBlockedOffset;
    using Engine::Match::Type::LobbyOpen::k_TheatreMode;
    using Engine::Match::Type::LobbyOpen::k_TheatreState;
    using Engine::Match::Type::LobbyOpen::k_WaitingUserRva;
    using Engine::Match::Type::LobbyProbe::k_ControllerTitleOffset;
    using Engine::Match::Type::LobbyProbe::k_GetSessionMapPrologue;
    using Engine::Match::Type::LobbyProbe::k_GetSessionMapRva;
    using Engine::Match::Type::LobbyProbe::k_LobbyProbeWindow;
    using Engine::Match::Type::LobbyProbe::k_OpenCustomGamesPrologue;
    using Engine::Match::Type::LobbyProbe::k_OpenCustomGamesRva;
    using Engine::Match::Type::LobbyProbe::k_SignInRunningOffset;
    using Engine::Match::Type::LobbyProbe::k_SignInRva;
    using Engine::Match::Type::LobbyProbe::k_StartSignInPrologue;
    using Engine::Match::Type::LobbyProbe::k_StartSignInRva;

    using std::chrono::seconds;
    using std::chrono::steady_clock;

    // Time limit of a request, from when the tool made it. By hand the whole way took about 45 s with the boot (2026-12-22).
    constexpr seconds k_RequestTimeout{ 150 };

    // Sign ins asked for at most, and how long each one has to leave "press start". By hand it took 4 s.
    constexpr std::uint32_t k_MaxSignIns{ 2 };
    constexpr seconds k_SignInTimeout{ 20 };

    // How long MCC has to show the lobby after the click. By hand it took 51 ms.
    constexpr seconds k_LobbyTimeout{ 20 };

    // How long MCC has to be in its main menu after it is taken back to it.
    constexpr seconds k_MainMenuTimeout{ 20 };

    // return: What was asked for, in the middle of a message.
    auto NameTarget(LobbyOpenTarget target) -> std::string_view
    {
        switch (target)
        {
        case LobbyOpenTarget::Theatre: return "the Theater";
        case LobbyOpenTarget::MainMenu: return "the main menu";
        default: return "the custom games lobby";
        }
    }

    auto Fail(std::string message) -> LobbyOpenStep
    {
        return { .Action = LobbyOpenAction::None, .State = LobbyOpenState::Failed, .Message = std::move(message) };
    }

    auto Wait(std::string message) -> LobbyOpenStep
    {
        return { .Action = LobbyOpenAction::None, .State = LobbyOpenState::Working, .Message = std::move(message) };
    }
}

namespace Engine::Match::System
{
    auto LobbyOpenService::Resolve() -> bool
    {
        if (m_IsResolved.load()) return true;

        const std::uintptr_t startSignIn{ m_AOBService.FindFunctionAtRva(k_StartSignInPrologue, k_StartSignInRva, k_LobbyProbeWindow,
            k_HostModuleName) };
        const std::uintptr_t openCustomGames{ m_AOBService.FindFunctionAtRva(k_OpenCustomGamesPrologue, k_OpenCustomGamesRva,
            k_LobbyProbeWindow, k_HostModuleName) };
        const std::uintptr_t getSessionMap{ m_AOBService.FindFunctionAtRva(k_GetSessionMapPrologue, k_GetSessionMapRva, k_LobbyProbeWindow,
            k_HostModuleName) };
        const std::uintptr_t findDefaultMaps{ m_AOBService.FindFunctionAtRva(k_FindDefaultMapsPrologue, k_FindDefaultMapsRva,
            k_LobbyProbeWindow, k_HostModuleName) };
        const std::uintptr_t isGameInstalled{ m_AOBService.FindFunctionAtRva(k_IsGameInstalledPrologue, k_IsGameInstalledRva,
            k_LobbyProbeWindow, k_HostModuleName) };

        if (startSignIn == 0 || openCustomGames == 0 || getSessionMap == 0 || findDefaultMaps == 0 || isGameInstalled == 0
            || !m_LobbyProbeService.IsExpectedBuild(openCustomGames - k_OpenCustomGamesRva))
        {
            m_Log.Message("[LobbyOpenService] ERROR: MCC is not the build Artemis knows, the lobby has to be opened by hand.");
            m_LobbyOpenStore.SetUnavailable("MCC is not the build Artemis knows.");
            return false;
        }

        // Without it the lobby can be opened all the same.
        const std::uintptr_t openTheatre{ m_AOBService.FindFunctionAtRva(k_OpenTheatrePrologue, k_OpenTheatreRva, k_LobbyProbeWindow,
            k_HostModuleName) };

        // The same for the way back to the main menu: without one of its functions MCC is only taken forward.
        const std::uintptr_t isCountingDown{ m_AOBService.FindFunctionAtRva(k_IsCountingDownPrologue, k_IsCountingDownRva, k_LobbyProbeWindow,
            k_HostModuleName) };
        const std::uintptr_t countSquad{ m_AOBService.FindFunctionAtRva(k_CountSquadPrologue, k_CountSquadRva, k_LobbyProbeWindow, k_HostModuleName) };
        auto back{ LobbyOpenService::FindSessionFunctions(openTheatre, openCustomGames - k_OpenCustomGamesRva) };
        if (isCountingDown == 0 || countSquad == 0) back.reset();
        if (back)
        {
            back->IsCountingDown = reinterpret_cast<IsCountingDownFunction>(isCountingDown);
            back->CountSquad = reinterpret_cast<CountSquadFunction>(countSquad);
        }
        else m_Log.Message("[LobbyOpenService] WARNING: The way back to the main menu was not found, the Theater and the lobby have to be left by hand.");

        this->SetFunctions(LobbyOpenFunctions{ .ModuleBase = openCustomGames - k_OpenCustomGamesRva,
            .StartSignIn = reinterpret_cast<StartSignInFunction>(startSignIn),
            .OpenCustomGames = reinterpret_cast<OpenCustomGamesFunction>(openCustomGames),
            .GetSessionMap = reinterpret_cast<GetSessionMapFunction>(getSessionMap),
            .FindDefaultMaps = reinterpret_cast<FindDefaultMapsFunction>(findDefaultMaps),
            .IsGameInstalled = reinterpret_cast<IsGameInstalledFunction>(isGameInstalled),
            .OpenTheatre = reinterpret_cast<OpenTheatreFunction>(openTheatre), .Back = back });
        return true;
    }

    auto LobbyOpenService::FindSessionFunctions(std::uintptr_t openTheatre, std::uintptr_t moduleBase) -> std::optional<LobbyBackFunctions>
    {
        if (openTheatre == 0) return std::nullopt;

        const std::uintptr_t getSession{ ResolveRelative(openTheatre, k_GetMenuSessionDisplacementOffset, k_GetMenuSessionNextInstructionOffset) };
        const std::uintptr_t setLobbyMode{ ResolveRelative(openTheatre, k_SetLobbyModeDisplacementOffset, k_SetLobbyModeNextInstructionOffset) };
        if (getSession != moduleBase + k_GetMenuSessionRva || setLobbyMode != moduleBase + k_SetLobbyModeRva) return std::nullopt;

        return LobbyBackFunctions{ .GetMenuSession = reinterpret_cast<GetMenuSessionFunction>(getSession),
            .SetLobbyMode = reinterpret_cast<SetLobbyModeFunction>(setLobbyMode) };
    }

    auto LobbyOpenService::SetFunctions(const LobbyOpenFunctions& functions) -> void
    {
        if (m_IsResolved.load()) return;

        m_Functions = functions;

        // Last: from here Update serves the requests on the MCC thread.
        m_IsResolved.store(true);
    }

    auto LobbyOpenService::Update() -> void
    {
        // A function of MCC that ran the lifecycle update again would come back here in the middle of a call.
        if (!m_LobbyOpenStore.IsWorking() || !m_IsResolved.load() || m_IsCalling) return;

        try
        {
            this->Serve();
        }
        catch (const std::exception& exception)
        {
            m_IsCalling = false;
            m_LobbyOpenStore.SetProgress(LobbyOpenState::Failed, exception.what());
            m_Log.Message("[LobbyOpenService] ERROR: Failed to open the lobby ({}).", exception.what());
        }
    }

    auto LobbyOpenService::Serve() -> void
    {
        const auto request{ m_LobbyOpenStore.GetRequest() };
        if (!request.has_value()) return;

        if (m_Progress.Number != request->Number) m_Progress = LobbyOpenProgress{ .Number = request->Number };

        if (request->Target == LobbyOpenTarget::Theatre && m_Functions.OpenTheatre == nullptr)
        {
            m_LobbyOpenStore.SetProgress(LobbyOpenState::Failed, "The function of MCC that opens the Theater was not found.");
            return;
        }

        LobbyOpenStep step{ LobbyOpenService::Decide(this->ReadFacts(request->Target), request->Time, steady_clock::now(), m_Progress) };

        // Looked at only here, because it calls MCC. The request waits until nothing is missing or its time ends.
        if (step.Action == LobbyOpenAction::OpenLobby)
        {
            if (std::string missing{ this->FindMissing() }; !missing.empty()) step = Wait(std::move(missing));
        }
        else if (step.Action == LobbyOpenAction::GoBack)
        {
            if (std::string problem{ this->FindBackProblem() }; !problem.empty()) step = Wait(std::move(problem));
        }

        if (step.State == LobbyOpenState::Working) m_Progress.Waiting = step.Message;

        if (m_LobbyOpenStore.SetProgress(step.State, step.Message))
        {
            if (step.State == LobbyOpenState::Failed) m_Log.Message("[LobbyOpenService] WARNING: {}", step.Message);
            else m_Log.Message("[LobbyOpenService] INFO: {}", step.Message);
        }

        if (step.Action == LobbyOpenAction::SignIn) this->SignIn();
        else if (step.Action == LobbyOpenAction::OpenLobby) this->OpenLobby(request->Target);
        else if (step.Action == LobbyOpenAction::GoBack) this->GoBack();
    }

    auto LobbyOpenService::Decide(const LobbyOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
        LobbyOpenProgress& progress) -> LobbyOpenStep
    {
        const ProbeSnapshot& snapshot{ facts.Snapshot };
        const std::string_view goal{ NameTarget(facts.Target) };

        if (facts.IsLobbyReady)
        {
            return { .Action = LobbyOpenAction::None, .State = LobbyOpenState::Ready,
                .Message = std::format("MCC is in {}.", goal) };
        }

        if (now - requestTime >= k_RequestTimeout)
        {
            return Fail(std::format("MCC did not reach {} in {} s. {} ({}).", goal, k_RequestTimeout.count(), progress.Waiting,
                LobbyOpenService::DescribePlace(snapshot)));
        }

        // It would open the lobby when the game ends, maybe under the hands of the user.
        if (facts.LoaderPhase == k_InGameLoaderPhase && facts.GameMode != 0) return Fail("A game is running, leave it first.");

        if (progress.IsLobbyCalled)
        {
            if (now - progress.LobbyCallTime < k_LobbyTimeout) return Wait(std::format("Button pressed, waiting for {}.", goal));

            return Fail(std::format("MCC did not open {} {} s after its button ({}).", goal, k_LobbyTimeout.count(),
                LobbyOpenService::DescribePlace(snapshot)));
        }

        const LobbyOpenPlace place{ LobbyOpenService::FindPlace(facts) };

        if (place != progress.Place)
        {
            progress.Place = place;
            progress.PlaceSince = now;
        }

        // MCC takes some frames to leave the screen, and is in none for a moment.
        if (progress.IsBackCalled && LobbyOpenService::IsQuietIn(snapshot, k_MainMenuState)) progress.IsBackDone = true;
        if (progress.IsBackCalled && !progress.IsBackDone)
        {
            if (now - progress.BackTime < k_MainMenuTimeout) return Wait("Going back to the main menu.");

            return Fail(std::format("MCC was not back in its main menu in {} s ({}).", k_MainMenuTimeout.count(), LobbyOpenService::DescribePlace(snapshot)));
        }

        const bool isSigningIn{ progress.SignInCount > 0 && now - progress.SignInTime < k_SignInTimeout };

        if (place == LobbyOpenPlace::None)
        {
            if (facts.IsUserWaiting && snapshot.Current.Id == k_PressStartState)
            {
                return Wait("Press start asks whether to activate another user, answer it by hand.");
            }

            if (LobbyOpenService::IsDialogOpen(facts.Screens)) return Wait("A dialog of MCC is open, close it by hand.");

            if (isSigningIn) return Wait("Signing in.");

            const bool isOther{ (snapshot.Current.Id == k_CustomGamesState && facts.Target != LobbyOpenTarget::CustomGames)
                || (snapshot.Current.Id == k_TheatreState && facts.Target != LobbyOpenTarget::Theatre) };
            return Wait(isOther ? "Waiting until the screen that is open can be left (a game that closes, a dialog or another lobby)." : "Waiting for \"press start\" or the main menu.");
        }

        if (now - progress.PlaceSince < k_QuietTime) return Wait("Waiting for MCC to be quiet.");

        if (place == LobbyOpenPlace::MainMenu)
        {
            return { .Action = LobbyOpenAction::OpenLobby, .State = LobbyOpenState::Working, .Message = std::format("Main menu, opening {}.", goal) };
        }

        if (place == LobbyOpenPlace::Theatre || place == LobbyOpenPlace::CustomGames)
        {
            if (progress.IsBackCalled) return Fail(std::format("MCC left its main menu before {} was opened, somebody is using it.", goal));

            return { .Action = LobbyOpenAction::GoBack, .State = LobbyOpenState::Working,
                .Message = std::format("{} is open, going back to the main menu.", place == LobbyOpenPlace::CustomGames ? "The custom games lobby" : "The Theater") };
        }

        if (isSigningIn) return Wait("Signing in.");

        if (progress.SignInCount >= k_MaxSignIns)
        {
            return Fail(std::format("MCC is still in \"press start\" after {} sign ins ({}).", k_MaxSignIns, LobbyOpenService::DescribePlace(snapshot)));
        }

        return { .Action = LobbyOpenAction::SignIn, .State = LobbyOpenState::Working, .Message = "Press start, signing in." };
    }

    auto LobbyOpenService::FindPlace(const LobbyOpenFacts& facts) -> LobbyOpenPlace
    {
        const ProbeSnapshot& snapshot{ facts.Snapshot };
        const auto isOpen{ [&](std::string_view screen) { return std::ranges::find(facts.Screens, screen) != facts.Screens.end(); } };

        if (LobbyOpenService::IsDialogOpen(facts.Screens)) return LobbyOpenPlace::None;

        if (facts.CanSignIn && !facts.IsUserWaiting && LobbyOpenService::IsQuietIn(snapshot, k_PressStartState) && isOpen(k_PressStartScreen)
            && snapshot.SignInState == 0 && snapshot.SignInRunning == 0)
        {
            return LobbyOpenPlace::PressStart;
        }

        // MCC only stays in the main menu with a user signed in, so the state says that too. The mode says that the squad has properties,
        // which the click writes without looking.
        if (facts.CanOpenLobby && LobbyOpenService::IsQuietIn(snapshot, k_MainMenuState) && isOpen(k_MainMenuScreen)
            && LobbyOpenService::IsHostInMenus(snapshot) && snapshot.Squad.Mode == k_MainMenuMode)
        {
            return LobbyOpenPlace::MainMenu;
        }

        // The one that was asked for is never left, and a lobby of another kind (Forge) neither.
        if (facts.CanGoBack && facts.LoaderPhase == 0 && LobbyOpenService::IsHostInMenus(snapshot))
        {
            const auto isIn{ [&](std::int32_t state, std::int32_t mode) { return LobbyOpenService::IsQuietIn(snapshot, state) && snapshot.Squad.Mode == mode; } };
            if (facts.Target != LobbyOpenTarget::Theatre && isIn(k_TheatreState, k_TheatreMode)) return LobbyOpenPlace::Theatre;
            if (facts.Target != LobbyOpenTarget::CustomGames && isIn(k_CustomGamesState, k_CustomGamesMode)) return LobbyOpenPlace::CustomGames;
        }

        return LobbyOpenPlace::None;
    }

    auto LobbyOpenService::IsQuietIn(const ProbeSnapshot& snapshot, std::int32_t state) -> bool
    {
        return snapshot.Current == ProbeState{ .Id = state, .Phase = k_ActivePhase } && snapshot.Pending.Id == 0;
    }

    auto LobbyOpenService::IsHostInMenus(const ProbeSnapshot& snapshot) -> bool
    {
        return snapshot.Lifecycle == k_PreGameLifecycleState
            && std::ranges::find(k_SquadHostStates, snapshot.SquadState) != k_SquadHostStates.end();
    }

    auto LobbyOpenService::IsDialogOpen(std::span<const std::string> screens) -> bool
    {
        return std::ranges::any_of(screens, [](const std::string& screen) { return screen.ends_with(k_DialogScreenSuffix); });
    }

    auto LobbyOpenService::ParseTarget(std::span<const std::string> lines) -> std::optional<LobbyOpenTarget>
    {
        if (lines.size() == 1 || (lines.size() == 2 && lines[1] == "lobby")) return LobbyOpenTarget::CustomGames;
        if (lines.size() == 2 && lines[1] == "theater") return LobbyOpenTarget::Theatre;
        if (lines.size() == 2 && lines[1] == "menu") return LobbyOpenTarget::MainMenu;
        return std::nullopt;
    }

    auto LobbyOpenService::DescribePlace(const ProbeSnapshot& snapshot) -> std::string
    {
        return std::format("ui {}/{}, ui pending {}, lobby mode {}, lifecycle {}, squad {}, sign in {}/{}, online {}", snapshot.Current.Id,
            snapshot.Current.Phase, snapshot.Pending.Id, snapshot.Squad.Mode, snapshot.Lifecycle, snapshot.SquadState,
            snapshot.SignInState, snapshot.SignInRunning, snapshot.OnlineState);
    }

    auto LobbyOpenService::ReadFacts(LobbyOpenTarget target) const -> LobbyOpenFacts
    {
        const auto readGlobal{ [&](std::uint32_t rva) { return m_MemoryReaderService.Read<std::uintptr_t>(m_Functions.ModuleBase, rva); } };

        const std::uintptr_t configuration{ readGlobal(k_GameConfigurationRva) };

        // While the installer checks its games, MCC reads the table of installed games without looking if it is there.
        const std::uintptr_t installer{ readGlobal(k_InstallerRva) };
        const bool isInstallerReady{ installer != 0
            && (m_MemoryReaderService.Read<std::uint8_t>(installer, k_InstallerCheckOffset) == 0 || readGlobal(k_InstalledGamesRva) != 0) };

        const bool isUserWaiting{ m_MemoryReaderService.Read<std::uint8_t>(m_Functions.ModuleBase, k_IsUserWaitingRva) != 0
            && m_MemoryReaderService.Read<std::int64_t>(m_Functions.ModuleBase, k_WaitingUserRva) == k_NoWaitingUser };

        const ProbeSnapshot snapshot{ m_LobbyProbeService.ReadSnapshot(m_Functions.ModuleBase, m_Functions.GetSessionMap) };
        // The mode too: with another one MCC is about to leave its main menu.
        const bool isReady{ target == LobbyOpenTarget::Theatre ? LobbyOpenService::IsQuietIn(snapshot, k_TheatreState)
            : target == LobbyOpenTarget::MainMenu ? LobbyOpenService::IsQuietIn(snapshot, k_MainMenuState) && snapshot.Squad.Mode == k_MainMenuMode
            : m_MatchCycleStore.IsLobbyOpen() };

        return LobbyOpenFacts{ .Snapshot = snapshot, .Screens = m_LobbyProbeService.ReadScreens(m_Functions.ModuleBase), .Target = target,
            .IsLobbyReady = isReady,
            .IsUserWaiting = isUserWaiting, .CanSignIn = readGlobal(k_SignInRva) != 0,
            .CanOpenLobby = isInstallerReady && readGlobal(k_MapCatalogRva) != 0 && configuration != 0,
            .CanGoBack = m_Functions.Back.has_value() && this->IsBackFree(snapshot.Current.Id),
            .LoaderPhase = m_FilmProbeService.ReadLoaderPhase(m_Functions.ModuleBase),
            .GameMode = configuration != 0 ? m_MemoryReaderService.Read<std::int32_t>(configuration, k_GameModeOffset) : 0 };
    }

    auto LobbyOpenService::IsBackFree(std::int32_t state) const -> bool
    {
        if (state != k_TheatreState && state != k_CustomGamesState) return false;

        const std::vector<ProbeScreen> screens{ m_LobbyProbeService.ListScreens(m_Functions.ModuleBase) };
        if (state == k_TheatreState)
        {
            const std::uintptr_t theatre{ FilmProbeService::FindTheatre(screens) };
            return theatre != 0 && m_MemoryReaderService.Read<std::int32_t>(theatre, k_TheatreStepOffset) == k_TheatreReadyStep
                && m_MemoryReaderService.Read<std::uint8_t>(theatre, k_TheatreIsBackBlockedOffset) == 0;
        }

        const auto lobby{ std::ranges::find(screens, k_CustomGamesScreenName, &ProbeScreen::Name) };
        if (lobby == screens.end()) return false;

        return m_MemoryReaderService.Read<std::int32_t>(lobby->Address, k_LobbyScreenStateOffset) == k_LobbyScreenReadyState
            && m_MemoryReaderService.Read<std::uint8_t>(lobby->Address, k_LobbyScreenIsLoadedOffset) != 0
            && m_MemoryReaderService.Read<std::uint8_t>(lobby->Address, k_LobbyScreenIsBlockedOffset) == 0;
    }

    auto LobbyOpenService::FindMissing() const -> std::string
    {
        if (!m_Functions.IsGameInstalled(k_ReachInstallId, k_MultiplayerPart)) return "MCC says that Reach is not installed.";

        MapRange range{ .Kind = k_DefaultMapKind };
        auto* catalog{ m_MemoryReaderService.Read<void*>(m_Functions.ModuleBase, k_MapCatalogRva) };
        const bool hasMaps{ catalog != nullptr && m_Functions.FindDefaultMaps(catalog, k_ReachTitle, &range) && range.Begin != nullptr };
        return hasMaps ? std::string{} : std::string{ "The maps of Reach are not loaded yet." };
    }

    auto LobbyOpenService::FindBackProblem() const -> std::string
    {
        if (m_Progress.Place == LobbyOpenPlace::CustomGames && m_MatchConfigStore.IsLaunchRequested()) return "A match is about to be launched from the lobby.";

        // Decide found them. The countdown is of the squad in both screens.
        void* squad{ m_Functions.Back->GetMenuSession(k_SquadSessionKind) };
        if (squad == nullptr) return "MCC has no squad yet.";
        if (m_Functions.Back->IsCountingDown(squad)) return "A countdown is running.";
        if (m_Functions.Back->CountSquad() > 1) return "There is someone else in the squad, leave the screen by hand.";
        return {};
    }

    auto LobbyOpenService::SignIn() -> void
    {
        ++m_Progress.SignInCount;
        m_Progress.SignInTime = steady_clock::now();

        const auto signIn{ m_MemoryReaderService.Read<std::uintptr_t>(m_Functions.ModuleBase, k_SignInRva) };
        if (signIn == 0) return;

        m_IsCalling = true;
        m_Functions.StartSignIn(reinterpret_cast<void*>(signIn), k_ActiveUser);
        m_IsCalling = false;

        // MCC marks the sign in as running inside the call, or does nothing if it has no device to take the user from.
        if (m_MemoryReaderService.Read<std::uint8_t>(signIn, k_SignInRunningOffset) == 0)
        {
            m_Log.Message("[LobbyOpenService] WARNING: MCC did not start the sign in (try {} of {}).", m_Progress.SignInCount, k_MaxSignIns);
        }
    }

    auto LobbyOpenService::OpenLobby(LobbyOpenTarget target) -> void
    {
        m_Progress.IsLobbyCalled = true;
        m_Progress.LobbyCallTime = steady_clock::now();

        alignas(16) std::array<std::byte, k_ControllerSize> controller{};
        std::memcpy(controller.data() + k_ControllerTitleOffset, &k_ReachTitle, sizeof(k_ReachTitle));

        m_IsCalling = true;
        if (target == LobbyOpenTarget::Theatre) m_Functions.OpenTheatre(controller.data());
        else m_Functions.OpenCustomGames(controller.data(), 0, 0);
        m_IsCalling = false;
    }

    auto LobbyOpenService::GoBack() -> void
    {
        m_Progress.IsBackCalled = true;
        m_Progress.BackTime = steady_clock::now();

        // Each screen writes the mode in the session its own button does.
        m_IsCalling = true;
        void* session{ m_Functions.Back->GetMenuSession(m_Progress.Place == LobbyOpenPlace::CustomGames ? k_SquadSessionKind : k_LocalSessionKind) };
        if (session != nullptr) m_Functions.Back->SetLobbyMode(session, k_BackLobbyMode);
        m_IsCalling = false;
    }
}
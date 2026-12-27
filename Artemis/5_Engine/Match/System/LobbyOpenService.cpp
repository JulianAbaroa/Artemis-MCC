module Engine.Match.System;
import :LobbyOpen;

import Engine.Base.Host.Type;
import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::FilmProbe::OpenTheatreFunction;
    using Engine::Match::Type::LobbyOpen::FindDefaultMapsFunction;
    using Engine::Match::Type::LobbyOpen::IsGameInstalledFunction;
    using Engine::Match::Type::LobbyOpen::LobbyOpenAction;
    using Engine::Match::Type::LobbyOpen::LobbyOpenFacts;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenStep;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
    using Engine::Match::Type::LobbyOpen::MapRange;
    using Engine::Match::Type::LobbyProbe::GetSessionMapFunction;
    using Engine::Match::Type::LobbyProbe::OpenCustomGamesFunction;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
    using Engine::Match::Type::LobbyProbe::ProbeState;
    using Engine::Match::Type::LobbyProbe::StartSignInFunction;

    using Engine::Base::Host::Type::k_HostModuleName;
    using Engine::Match::Type::k_PreGameLifecycleState;
    using Engine::Match::Type::FilmProbe::k_OpenTheatrePrologue;
    using Engine::Match::Type::FilmProbe::k_OpenTheatreRva;
    using Engine::Match::Type::LobbyOpen::k_ActivePhase;
    using Engine::Match::Type::LobbyOpen::k_ActiveUser;
    using Engine::Match::Type::LobbyOpen::k_ControllerSize;
    using Engine::Match::Type::LobbyOpen::k_DefaultMapKind;
    using Engine::Match::Type::LobbyOpen::k_DialogScreenSuffix;
    using Engine::Match::Type::LobbyOpen::k_FindDefaultMapsPrologue;
    using Engine::Match::Type::LobbyOpen::k_FindDefaultMapsRva;
    using Engine::Match::Type::LobbyOpen::k_GameConfigurationRva;
    using Engine::Match::Type::LobbyOpen::k_InstalledGamesRva;
    using Engine::Match::Type::LobbyOpen::k_InstallerCheckOffset;
    using Engine::Match::Type::LobbyOpen::k_InstallerRva;
    using Engine::Match::Type::LobbyOpen::k_IsGameInstalledPrologue;
    using Engine::Match::Type::LobbyOpen::k_IsGameInstalledRva;
    using Engine::Match::Type::LobbyOpen::k_IsUserWaitingRva;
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
    using Engine::Match::Type::LobbyOpen::k_SquadHostStates;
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

        this->SetFunctions(LobbyOpenFunctions{ .ModuleBase = openCustomGames - k_OpenCustomGamesRva,
            .StartSignIn = reinterpret_cast<StartSignInFunction>(startSignIn),
            .OpenCustomGames = reinterpret_cast<OpenCustomGamesFunction>(openCustomGames),
            .GetSessionMap = reinterpret_cast<GetSessionMapFunction>(getSessionMap),
            .FindDefaultMaps = reinterpret_cast<FindDefaultMapsFunction>(findDefaultMaps),
            .IsGameInstalled = reinterpret_cast<IsGameInstalledFunction>(isGameInstalled),
            .OpenTheatre = reinterpret_cast<OpenTheatreFunction>(openTheatre) });
        return true;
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

        if (step.State == LobbyOpenState::Working) m_Progress.Waiting = step.Message;

        if (m_LobbyOpenStore.SetProgress(step.State, step.Message))
        {
            if (step.State == LobbyOpenState::Failed) m_Log.Message("[LobbyOpenService] WARNING: {}", step.Message);
            else m_Log.Message("[LobbyOpenService] INFO: {}", step.Message);
        }

        if (step.Action == LobbyOpenAction::SignIn) this->SignIn();
        else if (step.Action == LobbyOpenAction::OpenLobby) this->OpenLobby(request->Target);
    }

    auto LobbyOpenService::Decide(const LobbyOpenFacts& facts, steady_clock::time_point requestTime, steady_clock::time_point now,
        LobbyOpenProgress& progress) -> LobbyOpenStep
    {
        const ProbeSnapshot& snapshot{ facts.Snapshot };
        const bool isTheatre{ facts.Target == LobbyOpenTarget::Theatre };
        const std::string_view goal{ isTheatre ? "the Theater" : "the lobby" };

        if (facts.IsLobbyReady)
        {
            return { .Action = LobbyOpenAction::None, .State = LobbyOpenState::Ready,
                .Message = isTheatre ? "The Theater is open." : "The custom games lobby of Reach is open." };
        }

        if (now - requestTime >= k_RequestTimeout)
        {
            return Fail(std::format("MCC did not reach {} in {} s. {} ({}).", goal, k_RequestTimeout.count(), progress.Waiting,
                LobbyOpenService::DescribePlace(snapshot)));
        }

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

        const bool isSigningIn{ progress.SignInCount > 0 && now - progress.SignInTime < k_SignInTimeout };

        if (place == LobbyOpenPlace::None)
        {
            if (facts.IsUserWaiting && snapshot.Current.Id == k_PressStartState)
            {
                return Wait("Press start asks whether to activate another user, answer it by hand.");
            }

            if (LobbyOpenService::IsDialogOpen(facts.Screens)) return Wait("A dialog of MCC is open, close it by hand.");

            return Wait(isSigningIn ? "Signing in." : "Waiting for \"press start\" or the main menu.");
        }

        if (now - progress.PlaceSince < k_QuietTime) return Wait("Waiting for MCC to be quiet.");

        if (place == LobbyOpenPlace::MainMenu)
        {
            return { .Action = LobbyOpenAction::OpenLobby, .State = LobbyOpenState::Working, .Message = std::format("Main menu, opening {}.", goal) };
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

    auto LobbyOpenService::DescribePlace(const ProbeSnapshot& snapshot) -> std::string
    {
        return std::format("ui {}/{}, ui pending {}, lobby mode {}, lifecycle {}, squad {}, sign in {}/{}, online {}", snapshot.Current.Id,
            snapshot.Current.Phase, snapshot.Pending.Id, snapshot.Squad.Mode, snapshot.Lifecycle, snapshot.SquadState,
            snapshot.SignInState, snapshot.SignInRunning, snapshot.OnlineState);
    }

    auto LobbyOpenService::ReadFacts(LobbyOpenTarget target) const -> LobbyOpenFacts
    {
        const auto readGlobal{ [&](std::uint32_t rva) { return m_MemoryReaderService.Read<std::uintptr_t>(m_Functions.ModuleBase, rva); } };

        // While the installer checks its games, MCC reads the table of installed games without looking if it is there.
        const std::uintptr_t installer{ readGlobal(k_InstallerRva) };
        const bool isInstallerReady{ installer != 0
            && (m_MemoryReaderService.Read<std::uint8_t>(installer, k_InstallerCheckOffset) == 0 || readGlobal(k_InstalledGamesRva) != 0) };

        const bool isUserWaiting{ m_MemoryReaderService.Read<std::uint8_t>(m_Functions.ModuleBase, k_IsUserWaitingRva) != 0
            && m_MemoryReaderService.Read<std::int64_t>(m_Functions.ModuleBase, k_WaitingUserRva) == k_NoWaitingUser };

        const ProbeSnapshot snapshot{ m_LobbyProbeService.ReadSnapshot(m_Functions.ModuleBase, m_Functions.GetSessionMap) };
        const bool isReady{ target == LobbyOpenTarget::Theatre ? LobbyOpenService::IsQuietIn(snapshot, k_TheatreState) : m_MatchCycleStore.IsLobbyOpen() };

        return LobbyOpenFacts{ .Snapshot = snapshot, .Screens = m_LobbyProbeService.ReadScreens(m_Functions.ModuleBase), .Target = target,
            .IsLobbyReady = isReady,
            .IsUserWaiting = isUserWaiting, .CanSignIn = readGlobal(k_SignInRva) != 0,
            .CanOpenLobby = isInstallerReady && readGlobal(k_MapCatalogRva) != 0 && readGlobal(k_GameConfigurationRva) != 0 };
    }

    auto LobbyOpenService::FindMissing() const -> std::string
    {
        if (!m_Functions.IsGameInstalled(k_ReachInstallId, k_MultiplayerPart)) return "MCC says that Reach is not installed.";

        MapRange range{ .Kind = k_DefaultMapKind };
        auto* catalog{ m_MemoryReaderService.Read<void*>(m_Functions.ModuleBase, k_MapCatalogRva) };
        const bool hasMaps{ catalog != nullptr && m_Functions.FindDefaultMaps(catalog, k_ReachTitle, &range) && range.Begin != nullptr };
        return hasMaps ? std::string{} : std::string{ "The maps of Reach are not loaded yet." };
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
}
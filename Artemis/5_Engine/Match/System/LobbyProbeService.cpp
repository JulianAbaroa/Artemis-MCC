module Engine.Match.System;
import :LobbyProbe;

import std;

namespace
{
    using Engine::Match::Type::LobbyProbe::ProbeField;
    using Engine::Match::Type::LobbyProbe::ProbeScreen;
    using Engine::Match::Type::LobbyProbe::ProbeSession;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
    using Engine::Match::Type::LobbyProbe::ProbeState;
    using Engine::Match::Type::LobbyProbe::UiStateEntry;

    using Engine::Match::Type::LobbyProbe::k_BootDoneRva;
    using Engine::Match::Type::LobbyProbe::k_ControllerTitleOffset;
    using Engine::Match::Type::LobbyProbe::k_EmptyMapIdRva;
    using Engine::Match::Type::LobbyProbe::k_FirstTimeDoneRva;
    using Engine::Match::Type::LobbyProbe::k_LifecycleStateRva;
    using Engine::Match::Type::LobbyProbe::k_LocalSessionRva;
    using Engine::Match::Type::LobbyProbe::k_MaxProbeScreens;
    using Engine::Match::Type::LobbyProbe::k_NtHeaderOffset;
    using Engine::Match::Type::LobbyProbe::k_NtTimestampOffset;
    using Engine::Match::Type::LobbyProbe::k_OldDialogRva;
    using Engine::Match::Type::LobbyProbe::k_OnlineKindOffset;
    using Engine::Match::Type::LobbyProbe::k_OnlineRva;
    using Engine::Match::Type::LobbyProbe::k_OnlineStateOffset;
    using Engine::Match::Type::LobbyProbe::k_OverlayGroupOffset;
    using Engine::Match::Type::LobbyProbe::k_ProbeBuildTimestamp;
    using Engine::Match::Type::LobbyProbe::k_ProbeSwitchFile;
    using Engine::Match::Type::LobbyProbe::k_ProbeUnknown;
    using Engine::Match::Type::LobbyProbe::k_ScreenLinkOffset;
    using Engine::Match::Type::LobbyProbe::k_ScreenManagerRva;
    using Engine::Match::Type::LobbyProbe::k_ScreenNameOffset;
    using Engine::Match::Type::LobbyProbe::k_ScreenNameSize;
    using Engine::Match::Type::LobbyProbe::k_ScreenNextOffset;
    using Engine::Match::Type::LobbyProbe::k_ScreenNodeNextOffset;
    using Engine::Match::Type::LobbyProbe::k_ScreenNodeScreenOffset;
    using Engine::Match::Type::LobbyProbe::k_ScreenNodesOffset;
    using Engine::Match::Type::LobbyProbe::k_SessionMapOffset;
    using Engine::Match::Type::LobbyProbe::k_SessionMapSize;
    using Engine::Match::Type::LobbyProbe::k_SessionModeMask;
    using Engine::Match::Type::LobbyProbe::k_SessionModeOffset;
    using Engine::Match::Type::LobbyProbe::k_SessionTitleMask;
    using Engine::Match::Type::LobbyProbe::k_SessionTitleOffset;
    using Engine::Match::Type::LobbyProbe::k_SignInRunningOffset;
    using Engine::Match::Type::LobbyProbe::k_SignInRva;
    using Engine::Match::Type::LobbyProbe::k_SignInStateOffset;
    using Engine::Match::Type::LobbyProbe::k_SquadSessionRva;
    using Engine::Match::Type::LobbyProbe::k_SquadStateRva;
    using Engine::Match::Type::LobbyProbe::k_UiCurrentStateOffset;
    using Engine::Match::Type::LobbyProbe::k_UiPendingStateOffset;
    using Engine::Match::Type::LobbyProbe::k_UiStateManagerRva;
    using Engine::Match::Type::LobbyProbe::k_UiStatePhaseOffset;
    using Engine::Match::Type::LobbyProbe::k_UiStates;

    auto FormatMap(const ProbeSession& session) -> std::string
    {
        std::string text{};
        for (const std::uint8_t value : session.Map) text += std::format("{:02X}", value);
        return text;
    }

    // return: Every field of the snapshot with its name, always in the same order.
    auto ListFields(const ProbeSnapshot& snapshot) -> std::vector<ProbeField>
    {
        return {
            { "ui", Engine::Match::System::LobbyProbeService::FormatState(snapshot.Current) },
            { "ui pending", Engine::Match::System::LobbyProbeService::FormatState(snapshot.Pending) },
            { "squad mode", std::to_string(snapshot.Squad.Mode) },
            { "squad title", std::to_string(snapshot.Squad.Title) },
            { "squad map", FormatMap(snapshot.Squad) },
            { "local mode", std::to_string(snapshot.Local.Mode) },
            { "local title", std::to_string(snapshot.Local.Title) },
            { "local map", FormatMap(snapshot.Local) },
            { "lifecycle", std::to_string(snapshot.Lifecycle) },
            { "squad state", std::to_string(snapshot.SquadState) },
            { "boot done", std::to_string(snapshot.BootDone) },
            { "first time done", std::to_string(snapshot.FirstTimeDone) },
            { "old dialog", std::to_string(snapshot.OldDialog) },
            { "sign in state", std::to_string(snapshot.SignInState) },
            { "sign in running", std::to_string(snapshot.SignInRunning) },
            { "online kind", std::to_string(snapshot.OnlineKind) },
            { "online state", std::to_string(snapshot.OnlineState) },
        };
    }

    auto AddSeparated(std::string& text, std::string_view part) -> void
    {
        if (!text.empty()) text += ", ";
        text += part;
    }
}

namespace Engine::Match::System
{
    auto LobbyProbeService::IsRequested() const -> bool
    {
        return this->HasSwitchFile(k_ProbeSwitchFile);
    }

    auto LobbyProbeService::HasSwitchFile(std::string_view name) const -> bool
    {
        const std::string directory{ m_SettingsStore.GetAppDataDirectory() };
        if (directory.empty()) return false;

        std::error_code error{};
        return std::filesystem::is_regular_file(std::filesystem::path{ directory } / name, error);
    }

    auto LobbyProbeService::ReadBuildTimestamp(std::uintptr_t imageBase) const -> std::uint32_t
    {
        const std::uint32_t header{ m_MemoryReaderService.Read<std::uint32_t>(imageBase, k_NtHeaderOffset) };
        return m_MemoryReaderService.Read<std::uint32_t>(imageBase + header, k_NtTimestampOffset);
    }

    auto LobbyProbeService::IsExpectedBuild(std::uintptr_t moduleBase) const -> bool
    {
        return this->ReadBuildTimestamp(moduleBase) == k_ProbeBuildTimestamp;
    }

    auto LobbyProbeService::ReadSnapshot(std::uintptr_t moduleBase, GetSessionMapFunction getSessionMap) const -> ProbeSnapshot
    {
        ProbeSnapshot snapshot{};

        if (const auto manager{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_UiStateManagerRva) }; manager != 0)
        {
            snapshot.Current = this->ReadState(moduleBase, m_MemoryReaderService.Read<std::uintptr_t>(manager, k_UiCurrentStateOffset));
            snapshot.Pending = this->ReadState(moduleBase, m_MemoryReaderService.Read<std::uintptr_t>(manager, k_UiPendingStateOffset));
        }

        snapshot.Local = this->ReadSession(moduleBase, k_LocalSessionRva, getSessionMap);
        snapshot.Squad = this->ReadSession(moduleBase, k_SquadSessionRva, getSessionMap);

        snapshot.Lifecycle = m_MemoryReaderService.Read<std::int32_t>(moduleBase, k_LifecycleStateRva);
        snapshot.SquadState = m_MemoryReaderService.Read<std::int32_t>(moduleBase, k_SquadStateRva);
        snapshot.BootDone = m_MemoryReaderService.Read<std::uint8_t>(moduleBase, k_BootDoneRva);
        snapshot.FirstTimeDone = m_MemoryReaderService.Read<std::uint8_t>(moduleBase, k_FirstTimeDoneRva);
        snapshot.OldDialog = m_MemoryReaderService.Read<std::uint8_t>(moduleBase, k_OldDialogRva);

        if (const auto signIn{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_SignInRva) }; signIn != 0)
        {
            snapshot.SignInState = m_MemoryReaderService.Read<std::int32_t>(signIn, k_SignInStateOffset);
            snapshot.SignInRunning = m_MemoryReaderService.Read<std::uint8_t>(signIn, k_SignInRunningOffset);
        }

        if (const auto online{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_OnlineRva) }; online != 0)
        {
            snapshot.OnlineKind = m_MemoryReaderService.Read<std::int32_t>(online, k_OnlineKindOffset);
            snapshot.OnlineState = m_MemoryReaderService.Read<std::int32_t>(online, k_OnlineStateOffset);
        }

        return snapshot;
    }

    auto LobbyProbeService::ListScreens(std::uintptr_t moduleBase) const -> std::vector<ProbeScreen>
    {
        std::vector<ProbeScreen> screens{};

        const auto manager{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_ScreenManagerRva) };
        if (manager == 0) return screens;

        this->AddGroup(manager, "screen", "screen2", screens);
        this->AddGroup(manager + k_OverlayGroupOffset, "overlay", "overlay2", screens);
        return screens;
    }

    auto LobbyProbeService::ReadScreens(std::uintptr_t moduleBase) const -> std::vector<std::string>
    {
        return LobbyProbeService::NameScreens(this->ListScreens(moduleBase));
    }

    auto LobbyProbeService::ReadControllerTitle(const void* controller) const -> std::int32_t
    {
        if (controller == nullptr) return k_ProbeUnknown;

        return m_MemoryReaderService.Read<std::int32_t>(reinterpret_cast<std::uintptr_t>(controller), k_ControllerTitleOffset);
    }

    auto LobbyProbeService::FindStateId(std::uintptr_t vtableRva) -> std::int32_t
    {
        const auto entry{ std::ranges::find_if(k_UiStates, [&](const UiStateEntry& state) { return state.VtableRva == vtableRva; }) };
        return entry != k_UiStates.end() ? entry->Id : k_ProbeUnknown;
    }

    auto LobbyProbeService::NameScreens(std::span<const ProbeScreen> screens) -> std::vector<std::string>
    {
        std::vector<std::string> names{};
        for (const ProbeScreen& screen : screens) names.push_back(std::format("{}:{}", screen.List, screen.Name));
        return names;
    }

    auto LobbyProbeService::JoinScreens(std::span<const std::string> screens) -> std::string
    {
        std::string text{};
        for (const std::string& screen : screens) text += " " + screen;
        return text;
    }

    auto LobbyProbeService::FormatState(const ProbeState& state) -> std::string
    {
        return std::format("{}/{}", state.Id, state.Phase);
    }

    auto LobbyProbeService::DescribeChanges(const ProbeSnapshot& previous, const ProbeSnapshot& current) -> std::string
    {
        return LobbyProbeService::JoinChanges(ListFields(previous), ListFields(current));
    }

    auto LobbyProbeService::DescribeSnapshot(const ProbeSnapshot& snapshot) -> std::string
    {
        return LobbyProbeService::JoinFields(ListFields(snapshot));
    }

    auto LobbyProbeService::JoinChanges(const std::vector<ProbeField>& previous, const std::vector<ProbeField>& current) -> std::string
    {
        std::string text{};

        for (std::size_t i = 0; i < current.size() && i < previous.size(); ++i)
        {
            if (previous[i].Value == current[i].Value) continue;
            AddSeparated(text, std::format("{} {} -> {}", current[i].Name, previous[i].Value, current[i].Value));
        }

        return text;
    }

    auto LobbyProbeService::JoinFields(const std::vector<ProbeField>& fields) -> std::string
    {
        std::string text{};
        for (const auto& [name, value] : fields) AddSeparated(text, std::format("{} {}", name, value));
        return text;
    }

    auto LobbyProbeService::ReadState(std::uintptr_t moduleBase, std::uintptr_t stateAddress) const -> ProbeState
    {
        if (stateAddress == 0) return {};

        const auto vtable{ m_MemoryReaderService.Read<std::uintptr_t>(stateAddress, 0) };
        return ProbeState{ .Id = LobbyProbeService::FindStateId(vtable - moduleBase),
            .Phase = m_MemoryReaderService.Read<std::int32_t>(stateAddress, k_UiStatePhaseOffset) };
    }

    auto LobbyProbeService::ReadSession(std::uintptr_t moduleBase, std::uint32_t sessionRva, GetSessionMapFunction getSessionMap) const
        -> ProbeSession
    {
        if (getSessionMap == nullptr) return {};

        const auto session{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, sessionRva) };
        if (session == 0) return {};

        const auto map{ reinterpret_cast<std::uintptr_t>(getSessionMap(reinterpret_cast<const void*>(session))) };
        if (map == 0 || map == moduleBase + k_EmptyMapIdRva) return {};

        const std::uintptr_t properties{ map - k_SessionMapOffset };
        return ProbeSession{ .Mode = m_MemoryReaderService.Read<std::uint8_t>(properties, k_SessionModeOffset) & k_SessionModeMask,
            .Title = m_MemoryReaderService.Read<std::uint8_t>(properties, k_SessionTitleOffset) & k_SessionTitleMask,
            .Map = m_MemoryReaderService.ReadArray<std::uint8_t, k_SessionMapSize>(properties, k_SessionMapOffset) };
    }

    auto LobbyProbeService::AddGroup(std::uintptr_t group, std::string_view first, std::string_view second, std::vector<ProbeScreen>& screens) const
        -> void
    {
        // A read that fails gives 0 and ends the list, and the count ends one that never comes back to its head.
        auto link{ m_MemoryReaderService.Read<std::uintptr_t>(group, k_ScreenNextOffset) };
        for (std::size_t i = 0; i < k_MaxProbeScreens && link != 0 && link != group + k_ScreenLinkOffset; ++i)
        {
            const std::uintptr_t screen{ link - k_ScreenLinkOffset };
            screens.push_back(ProbeScreen{ .List = first, .Name = this->ReadScreenName(screen), .Address = screen });
            link = m_MemoryReaderService.Read<std::uintptr_t>(screen, k_ScreenNextOffset);
        }

        const std::uintptr_t head{ group + k_ScreenNodesOffset };
        auto node{ m_MemoryReaderService.Read<std::uintptr_t>(head, k_ScreenNodeNextOffset) };
        for (std::size_t i = 0; i < k_MaxProbeScreens && node != 0 && node != head; ++i)
        {
            const auto screen{ m_MemoryReaderService.Read<std::uintptr_t>(node, k_ScreenNodeScreenOffset) };
            screens.push_back(ProbeScreen{ .List = second, .Name = this->ReadScreenName(screen), .Address = screen });
            node = m_MemoryReaderService.Read<std::uintptr_t>(node, k_ScreenNodeNextOffset);
        }
    }

    auto LobbyProbeService::ReadScreenName(std::uintptr_t screen) const -> std::string
    {
        const auto characters{ m_MemoryReaderService.ReadArray<char, k_ScreenNameSize>(screen, k_ScreenNameOffset) };
        const std::string name{ characters.begin(), std::ranges::find(characters, '\0') };
        const bool isText{ !name.empty() && std::ranges::all_of(name, [](char character) { return character > ' ' && character <= '~'; }) };
        return isText ? name : "?";
    }
}
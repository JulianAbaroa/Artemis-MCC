export module Engine.Match.System:LobbyProbe;

import Services.Settings.State;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import std;

export namespace Engine::Match::System
{
    // Reads what MCC keeps about its menus and its lobby, for the probe that measures the way from the main menu to the custom games lobby.
    // note: It never writes memory of MCC. Every read goes through the MemoryReaderService, so a wrong address gives zeros and not a crash.
    class LobbyProbeService
    {
    private:
        using SettingsStore = Services::Settings::State::SettingsStore;

        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;

        using GetSessionMapFunction = Engine::Match::Type::LobbyProbe::GetSessionMapFunction;
        using ProbeSession = Engine::Match::Type::LobbyProbe::ProbeSession;
        using ProbeSnapshot = Engine::Match::Type::LobbyProbe::ProbeSnapshot;
        using ProbeState = Engine::Match::Type::LobbyProbe::ProbeState;

    public:
        LobbyProbeService(SettingsStore& settingsStore, MemoryReaderService& memoryReaderService) :
            m_SettingsStore(settingsStore), m_MemoryReaderService(memoryReaderService) {}
        ~LobbyProbeService() = default;

        LobbyProbeService(const LobbyProbeService&) = delete;
        auto operator=(const LobbyProbeService&) -> LobbyProbeService& = delete;

        // return: Whether the file that turns the probe on is in the storage folder. False without a storage folder.
        // note: Touches the disk: only when the hooks are installed.
        auto IsRequested() const -> bool;

        // return: Whether the image is the build of MCC the rvas of the probe were read from.
        auto IsExpectedBuild(std::uintptr_t moduleBase) const -> bool;

        // Reads the state of the menus, the sessions and the online layer.
        // param getSessionMap: The getter of MCC. It is called only with a session that exists.
        // note: MCC thread, the one that changes all of it.
        auto ReadSnapshot(std::uintptr_t moduleBase, GetSessionMapFunction getSessionMap) const -> ProbeSnapshot;

        // return: The open screens and overlays as "list:name", in the order MCC looks for them. The lists are screen, screen2, overlay and
        // overlay2 (the second list of each group).
        // note: MCC thread, the one that opens and closes them.
        auto ReadScreens(std::uintptr_t moduleBase) const -> std::vector<std::string>;

        // return: The game a controller of the menu has chosen (6 = Reach).
        auto ReadControllerTitle(const void* controller) const -> std::int32_t;

        // return: The id of the UI state with that vtable, k_ProbeUnknown if it is none of them.
        static auto FindStateId(std::uintptr_t vtableRva) -> std::int32_t;

        // return: The fields that differ as "name old -> new", separated by commas. Empty if none does.
        static auto DescribeChanges(const ProbeSnapshot& previous, const ProbeSnapshot& current) -> std::string;

        // return: Every field as "name value", separated by commas.
        static auto DescribeSnapshot(const ProbeSnapshot& snapshot) -> std::string;

    private:
        SettingsStore& m_SettingsStore;
        MemoryReaderService& m_MemoryReaderService;

        auto ReadState(std::uintptr_t moduleBase, std::uintptr_t stateAddress) const -> ProbeState;
        auto ReadSession(std::uintptr_t moduleBase, std::uint32_t sessionRva, GetSessionMapFunction getSessionMap) const -> ProbeSession;

        // Adds the names of the two lists of a group of screens.
        auto AddGroup(std::uintptr_t group, std::string_view label, std::vector<std::string>& screens) const -> void;

        // return: The name of a screen, "?" if it cannot be read or is not text.
        auto ReadScreenName(std::uintptr_t screen) const -> std::string;
    };
}
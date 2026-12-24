export module Engine.Match.System:LobbyProbe;

import Services.Settings.State;
import Engine.Base.Memory.System;
import Engine.Match.Type;
import std;

export namespace Engine::Match::System
{
    // Reads what MCC keeps about its menus and its lobby, for the probe that measures the way from the main menu to the custom games lobby.
    // The film probe reads the menus and writes its lines with it too.
    // note: It never writes memory of MCC. Every read goes through the MemoryReaderService, so a wrong address gives zeros and not a crash.
    class LobbyProbeService
    {
    private:
        using SettingsStore = Services::Settings::State::SettingsStore;

        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;

        using GetSessionMapFunction = Engine::Match::Type::LobbyProbe::GetSessionMapFunction;
        using ProbeField = Engine::Match::Type::LobbyProbe::ProbeField;
        using ProbeScreen = Engine::Match::Type::LobbyProbe::ProbeScreen;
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

        // return: Whether the storage folder has that file. False without a storage folder.
        // note: Touches the disk.
        auto HasSwitchFile(std::string_view name) const -> bool;

        // return: The link time in the header of a loaded image, 0 if it cannot be read.
        auto ReadBuildTimestamp(std::uintptr_t imageBase) const -> std::uint32_t;

        // return: Whether the image is the build of MCC the rvas of the probe were read from.
        auto IsExpectedBuild(std::uintptr_t moduleBase) const -> bool;

        // Reads the state of the menus, the sessions and the online layer.
        // param getSessionMap: The getter of MCC. It is called only with a session that exists. Without it the sessions stay unknown.
        // note: MCC thread, the one that changes all of it.
        auto ReadSnapshot(std::uintptr_t moduleBase, GetSessionMapFunction getSessionMap) const -> ProbeSnapshot;

        // return: The open screens and overlays, in the order MCC looks for them.
        // note: MCC thread, the one that opens and closes them.
        auto ListScreens(std::uintptr_t moduleBase) const -> std::vector<ProbeScreen>;

        // return: The names of ListScreens as "list:name".
        // note: MCC thread.
        auto ReadScreens(std::uintptr_t moduleBase) const -> std::vector<std::string>;

        // return: The game a controller of the menu has chosen (6 = Reach).
        auto ReadControllerTitle(const void* controller) const -> std::int32_t;

        // return: The id of the UI state with that vtable, k_ProbeUnknown if it is none of them.
        static auto FindStateId(std::uintptr_t vtableRva) -> std::int32_t;

        static auto NameScreens(std::span<const ProbeScreen> screens) -> std::vector<std::string>;

        // return: The names with a space before each one.
        static auto JoinScreens(std::span<const std::string> screens) -> std::string;

        // return: The state as "id/phase".
        static auto FormatState(const ProbeState& state) -> std::string;

        // return: The fields that differ as "name old -> new", separated by commas. Empty if none does.
        // param previous, current: Fields of the same kind of snapshot.
        static auto JoinChanges(const std::vector<ProbeField>& previous, const std::vector<ProbeField>& current) -> std::string;

        // return: Every field as "name value", separated by commas.
        static auto JoinFields(const std::vector<ProbeField>& fields) -> std::string;

        // return: The fields that differ as "name old -> new", separated by commas. Empty if none does.
        static auto DescribeChanges(const ProbeSnapshot& previous, const ProbeSnapshot& current) -> std::string;

        // return: Every field as "name value", separated by commas.
        static auto DescribeSnapshot(const ProbeSnapshot& snapshot) -> std::string;

    private:
        SettingsStore& m_SettingsStore;
        MemoryReaderService& m_MemoryReaderService;

        auto ReadState(std::uintptr_t moduleBase, std::uintptr_t stateAddress) const -> ProbeState;
        auto ReadSession(std::uintptr_t moduleBase, std::uint32_t sessionRva, GetSessionMapFunction getSessionMap) const -> ProbeSession;

        // Adds the two lists of a group of screens.
        auto AddGroup(std::uintptr_t group, std::string_view first, std::string_view second, std::vector<ProbeScreen>& screens) const -> void;

        // return: The name of a screen, "?" if it cannot be read or is not text.
        auto ReadScreenName(std::uintptr_t screen) const -> std::string;
    };
}
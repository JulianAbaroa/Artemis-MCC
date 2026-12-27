export module Engine.Match.System:MatchConfig;

import Common.Log.System;
import Services.Settings.State;
import Engine.Match.Type;
import Engine.Match.State;
import std;

export namespace Engine::Match::System
{
    // Library of recorded match configurations and their transplant into the engine start (DA0123, A15 sec. 5).
    // note: Each configuration is a file <Storage Folder>/MatchConfigs/<name>.bin. It holds the XUID of the user, so it never goes
    // to the repo.
    class MatchConfigService
    {
    private:
        using path = std::filesystem::path;

        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;

        using FilmConfig = Engine::Match::Type::FilmConfig;
        using MatchConfig = Engine::Match::Type::MatchConfig;
        using MatchConfigStore = Engine::Match::State::MatchConfigStore;

    public:
        MatchConfigService(Log& log, SettingsStore& settingsStore, MatchConfigStore& matchConfigStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_MatchConfigStore(matchConfigStore) {}
        ~MatchConfigService() = default;

        MatchConfigService(const MatchConfigService&) = delete;
        auto operator=(const MatchConfigService&) -> MatchConfigService& = delete;

        // return: Names of the recorded configurations, sorted. Empty if the storage folder is not set.
        // note: Reads the folder. Called on a user action, not every frame.
        auto ListConfigs() const -> std::vector<std::string>;

        // return: The map of each recorded configuration, by the name of the configuration. One that cannot be read is left out.
        // note: Reads every file: a user action, never the game thread.
        auto ListConfigMaps() const -> std::vector<Engine::Match::Type::ConfigMap>;

        // return: A name for a new configuration made from free text (the name of a map variant): the characters the rule does not allow
        // are dropped, repeated spaces become one and a final space or dot goes, cut to the longest name. Empty if nothing is left.
        // note: The result passes GetNameProblem unless it is a device name.
        static auto SuggestName(std::string_view text) -> std::string;

        // return: Why the name cannot be used for a configuration (empty, too long, a device name of Windows, a character outside
        // letters, digits, spaces, '_', '-' and '.'), empty if it can. The same rule as ArmRecord and Rename.
        static auto GetNameProblem(std::string_view name) -> std::string;

        // Renames a recorded configuration. It does not overwrite another one, and it refuses the pending one so the pending name never
        // goes stale without the user knowing.
        // return: Empty on success, otherwise the reason it was not renamed.
        // note: Touches the folder: a user action, never the game thread.
        auto RenameConfig(std::string_view from, std::string_view to) -> std::string;

        // Moves a recorded configuration to the _deleted folder of the library instead of erasing it (the listing does not enter
        // subfolders, DA0283). A file already there under the same name is kept: the new one gets " (2)", " (3)"...
        // return: Empty on success, otherwise the reason it was not deleted. The pending configuration is refused as in RenameConfig.
        // note: Touches the folder: a user action, never the game thread.
        auto DeleteConfig(std::string_view name) -> std::string;

        // Reads a recorded configuration and makes it the pending one.
        // return: False if the name is not valid, or the file cannot be read or has the wrong size.
        auto LoadPending(std::string_view name) -> bool;

        // Reads the map variant of a recorded configuration (Q98, DA0266), without making the configuration pending.
        // return: The k_MapVariantSize bytes of the map variant, empty if the name is not valid or the file cannot be read.
        // note: Reads the file: never from the game thread.
        auto ReadMapVariant(std::string_view name) const -> std::vector<std::byte>;

        // return: The whole recorded configuration, empty if the name is not valid or the file cannot be read or has the wrong size.
        // note: Reads the file: never from the game thread.
        auto ReadConfigBytes(std::string_view name) const -> std::vector<std::byte>;

        // Creates a recorded configuration from a template and the map variant of a decoded .mvar, without opening the map in the lobby
        // (Q106, DA0290). The new configuration is the template with the map variant block replaced, saved as <name>.bin.
        // param templateName: Recorded configuration to copy. Its map variant must be one of Forge World.
        // param mapVariant: The k_MapVariantSize bytes of the decoded map variant, also of Forge World.
        // param name: Name of the new configuration, checked by the same rule as Record and Rename. It never overwrites a configuration.
        // return: Empty on success, otherwise the reason it was refused (name, map id of the template or of the map variant, version,
        // an existing name, the file could not be written).
        // note: Touches the folder: a user action, never the game thread.
        auto CreateFromMvar(std::string_view templateName, std::span<const std::byte> mapVariant, std::string_view name) -> std::string;

        // Creates a recorded configuration from a template and the map variant a film carries (BOT3), through CreateFromMvar. The engine is not needed.
        // param film: File of the film (.film or .mov). Only its first bytes are read, and nothing is written to it.
        // param isWithoutMovable: Leaves out the objects a match moves (RemoveMovable) and keeps the gametype from making flags (FreeFlagStands): the map puts what
        // stays still, with the flag stands, and a .gpose what moves.
        // return: What was created, or why it was refused: the film cannot be read or carries no map variant, it does not fit the one of the template
        // (version, map id, quotas), or any reason of CreateFromMvar.
        // note: Touches the disk: a user action, never the game thread.
        auto CreateFromFilm(std::string_view templateName, const path& film, std::string_view name, bool isWithoutMovable)
            -> std::expected<FilmConfig, std::string>;

        // Clears the pending configuration, so the next start is the match of MCC unchanged.
        auto ClearPending() -> void;

        // Arms the record of the next engine start under a name. A configuration with the same name is replaced.
        // return: False if the name is empty, too long, a device name of Windows (CON, NUL, COM1...) or holds characters other than
        // letters, digits, spaces, '_', '-' and '.'.
        auto ArmRecord(std::string_view name) -> bool;

        // Asks the lifecycle hook to launch the match of the custom games lobby on the next frame of MCC (DA0124).
        // return: The time of the request, which names it for CancelLaunch.
        // note: Without a pending configuration, the match of the lobby starts unchanged.
        auto RequestLaunch() -> std::chrono::steady_clock::time_point;

        // Withdraws the launch request if the lifecycle hook did not take it yet.
        auto CancelLaunch() -> void;

        // Withdraws the launch request only if it is the one RequestLaunch gave that time, so nobody withdraws the launch of another (the bench, the user).
        // return: Whether it was still there. If not, MCC took it already or a later one is in its place.
        auto CancelLaunch(std::chrono::steady_clock::time_point requestTime) -> bool;

        // Disarms the record of the next engine start.
        auto CancelRecord() -> void;

        // Writes the configuration of MCC to the library if a record is armed, and disarms it.
        // note: Called by the start hook on the MCC thread, before the transplant, so it records the match of the lobby. Throws only
        // when out of memory.
        auto Record(const std::byte* configuration) -> void;

        // Takes the pending configuration and builds the configuration the engine starts with: the one of MCC with the blocks of the
        // pending one over it (k_TransplantBlocks).
        // param start: Out. Configuration the engine starts with. Left untouched if nothing is pending.
        // return: False if nothing is pending.
        // note: Called by the start hook on the MCC thread. Throws only when out of memory. Sets the name of the start (GetStartConfigName), empty
        // when nothing was transplanted.
        auto Transplant(const std::byte* configuration, std::vector<std::byte>& start) -> bool;

        // return: The name of the configuration the current engine start transplanted, empty when it used none (or before the first start).
        // note: Set before the start is counted (MatchCycleStore::AddEngineStart), so whoever reads the start count first sees the name of that start.
        auto GetStartConfigName() const -> std::string;

    private:
        Log& m_Log;
        SettingsStore& m_SettingsStore;
        MatchConfigStore& m_MatchConfigStore;

        // return: The recorded configuration of that name, null (with the reason logged) if the name is not valid or the file cannot be
        // read or has the wrong size.
        auto ReadConfig(std::string_view name) const -> std::shared_ptr<MatchConfig>;

        // return: The folder of the library, empty if the storage folder is not set.
        auto GetLibraryFolder() const -> path;
    };
}
export module Engine.Match.System:FilmProbe;

import :LobbyProbe;

import Engine.Base.Memory.System;
import Engine.Match.Type;
import std;

export namespace Engine::Match::System
{
    // Reads what MCC and Reach keep about a film, from the list of the Theater screen to the end of the playback, for the probe that measures
    // how to open one without hands (DA0548).
    // note: It only reads: it calls no function of MCC or Reach and takes none of their locks. Every read goes through the MemoryReaderService,
    // so a wrong address gives zeros and not a crash.
    class FilmProbeService
    {
    private:
        using milliseconds = std::chrono::milliseconds;

        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;

        using FilmId = Engine::Match::Type::FilmProbe::FilmId;
        using FilmProbeSnapshot = Engine::Match::Type::FilmProbe::FilmProbeSnapshot;
        using FilmProgress = Engine::Match::Type::FilmProbe::FilmProgress;
        using FilmReturn = Engine::Match::Type::FilmProbe::FilmReturn;
        using ProbeFilm = Engine::Match::Type::FilmProbe::ProbeFilm;
        using ProbeField = Engine::Match::Type::LobbyProbe::ProbeField;
        using ProbeScreen = Engine::Match::Type::LobbyProbe::ProbeScreen;

    public:
        FilmProbeService(MemoryReaderService& memoryReaderService, LobbyProbeService& lobbyProbeService) :
            m_MemoryReaderService(memoryReaderService), m_LobbyProbeService(lobbyProbeService) {}
        ~FilmProbeService() = default;

        FilmProbeService(const FilmProbeService&) = delete;
        auto operator=(const FilmProbeService&) -> FilmProbeService& = delete;

        // return: Whether the file that turns the probe on is in the storage folder. False without a storage folder.
        // note: Touches the disk: only when the hooks are installed.
        auto IsRequested() const -> bool;

        // return: Whether the image is the build of Reach the rvas of the film were read from.
        auto IsExpectedReach(std::uintptr_t reachBase) const -> bool;

        // return: The phase of the loader of MCC, 0 without a game.
        auto ReadLoaderPhase(std::uintptr_t moduleBase) const -> std::int32_t;

        // Reads the menus, the loader, the Theater screen and the film.
        // param reachBase: Base of haloreach.dll, or 0 to leave the fields of the film at zero.
        // param theatre: The open Theater screen, or 0.
        // note: MCC thread.
        auto ReadSnapshot(std::uintptr_t moduleBase, std::uintptr_t reachBase, std::uintptr_t theatre) const -> FilmProbeSnapshot;

        auto ReadProgress(std::uintptr_t reachBase) const -> FilmProgress;

        // return: The progress of the film being played, or nothing when Reach is not loaded or is a build whose rvas are not known.
        // note: Any thread.
        auto ReadCurrentProgress() const -> std::optional<FilmProgress>;

        // return: The films on this PC MCC lists, of every game, in its order.
        // note: MCC thread, with the Theater screen in its last step: MCC waits for its content thread before it, so the lists are still.
        auto ReadFilms(std::uintptr_t moduleBase) const -> std::vector<ProbeFilm>;

        // return: The film the Theater screen will start.
        auto ReadChosenFilm(std::uintptr_t theatre) const -> FilmId;

        // return: The path MCC gives to the next film it launches. Empty if there is none.
        auto ReadLaunchPath(std::uintptr_t moduleBase) const -> std::string;

        // return: The reason the game gives for its end. Empty if it gives none.
        auto ReadEndReason(const char* reason) const -> std::string;

        // return: The Theater screen among the open ones, 0 if it is closed.
        static auto FindTheatre(std::span<const ProbeScreen> screens) -> std::uintptr_t;

        // Follows the end of a film with the last look at MCC.
        // param now: Time since any fixed moment.
        // return: True once per film, when it ended and MCC has been in one screen for k_ReturnSettleTime.
        static auto FollowReturn(FilmReturn& state, const FilmProbeSnapshot& snapshot, milliseconds now) -> bool;

        // return: Every field with its name, always in the same order.
        static auto ListFields(const FilmProbeSnapshot& snapshot) -> std::vector<ProbeField>;

        // return: The id as hexadecimal digits.
        static auto FormatId(const FilmId& id) -> std::string;

        static auto DescribeFilm(const ProbeFilm& film) -> std::string;

    private:
        MemoryReaderService& m_MemoryReaderService;
        LobbyProbeService& m_LobbyProbeService;

        // return: The text of a string of MCC, with '?' for what is not plain text. Empty if it cannot be read.
        auto ReadString(std::uintptr_t address) const -> std::string;
    };
}
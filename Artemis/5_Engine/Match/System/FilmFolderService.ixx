export module Engine.Match.System:FilmFolder;

import Common.Log.System;
import Engine.Match.Type;
import std;

export namespace Engine::Match::System
{
    // Puts a film where MCC lists it, without losing any film of the user (BOT4). Every film of the user that MCC could delete when the Theater opens is first
    // copied to a folder of Artemis and compared byte by byte. Only then a film from anywhere else is copied to the Movie folder with the date of now.
    // note: It deletes only copies it made itself, and changes no file of the user.
    // note: Touches the disk with files of hundreds of MB: never on a thread of MCC.
    class FilmFolderService
    {
    private:
        using path = std::filesystem::path;

        using Log = Common::Log::System::Log;

        using FilmCopy = Engine::Match::Type::FilmFolder::FilmCopy;
        using FilmFile = Engine::Match::Type::FilmFolder::FilmFile;
        using FilmFolders = Engine::Match::Type::FilmFolder::FilmFolders;

    public:
        explicit FilmFolderService(Log& log) : m_Log(log) {}
        ~FilmFolderService() = default;

        FilmFolderService(const FilmFolderService&) = delete;
        auto operator=(const FilmFolderService&) -> FilmFolderService& = delete;

        // note: The one of the backups is next to the Artemis folder and not in it, because the Workbench can delete that one whole.
        // return: The folders of MCC of this user and the ones of Artemis, nothing if Windows does not give LocalAppDataLow.
        // param appData: The Artemis folder of LOCALAPPDATA.
        static auto FindFolders(const path& appData) -> std::optional<FilmFolders>;

        // Leaves the film in the Movie folder and every film of the user in danger with a copy.
        // param film: A .mov or a .film. One MCC deleted from the Movie folder meanwhile is taken from its backup, and one it moved there from autosave from there.
        // param playing: Name of the copy MCC has open, which stays. Empty if there is none.
        // return: The name of the file in the Movie folder, or why the Theater must not be opened. Then the copy is not left there.
        auto Prepare(const FilmFolders& folders, const path& film, std::string_view playing = {}) -> std::expected<std::string, std::string>;

        // Deletes the copies Artemis made in the Movie folder. One that is in use stays for the next time.
        // param keep: Names of the copies that stay.
        // return: How many copies are left in the list.
        auto RemoveCopies(const FilmFolders& folders, std::span<const std::string> keep) const -> std::size_t;

        // return: The files that are not among the newest ones, by the date of writing or by the one of creation: what MCC reads is not known for sure.
        // param count: How many of the newest are safe.
        static auto FindInDanger(std::span<const FilmFile> files, std::size_t count) -> std::vector<path>;

        // return: The name of the copy of a film. The same file always gets the same one, and another file another one.
        static auto NameCopy(const path& film) -> std::string;

    private:
        Log& m_Log;

        // Backup of each film this process kept, by the name of the film in lower case.
        std::unordered_map<std::wstring, path> m_Backups{};

        // They throw when the disk fails, so nothing goes on with half of the work done.
        auto PrepareFilm(const FilmFolders& folders, const path& film, std::string_view playing) -> std::string;
        auto CopyFilm(const FilmFolders& folders, const path& film) const -> std::string;

        // param safeCount: How many of the newest films need no backup.
        auto KeepFilms(const FilmFolders& folders, std::size_t safeCount) -> void;
        auto KeepFilm(const FilmFolders& folders, const path& film) -> void;

        // return: The film, or where it is now if it was in a folder of MCC and is not any more. Empty if there is neither.
        auto FindFilm(const FilmFolders& folders, const path& film) const -> path;

        static auto ListFilms(const FilmFolders& folders) -> std::vector<FilmFile>;
        static auto ReadCopies(const FilmFolders& folders) -> std::vector<FilmCopy>;
        static auto WriteCopies(const FilmFolders& folders, std::span<const FilmCopy> copies) -> void;

        // return: Whether the file in Movie is one of the copies of the list.
        static auto IsCopy(const FilmFolders& folders, std::span<const FilmCopy> copies, const path& film) -> bool;
    };
}
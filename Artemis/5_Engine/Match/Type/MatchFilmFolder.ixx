export module Engine.Match.Type:FilmFolder;

import std;

// The folder of films of MCC (BOT4). When the Theater opens, and when a game closes, MCC moves the new films of its autosave folder to Movie and deletes
// the oldest ones over its limit (0x47b300).
export namespace Engine::Match::Type::FilmFolder
{
    // The same film has the second one in the autosave folder, and wherever it was copied from there. The Theater lists only the first one.
    inline constexpr std::string_view k_FilmExtension{ ".mov" };
    inline constexpr std::string_view k_AutosaveExtension{ ".film" };

    // MCC keeps 12. One less is counted as safe, so a film that arrives meanwhile pushes out nothing that is not kept.
    inline constexpr std::size_t k_SafeFilmCount{ 11 };

    // Biggest film the game opens (0x8935c), and how every film starts.
    inline constexpr std::uintmax_t k_MaxFilmSize{ 0x1F400000 };
    inline constexpr std::string_view k_FilmMagic{ "_blf" };

    // Start of the names of the copies Artemis makes. The list says which ones are its own, the name alone does not.
    inline constexpr std::string_view k_CopyPrefix{ "artemis_" };

    struct FilmFolders
    {
        // Of MCC.
        std::filesystem::path Movie{};
        std::filesystem::path Autosave{};
        // Of Artemis: the films of the user MCC is about to delete, and the list of the copies Artemis made in Movie.
        std::filesystem::path Backup{};
        std::filesystem::path List{};
    };

    // A film MCC may delete.
    struct FilmFile
    {
        std::filesystem::path Path{};
        std::filesystem::file_time_type WriteTime{};
        std::filesystem::file_time_type CreationTime{};
    };

    // A copy Artemis made in Movie.
    struct FilmCopy
    {
        std::string Name{};
        std::uintmax_t Size{ 0 };
    };
}
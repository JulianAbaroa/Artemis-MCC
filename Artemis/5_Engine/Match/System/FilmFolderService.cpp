module;

#include <Windows.h>
#include <ShlObj.h>
#include <KnownFolders.h>

module Engine.Match.System;
import :FilmFolder;

import Common.Hash.System;
import Engine.Match.Type;
import std;

namespace
{
    using Common::Hash::System::Fnv1a64;

    using Engine::Match::Type::FilmFolder::k_AutosaveExtension;
    using Engine::Match::Type::FilmFolder::k_CopyPrefix;
    using Engine::Match::Type::FilmFolder::k_FilmExtension;
    using Engine::Match::Type::FilmFolder::k_FilmMagic;
    using Engine::Match::Type::FilmFolder::k_MaxFilmSize;
    using Engine::Match::Type::FilmFolder::k_SafeFilmCount;

    using std::filesystem::copy_options;
    using std::filesystem::file_time_type;
    using std::filesystem::path;

    // Folder of the backups, next to the one of Artemis in LOCALAPPDATA, and the list inside that one.
    constexpr std::string_view k_BackupFolder{ "ArtemisFilmBackup" };
    constexpr std::string_view k_ListFile{ "film_copies.txt" };

    // End of the name of a file that is not whole yet. MCC does not list it.
    constexpr std::string_view k_PartSuffix{ ".part" };

    // Letters of the name of a film its copy keeps, and most names tried for a backup.
    constexpr std::size_t k_MaxNameLength{ 40 };
    constexpr std::size_t k_MaxBackupNames{ 1000 };

    constexpr std::size_t k_CompareSize{ 1 << 20 };

    auto HasExtension(const path& file, std::string_view extension) -> bool
    {
        const std::wstring own{ file.extension().wstring() };
        return std::ranges::equal(own, extension, [](wchar_t left, char right) { return std::towlower(left) == static_cast<wchar_t>(right); });
    }

    // return: Text of a path for a message, with '?' for what is not plain text.
    auto Describe(const path& file) -> std::string
    {
        std::string text{};
        for (const wchar_t character : file.wstring()) text += character >= L' ' && character <= L'~' ? static_cast<char>(character) : '?';
        return text;
    }

    auto ToLower(std::wstring text) -> std::wstring
    {
        for (wchar_t& character : text) character = static_cast<wchar_t>(std::towlower(character));
        return text;
    }

    auto ReadCreationTime(const path& file) -> file_time_type
    {
        WIN32_FILE_ATTRIBUTE_DATA data{};
        if (!GetFileAttributesExW(file.c_str(), GetFileExInfoStandard, &data)) throw std::runtime_error("could not read the date of " + Describe(file));

        const std::uint64_t ticks{ (static_cast<std::uint64_t>(data.ftCreationTime.dwHighDateTime) << 32) | data.ftCreationTime.dwLowDateTime };
        return file_time_type{ file_time_type::duration{ static_cast<file_time_type::rep>(ticks) } };
    }

    auto IsEqual(const path& left, const path& right) -> bool
    {
        std::ifstream first{ left, std::ios::binary };
        std::ifstream second{ right, std::ios::binary };
        if (!first || !second) return false;

        std::vector<char> firstBytes(k_CompareSize);
        std::vector<char> secondBytes(k_CompareSize);

        while (true)
        {
            first.read(firstBytes.data(), static_cast<std::streamsize>(firstBytes.size()));
            second.read(secondBytes.data(), static_cast<std::streamsize>(secondBytes.size()));
            if (first.bad() || second.bad() || first.gcount() != second.gcount()) return false;
            if (std::memcmp(firstBytes.data(), secondBytes.data(), static_cast<std::size_t>(first.gcount())) != 0) return false;
            if (first.eof() || second.eof()) return first.eof() && second.eof();
        }
    }

    // Copies a file under another name and only then gives it its own, so a file with its name is always whole.
    // param time: The date of writing of the copy.
    auto CopyWhole(const path& source, const path& target, file_time_type time) -> void
    {
        const path part{ target.wstring() + path{ k_PartSuffix }.wstring() };

        std::filesystem::copy_file(source, part, copy_options::overwrite_existing);
        // The copy of a read-only film would be one Artemis cannot delete.
        std::filesystem::permissions(part, std::filesystem::perms::owner_write, std::filesystem::perm_options::add);
        std::filesystem::last_write_time(part, time);
        if (!IsEqual(source, part)) throw std::runtime_error("the copy of " + Describe(source) + " is not equal to it");
        std::filesystem::rename(part, target);
    }
}

namespace Engine::Match::System
{
    auto FilmFolderService::FindFolders(const path& appData) -> std::optional<FilmFolders>
    {
        PWSTR folder{ nullptr };
        std::optional<FilmFolders> result{};

        if (!appData.empty() && SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, nullptr, &folder)) && folder != nullptr)
        {
            const path temporary{ path{ folder } / "MCC" / "Temporary" };
            result = FilmFolders{ .Movie = temporary / "UserContent" / "HaloReach" / "Movie", .Autosave = temporary / "HaloReach" / "autosave",
                .Backup = appData.parent_path() / k_BackupFolder, .List = appData / k_ListFile };
        }

        CoTaskMemFree(folder);
        return result;
    }

    auto FilmFolderService::Prepare(const FilmFolders& folders, const path& film, std::string_view playing) -> std::expected<std::string, std::string>
    {
        try
        {
            const path file{ film.is_absolute() ? this->FindFilm(folders, film) : path{} };
            if (file.empty()) return std::unexpected("there is no film " + Describe(film));

            // With the letters the disk has, so a name can be compared.
            return this->PrepareFilm(folders, std::filesystem::canonical(file), playing);
        }
        catch (const std::exception& exception)
        {
            return std::unexpected(std::string{ exception.what() });
        }
    }

    auto FilmFolderService::PrepareFilm(const FilmFolders& folders, const path& film, std::string_view playing) -> std::string
    {
        const bool isListed{ HasExtension(film, k_FilmExtension) };
        if (!isListed && !HasExtension(film, k_AutosaveExtension)) throw std::runtime_error(Describe(film) + " is not a .mov or .film file");
        if (!std::filesystem::is_directory(folders.Movie)) throw std::runtime_error("MCC has no folder of films (" + Describe(folders.Movie) + ")");

        std::array<char, k_FilmMagic.size()> magic{};
        std::ifstream{ film, std::ios::binary }.read(magic.data(), magic.size());
        if (std::string_view{ magic.data(), magic.size() } != k_FilmMagic) throw std::runtime_error(Describe(film) + " is not a film of Reach");
        if (std::filesystem::file_size(film) > k_MaxFilmSize) throw std::runtime_error(Describe(film) + " is bigger than what Reach opens");

        // A film that is already there is opened as it is, unless MCC would delete it first.
        const bool isInMovie{ isListed && std::filesystem::equivalent(film.parent_path(), folders.Movie) };
        const std::string ownName{ isInMovie ? Describe(film.filename()) : std::string{} };
        const std::array keep{ ownName, std::string{ playing } };
        this->RemoveCopies(folders, keep);

        std::string name{ ownName };
        const auto inDanger{ FilmFolderService::FindInDanger(FilmFolderService::ListFilms(folders), k_SafeFilmCount) };
        const auto isFilm{ [&](const path& file) { return std::filesystem::equivalent(file, film); } };

        try
        {
            if (!isInMovie || ownName.contains('?') || std::ranges::any_of(inDanger, isFilm))
            {
                // Before the copy is there, the one it will push out too: MCC may delete films at any moment.
                this->KeepFilms(folders, k_SafeFilmCount - 1);
                name = this->CopyFilm(folders, film);
            }

            this->KeepFilms(folders, k_SafeFilmCount);
        }
        catch (const std::exception&)
        {
            // MCC may open the Theater without Artemis: the copy must not push out a film that has none.
            this->RemoveCopies(folders, keep);
            throw;
        }
        return name;
    }

    auto FilmFolderService::CopyFilm(const FilmFolders& folders, const path& film) const -> std::string
    {
        const std::string name{ FilmFolderService::NameCopy(film) };
        const path target{ folders.Movie / name };
        std::vector<FilmCopy> copies{ FilmFolderService::ReadCopies(folders) };

        if (std::filesystem::exists(target))
        {
            if (!FilmFolderService::IsCopy(folders, copies, target)) throw std::runtime_error(Describe(target) + " is there and Artemis did not make it");

            std::filesystem::last_write_time(target, file_time_type::clock::now());
            return name;
        }

        // The list goes first: a copy that is not in it would never be deleted.
        std::erase_if(copies, [&](const FilmCopy& copy) { return copy.Name == name; });
        copies.push_back(FilmCopy{ .Name = name, .Size = std::filesystem::file_size(film) });
        FilmFolderService::WriteCopies(folders, copies);

        CopyWhole(film, target, file_time_type::clock::now());
        m_Log.Message("[FilmFolderService] INFO: Copied {} to the films of MCC as {}.", Describe(film), name);
        return name;
    }

    auto FilmFolderService::KeepFilms(const FilmFolders& folders, std::size_t safeCount) -> void
    {
        const std::vector<FilmCopy> copies{ FilmFolderService::ReadCopies(folders) };

        for (const path& film : FilmFolderService::FindInDanger(FilmFolderService::ListFilms(folders), safeCount))
        {
            if (!FilmFolderService::IsCopy(folders, copies, film)) this->KeepFilm(folders, film);
        }
    }

    auto FilmFolderService::FindFilm(const FilmFolders& folders, const path& film) const -> path
    {
        std::error_code error{};
        if (std::filesystem::is_regular_file(film, error)) return film;

        const bool wasInAutosave{ std::filesystem::equivalent(film.parent_path(), folders.Autosave, error) };
        if (!wasInAutosave && !std::filesystem::equivalent(film.parent_path(), folders.Movie, error)) return {};

        const path moved{ folders.Movie / (film.stem().wstring() + path{ k_FilmExtension }.wstring()) };
        if (wasInAutosave && std::filesystem::is_regular_file(moved, error)) return moved;

        for (const path& name : { film.filename(), moved.filename() })
        {
            const auto backup{ m_Backups.find(ToLower(name.wstring())) };
            if (backup != m_Backups.end() && std::filesystem::is_regular_file(backup->second, error)) return backup->second;
        }
        return {};
    }

    auto FilmFolderService::KeepFilm(const FilmFolders& folders, const path& film) -> void
    {
        std::filesystem::create_directories(folders.Backup);
        const file_time_type time{ std::filesystem::last_write_time(film) };

        for (std::size_t i = 0; i < k_MaxBackupNames; ++i)
        {
            const std::wstring number{ i == 0 ? std::wstring{} : std::format(L"_{}", i + 1) };
            const path target{ folders.Backup / (film.stem().wstring() + number + film.extension().wstring()) };

            if (!std::filesystem::exists(target))
            {
                CopyWhole(film, target, time);
                m_Backups[ToLower(film.filename().wstring())] = target;
                m_Log.Message("[FilmFolderService] INFO: MCC may delete {}, kept a copy in {}.", Describe(film), Describe(target));
                return;
            }

            // It was compared when it was made: the same name, size and date is the same film.
            if (std::filesystem::file_size(target) == std::filesystem::file_size(film) && std::filesystem::last_write_time(target) == time)
            {
                m_Backups[ToLower(film.filename().wstring())] = target;
                return;
            }
        }

        throw std::runtime_error("there is no free name to keep " + Describe(film));
    }

    auto FilmFolderService::RemoveCopies(const FilmFolders& folders, std::span<const std::string> keep) const -> std::size_t
    {
        std::vector<FilmCopy> copies{ FilmFolderService::ReadCopies(folders) };
        if (copies.empty()) return 0;

        const std::size_t count{ copies.size() };
        std::erase_if(copies, [&](const FilmCopy& copy) {
            if (std::ranges::contains(keep, copy.Name)) return false;

            const path file{ folders.Movie / copy.Name };
            std::error_code error{};
            std::filesystem::remove(path{ file.wstring() + path{ k_PartSuffix }.wstring() }, error);

            if (!std::filesystem::exists(file, error)) return true;

            // Another file with the name of a copy is not the copy. It is forgotten and stays.
            return !FilmFolderService::IsCopy(folders, std::array{ copy }, file) || std::filesystem::remove(file, error);
        });

        if (copies.size() != count) FilmFolderService::WriteCopies(folders, copies);
        return copies.size();
    }

    auto FilmFolderService::FindInDanger(std::span<const FilmFile> files, std::size_t count) -> std::vector<path>
    {
        std::vector<path> inDanger{};
        std::vector<const FilmFile*> order{};
        for (const FilmFile& file : files) order.push_back(&file);

        const auto addOldest{ [&](auto time) {
            std::ranges::sort(order, std::greater{}, time);
            for (std::size_t i = count; i < order.size(); ++i)
            {
                if (!std::ranges::contains(inDanger, order[i]->Path)) inDanger.push_back(order[i]->Path);
            }
        } };

        addOldest(&FilmFile::WriteTime);
        addOldest(&FilmFile::CreationTime);
        return inDanger;
    }

    auto FilmFolderService::NameCopy(const path& film) -> std::string
    {
        const std::u8string full{ film.lexically_normal().u8string() };
        const std::string identity{ std::format("{}|{}|{}", std::string{ full.begin(), full.end() }, std::filesystem::file_size(film),
            std::filesystem::last_write_time(film).time_since_epoch().count()) };
        const std::uint64_t hash{ Fnv1a64(std::span{ reinterpret_cast<const std::uint8_t*>(identity.data()), identity.size() }) };

        std::string stem{};
        for (const wchar_t character : film.stem().wstring())
        {
            const bool isPlain{ character <= L'~' && (std::isalnum(static_cast<int>(character)) != 0 || character == L'-' || character == L'_') };
            if (stem.size() < k_MaxNameLength) stem += isPlain ? static_cast<char>(character) : '_';
        }

        return std::format("{}{}_{:08x}{}", k_CopyPrefix, stem, static_cast<std::uint32_t>(hash ^ (hash >> 32)), k_FilmExtension);
    }

    auto FilmFolderService::ListFilms(const FilmFolders& folders) -> std::vector<FilmFile>
    {
        std::vector<FilmFile> films{};
        const auto addFolder{ [&](const path& folder, std::string_view extension) {
            for (const auto& entry : std::filesystem::directory_iterator{ folder })
            {
                if (!entry.is_regular_file() || !HasExtension(entry.path(), extension)) continue;
                films.push_back(FilmFile{ .Path = entry.path(), .WriteTime = entry.last_write_time(), .CreationTime = ReadCreationTime(entry.path()) });
            }
        } };

        addFolder(folders.Movie, k_FilmExtension);
        // The ones of the last matches go to Movie when the Theater opens, and count too.
        if (std::filesystem::exists(folders.Autosave)) addFolder(folders.Autosave, k_AutosaveExtension);
        return films;
    }

    auto FilmFolderService::ReadCopies(const FilmFolders& folders) -> std::vector<FilmCopy>
    {
        std::vector<FilmCopy> copies{};
        std::ifstream input{ folders.List };

        // One per line: the size and the name. A name with a folder in it is not one Artemis wrote.
        for (FilmCopy copy{}; input >> copy.Size >> copy.Name;)
        {
            if (copy.Name.starts_with(k_CopyPrefix) && copy.Name.find_first_of("\\/:") == std::string::npos) copies.push_back(copy);
        }
        return copies;
    }

    auto FilmFolderService::WriteCopies(const FilmFolders& folders, std::span<const FilmCopy> copies) -> void
    {
        const path part{ folders.List.wstring() + path{ k_PartSuffix }.wstring() };
        {
            std::ofstream output{ part, std::ios::trunc };
            for (const FilmCopy& copy : copies) output << copy.Size << ' ' << copy.Name << '\n';
            output.flush();
            if (!output) throw std::runtime_error("could not write " + Describe(part));
        }
        std::filesystem::rename(part, folders.List);
    }

    auto FilmFolderService::IsCopy(const FilmFolders& folders, std::span<const FilmCopy> copies, const path& film) -> bool
    {
        std::error_code error{};
        const std::uintmax_t size{ std::filesystem::file_size(film, error) };
        const std::string name{ Describe(film.filename()) };

        return !error && film.parent_path() == folders.Movie
            && std::ranges::any_of(copies, [&](const FilmCopy& copy) { return copy.Name == name && copy.Size == size; });
    }
}
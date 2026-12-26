module;

#include <Windows.h>
#include <ShlObj.h>
#include <KnownFolders.h>

module Engine.Match.System;
import :MapVariantCatalog;

import Common.Text.System;
import Blam.Layout.MapVariantFile.Type;
import std;

namespace
{
    namespace FileParse = Blam::Layout::MapVariantFile::Type::Parse;
    namespace FilmFile = Blam::Layout::MapVariantFile::Type::Film;

    using Common::Text::System::WideToUtf8;
    using Engine::Match::Type::MapVariantEntry;
    using FileParse::k_CatalogBytes;

    // Folders under the account folder that hold the map variants of Reach.
    constexpr std::string_view k_GameFolder{ "HaloReach" };
    constexpr std::string_view k_MapFolder{ "Map" };
    constexpr std::string_view k_Extension{ ".mvar" };

    // Folder of the films, under the folder of an account and under the one of the downloads of MCC, and their extensions.
    constexpr std::string_view k_FilmFolder{ "Movie" };
    constexpr std::string_view k_SavedFilmExtension{ ".film" };
    constexpr std::string_view k_DownloadedFilmExtension{ ".mov" };

    // return: The folder of MCC in LocalAppDataLow, empty if Windows does not give it.
    auto FindMccFolder() -> std::filesystem::path
    {
        PWSTR folder{ nullptr };
        std::filesystem::path result{};

        if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppDataLow, 0, nullptr, &folder)) && folder != nullptr)
        {
            result = std::filesystem::path{ folder } / "MCC";
        }

        CoTaskMemFree(folder);
        return result;
    }

    // return: The first bytes of a file, fewer if it is shorter, empty if it cannot be opened.
    auto ReadStart(const std::filesystem::path& file, std::size_t count) -> std::vector<std::byte>
    {
        std::ifstream stream{ file, std::ios::binary };
        std::vector<std::byte> bytes(count);

        if (!stream) return {};

        stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        bytes.resize(static_cast<std::size_t>(stream.gcount()));
        return bytes;
    }

    auto SortByName(std::vector<MapVariantEntry>& entries) -> void
    {
        std::ranges::sort(entries, [](const MapVariantEntry& first, const MapVariantEntry& second) {
            return std::tie(first.Name, first.Path) < std::tie(second.Name, second.Path);
            });
    }
}

namespace Engine::Match::System
{
    auto MapVariantCatalogService::List() const -> std::vector<MapVariantEntry>
    {
        const path mcc{ FindMccFolder() };
        if (mcc.empty()) return {};

        const path localFiles{ mcc / "LocalFiles" };
        std::vector<MapVariantEntry> entries{ this->ListIn(localFiles) };
        std::vector<MapVariantEntry> films{ this->ListFilmsIn(mcc / "Temporary" / "UserContent" / k_GameFolder / k_FilmFolder, {}) };

        std::error_code error{};
        for (const auto& account : std::filesystem::directory_iterator(localFiles, error))
        {
            films.append_range(this->ListFilmsIn(account.path() / k_GameFolder / k_FilmFolder, account.path().filename().string()));
        }

        SortByName(films);
        entries.append_range(std::move(films));
        return entries;
    }

    auto MapVariantCatalogService::ListFilmsIn(const path& folder, std::string_view account) const -> std::vector<MapVariantEntry>
    {
        std::vector<MapVariantEntry> entries{};
        std::error_code error{};

        for (const auto& file : std::filesystem::directory_iterator(folder, error))
        {
            const path extension{ file.path().extension() };
            if (!file.is_regular_file(error) || (extension != k_SavedFilmExtension && extension != k_DownloadedFilmExtension)) continue;

            const auto film{ FilmFile::Read(ReadStart(file.path(), FilmFile::k_FilmHeadBytes)) };

            if (!film)
            {
                m_Log.Message("[MapVariantCatalogService] INFO: Skipped {} ({}).", file.path().filename().string(), film.error());
                continue;
            }

            entries.push_back(MapVariantEntry{ .Path = file.path(), .IsFilm = true,
                .Name = film->Name.empty() ? file.path().filename().string() : WideToUtf8(film->Name), .Account = std::string{ account },
                .Modified = std::chrono::clock_cast<std::chrono::system_clock>(file.last_write_time(error)) });
        }

        SortByName(entries);
        return entries;
    }

    auto MapVariantCatalogService::ListIn(const path& localFiles) const -> std::vector<MapVariantEntry>
    {
        std::vector<MapVariantEntry> entries{};
        std::error_code error{};

        for (const auto& account : std::filesystem::directory_iterator(localFiles, error))
        {
            const path folder{ account.path() / k_GameFolder / k_MapFolder };

            for (const auto& file : std::filesystem::directory_iterator(folder, error))
            {
                if (!file.is_regular_file(error) || file.path().extension() != k_Extension) continue;

                const std::vector<std::byte> start{ ReadStart(file.path(), k_CatalogBytes) };
                const FileParse::MapVariantFileResult parsed{ FileParse::Read(start) };

                if (!parsed.IsOk())
                {
                    m_Log.Message("[MapVariantCatalogService] WARNING: Skipped {} ({}).", file.path().filename().string(), parsed.Error);
                    continue;
                }

                MapVariantEntry entry{};
                entry.Path = file.path();
                entry.Name = parsed.File.Name.empty() ? file.path().filename().string() : WideToUtf8(parsed.File.Name);
                entry.Description = WideToUtf8(parsed.File.Description);
                entry.Account = account.path().filename().string();
                entry.Modified = std::chrono::clock_cast<std::chrono::system_clock>(file.last_write_time(error));
                entries.push_back(std::move(entry));
            }
        }

        SortByName(entries);
        return entries;
    }
}
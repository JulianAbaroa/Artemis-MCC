module DevTools.Viewer.Recap.System;
import :Files;
import :Tracks;

import Common.Engine.Type;
import Common.Math.System;
import Common.Team.Type;
import Blam.Layout.MatchFile.System;
import Blam.Runtime.Player.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Common::Math::System::IsFinite;
    using Common::Team::Type::Team;
    using Blam::Layout::MatchFile::System::ReadMatch;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchReading;
    using Blam::Layout::MatchFile::Type::MatchRecording;
    using Blam::Layout::MatchFile::Type::MatchSampleIndex;
    using Blam::Runtime::Player::Type::Alive::ConnectionState;
    using DevTools::Viewer::Recap::Type::RecapFile;
    using DevTools::Viewer::Recap::Type::RecapFlagSample;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapPlayerSample;
    using DevTools::Viewer::Recap::Type::RecapSample;
    using DevTools::Viewer::Theater::Type::TheaterFilmTick;

    namespace MatchPlayerBit = Blam::Layout::MatchFile::Type::MatchPlayerBit;

    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::MatchFile::Type::k_MatchesFolderName;

    auto TeamOf(std::uint8_t team) -> Team
    {
        return team < static_cast<std::uint8_t>(Team::Neutral) ? static_cast<Team>(team) : Team::Neutral;
    }

    // return: Whether the player is in the map: alive, with a body and still in the match.
    auto IsShown(const MatchPlayerRow& row) -> bool
    {
        // note: The connection is bits: who leaves before the first spawn is 10.
        const bool isGone{ (row.Connection & std::to_underlying(ConnectionState::Disconnected)) != 0 };
        return (row.Bits & MatchPlayerBit::k_Living) == MatchPlayerBit::k_Living && !isGone && IsFinite(row.Position);
    }
}

namespace DevTools::Viewer::Recap::System
{
    auto MakeRecapMatch(const MatchRecording& recording) -> RecapMatch
    {
        std::vector<RecapSample> samples{};
        samples.reserve(recording.Samples.size());

        for (const MatchSampleIndex& index : recording.Samples)
        {
            RecapSample sample{ .Tick = index.Row.Tick };
            sample.Players.reserve(index.Row.PlayerCount);

            for (const MatchPlayerRow& row : recording.PlayersOf(index))
            {
                if (IsShown(row)) sample.Players.push_back(RecapPlayerSample{ .Slot = row.Slot, .Team = TeamOf(row.Team), .Biped = row.Biped, .Position = row.Position });
            }

            for (const MatchFlagRow& row : recording.FlagsOf(index))
            {
                sample.Flags.push_back(RecapFlagSample{ .Owner = TeamOf(row.BaseTeam), .CarrierSlot = row.CarrierSlot });
            }

            samples.push_back(std::move(sample));
        }

        RecapMatch match{ .Tracks = MakeRecapTracks(samples) };
        if (recording.Meta)
        {
            match.MapVariant = recording.Meta->MapVariant;
            match.Film = recording.Meta->Film;
        }
        if (!samples.empty())
        {
            match.FirstTick = samples.front().Tick;
            match.LastTick = samples.back().Tick;
        }

        return match;
    }

    auto ListRecapFiles(const std::filesystem::path& folder) -> std::vector<RecapFile>
    {
        std::vector<std::pair<std::filesystem::file_time_type, RecapFile>> found{};

        std::error_code error{};
        for (std::filesystem::directory_iterator it{ folder, error }, end{}; !error && it != end; it.increment(error))
        {
            std::error_code fileError{};
            if (!it->is_regular_file(fileError) || it->path().extension() != ".gmatch") continue;

            const std::filesystem::file_time_type written{ it->last_write_time(fileError) };
            const std::uintmax_t bytes{ it->file_size(fileError) };
            if (fileError) continue;

            try
            {
                const std::u8string name{ it->path().stem().u8string() };
                found.emplace_back(written, RecapFile{ .Name = std::string{ name.begin(), name.end() }, .Path = it->path(), .Bytes = bytes });
            }
            catch (const std::system_error&)
            {
                // note: A name that is not text is left out, and the others are listed.
            }
        }

        std::ranges::sort(found, std::ranges::greater{}, [](const auto& item) { return std::pair{ item.first, item.second.Path }; });

        std::vector<RecapFile> files{};
        files.reserve(found.size());
        for (auto& item : found) files.push_back(std::move(item.second));
        return files;
    }

    auto RecapReaderService::RequestList() -> void
    {
        this->Start([this]() -> std::string {
            const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
            if (storage.empty()) throw std::runtime_error{ "There is no Artemis folder in LOCALAPPDATA." };

            std::vector<RecapFile> files{ ListRecapFiles(std::filesystem::path{ storage } / k_MatchesFolderName) };
            const std::size_t count{ files.size() };
            m_RecapStore.SetFiles(std::move(files));
            return count == 0 ? std::string{ "There are no matches in the folder Matches of Artemis." } : std::format("{} match(es) in the folder.", count);
        });
    }

    auto RecapReaderService::RequestLoad(std::filesystem::path path) -> bool
    {
        const std::uint64_t starts{ m_RecapStore.GetEngineStarts() };
        return this->Start([this, path = std::move(path), starts]() -> std::string {
            this->Load(path, starts);
            return {};
        });
    }

    auto RecapReaderService::FollowTheater(const std::optional<TheaterFilmTick>& film) -> void
    {
        if (!film)
        {
            m_Followed.reset();
            // note: A reading that has not ended would put it back.
            if (m_FollowedFile.empty() || m_RecapStore.CopyStatus().IsBusy) return;

            const std::shared_ptr<const RecapMatch> left{ m_RecapStore.GetMatch() };
            if (left && left->Path == m_FollowedFile) m_RecapStore.SetMatch(nullptr, m_RecapStore.GetEngineStarts());
            m_FollowedFile.clear();
            return;
        }

        const std::pair<std::uint64_t, std::uint64_t> followed{ film->Load, m_RecapStore.GetEngineStarts() };
        if (m_Followed == followed) return;

        const std::shared_ptr<const RecapMatch> match{ m_RecapStore.GetMatch() };
        if (match && match->Path == film->MatchFile)
        {
            m_Followed = followed;
            return;
        }

        // Asked once for each load and match of the game: a file that cannot be read is not read again in every frame. Another reading is waited for.
        if (!this->RequestLoad(film->MatchFile)) return;

        m_Followed = followed;
        m_FollowedFile = film->MatchFile;
    }

    auto RecapReaderService::Start(std::function<std::string()> work) -> bool
    {
        if (!m_RecapStore.BeginRead()) return false;

        try
        {
            // note: The thread before this one gave its turn back, so it is at its end and the join of the assignment does not wait for a reading.
            m_Reader = std::jthread{ [this, work = std::move(work)]() -> void {
                std::string message{};
                bool isProblem{ false };

                // note: Nothing may leave the thread, also with no memory left, and the turn is always given back.
                try
                {
                    try
                    {
                        message = work();
                    }
                    catch (const std::exception& problem)
                    {
                        isProblem = true;
                        message = problem.what();
                        m_Log.Message("[RecapReaderService] WARNING: {}", message);
                    }
                }
                catch (...)
                {
                    isProblem = true;
                }
                m_RecapStore.EndRead(std::move(message), isProblem);
            } };
        }
        catch (const std::exception&)
        {
            m_RecapStore.EndRead("The thread that reads the matches did not start. Try again.", true);
        }

        return true;
    }

    auto RecapReaderService::Load(const std::filesystem::path& path, std::uint64_t engineStarts) -> void
    {
        std::ifstream stream{ path, std::ios::binary };
        if (!stream) throw std::runtime_error{ "The file of the match cannot be opened." };

        const MatchReading reading{ ReadMatch(stream) };
        if (!reading.Problem.empty()) throw std::runtime_error{ std::format("The match cannot be read: {}", reading.Problem) };

        RecapMatch match{ MakeRecapMatch(reading.Recording) };
        if (match.Tracks.empty()) throw std::runtime_error{ "The match has no players to draw." };

        match.Path = path;

        const auto seconds{ static_cast<std::uint32_t>(static_cast<float>(match.LastTick - match.FirstTick) / k_TicksPerSecond) };
        match.Summary = std::format("{}, {}:{:02}, {} players{}", match.MapVariant.empty() ? "Map without a name" : match.MapVariant.c_str(), seconds / 60, seconds % 60,
            match.Tracks.size(), reading.CutReason.empty() ? "" : ". The file is cut: what was before the cut is loaded");

        const std::string summary{ match.Summary };
        if (!m_RecapStore.SetMatch(std::make_shared<const RecapMatch>(std::move(match)), engineStarts)) throw std::runtime_error{ "Another match or film started while it was read. Load it again." };

        m_Log.Message("[RecapReaderService] INFO: Match loaded for the recap: {}.", summary);
    }
}
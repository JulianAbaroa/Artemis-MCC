module;

#include <windows.h>

module Engine.Match.System;
import :FilmProbe;

import Engine.Base.Film.Type;
import Engine.Base.Host.Type;
import std;

namespace
{
    using Engine::Base::Film::Type::k_FilmScaleRva;
    using Engine::Base::Film::Type::k_FilmScaleSourceRva;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Match::Type::LobbyProbe::ProbeSnapshot;
    using Engine::Match::Type::LobbyProbe::ProbeState;

    using Engine::Match::Type::FilmProbe::k_ClosingUiState;
    using Engine::Match::Type::FilmProbe::k_ContentGameCount;
    using Engine::Match::Type::FilmProbe::k_ContentItemOffset;
    using Engine::Match::Type::FilmProbe::k_ContentKindCount;
    using Engine::Match::Type::FilmProbe::k_ContentListsOffset;
    using Engine::Match::Type::FilmProbe::k_ContentListSize;
    using Engine::Match::Type::FilmProbe::k_ContentManagerRva;
    using Engine::Match::Type::FilmProbe::k_ContentNextOffset;
    using Engine::Match::Type::FilmProbe::k_EndCodeRva;
    using Engine::Match::Type::FilmProbe::k_EndReasonSize;
    using Engine::Match::Type::FilmProbe::k_FilmContentKind;
    using Engine::Match::Type::FilmProbe::k_FilmErrorCodeRva;
    using Engine::Match::Type::FilmProbe::k_FilmFrameRva;
    using Engine::Match::Type::FilmProbe::k_FilmGameMode;
    using Engine::Match::Type::FilmProbe::k_FilmHasErrorRva;
    using Engine::Match::Type::FilmProbe::k_FilmIdOffset;
    using Engine::Match::Type::FilmProbe::k_FilmIdSize;
    using Engine::Match::Type::FilmProbe::k_FilmIsCorruptOffset;
    using Engine::Match::Type::FilmProbe::k_FilmIsLeavingRva;
    using Engine::Match::Type::FilmProbe::k_FilmJumpIndexRva;
    using Engine::Match::Type::FilmProbe::k_FilmKindOffset;
    using Engine::Match::Type::FilmProbe::k_FilmMinVersionRva;
    using Engine::Match::Type::FilmProbe::k_FilmPathOffset;
    using Engine::Match::Type::FilmProbe::k_FilmProbeSwitchFile;
    using Engine::Match::Type::FilmProbe::k_FilmReaderRva;
    using Engine::Match::Type::FilmProbe::k_FilmReadRva;
    using Engine::Match::Type::FilmProbe::k_FilmRequiredRva;
    using Engine::Match::Type::FilmProbe::k_FilmSecondsOffset;
    using Engine::Match::Type::FilmProbe::k_FilmSeekFrameRva;
    using Engine::Match::Type::LobbyOpen::k_ActivePhase;
    using Engine::Match::Type::LobbyOpen::k_GameConfigurationRva;
    using Engine::Match::Type::FilmProbe::k_GameModeOffset;
    using Engine::Match::Type::FilmProbe::k_HasEndedRva;
    using Engine::Match::Type::FilmProbe::k_InGameLoaderPhase;
    using Engine::Match::Type::FilmProbe::k_InGameUiState;
    using Engine::Match::Type::FilmProbe::k_IsLeaveSentRva;
    using Engine::Match::Type::FilmProbe::k_LaunchPathOffset;
    using Engine::Match::Type::FilmProbe::k_LoaderPhaseOffset;
    using Engine::Match::Type::FilmProbe::k_LoaderRva;
    using Engine::Match::Type::FilmProbe::k_LoaderTargetOffset;
    using Engine::Match::Type::FilmProbe::k_LocalProviderOffset;
    using Engine::Match::Type::FilmProbe::k_MaxProbeFilms;
    using Engine::Match::Type::FilmProbe::k_MaxProbePath;
    using Engine::Match::Type::FilmProbe::k_ReachBuildTimestamp;
    using Engine::Match::Type::FilmProbe::k_ReturnSettleTime;
    using Engine::Match::Type::FilmProbe::k_StringLengthOffset;
    using Engine::Match::Type::FilmProbe::k_StringTextOffset;
    using Engine::Match::Type::FilmProbe::k_TheatreFilmIdOffset;
    using Engine::Match::Type::FilmProbe::k_TheatreHasFilmsOffset;
    using Engine::Match::Type::FilmProbe::k_TheatreScreenName;
    using Engine::Match::Type::FilmProbe::k_TheatreStepOffset;

    using std::chrono::milliseconds;

    // return: The speed with one decimal, so a ramp gives few different values. 0 only when it is 0 or not a number.
    auto RoundScale(float scale) -> float
    {
        if (!std::isfinite(scale) || scale == 0.0f) return 0.0f;

        // A very slow film is not a paused one.
        const float rounded{ std::round(scale * 10.0f) / 10.0f };
        return rounded != 0.0f ? rounded : std::copysign(0.1f, scale);
    }

    // Replaces what is not plain text, so a wrong read cannot break the log.
    auto CleanText(std::string text) -> std::string
    {
        std::ranges::replace_if(text, [](char character) { return character < ' ' || character > '~'; }, '?');
        return text;
    }
}

namespace Engine::Match::System
{
    auto FilmProbeService::IsRequested() const -> bool
    {
        return m_LobbyProbeService.HasSwitchFile(k_FilmProbeSwitchFile);
    }

    auto FilmProbeService::IsExpectedReach(std::uintptr_t reachBase) const -> bool
    {
        return m_LobbyProbeService.ReadBuildTimestamp(reachBase) == k_ReachBuildTimestamp;
    }

    auto FilmProbeService::ReadLoaderPhase(std::uintptr_t moduleBase) const -> std::int32_t
    {
        const auto loader{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_LoaderRva) };
        return loader != 0 ? m_MemoryReaderService.Read<std::int32_t>(loader, k_LoaderPhaseOffset) : 0;
    }

    auto FilmProbeService::ReadSnapshot(std::uintptr_t moduleBase, std::uintptr_t reachBase, std::uintptr_t theatre) const
        -> FilmProbeSnapshot
    {
        // Without the getter of MCC, which this probe does not call, the sessions stay unknown.
        const ProbeSnapshot menus{ m_LobbyProbeService.ReadSnapshot(moduleBase, nullptr) };

        FilmProbeSnapshot snapshot{};
        snapshot.Current = menus.Current;
        snapshot.Pending = menus.Pending;
        snapshot.Lifecycle = menus.Lifecycle;
        snapshot.SquadState = menus.SquadState;

        snapshot.LoaderPhase = this->ReadLoaderPhase(moduleBase);
        if (const auto loader{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_LoaderRva) }; loader != 0)
        {
            snapshot.LoaderTarget = m_MemoryReaderService.Read<std::int32_t>(loader, k_LoaderTargetOffset);
        }

        if (const auto configuration{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_GameConfigurationRva) }; configuration != 0)
        {
            snapshot.GameMode = m_MemoryReaderService.Read<std::int32_t>(configuration, k_GameModeOffset);
        }

        snapshot.EndCode = m_MemoryReaderService.Read<std::int32_t>(moduleBase, k_EndCodeRva);
        snapshot.HasEnded = m_MemoryReaderService.Read<std::uint8_t>(moduleBase, k_HasEndedRva);
        snapshot.IsLeaveSent = m_MemoryReaderService.Read<std::uint8_t>(moduleBase, k_IsLeaveSentRva);

        if (theatre != 0)
        {
            snapshot.TheatreStep = m_MemoryReaderService.Read<std::int32_t>(theatre, k_TheatreStepOffset);
            snapshot.TheatreHasFilms = m_MemoryReaderService.Read<std::uint8_t>(theatre, k_TheatreHasFilmsOffset);
            snapshot.TheatreFilm = this->ReadChosenFilm(theatre);
        }

        if (reachBase != 0)
        {
            const FilmProgress progress{ this->ReadProgress(reachBase) };
            snapshot.Reader = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmReaderRva);
            snapshot.IsRead = progress.Read == progress.Required ? 1 : 0;
            snapshot.Scale = RoundScale(progress.Scale);
            snapshot.ScaleSource = m_MemoryReaderService.Read<std::uint8_t>(reachBase, k_FilmScaleSourceRva);
            snapshot.IsLeaving = m_MemoryReaderService.Read<std::uint8_t>(reachBase, k_FilmIsLeavingRva);
            snapshot.SeekFrame = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmSeekFrameRva);
            snapshot.JumpIndex = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmJumpIndexRva);
            snapshot.HasError = m_MemoryReaderService.Read<std::uint8_t>(reachBase, k_FilmHasErrorRva);
            snapshot.ErrorCode = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmErrorCodeRva);
            snapshot.MinVersion = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmMinVersionRva);
        }

        return snapshot;
    }

    auto FilmProbeService::ReadProgress(std::uintptr_t reachBase) const -> FilmProgress
    {
        return FilmProgress{ .Frame = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmFrameRva),
            .Read = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmReadRva),
            .Required = m_MemoryReaderService.Read<std::int32_t>(reachBase, k_FilmRequiredRva),
            .Scale = m_MemoryReaderService.Read<float>(reachBase, k_FilmScaleRva) };
    }

    auto FilmProbeService::ReadCurrentProgress() const -> std::optional<FilmProgress>
    {
        const auto reachBase{ reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(k_GameModuleName)) };
        if (reachBase == 0 || !this->IsExpectedReach(reachBase)) return std::nullopt;
        return this->ReadProgress(reachBase);
    }

    auto FilmProbeService::ReadFilms(std::uintptr_t moduleBase) const -> std::vector<ProbeFilm>
    {
        std::vector<ProbeFilm> films{};

        const auto manager{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_ContentManagerRva) };
        const auto provider{ manager != 0 ? m_MemoryReaderService.Read<std::uintptr_t>(manager, k_LocalProviderOffset) : 0 };
        if (provider == 0) return films;

        for (std::size_t game = 0; game < k_ContentGameCount; ++game)
        {
            const std::size_t list{ k_FilmContentKind + game * k_ContentKindCount };
            const std::uintptr_t head{ provider + k_ContentListsOffset + list * k_ContentListSize };

            // A read that fails gives 0 and ends the list, and the count ends one that never comes back to its head.
            auto node{ m_MemoryReaderService.Read<std::uintptr_t>(head, k_ContentNextOffset) };
            for (std::size_t i = 0; i < k_MaxProbeFilms && node != 0 && node != head; ++i)
            {
                if (const auto item{ m_MemoryReaderService.Read<std::uintptr_t>(node, k_ContentItemOffset) }; item != 0)
                {
                    films.push_back(ProbeFilm{ .Game = game,
                        .Id = { .Bytes = m_MemoryReaderService.ReadArray<std::uint8_t, k_FilmIdSize>(item, k_FilmIdOffset) },
                        .Path = this->ReadString(item + k_FilmPathOffset),
                        .IsCorrupt = m_MemoryReaderService.Read<std::uint8_t>(item, k_FilmIsCorruptOffset),
                        .Kind = m_MemoryReaderService.Read<std::int32_t>(item, k_FilmKindOffset),
                        .Seconds = m_MemoryReaderService.Read<std::int32_t>(item, k_FilmSecondsOffset) });
                }

                node = m_MemoryReaderService.Read<std::uintptr_t>(node, k_ContentNextOffset);
            }
        }

        return films;
    }

    auto FilmProbeService::ReadChosenFilm(std::uintptr_t theatre) const -> FilmId
    {
        return FilmId{ .Bytes = m_MemoryReaderService.ReadArray<std::uint8_t, k_FilmIdSize>(theatre, k_TheatreFilmIdOffset) };
    }

    auto FilmProbeService::ReadLaunchPath(std::uintptr_t moduleBase) const -> std::string
    {
        const auto configuration{ m_MemoryReaderService.Read<std::uintptr_t>(moduleBase, k_GameConfigurationRva) };
        return configuration != 0 ? this->ReadString(configuration + k_LaunchPathOffset) : std::string{};
    }

    auto FilmProbeService::ReadEndReason(const char* reason) const -> std::string
    {
        if (reason == nullptr) return {};

        const auto characters{ m_MemoryReaderService.ReadArray<char, k_EndReasonSize>(reinterpret_cast<std::uintptr_t>(reason), 0) };
        return CleanText(std::string{ characters.begin(), std::ranges::find(characters, '\0') });
    }

    auto FilmProbeService::FindTheatre(std::span<const ProbeScreen> screens) -> std::uintptr_t
    {
        const auto theatre{ std::ranges::find(screens, k_TheatreScreenName, &ProbeScreen::Name) };
        return theatre != screens.end() ? theatre->Address : 0;
    }

    auto FilmProbeService::FollowReturn(FilmReturn& state, const FilmProbeSnapshot& snapshot, milliseconds now) -> bool
    {
        if (snapshot.LoaderPhase != 0)
        {
            // In the game the mode is the one of the game. While it loads it may still be the one of the last game, and while it closes MCC may
            // have cleared it.
            const bool wasFilm{ state.IsRunning && state.IsFilm && snapshot.LoaderPhase != k_InGameLoaderPhase };
            const bool isFilm{ snapshot.GameMode == k_FilmGameMode || wasFilm };
            state = FilmReturn{ .IsRunning = true, .IsFilm = isFilm };
            return false;
        }

        if (state.IsRunning) state = FilmReturn{ .IsWaiting = state.IsFilm, .EndTime = now, .UiTime = now };
        if (!state.IsWaiting) return false;

        const ProbeState& ui{ snapshot.Current };
        const bool isOpen{ ui.Phase == k_ActivePhase && snapshot.Pending.Id == 0 && ui.Id != k_ClosingUiState && ui.Id != k_InGameUiState };

        if (!isOpen || ui != state.Ui)
        {
            state.Ui = isOpen ? ui : ProbeState{};
            state.UiTime = now;
            return false;
        }

        if (now - state.UiTime < k_ReturnSettleTime) return false;

        state.IsWaiting = false;
        return true;
    }

    auto FilmProbeService::ListFields(const FilmProbeSnapshot& snapshot) -> std::vector<ProbeField>
    {
        return {
            { "ui", LobbyProbeService::FormatState(snapshot.Current) },
            { "ui pending", LobbyProbeService::FormatState(snapshot.Pending) },
            { "lifecycle", std::to_string(snapshot.Lifecycle) },
            { "squad state", std::to_string(snapshot.SquadState) },
            { "loader", std::to_string(snapshot.LoaderPhase) },
            { "loader target", std::to_string(snapshot.LoaderTarget) },
            { "game mode", std::to_string(snapshot.GameMode) },
            { "end code", std::to_string(snapshot.EndCode) },
            { "ended", std::to_string(snapshot.HasEnded) },
            { "leave sent", std::to_string(snapshot.IsLeaveSent) },
            { "theatre step", std::to_string(snapshot.TheatreStep) },
            { "theatre has films", std::to_string(snapshot.TheatreHasFilms) },
            { "theatre film", FilmProbeService::FormatId(snapshot.TheatreFilm) },
            { "reader", std::to_string(snapshot.Reader) },
            { "read whole", std::to_string(snapshot.IsRead) },
            { "scale", std::format("{:.1f}", snapshot.Scale) },
            { "scale source", std::to_string(snapshot.ScaleSource) },
            { "leaving", std::to_string(snapshot.IsLeaving) },
            { "seek", std::to_string(snapshot.SeekFrame) },
            { "jump", std::to_string(snapshot.JumpIndex) },
            { "film error", std::to_string(snapshot.HasError) },
            { "film error code", std::to_string(snapshot.ErrorCode) },
            { "min version", std::to_string(snapshot.MinVersion) },
        };
    }

    auto FilmProbeService::FormatId(const FilmId& id) -> std::string
    {
        std::string text{};
        for (const std::uint8_t value : id.Bytes) text += std::format("{:02X}", value);
        return text;
    }

    auto FilmProbeService::DescribeFilm(const ProbeFilm& film) -> std::string
    {
        return std::format("film of game {}: id {}, corrupt {}, kind {}, {} s, path \"{}\"", film.Game, FilmProbeService::FormatId(film.Id),
            film.IsCorrupt, film.Kind, film.Seconds, film.Path);
    }

    auto FilmProbeService::ReadString(std::uintptr_t address) const -> std::string
    {
        const auto length{ m_MemoryReaderService.Read<std::uint32_t>(address, k_StringLengthOffset) };
        const auto characters{ m_MemoryReaderService.Read<std::uintptr_t>(address, k_StringTextOffset) };
        if (characters == 0 || length == 0) return {};

        std::string text((std::min)(length, k_MaxProbePath), '\0');
        if (!m_MemoryReaderService.ReadRaw(characters, text.data(), text.size())) return {};

        return CleanText(std::move(text));
    }
}
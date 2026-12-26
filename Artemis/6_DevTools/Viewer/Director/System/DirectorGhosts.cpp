module DevTools.Viewer.Director.System;
import :Ghosts;
import :Tracks;

import Common.Hash.System;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.System;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using Common::Hash::System::Fnv1a64;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using Blam::Runtime::Theater::Type::Run::RunLocation;
    using Blam::Runtime::Theater::Type::Run::RunScope;
    using DevTools::Viewer::Theater::System::IsUpdateShown;
    using DevTools::Viewer::Theater::System::RunSecondsAt;
    using DevTools::Viewer::Theater::Type::TheaterControls;
    using DevTools::Viewer::Theater::Type::TheaterLibrary;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::GhostChoice;
    using DevTools::Viewer::Director::Type::GhostPhase;
    using DevTools::Viewer::Director::Type::GhostPick;
    using DevTools::Viewer::Director::Type::GhostScope;
    using DevTools::Viewer::Director::Type::GhostStart;
    using DevTools::Viewer::Director::Type::GhostStatus;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::SubjectKey;

    using DevTools::Viewer::Director::Type::k_GhostEndSeconds;

    // return: Whether the run a came before b in the training.
    auto IsEarlier(const IndexEntry& a, const IndexEntry& b) -> bool
    {
        return std::tie(a.Update, a.Episode) < std::tie(b.Update, b.Episode);
    }

    auto IsBetter(const IndexEntry& a, const IndexEntry& b) -> bool
    {
        if (a.Return != b.Return) return a.Return > b.Return;

        return IsEarlier(a, b);
    }

    // return: The place of the run in the draw of the seed. It depends on nothing but both, so it is the same in any load and on any machine.
    auto LotOf(std::uint32_t seed, const IndexEntry& run) -> std::uint64_t
    {
        const std::array<std::uint32_t, 5> words{ seed, run.Pid, run.MatchId, run.TickStart, run.Player };
        std::array<std::uint8_t, sizeof(words)> bytes{};
        std::memcpy(bytes.data(), words.data(), bytes.size());

        // note: The hash of runs that differ only in their last bytes stays close in its high bits, which are the ones that order them, so it is mixed once more.
        std::uint64_t lot{ Fnv1a64(bytes) };
        lot = (lot ^ (lot >> 33)) * 0xFF51AFD7ED558CCDull;
        lot = (lot ^ (lot >> 33)) * 0xC4CEB9FE1A85EC53ull;
        return lot ^ (lot >> 33);
    }
}

namespace DevTools::Viewer::Director::System
{
    auto GhostPickName(GhostPick pick) -> std::string_view
    {
        switch (pick)
        {
        case GhostPick::Turn: return "turn";
        case GhostPick::Best: return "best";
        case GhostPick::First: return "first";
        case GhostPick::Random: return "random";
        case GhostPick::Fastest: return "fastest";
        }

        return "turn";
    }

    auto IsGhostChoiceValid(ShotKind kind, const GhostChoice& choice) -> bool
    {
        if (choice == GhostChoice{}) return true;

        return kind == ShotKind::Follow && choice.Pick <= GhostPick::Fastest && (choice.Updates.Last == 0 || choice.Updates.First <= choice.Updates.Last);
    }

    auto FitGhostChoice(const GhostChoice& choice) -> GhostChoice
    {
        GhostChoice fitted{ choice };
        if (fitted.Pick != GhostPick::Random) fitted.Seed = 0;
        if (fitted.Updates.Last != 0) fitted.Updates.Last = (std::max)(fitted.Updates.First, fitted.Updates.Last);
        return fitted;
    }

    auto IsGhostChosen(const Shot& shot) -> bool
    {
        return shot.Kind == ShotKind::Follow && shot.Ghost.Pick != GhostPick::Turn;
    }

    auto GhostStartSeconds(const TheaterLibrary& runs, std::size_t run, bool isRealTime) -> double
    {
        return isRealTime && run < runs.Summary.Runs.size() ? runs.Summary.Runs[run].StartSeconds : 0.0;
    }

    auto GhostEndSeconds(const TheaterLibrary& runs, std::size_t run, bool isRealTime) -> double
    {
        return GhostStartSeconds(runs, run, isRealTime) + (run < runs.Summary.Runs.size() ? runs.Summary.Runs[run].Seconds : 0.0);
    }

    auto StartOfGhost(const TheaterLibrary& runs, std::size_t run, const Shot& shot, const GhostScope& scope) -> GhostStart
    {
        const double first{ GhostStartSeconds(runs, run, scope.IsRealTime) };
        const double last{ GhostEndSeconds(runs, run, scope.IsRealTime) - k_GhostEndSeconds };
        const double wanted{ shot.Mark.StartSeconds ? first + *shot.Mark.StartSeconds : scope.Seconds };
        const bool isInside{ wanted >= first && (wanted <= last || wanted == first) };
        return GhostStart{ .Seconds = isInside ? wanted : first, .IsMoved = !isInside };
    }

    auto DoesShotNeedFlags(const Shot& shot) -> bool
    {
        return shot.Kind == ShotKind::Follow && (shot.FollowSubjectRole != FollowRole::Agent || (shot.FollowSecond && *shot.FollowSecond != FollowRole::Agent));
    }

    auto GhostScopeOf(const Shot& shot, const TheaterControls& panel, double clockSeconds, std::uint32_t mapId) -> GhostScope
    {
        if (!shot.Mark.StartSeconds) return GhostScope{ .Seconds = clockSeconds, .IsRealTime = panel.IsRealTime, .Updates = panel.Updates, .MapId = mapId };

        return GhostScope{ .Seconds = *shot.Mark.StartSeconds, .IsRealTime = shot.Mark.IsRealTime, .Updates = shot.Mark.Updates.value_or(panel.Updates), .MapId = mapId };
    }

    auto FindGhost(const TheaterLibrary& runs, const SubjectKey& key) -> std::optional<std::size_t>
    {
        const auto run{ std::ranges::find(runs.Runs, key, [](const RunLocation& each) { return GhostSubject(each.Entry); }) };
        if (run == runs.Runs.end()) return std::nullopt;

        return static_cast<std::size_t>(run - runs.Runs.begin());
    }

    auto GhostSecondsAt(const TheaterLibrary& runs, std::size_t run, double clockSeconds, bool isRealTime) -> std::optional<double>
    {
        return RunSecondsAt(clockSeconds, run < runs.Summary.Runs.size() ? runs.Summary.Runs[run].StartSeconds : 0.0, isRealTime);
    }

    auto CanPickGhost(const TheaterLibrary& runs, std::size_t run, const GhostChoice& choice, const GhostScope& scope) -> bool
    {
        // note: What is of nobody in a film has no body to follow.
        if (run >= runs.Runs.size() || runs.Runs[run].Scope == RunScope::FilmWorld) return false;

        const std::uint32_t mapId{ runs.Runs[run].MapId };
        if (scope.MapId != 0 && mapId != 0 && mapId != scope.MapId) return false;

        const IndexEntry& entry{ runs.Runs[run].Entry };
        if (!IsUpdateShown(scope.Updates, entry.Update) || !IsUpdateShown(choice.Updates, entry.Update)) return false;
        if (choice.Pick == GhostPick::Best) return std::isfinite(entry.Return);
        if (choice.Pick == GhostPick::First) return entry.Captured;
        if (choice.Pick == GhostPick::Fastest) return entry.Captured && entry.TickEnd > entry.TickStart;
        if (choice.Pick == GhostPick::Random) return true;

        const std::optional<double> seconds{ GhostSecondsAt(runs, run, scope.Seconds, scope.IsRealTime) };
        return seconds && run < runs.Summary.Runs.size() && *seconds < runs.Summary.Runs[run].Seconds;
    }

    auto PickGhost(const TheaterLibrary& runs, const GhostChoice& choice, const GhostScope& scope, const SubjectKey& last) -> std::optional<std::size_t>
    {
        const std::size_t count{ runs.Runs.size() };
        if (choice.Pick == GhostPick::Turn)
        {
            const std::optional<std::size_t> before{ FindGhost(runs, last) };
            const std::size_t first{ before ? *before + 1 : 0 };
            for (std::size_t offset{ 0 }; offset < count; ++offset)
            {
                const std::size_t run{ (first + offset) % count };
                if (CanPickGhost(runs, run, choice, scope)) return run;
            }
            return std::nullopt;
        }

        const auto isBefore{ [&choice](const IndexEntry& a, const IndexEntry& b)
        {
            if (choice.Pick == GhostPick::Best) return IsBetter(a, b);
            if (choice.Pick == GhostPick::Fastest && a.TickEnd - a.TickStart != b.TickEnd - b.TickStart) return a.TickEnd - a.TickStart < b.TickEnd - b.TickStart;
            return IsEarlier(a, b);
        } };

        std::optional<std::size_t> picked{};
        if (choice.Pick == GhostPick::Random)
        {
            std::uint64_t lowest{ 0 };
            for (std::size_t run{ 0 }; run < count; ++run)
            {
                if (!CanPickGhost(runs, run, choice, scope)) continue;

                const std::uint64_t lot{ LotOf(choice.Seed, runs.Runs[run].Entry) };
                if (picked && lot >= lowest) continue;

                lowest = lot;
                picked = run;
            }
            return picked;
        }

        for (std::size_t run{ 0 }; run < count; ++run)
        {
            if (CanPickGhost(runs, run, choice, scope) && (!picked || isBefore(runs.Runs[run].Entry, runs.Runs[*picked].Entry))) picked = run;
        }
        return picked;
    }

    auto DescribeGhost(const GhostStatus& ghost) -> std::string
    {
        std::string text{ std::format("ghost of episode {}, update {}, return {:.2f}", ghost.Episode, ghost.Update, ghost.Return) };
        switch (ghost.Phase)
        {
        case GhostPhase::Reading: text += ": reading its run"; break;
        case GhostPhase::Unreadable: text += ": its run cannot be read"; break;
        case GhostPhase::NotStarted: text += ": its run has not started at this second of the theater"; break;
        case GhostPhase::Ended: text += ": its run is over at this second of the theater"; break;
        case GhostPhase::NoBody: text += ": it has no body now"; break;
        case GhostPhase::Playing: break;
        }

        if (ghost.IsStartMoved) text += ". It is over before the start of the shot, which goes from the start of the run";
        if (ghost.IsFlagUnknown) text += ". The recording does not say which flag is its own, so the shot does not go to any";
        return text;
    }
}
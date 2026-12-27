module DevTools.Viewer.Recap.System;
import :Story;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Common.Semantic.Type;
import Common.Team.Type;
import Blam.Layout.MatchFile.Type;
import Blam.Runtime.Player.Type;
import DevTools.Viewer.Recap.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Common::Math::System::Distance;
    using Common::Math::System::IsFinite;
    using Common::Semantic::Type::Event;
    using Common::Semantic::Type::FlagState;
    using Common::Team::Type::Team;
    using Blam::Layout::MatchFile::Type::MatchEventRow;
    using Blam::Layout::MatchFile::Type::MatchFlagRow;
    using Blam::Layout::MatchFile::Type::MatchPlayerRow;
    using Blam::Layout::MatchFile::Type::MatchRecording;
    using Blam::Layout::MatchFile::Type::MatchSampleIndex;
    using Blam::Runtime::Player::Type::Alive::ConnectionState;
    using DevTools::Viewer::Recap::System::IsInMap;
    using DevTools::Viewer::Recap::System::TeamOfRow;
    using DevTools::Viewer::Recap::Type::RecapDeath;
    using DevTools::Viewer::Recap::Type::RecapFlagPoint;
    using DevTools::Viewer::Recap::Type::RecapFlagTrack;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapPlay;
    using DevTools::Viewer::Recap::Type::RecapRoute;
    using DevTools::Viewer::Recap::Type::RecapRoutePoint;
    using DevTools::Viewer::Recap::Type::RecapScore;

    namespace MatchPlayerBit = Blam::Layout::MatchFile::Type::MatchPlayerBit;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using DevTools::Viewer::Recap::Type::k_CaptureSeconds;
    using DevTools::Viewer::Recap::Type::k_CaptureWorth;
    using DevTools::Viewer::Recap::Type::k_IdleDistance;
    using DevTools::Viewer::Recap::Type::k_IdleFraction;
    using DevTools::Viewer::Recap::Type::k_IdleLeastSeconds;
    using DevTools::Viewer::Recap::Type::k_MaxPlays;
    using DevTools::Viewer::Recap::Type::k_PlayFlagLeadSeconds;
    using DevTools::Viewer::Recap::Type::k_PlayFromEndSeconds;
    using DevTools::Viewer::Recap::Type::k_PlayFromStartSeconds;
    using DevTools::Viewer::Recap::Type::k_PlayGapSeconds;
    using DevTools::Viewer::Recap::Type::k_PlaySeconds;
    using DevTools::Viewer::Recap::Type::k_PlayStreakLeadSeconds;
    using DevTools::Viewer::Recap::Type::k_RecapTeams;
    using DevTools::Viewer::Recap::Type::k_RouteCutDistance;
    using DevTools::Viewer::Recap::Type::k_RouteLeastSamples;
    using DevTools::Viewer::Recap::Type::k_RunWorthPerUnit;
    using DevTools::Viewer::Recap::Type::k_StreakLeastKills;
    using DevTools::Viewer::Recap::Type::k_StreakSeconds;
    using DevTools::Viewer::Recap::Type::k_StreakWorthPerKill;

    // Every slot a row can say.
    constexpr std::size_t k_Slots{ 256 };

    // Who a player is at a sample: nobody (Neutral) once it left.
    struct Presence
    {
        Team Side{ Team::Neutral };
        // Its biped while it lives, k_NoHandle otherwise.
        std::uint32_t Biped{ k_NoHandle };
        Vec3 Position{};
    };

    // The players of a sample, by slot.
    struct Presences : std::array<Presence, k_Slots>
    {
    };

    // A kill or a capture and the team of who did it.
    struct Feat
    {
        std::uint32_t Tick{};
        std::uint8_t Slot{ k_NoSlot };
        Team Side{ Team::Neutral };
    };

    // A death with the player, which the match does not keep.
    struct Loss
    {
        RecapDeath Death{};
        std::uint8_t Slot{ k_NoSlot };
    };

    // How many seconds a player of a team was seen in, and in how many it moved.
    struct Motion
    {
        std::size_t Seconds{};
        std::size_t Moved{};
    };

    // A play that may be chosen.
    struct Candidate
    {
        float Worth{};
        double Start{};
        std::string Label{};
    };

    auto SecondsOf(std::uint32_t tick) -> double
    {
        return static_cast<double>(tick) / static_cast<double>(k_TicksPerSecond);
    }

    // return: The place of the team in the scoreboard, none for one it does not count.
    auto ColumnOf(Team team) -> std::optional<std::size_t>
    {
        const auto column{ static_cast<std::size_t>(std::to_underlying(team)) };
        return column < k_RecapTeams ? std::optional{ column } : std::nullopt;
    }

    auto NameOf(Team team) -> std::string_view
    {
        switch (team)
        {
        case Team::Red: return "Red";
        case Team::Blue: return "Blue";
        case Team::Green: return "Green";
        case Team::Orange: return "Orange";
        case Team::Purple: return "Purple";
        case Team::Gold: return "Gold";
        case Team::Brown: return "Brown";
        case Team::Pink: return "Pink";
        case Team::Neutral:
        default: return "Neutral";
        }
    }

    auto PresencesOf(const MatchRecording& recording, const MatchSampleIndex& sample) -> Presences
    {
        Presences presences{};
        for (const MatchPlayerRow& row : recording.PlayersOf(sample))
        {
            if ((row.Connection & std::to_underlying(ConnectionState::Disconnected)) != 0) continue;

            Presence& presence{ presences[row.Slot] };
            presence.Side = TeamOfRow(row.Team);
            if (!IsInMap(row)) continue;

            presence.Biped = row.Biped;
            presence.Position = row.Position;
        }

        return presences;
    }

    // Counts whether each player moved since a second before.
    auto CountMotion(std::map<std::pair<std::uint8_t, Team>, Motion>& motions, const Presences& before, const Presences& now) -> void
    {
        for (std::size_t slot{ 0 }; slot < k_NoSlot; ++slot)
        {
            const Presence& from{ before[slot] };
            const Presence& to{ now[slot] };
            if (from.Biped == k_NoHandle || from.Biped != to.Biped || from.Side != to.Side) continue;

            Motion& motion{ motions[{ static_cast<std::uint8_t>(slot), from.Side }] };
            ++motion.Seconds;
            if (Distance(from.Position, to.Position) > k_IdleDistance) ++motion.Moved;
        }
    }

    auto IsAway(const std::map<std::pair<std::uint8_t, Team>, Motion>& motions, std::uint8_t slot, Team team) -> bool
    {
        const auto found{ motions.find({ slot, team }) };
        if (found == motions.end() || found->second.Seconds < k_IdleLeastSeconds) return false;

        return static_cast<float>(found->second.Moved) < static_cast<float>(found->second.Seconds) * (1.0f - k_IdleFraction);
    }

    // return: The captures of the flag of the owner between the two ticks, none without one.
    auto CaptureIn(const std::vector<Feat>& captures, Team owner, std::uint32_t first, std::uint32_t last) -> std::optional<std::uint32_t>
    {
        const std::uint32_t end{ last + static_cast<std::uint32_t>(k_CaptureSeconds * k_TicksPerSecond) };
        const auto found{ std::ranges::find_if(captures, [owner, first, end](const Feat& capture)
            { return capture.Tick >= first && capture.Tick <= end && capture.Side != owner && capture.Side != Team::Neutral; }) };
        return found != captures.end() ? std::optional{ found->Tick } : std::nullopt;
    }

    // Adds the route of the points of a flag that was away of its stand, when somebody carried it long enough.
    auto AppendRoute(RecapMatch& match, const RecapFlagTrack& flag, std::span<const RecapFlagPoint> away, const std::vector<Feat>& captures, const std::map<std::uint32_t, Team>& carriers) -> void
    {
        RecapRoute route{ .FirstTick = away.front().Tick };
        const RecapFlagPoint* last{ nullptr };
        std::size_t carried{ 0 };

        for (const RecapFlagPoint& point : away)
        {
            if (point.State != FlagState::Carried)
            {
                last = nullptr;
                continue;
            }

            route.Points.push_back(RecapRoutePoint{ .Position = point.Position, .IsJoined = last != nullptr && Distance(last->Position, point.Position) <= k_RouteCutDistance });
            route.LastTick = point.Tick;
            last = &point;
            ++carried;

            const float distance{ Distance(point.Position, flag.Stand) };
            if (carried > 1 && distance <= route.Distance) continue;

            route.Distance = distance;
            route.FarthestTick = point.Tick;
            if (const auto side{ carriers.find(point.Tick) }; side != carriers.end()) route.Team = side->second;
        }

        if (carried <= k_RouteLeastSamples) return;

        route.CaptureTick = CaptureIn(captures, flag.Owner, route.FirstTick, route.LastTick);
        match.Routes.push_back(std::move(route));
    }

    auto AddRoutes(RecapMatch& match, const std::vector<Feat>& captures, const std::map<std::pair<Team, std::uint32_t>, Team>& carriers) -> void
    {
        for (const RecapFlagTrack& flag : match.Flags)
        {
            std::map<std::uint32_t, Team> sides{};
            for (const auto& [key, side] : carriers)
            {
                if (key.first == flag.Owner) sides.emplace(key.second, side);
            }

            const std::span<const RecapFlagPoint> points{ flag.Points };
            std::size_t first{ 0 };
            for (std::size_t i{ 0 }; i <= points.size(); ++i)
            {
                if (i < points.size() && points[i].State != FlagState::Home) continue;

                if (i > first) AppendRoute(match, flag, points.subspan(first, i - first), captures, sides);
                first = i + 1;
            }
        }

        std::ranges::stable_sort(match.Routes, {}, &RecapRoute::LastTick);
    }

    // return: What a streak of that many kills is called.
    auto StreakLabel(std::size_t kills) -> std::string
    {
        if (kills == 3) return "Triple kill";
        if (kills == 4) return "Quad kill";
        return std::format("{} kills", kills);
    }

    auto AddPlays(RecapMatch& match, const std::vector<Feat>& kills) -> void
    {
        std::vector<Candidate> candidates{};
        for (const RecapRoute& route : match.Routes)
        {
            if (route.Team == Team::Neutral) continue;

            const double end{ SecondsOf(route.CaptureTick ? route.LastTick : route.FarthestTick) };
            candidates.push_back(Candidate{ .Worth = route.CaptureTick ? k_CaptureWorth : route.Distance * k_RunWorthPerUnit, .Start = end - k_PlayFlagLeadSeconds,
                .Label = std::format("{} {}", NameOf(route.Team), route.CaptureTick ? "captures" : "flag run") });
        }

        for (std::size_t i{ 0 }; i < kills.size(); ++i)
        {
            const double start{ SecondsOf(kills[i].Tick) };
            std::size_t streak{ 0 };
            for (std::size_t other{ i }; other < kills.size() && SecondsOf(kills[other].Tick) - start < k_StreakSeconds; ++other)
            {
                if (kills[other].Slot == kills[i].Slot) ++streak;
            }

            if (streak >= k_StreakLeastKills)
            {
                candidates.push_back(Candidate{ .Worth = static_cast<float>(streak) * k_StreakWorthPerKill, .Start = start - k_PlayStreakLeadSeconds, .Label = StreakLabel(streak) });
            }
        }

        std::ranges::stable_sort(candidates, std::ranges::greater{}, &Candidate::Worth);

        const double first{ SecondsOf(match.FirstTick) + k_PlayFromStartSeconds };
        const double last{ SecondsOf(match.LastTick) - k_PlayFromEndSeconds };
        std::vector<Candidate> chosen{};
        for (Candidate& candidate : candidates)
        {
            if (chosen.size() == k_MaxPlays) break;
            if (candidate.Start <= first || candidate.Start >= last) continue;

            const bool isNear{ std::ranges::any_of(chosen, [&candidate](const Candidate& other) { return std::abs(other.Start - candidate.Start) <= k_PlayGapSeconds; }) };
            if (!isNear) chosen.push_back(std::move(candidate));
        }

        std::ranges::sort(chosen, {}, &Candidate::Start);
        for (Candidate& play : chosen)
        {
            const auto tick{ static_cast<std::uint32_t>(std::llround(play.Start * k_TicksPerSecond)) };
            match.Plays.push_back(RecapPlay{ .FirstTick = tick, .LastTick = (std::min)(tick + static_cast<std::uint32_t>(k_PlaySeconds * k_TicksPerSecond), match.LastTick),
                .Label = std::move(play.Label) });
        }
    }

    // Adds a row of the scoreboard each time a number of it changes.
    auto AddScores(RecapMatch& match, const MatchRecording& recording, const std::vector<Feat>& kills, const std::vector<Loss>& losses, const std::map<std::pair<std::uint8_t, Team>, Motion>& motions) -> void
    {
        std::size_t kill{ 0 };
        std::size_t loss{ 0 };
        RecapScore score{};

        for (const MatchSampleIndex& sample : recording.Samples)
        {
            RecapScore next{ score };
            next.Tick = sample.Row.Tick;
            for (std::size_t team{ 0 }; team < k_RecapTeams; ++team) next.Points[team] = sample.Row.Score[team];

            for (; kill < kills.size() && kills[kill].Tick <= sample.Row.Tick; ++kill)
            {
                if (const auto column{ ColumnOf(kills[kill].Side) }; column && !IsAway(motions, kills[kill].Slot, kills[kill].Side)) ++next.Kills[*column];
            }

            for (; loss < losses.size() && losses[loss].Death.Tick <= sample.Row.Tick; ++loss)
            {
                const RecapDeath& death{ losses[loss].Death };
                if (const auto column{ ColumnOf(death.Team) }; column && !IsAway(motions, losses[loss].Slot, death.Team)) ++next.Deaths[*column];
            }

            const bool isSame{ next.Points == score.Points && next.Kills == score.Kills && next.Deaths == score.Deaths };
            if (isSame && !match.Scores.empty()) continue;

            match.Scores.push_back(next);
            score = next;
        }
    }
}

namespace DevTools::Viewer::Recap::System
{
    auto IsInMap(const MatchPlayerRow& row) -> bool
    {
        // note: The connection is bits: who leaves before the first spawn is 10.
        const bool isGone{ (row.Connection & std::to_underlying(ConnectionState::Disconnected)) != 0 };
        return (row.Bits & MatchPlayerBit::k_Living) == MatchPlayerBit::k_Living && !isGone && IsFinite(row.Position);
    }

    auto TeamOfRow(std::uint8_t team) -> Team
    {
        return team < static_cast<std::uint8_t>(Team::Neutral) ? static_cast<Team>(team) : Team::Neutral;
    }

    auto AddRecapStory(RecapMatch& match, const MatchRecording& recording) -> void
    {
        if (recording.Samples.empty()) return;

        std::vector<const MatchEventRow*> events{};
        for (const MatchEventRow& event : recording.Events)
        {
            const auto kind{ static_cast<Event>(event.Kind) };
            if (kind == Event::Kill || kind == Event::FlagCaptured) events.push_back(&event);
        }
        std::ranges::stable_sort(events, {}, [](const MatchEventRow* event) { return event->Tick; });

        std::vector<Feat> kills{};
        std::vector<Feat> captures{};
        std::vector<Loss> losses{};
        std::map<std::pair<std::uint8_t, Team>, Motion> motions{};
        std::map<Team, RecapFlagTrack> flags{};
        // The team of who has each flag at each tick.
        std::map<std::pair<Team, std::uint32_t>, Team> carriers{};

        Presences before{};
        Presences secondBefore{};
        std::uint32_t secondTick{ recording.Samples.front().Row.Tick };
        std::uint32_t last{};
        std::size_t next{ 0 };

        for (std::size_t i{ 0 }; i < recording.Samples.size(); ++i)
        {
            const MatchSampleIndex& sample{ recording.Samples[i] };
            const std::uint32_t tick{ sample.Row.Tick };
            // As in the tracks: a tick that repeats or goes back is left out.
            if (i > 0 && tick <= last) continue;
            last = tick;

            const Presences now{ PresencesOf(recording, sample) };

            // The team of who did something is the one it had just before: the first sample from then on may already be of another life.
            for (; next < events.size() && events[next]->Tick <= tick; ++next)
            {
                const MatchEventRow& event{ *events[next] };
                const Presences& then{ i == 0 ? now : before };
                const Feat feat{ .Tick = event.Tick, .Slot = event.CauseSlot, .Side = then[event.CauseSlot].Side };

                if (static_cast<Event>(event.Kind) == Event::FlagCaptured) captures.push_back(feat);
                else if (feat.Side != Team::Neutral && then[event.EffectSlot].Side != feat.Side) kills.push_back(feat);
            }

            for (std::size_t slot{ 0 }; slot < k_NoSlot; ++slot)
            {
                const Presence& was{ before[slot] };
                if (was.Biped == k_NoHandle || now[slot].Side != was.Side || now[slot].Biped == was.Biped) continue;

                losses.push_back(Loss{ .Death = { .Tick = tick, .Position = was.Position, .Team = was.Side }, .Slot = static_cast<std::uint8_t>(slot) });
            }

            if (i == 0) secondBefore = now;
            else if (tick - secondTick >= static_cast<std::uint32_t>(k_TicksPerSecond))
            {
                CountMotion(motions, secondBefore, now);
                secondBefore = now;
                secondTick = tick;
            }

            for (const MatchFlagRow& row : recording.FlagsOf(sample))
            {
                const Team owner{ TeamOfRow(row.BaseTeam) };
                if (owner == Team::Neutral || !IsFinite(row.Position) || !IsFinite(row.Stand)) continue;

                RecapFlagTrack& flag{ flags[owner] };
                flag.Owner = owner;
                flag.Stand = row.Stand;
                flag.Points.push_back(RecapFlagPoint{ .Tick = tick, .State = static_cast<FlagState>(row.State), .CarrierSlot = row.CarrierSlot, .Position = row.Position });
                if (row.CarrierSlot != k_NoSlot) carriers[{ owner, tick }] = now[row.CarrierSlot].Side;
            }

            before = now;
        }

        for (auto& [owner, flag] : flags) match.Flags.push_back(std::move(flag));
        for (const Loss& loss : losses) match.Deaths.push_back(loss.Death);

        AddRoutes(match, captures, carriers);
        AddScores(match, recording, kills, losses, motions);
        AddPlays(match, kills);
    }

    auto ScoreAt(const RecapMatch& match, std::uint32_t tick) -> RecapScore
    {
        const auto after{ std::ranges::upper_bound(match.Scores, tick, {}, &RecapScore::Tick) };
        return after == match.Scores.begin() ? RecapScore{} : *std::prev(after);
    }

    auto PlayAt(const RecapMatch& match, std::uint32_t tick) -> const RecapPlay*
    {
        const auto found{ std::ranges::find_if(match.Plays, [tick](const RecapPlay& play) { return tick >= play.FirstTick && tick < play.LastTick; }) };
        return found != match.Plays.end() ? &*found : nullptr;
    }
}
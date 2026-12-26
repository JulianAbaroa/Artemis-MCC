module DevTools.Viewer.Recap.System;
import :Tracks;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.MatchFile.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Common::Math::System::Distance;
    using DevTools::Viewer::Recap::Type::RecapDot;
    using DevTools::Viewer::Recap::Type::RecapFlagSample;
    using DevTools::Viewer::Recap::Type::RecapFrame;
    using DevTools::Viewer::Recap::Type::RecapMatch;
    using DevTools::Viewer::Recap::Type::RecapPlayerSample;
    using DevTools::Viewer::Recap::Type::RecapPoint;
    using DevTools::Viewer::Recap::Type::RecapSample;
    using DevTools::Viewer::Recap::Type::RecapTrack;
    using DevTools::Viewer::Recap::Type::RecapTrail;
    using DevTools::Viewer::Recap::Type::TrailPoint;

    using Common::Engine::Type::k_TicksPerSecond;
    using Blam::Layout::MatchFile::Type::k_MatchSampleEveryTicks;
    using Blam::Layout::MatchFile::Type::k_NoSlot;
    using DevTools::Viewer::Recap::Type::k_JumpNeighborFactor;
    using DevTools::Viewer::Recap::Type::k_JumpSpeed;
    using DevTools::Viewer::Recap::Type::k_MaxGapDistance;
    using DevTools::Viewer::Recap::Type::k_MaxGapTicks;
    using DevTools::Viewer::Recap::Type::k_TeleportSpeed;

    auto Lerp(const Vec3& a, const Vec3& b, float fraction) -> Vec3
    {
        return Vec3{ a.X + (b.X - a.X) * fraction, a.Y + (b.Y - a.Y) * fraction, a.Z + (b.Z - a.Z) * fraction };
    }

    // return: Whether two points in a row may be the same life with nothing missing between them.
    auto IsSameLife(const RecapPoint& before, const RecapPoint& after) -> bool
    {
        return before.Biped == after.Biped && after.Tick - before.Tick <= k_MaxGapTicks;
    }

    // return: World units per second from the point before to the one at the index, 0 when they are not of the same life.
    auto SpeedInto(const std::vector<RecapPoint>& points, std::size_t index) -> float
    {
        if (index == 0 || index >= points.size() || !IsSameLife(points[index - 1], points[index])) return 0.0f;

        const float seconds{ static_cast<float>(points[index].Tick - points[index - 1].Tick) / k_TicksPerSecond };
        return Distance(points[index - 1].Position, points[index].Position) / seconds;
    }

    auto MarkCuts(std::vector<RecapPoint>& points) -> void
    {
        for (std::size_t i{ 1 }; i < points.size(); ++i)
        {
            if (!IsSameLife(points[i - 1], points[i])) continue;

            const float speed{ SpeedInto(points, i) };
            const float neighbor{ (std::max)(SpeedInto(points, i - 1), SpeedInto(points, i + 1)) };
            const bool isJump{ speed > k_JumpSpeed && neighbor < speed * k_JumpNeighborFactor };

            const bool isFarGap{ points[i].Tick - points[i - 1].Tick > k_MatchSampleEveryTicks && Distance(points[i - 1].Position, points[i].Position) > k_MaxGapDistance };

            points[i].IsJoined = speed <= k_TeleportSpeed && !isJump && !isFarGap;
        }
    }

    // return: The place between two points of the way at the tick.
    auto PositionAt(const RecapPoint& before, const RecapPoint& after, double tick) -> Vec3
    {
        const double span{ static_cast<double>(after.Tick - before.Tick) };
        return Lerp(before.Position, after.Position, static_cast<float>((tick - static_cast<double>(before.Tick)) / span));
    }

    // Adds the trails of a track, one per piece without a cut and per way to be drawn.
    // param next: The first point after the tick.
    auto AppendTrails(std::vector<RecapTrail>& out, const std::vector<RecapPoint>& points, std::size_t next, std::uint32_t tick, float trailTicks) -> void
    {
        const double end{ static_cast<double>(tick) };
        const double start{ end - static_cast<double>(trailTicks) };

        const auto strengthAt = [end, trailTicks](double at) -> float
        {
            return std::clamp(1.0f - static_cast<float>(end - at) / trailTicks, 0.0f, 1.0f);
        };

        std::size_t first{ next };
        while (first > 0 && static_cast<double>(points[first - 1].Tick) > start) --first;

        // note: The step the trail starts in and the one the tick is in are drawn in part, so the trail moves with every tick and not with every sample.
        RecapTrail trail{};
        const auto flush = [&out, &trail]() -> void
        {
            if (trail.Points.size() > 1) out.push_back(std::move(trail));
            trail = RecapTrail{};
        };

        for (std::size_t i{ (std::max)(first, std::size_t{ 1 }) }; i <= next && i < points.size(); ++i)
        {
            const RecapPoint& before{ points[i - 1] };
            const RecapPoint& after{ points[i] };

            if (!after.IsJoined)
            {
                flush();
                continue;
            }

            const double from{ (std::max)(static_cast<double>(before.Tick), start) };
            const double to{ (std::min)(static_cast<double>(after.Tick), end) };
            if (to <= from) continue;

            const bool isCarrier{ before.Flag.has_value() };
            if (trail.Points.empty() || trail.IsCarrier != isCarrier || trail.Team != before.Team)
            {
                flush();
                trail.Team = before.Team;
                trail.IsCarrier = isCarrier;
                trail.Points.push_back(TrailPoint{ .Position = PositionAt(before, after, from), .Strength = strengthAt(from) });
            }

            trail.Points.push_back(TrailPoint{ .Position = PositionAt(before, after, to), .Strength = strengthAt(to) });
        }

        flush();
    }
}

namespace DevTools::Viewer::Recap::System
{
    auto MakeRecapTracks(std::span<const RecapSample> samples) -> std::vector<RecapTrack>
    {
        std::map<std::uint8_t, std::vector<RecapPoint>> bySlot{};
        std::optional<std::uint32_t> last{};

        for (const RecapSample& sample : samples)
        {
            if (last && sample.Tick <= *last) continue;
            last = sample.Tick;

            for (const RecapPlayerSample& player : sample.Players)
            {
                if (player.Slot == k_NoSlot) continue;

                RecapPoint point{ .Tick = sample.Tick, .Position = player.Position, .Biped = player.Biped, .Team = player.Team };

                const auto carried{ std::ranges::find(sample.Flags, player.Slot, &RecapFlagSample::CarrierSlot) };
                if (carried != sample.Flags.end()) point.Flag = carried->Owner;

                bySlot[player.Slot].push_back(point);
            }
        }

        std::vector<RecapTrack> tracks{};
        tracks.reserve(bySlot.size());

        for (auto& [slot, points] : bySlot)
        {
            MarkCuts(points);
            tracks.push_back(RecapTrack{ .Slot = slot, .Points = std::move(points) });
        }

        return tracks;
    }

    auto MakeRecapFrame(const RecapMatch& match, std::uint32_t tick, float trailTicks) -> RecapFrame
    {
        RecapFrame frame{};

        for (const RecapTrack& track : match.Tracks)
        {
            const std::vector<RecapPoint>& points{ track.Points };
            const auto after{ std::ranges::upper_bound(points, tick, {}, &RecapPoint::Tick) };
            const std::size_t next{ static_cast<std::size_t>(after - points.begin()) };
            if (next == 0) continue;

            const RecapPoint& before{ points[next - 1] };
            const bool isMoving{ next < points.size() && points[next].IsJoined };

            // note: With nothing to join it to, the last point of a life or of a side of a teleport holds until the sample after it.
            if (isMoving || tick - before.Tick < k_MatchSampleEveryTicks)
            {
                frame.Dots.push_back(RecapDot{ .Slot = track.Slot,
                    .Position = isMoving ? PositionAt(before, points[next], static_cast<double>(tick)) : before.Position,
                    .Team = before.Team, .Flag = before.Flag });
            }

            if (trailTicks > 0.0f) AppendTrails(frame.Trails, points, next, tick, trailTicks);
        }

        return frame;
    }
}
module DevTools.Viewer.Director.System;
import :Tracks;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    namespace VecMath = Common::Math::System;

    using Common::Math::Type::Vec3;
    using Blam::Layout::Pose::Type::PoseBlock;
    using Blam::Layout::Pose::Type::PoseBlockFrame;
    using Blam::Layout::Pose::Type::PoseBlockObject;
    using Blam::Layout::Pose::Type::PoseRole;
    using Blam::Runtime::Theater::Type::Index::IndexEntry;
    using DevTools::Viewer::Director::Type::FollowObject;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::FollowSubject;
    using DevTools::Viewer::Director::Type::HeadNode;
    using DevTools::Viewer::Director::Type::HeadNodeMap;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectSource;
    using DevTools::Viewer::Director::Type::SubjectTrack;
    using DevTools::Viewer::Director::Type::TrackFlag;
    using DevTools::Viewer::Director::Type::TrackSample;

    using DevTools::Viewer::Director::System::LookFrom;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Common::Math::Type::k_WorldUp;
    using Blam::Runtime::Theater::Type::Run::k_MaxGapTicks;
    using Blam::Runtime::Theater::Type::Run::k_TeleportStepPerTick;
    using DevTools::Viewer::Director::Type::k_FollowMotionMinSpeed;
    using DevTools::Viewer::Director::Type::k_MinUpright;
    using DevTools::Viewer::Director::Type::k_TrackTeams;

    // The most a flag at rest moves between two samples, in world units: it settles by thousandths for half a second, and the first step of its fall is 0.015.
    constexpr float k_RestStep{ 0.005f };

    constexpr float k_MinLength{ 1e-4f };

    // The most of the distance to the stand of the others that a ghost may be from its own when it is born.
    constexpr float k_BornNearness{ 0.5f };

    auto PositionOf(const PoseBlockObject& object, std::size_t node) -> Vec3
    {
        using Blam::Layout::Pose::System::DequantizePosition;

        const std::array<std::int32_t, 3>& steps{ object.Positions[node] };
        return Vec3{ DequantizePosition(steps[0]), DequantizePosition(steps[1]), DequantizePosition(steps[2]) };
    }

    // return: A direction of a node in the world.
    auto DirectionOf(const PoseBlockObject& object, std::size_t node, const Vec3& inNode) -> Vec3
    {
        const std::array<float, 9> rows{ Blam::Layout::Pose::System::DequantizeRotation(object.Rotations[node]) };
        return Vec3{ (rows[0] * inNode.X) + (rows[3] * inNode.Y) + (rows[6] * inNode.Z), (rows[1] * inNode.X) + (rows[4] * inNode.Y) + (rows[7] * inNode.Z),
            (rows[2] * inNode.X) + (rows[5] * inNode.Y) + (rows[8] * inNode.Z) };
    }

    // return: Whether something went from one place to the other in these ticks without a jump.
    auto IsNear(const Vec3& from, const Vec3& to, std::uint32_t ticks) -> bool
    {
        return ticks > 0 && ticks <= k_MaxGapTicks && VecMath::Distance(from, to) <= k_TeleportStepPerTick * static_cast<float>(ticks);
    }

    // return: The velocity between two places, in world units per second.
    auto VelocityOf(const Vec3& from, const Vec3& to, std::uint32_t ticks) -> Vec3
    {
        return VecMath::Scale(VecMath::Subtract(to, from), k_TicksPerSecond / static_cast<float>(ticks));
    }

    auto Blend(const Vec3& from, const Vec3& to, float fraction) -> Vec3
    {
        return VecMath::Add(from, VecMath::Scale(VecMath::Subtract(to, from), fraction));
    }

    auto SampleOf(const PoseBlockFrame& frame, SubjectTrack& track, const HeadNodeMap& heads) -> TrackSample
    {
        TrackSample sample{ .GameTick = frame.GameTick };
        std::array<std::uint32_t, k_TrackTeams> carriers{};
        carriers.fill(k_NoHandle);

        for (const PoseBlockObject& object : frame.Objects)
        {
            if (object.Positions.empty()) continue;

            if (object.Role == PoseRole::Biped && object.OwnerPlayer == track.Key.Player)
            {
                track.Team = object.Team;
                sample.Biped = object.Handle;
                sample.Root = PositionOf(object, 0);
                sample.Eye = sample.Root;

                const auto head{ heads.find(object.DefinitionIndex) };
                if (head == heads.end() || head->second.Node >= object.Positions.size()) continue;

                sample.Eye = PositionOf(object, head->second.Node);
                sample.Look = VecMath::Normalize(DirectionOf(object, head->second.Node, head->second.Look), Vec3{});

                const std::optional<std::size_t>& heading{ head->second.Heading };
                if (!heading || *heading >= object.Rotations.size()) continue;

                sample.Look = LookFrom(sample.Look, DirectionOf(object, *heading, Vec3{ 1.0f, 0.0f, 0.0f }), DirectionOf(object, *heading, k_WorldUp));
            }
            else if (object.Role == PoseRole::World && object.Team < k_TrackTeams)
            {
                // note: While the engine makes a flag again there may be two of a team in a frame: the one somebody carries is the one in play.
                TrackFlag& flag{ sample.Flags[object.Team] };
                const bool isCarried{ object.ParentHandle != k_NoHandle };
                if (flag.IsThere && !isCarried) continue;

                flag = TrackFlag{ .Position = PositionOf(object, 0), .Handle = object.Handle, .IsThere = true, .IsCarried = isCarried };
                carriers[object.Team] = object.ParentHandle;
            }
        }

        // Nobody carries the flag of its own team, so whoever carries one says whose both are.
        if (track.OwnFlag || sample.Biped == k_NoHandle || track.Team >= k_TrackTeams) return sample;

        for (const PoseBlockObject& object : frame.Objects)
        {
            if (object.Role != PoseRole::Biped || object.Team >= k_TrackTeams) continue;

            const auto carried{ std::ranges::find(carriers, object.Handle) };
            if (carried == carriers.end()) continue;

            const std::size_t flag{ static_cast<std::size_t>(carried - carriers.begin()) };
            track.OwnFlag = object.Team == track.Team ? k_TrackTeams - 1 - flag : flag;
        }

        return sample;
    }

    // The bodies of the track: their velocity and the look of the ones whose head is not known.
    auto FinishBodies(SubjectTrack& track) -> void
    {
        Vec3 lastLook{ 1.0f, 0.0f, 0.0f };

        for (std::size_t index{ 0 }; index < track.Samples.size(); ++index)
        {
            TrackSample& sample{ track.Samples[index] };
            if (sample.Biped == k_NoHandle) continue;

            if (index > 0)
            {
                const TrackSample& before{ track.Samples[index - 1] };
                const std::uint32_t ticks{ sample.GameTick - before.GameTick };
                if (before.Biped == sample.Biped && IsNear(before.Root, sample.Root, ticks)) sample.Velocity = VelocityOf(before.Root, sample.Root, ticks);
            }

            if (!(VecMath::Length(sample.Look) > k_MinLength))
            {
                const Vec3 flat{ sample.Velocity.X, sample.Velocity.Y, 0.0f };
                sample.Look = VecMath::Length(flat) > k_FollowMotionMinSpeed ? VecMath::Normalize(flat, lastLook) : lastLook;
            }
            lastLook = sample.Look;
        }
    }

    // return: Where a flag stands, from the samples as they were recorded, nothing when it is never seen there.
    auto FindStand(const SubjectTrack& track, std::size_t team) -> std::optional<Vec3>
    {
        std::optional<Vec3> stand{};
        bool isResting{ false };
        bool isHome{ false };
        const TrackFlag* before{ nullptr };

        for (const TrackSample& sample : track.Samples)
        {
            const TrackFlag& flag{ sample.Flags[team] };
            if (!flag.IsThere) continue;

            // A new handle is a flag the engine just made, and it makes it at its stand.
            const bool isNew{ !before || before->Handle != flag.Handle };
            if (isResting && (flag.IsCarried || isNew)) return stand;

            isHome = !flag.IsCarried && (isHome || isNew);
            if (isHome)
            {
                const bool isStill{ !isNew && !before->IsCarried && VecMath::Distance(before->Position, flag.Position) <= k_RestStep };
                if (isStill || !isResting) stand = flag.Position;
                isResting = isResting || isStill;
            }
            before = &flag;
        }

        return stand;
    }

    // return: The flag of a ghost in a run where nobody carried any: the one whose stand it is born next to, nothing when it is not seen at its start or it is not
    // clearly nearer to one of them (a run that begins in the middle of a round).
    // note: In 1146 matches of 9 trainings the own stand was at less than 0.3 of the distance to the other one, and this said the same as the carriers in all but one
    // of the 895 with a carrier, a run whose round began again with the sides changed. There the carriers are right.
    auto FindOwnFlag(const SubjectTrack& track) -> std::optional<std::size_t>
    {
        const auto first{ std::ranges::find_if(track.Samples, [](const TrackSample& sample) { return sample.Biped != k_NoHandle; }) };
        if (first == track.Samples.end() || first->GameTick - track.Key.TickStart > k_MaxGapTicks || !track.Stands[0] || !track.Stands[1]) return std::nullopt;

        const std::array<float, k_TrackTeams> far{ VecMath::Distance(first->Root, *track.Stands[0]), VecMath::Distance(first->Root, *track.Stands[1]) };
        const std::size_t near{ far[0] < far[1] ? std::size_t{ 0 } : std::size_t{ 1 } };
        if (!(far[near] < far[k_TrackTeams - 1 - near] * k_BornNearness)) return std::nullopt;
        return near;
    }

    // The flag of a team: its velocity while it is carried and its last place while it is missing.
    auto FinishFlag(SubjectTrack& track, std::size_t team) -> void
    {
        std::optional<std::size_t> last{};

        for (std::size_t index{ 0 }; index < track.Samples.size(); ++index)
        {
            TrackSample& sample{ track.Samples[index] };
            TrackFlag& flag{ sample.Flags[team] };

            if (!last)
            {
                if (flag.IsThere) last = index;
                continue;
            }

            const TrackFlag& before{ track.Samples[*last].Flags[team] };
            const std::uint32_t ticks{ sample.GameTick - track.Samples[*last].GameTick };

            if (!flag.IsThere)
            {
                if (ticks <= k_MaxGapTicks) flag = TrackFlag{ .Position = before.Position, .Handle = before.Handle, .IsThere = true };
                continue;
            }

            if (flag.IsCarried && before.Handle == flag.Handle && IsNear(before.Position, flag.Position, ticks))
            {
                flag.Velocity = VelocityOf(before.Position, flag.Position, ticks);
            }
            last = index;
        }
    }
}

namespace DevTools::Viewer::Director::System
{
    auto GhostSubject(const IndexEntry& entry) -> SubjectKey
    {
        return SubjectKey{ .Source = SubjectSource::Ghost, .Player = entry.Player, .Pid = entry.Pid, .MatchId = entry.MatchId, .TickStart = entry.TickStart };
    }

    auto MakeTrack(const IndexEntry& entry) -> SubjectTrack
    {
        return SubjectTrack{ .Key = GhostSubject(entry), .TickEnd = entry.TickEnd };
    }

    auto LookFrom(const Vec3& head, const Vec3& headingForward, const Vec3& headingUp) -> Vec3
    {
        const Vec3 flat{ headingForward.X, headingForward.Y, 0.0f };
        if (headingUp.Z < k_MinUpright || !(VecMath::Length(flat) > k_MinLength)) return head;

        const float up{ std::clamp(head.Z, -1.0f, 1.0f) };
        const Vec3 level{ VecMath::Scale(VecMath::Normalize(flat, Vec3{}), std::sqrt(1.0f - (up * up))) };
        return Vec3{ level.X, level.Y, up };
    }

    auto AddBlock(SubjectTrack& track, const PoseBlock& block, const HeadNodeMap& heads) -> void
    {
        for (const PoseBlockFrame& frame : block.Frames)
        {
            if (frame.MatchId != track.Key.MatchId || frame.GameTick < track.Key.TickStart || frame.GameTick > track.TickEnd) continue;
            if (!track.Samples.empty() && frame.GameTick <= track.Samples.back().GameTick) continue;

            track.Samples.push_back(SampleOf(frame, track, heads));
        }
    }

    auto FinishTrack(SubjectTrack& track) -> void
    {
        FinishBodies(track);

        for (std::size_t team{ 0 }; team < k_TrackTeams; ++team)
        {
            track.Stands[team] = FindStand(track, team);
            FinishFlag(track, team);
        }
        if (!track.OwnFlag) track.OwnFlag = FindOwnFlag(track);
    }

    auto FirstBodySeconds(const SubjectTrack& track, double seconds) -> std::optional<double>
    {
        if (SubjectAt(track, seconds)) return seconds;

        // note: A little after the sample, so the sum back to its tick does not fall before it.
        const auto secondsOf{ [&track](const TrackSample& sample)
        {
            return (static_cast<double>(sample.GameTick) - static_cast<double>(track.Key.TickStart)) / static_cast<double>(k_TicksPerSecond) + 1e-6;
        } };
        const auto isSeen{ [&](const TrackSample& sample) { return sample.Biped != k_NoHandle && SubjectAt(track, secondsOf(sample)).has_value(); } };

        const auto after{ std::ranges::find_if(track.Samples, [&](const TrackSample& sample) { return secondsOf(sample) > seconds && isSeen(sample); }) };
        const auto found{ after != track.Samples.end() ? after : std::ranges::find_if(track.Samples, isSeen) };
        return found != track.Samples.end() ? std::optional<double>{ secondsOf(*found) } : std::nullopt;
    }

    auto SubjectAt(const SubjectTrack& track, double seconds) -> std::optional<FollowSubject>
    {
        if (!(seconds >= 0.0) || track.Samples.empty()) return std::nullopt;

        const double tick{ static_cast<double>(track.Key.TickStart) + (seconds * static_cast<double>(k_TicksPerSecond)) };
        if (tick > static_cast<double>(track.TickEnd)) return std::nullopt;

        const auto after{ std::ranges::upper_bound(track.Samples, tick, {}, [](const TrackSample& sample) { return static_cast<double>(sample.GameTick); }) };

        // note: The recorder samples from its own start, so a run may begin a tick before its first sample.
        const TrackSample& from{ after == track.Samples.begin() ? *after : *std::prev(after) };
        if (std::abs(tick - static_cast<double>(from.GameTick)) > static_cast<double>(k_MaxGapTicks) || from.Biped == k_NoHandle) return std::nullopt;

        const TrackSample* const to{ after != track.Samples.begin() && after != track.Samples.end() ? &*after : nullptr };
        const std::uint32_t ticks{ to ? to->GameTick - from.GameTick : 0 };
        const float fraction{ to ? static_cast<float>((tick - static_cast<double>(from.GameTick)) / static_cast<double>(ticks)) : 0.0f };

        FollowSubject subject{ .Key = track.Key, .Eye = from.Eye, .Aim = from.Look, .Velocity = from.Velocity };
        if (to && to->Biped == from.Biped && IsNear(from.Root, to->Root, ticks))
        {
            subject.Eye = Blend(from.Eye, to->Eye, fraction);
            subject.Aim = VecMath::Normalize(Blend(from.Look, to->Look, fraction), from.Look);
            subject.Velocity = Blend(from.Velocity, to->Velocity, fraction);
        }

        // note: With two teams the enemy is the other one. Without knowing its side a ghost has no objectives.
        if (!track.OwnFlag) return subject;

        const auto flagOf{ [&](std::size_t team) -> std::optional<FollowObject>
        {
            const TrackFlag& flag{ from.Flags[team] };
            if (!flag.IsThere) return std::nullopt;

            FollowObject object{ .Position = flag.Position, .Velocity = flag.Velocity };
            if (!to) return object;

            const TrackFlag& next{ to->Flags[team] };
            if (next.IsThere && next.Handle == flag.Handle && IsNear(flag.Position, next.Position, ticks))
            {
                object.Position = Blend(flag.Position, next.Position, fraction);
                object.Velocity = Blend(flag.Velocity, next.Velocity, fraction);
            }
            return object;
        } };
        const auto standOf{ [&track](std::size_t team) -> std::optional<FollowObject>
        {
            if (!track.Stands[team]) return std::nullopt;

            return FollowObject{ .Position = *track.Stands[team] };
        } };
        const auto place{ [&subject](FollowRole role) -> std::optional<FollowObject>& { return subject.Objects[static_cast<std::size_t>(role) - 1]; } };

        const std::size_t own{ *track.OwnFlag };
        const std::size_t enemy{ k_TrackTeams - 1 - own };
        place(FollowRole::OwnFlag) = flagOf(own);
        place(FollowRole::EnemyFlag) = flagOf(enemy);
        place(FollowRole::OwnStand) = standOf(own);
        place(FollowRole::EnemyStand) = standOf(enemy);
        return subject;
    }
}
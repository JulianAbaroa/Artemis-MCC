module DevTools.Viewer.Director.System;
import :Shots;
import :Ghosts;
import :Paths;
import :Movers;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Perception.Details.Type;
import Perception.Entities.Type;
import Perception.Players.Type;
import Views.View.Type;
import Views.View.System;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Roster.Type;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    namespace VecMath = Common::Math::System;

    using Common::Math::Type::Vec3;
    using Perception::Details::Type::ObjectiveDetails;
    using Perception::Entities::Type::Entities;
    using Perception::Players::Type::Player;
    using Views::View::System::SideObjectivesOf;
    using Views::View::Type::SideObjectives;
    using Perception::Players::Type::Players;
    using DevTools::Viewer::Director::Type::AdvanceInput;
    using DevTools::Viewer::Director::Type::FollowAim;
    using DevTools::Viewer::Director::Type::FollowFrame;
    using DevTools::Viewer::Director::Type::FollowMotionState;
    using DevTools::Viewer::Director::Type::FollowPreset;
    using DevTools::Viewer::Director::Type::FollowSubject;
    using DevTools::Viewer::Director::Type::FollowSubjectList;
    using DevTools::Viewer::Director::Type::FollowObject;
    using DevTools::Viewer::Director::Type::FollowRole;
    using DevTools::Viewer::Director::Type::SubjectKey;
    using DevTools::Viewer::Director::Type::SubjectSource;
    using DevTools::Viewer::Director::Type::WallResult;
    using DevTools::Viewer::Interpolation::Type::FramePoses;
    using DevTools::Viewer::Director::Type::PovDecision;
    using DevTools::Viewer::Director::Type::RoundKey;
    using DevTools::Viewer::Director::Type::DirectorFile;
    using DevTools::Viewer::Director::Type::Sequence;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotKind;
    using DevTools::Viewer::Director::Type::ShotMark;
    using DevTools::Viewer::Director::Type::ShotList;
    using DevTools::Viewer::Director::Type::ShotEnd;
    using DevTools::Viewer::Director::Type::ShotEndKind;
    using DevTools::Viewer::Director::Type::ShotIndexList;
    using DevTools::Viewer::Director::Type::ShotPose;
    using DevTools::Viewer::Director::Type::ShotYawPitch;
    using DevTools::Viewer::Roster::Type::RosterEntry;

    using Common::Engine::Type::k_NoHandle;
    using Common::Math::Type::k_DegreesPerRadian;
    using Common::Math::Type::k_RadiansPerDegree;
    using Common::Math::Type::k_WorldUp;
    using DevTools::Viewer::Director::Type::k_MaxFovDegrees;
    using DevTools::Viewer::Director::Type::k_MinFovDegrees;
    using DevTools::Viewer::Director::Type::k_DefaultMapKey;
    using DevTools::Viewer::Director::Type::k_DefaultShotRounds;
    using DevTools::Viewer::Director::Type::k_TopDownAspect;
    using DevTools::Viewer::Director::Type::k_TopDownMargin;
    using DevTools::Viewer::Director::Type::k_TopDownName;
    using DevTools::Viewer::Director::Type::k_TopDownPitchDegrees;
    using DevTools::Viewer::Director::Type::k_FollowCraneHeight;
    using DevTools::Viewer::Director::Type::k_FollowLineSpread;
    using DevTools::Viewer::Director::Type::k_FollowMaxDistance;
    using DevTools::Viewer::Director::Type::k_FollowObjectLift;
    using DevTools::Viewer::Director::Type::k_DefaultFollowFrameLagSeconds;
    using DevTools::Viewer::Director::Type::k_DefaultFollowLagSeconds;
    using DevTools::Viewer::Director::Type::k_FollowMaxElevation;
    using DevTools::Viewer::Director::Type::k_FollowMotionEnterSpeed;
    using DevTools::Viewer::Director::Type::k_FollowMotionFlipCosine;
    using DevTools::Viewer::Director::Type::k_FollowMotionFlipSeconds;
    using DevTools::Viewer::Director::Type::k_FollowMotionMinSpeed;
    using DevTools::Viewer::Director::Type::k_FollowTopDownElevation;
    using DevTools::Viewer::Director::Type::k_FollowMinDistance;
    using DevTools::Viewer::Director::Type::k_FollowMaxDeltaSeconds;
    using DevTools::Viewer::Director::Type::k_FollowSnapDistance;
    using DevTools::Viewer::Director::Type::k_FollowWallMinCosine;
    using DevTools::Viewer::Director::Type::k_FollowWallResultSeconds;
    using DevTools::Viewer::Director::Type::k_FollowWallMargin;
    using DevTools::Viewer::Director::Type::k_DefaultShotSeconds;
    using DevTools::Viewer::Director::Type::k_MaxCenterDistance;
    using DevTools::Viewer::Director::Type::k_NoDoubleCutSeconds;
    using DevTools::Viewer::Director::Type::k_NoHitDistance;
    using DevTools::Viewer::Director::Type::k_NoHitDrop;
    using DevTools::Viewer::Theater::Type::k_MaxSpeed;
    using DevTools::Viewer::Theater::Type::k_MinSpeed;

    constexpr std::size_t k_MaxKeyLength{ 64 };

    // The least length of a horizontal part or a step that still gives a direction.
    constexpr float k_MinDirectionLength{ 1e-3f };

    // return: The point a fraction of the way from a to b.
    auto Lerp(const Vec3& a, const Vec3& b, float fraction) -> Vec3
    {
        return VecMath::Add(a, VecMath::Scale(VecMath::Subtract(b, a), fraction));
    }
}

namespace DevTools::Viewer::Director::System
{
    auto ShotKindName(ShotKind kind) -> std::string_view
    {
        switch (kind)
        {
        case ShotKind::Fixed: return "fixed";
        case ShotKind::Orbit: return "orbit";
        case ShotKind::Pov: return "pov";
        case ShotKind::Follow: return "follow";
        }

        return "?";
    }

    auto ShotTypeName(const Shot& shot) -> std::string_view
    {
        return shot.Path ? "path" : !shot.Keys.empty() ? "points" : shot.Rail ? "rail" : shot.Chase ? "chase" : ShotKindName(shot.Kind);
    }

    auto FollowFrameName(FollowFrame frame) -> std::string_view
    {
        switch (frame)
        {
        case FollowFrame::Aim: return "aim";
        case FollowFrame::Motion: return "motion";
        case FollowFrame::World: return "world";
        }

        return "aim";
    }

    auto FollowRoleName(FollowRole role) -> std::string_view
    {
        switch (role)
        {
        case FollowRole::Agent: return "agent";
        case FollowRole::OwnFlag: return "own_flag";
        case FollowRole::EnemyFlag: return "enemy_flag";
        case FollowRole::OwnStand: return "own_stand";
        case FollowRole::EnemyStand: return "enemy_stand";
        }

        return "agent";
    }

    auto DoesShotNeedAgent(ShotKind kind) -> bool
    {
        return kind == ShotKind::Pov || kind == ShotKind::Follow;
    }

    auto DefaultShotName(const ShotList& shots, ShotKind kind) -> std::string
    {
        const auto sameKind{ std::ranges::count(shots, kind, &Shot::Kind) };
        const std::string_view label{ kind == ShotKind::Fixed ? "Fixed" : kind == ShotKind::Orbit ? "Orbit" : kind == ShotKind::Pov ? "POV" : "Follow" };
        return std::format("{} {}", label, sameKind + 1);
    }

    auto IsShotEndValid(const ShotEnd& end) -> bool
    {
        switch (end.Kind)
        {
        case ShotEndKind::Seconds:
            return end.Value > 0.0f && std::isfinite(end.Value);

        case ShotEndKind::Rounds:
            return end.Value >= 1.0f && std::isfinite(end.Value) && end.Value == std::floor(end.Value);

        case ShotEndKind::Hold:
            return true;
        }

        return false;
    }

    auto IsShotValid(const Shot& shot) -> bool
    {
        if (!IsShotEndValid(shot.End) || !IsGhostChoiceValid(shot.Kind, shot.Ghost)) return false;
        const int moves{ (shot.Path ? 1 : 0) + (shot.Keys.empty() ? 0 : 1) + (shot.Rail ? 1 : 0) + (shot.Chase ? 1 : 0) };
        if (moves > 1 || (moves == 1 && shot.Kind != ShotKind::Fixed)) return false;
        if ((shot.Path && !IsPathValid(*shot.Path)) || (shot.Rail && !IsRailValid(*shot.Rail)) || (shot.Chase && !IsChaseValid(*shot.Chase))) return false;
        if (!AreKeysValid(shot.Keys)) return false;
        if (shot.Scene && ((shot.Kind != ShotKind::Fixed && shot.Kind != ShotKind::Orbit) || !IsSceneValid(*shot.Scene))) return false;
        if (shot.Float && (shot.Kind == ShotKind::Pov || !IsFloatValid(*shot.Float))) return false;
        if (shot.FovDegrees && (shot.Kind == ShotKind::Pov || !(*shot.FovDegrees >= k_MinFovDegrees && *shot.FovDegrees <= k_MaxFovDegrees))) return false;

        switch (shot.Kind)
        {
        case ShotKind::Fixed:
            return VecMath::IsFinite(shot.Eye) && std::isfinite(shot.Yaw) && std::isfinite(shot.Pitch);

        case ShotKind::Orbit:
            return VecMath::IsFinite(shot.Center) && std::isfinite(shot.Radius) && shot.Radius >= 0.0f && std::isfinite(shot.Height) &&
                std::isfinite(shot.StartDegrees) && std::isfinite(shot.DegreesPerSecond);

        case ShotKind::Pov:
            return true;

        case ShotKind::Follow:
            return std::isfinite(shot.FollowAzimuth) && std::isfinite(shot.FollowElevation) && std::isfinite(shot.FollowDistance) && shot.FollowDistance >= 0.0f &&
                std::isfinite(shot.FollowSide) && std::isfinite(shot.FollowLookAhead) && shot.FollowLookAhead >= 0.0f && std::isfinite(shot.FollowSpin) &&
                std::isfinite(shot.FollowLagSeconds) && shot.FollowLagSeconds >= 0.0f && std::isfinite(shot.FollowFrameLagSeconds) && shot.FollowFrameLagSeconds >= 0.0f && shot.FollowFrameKind <= FollowFrame::World &&
                shot.FollowSubjectRole <= FollowRole::EnemyStand && (!shot.FollowSecond || *shot.FollowSecond <= FollowRole::EnemyStand);
        }

        return false;
    }

    auto IsMarkValid(ShotKind kind, const ShotMark& mark) -> bool
    {
        if (mark.StartSeconds && !(std::isfinite(*mark.StartSeconds) && *mark.StartSeconds >= 0.0)) return false;
        if (mark.IsRealClock && kind != ShotKind::Orbit) return false;
        if (mark.Updates && mark.Updates->Last != 0 && mark.Updates->First > mark.Updates->Last) return false;
        if (mark.Speed == 0.0f) return mark.IsRealClock;

        return mark.Speed >= k_MinSpeed && mark.Speed <= k_MaxSpeed;
    }

    auto FitMark(ShotKind kind, const ShotMark& mark) -> ShotMark
    {
        ShotMark fitted{ mark };
        if (fitted.StartSeconds && !std::isfinite(*fitted.StartSeconds)) fitted.StartSeconds.reset();
        if (fitted.StartSeconds) fitted.StartSeconds = (std::max)(*fitted.StartSeconds, 0.0);
        if (kind != ShotKind::Orbit) fitted.IsRealClock = false;
        if (fitted.Updates && fitted.Updates->Last != 0) fitted.Updates->Last = (std::max)(fitted.Updates->First, fitted.Updates->Last);

        if (!std::isfinite(fitted.Speed)) fitted.Speed = 1.0f;
        if (fitted.IsRealClock && fitted.Speed < k_MinSpeed / 2.0f) fitted.Speed = 0.0f;
        else if (!fitted.IsRealClock && mark.Speed == 0.0f) fitted.Speed = 1.0f;
        else fitted.Speed = std::clamp(fitted.Speed, k_MinSpeed, k_MaxSpeed);
        return fitted;
    }

    auto MakeFixedShot(std::string name, const Vec3& eye, float yaw, float pitch) -> Shot
    {
        Shot shot{};
        shot.Kind = ShotKind::Fixed;
        shot.Name = std::move(name);
        shot.Eye = eye;
        shot.Yaw = yaw;
        shot.Pitch = pitch;
        return shot;
    }

    auto MakeTopDownShot(const Vec3& min, const Vec3& max, float fovDegrees) -> Shot
    {
        const float fov{ std::clamp(fovDegrees, k_MinFovDegrees, k_MaxFovDegrees) };
        const float focal{ 1.0f / std::tan(fov * k_RadiansPerDegree * 0.5f) };

        // note: With a yaw of 0 the right of the picture is along Y, and with a quarter of a turn along X.
        const bool isAlongY{ max.Y - min.Y >= max.X - min.X };
        const float across{ isAlongY ? max.Y - min.Y : max.X - min.X };
        const float up{ isAlongY ? max.X - min.X : max.Y - min.Y };

        // The top of the box is the nearest to the camera, so it is what has to fit.
        const float distance{ (std::max)(across * 0.5f * focal / k_TopDownAspect, up * 0.5f * focal) * (1.0f + k_TopDownMargin) };
        const float yaw{ isAlongY ? 0.0f : 90.0f * k_RadiansPerDegree };
        const float pitch{ -k_TopDownPitchDegrees * k_RadiansPerDegree };

        const Vec3 target{ (min.X + max.X) * 0.5f, (min.Y + max.Y) * 0.5f, max.Z };
        const Vec3 forward{ std::cos(pitch) * std::cos(yaw), std::cos(pitch) * std::sin(yaw), std::sin(pitch) };

        Shot shot{ MakeFixedShot(std::string{ k_TopDownName }, VecMath::Subtract(target, VecMath::Scale(forward, distance)), yaw, pitch) };
        shot.End = ShotEnd{ .Kind = ShotEndKind::Hold };
        shot.FovDegrees = fov;
        return shot;
    }

    auto PutSoloShot(DirectorFile& file, Shot shot, std::uint32_t id) -> void
    {
        const std::string name{ shot.Name };

        const auto same{ std::ranges::find(file.Shots, name, &Shot::Name) };
        shot.Id = same != file.Shots.end() ? same->Id : id;
        const std::uint32_t used{ shot.Id };

        if (same != file.Shots.end()) *same = std::move(shot);
        else file.Shots.push_back(std::move(shot));

        auto sequence{ std::ranges::find(file.Sequences, name, &Sequence::Name) };
        if (sequence == file.Sequences.end()) sequence = file.Sequences.insert(file.Sequences.end(), Sequence{ .Name = name });

        sequence->ShotIds.assign(1, used);
        file.ActiveSequence = name;
    }

    auto OrbitPose(const Shot& shot, double elapsedSeconds) -> ShotPose
    {
        const double seconds{ std::isfinite(elapsedSeconds) ? elapsedSeconds : 0.0 };

        // The remainder keeps the angle small, so a long run does not lose the precision of the float.
        const double degrees{ std::fmod(static_cast<double>(shot.StartDegrees) + static_cast<double>(shot.DegreesPerSecond) * seconds, 360.0) };
        const float angle{ static_cast<float>(degrees) * k_RadiansPerDegree };

        const Vec3 eye{ shot.Center.X + shot.Radius * std::cos(angle), shot.Center.Y + shot.Radius * std::sin(angle), shot.Center.Z + shot.Height };

        return ShotPose{ .Eye = eye, .Forward = VecMath::Normalize(VecMath::Subtract(shot.Center, eye), Vec3{ 1.0f, 0.0f, 0.0f }) };
    }

    auto YawPitchOf(const Vec3& forward) -> ShotYawPitch
    {
        const float length{ VecMath::Length(forward) };
        if (!(length > 1e-6f) || !std::isfinite(length)) return ShotYawPitch{};

        return ShotYawPitch{ .Yaw = std::atan2(forward.Y, forward.X), .Pitch = std::asin(std::clamp(forward.Z / length, -1.0f, 1.0f)) };
    }

    auto FollowHorizontalOf(const Vec3& aim) -> std::optional<Vec3>
    {
        if (!VecMath::IsFinite(aim)) return std::nullopt;

        const Vec3 horizontal{ aim.X, aim.Y, 0.0f };
        if (!(VecMath::Length(horizontal) > k_MinDirectionLength)) return std::nullopt;

        return VecMath::Normalize(horizontal);
    }

    auto FollowForwardOf(FollowFrame frame, const FollowSubject& subject) -> std::optional<Vec3>
    {
        switch (frame)
        {
        case FollowFrame::Aim:
            return FollowHorizontalOf(subject.Aim);

        case FollowFrame::Motion:
        {
            if (!VecMath::IsFinite(subject.Velocity)) return std::nullopt;

            const Vec3 plane{ subject.Velocity.X, subject.Velocity.Y, 0.0f };
            if (!(VecMath::Length(plane) > k_FollowMotionMinSpeed)) return std::nullopt;

            return VecMath::Normalize(plane);
        }

        case FollowFrame::World:
            return Vec3{ 1.0f, 0.0f, 0.0f };
        }

        return std::nullopt;
    }

    auto MotionHeading(FollowMotionState& state, const Vec3& velocity, double dtSeconds) -> std::optional<Vec3>
    {
        const double dt{ std::isfinite(dtSeconds) && dtSeconds > 0.0 ? dtSeconds : 0.0 };
        const Vec3 plane{ VecMath::IsFinite(velocity) ? velocity.X : 0.0f, VecMath::IsFinite(velocity) ? velocity.Y : 0.0f, 0.0f };
        const float speed{ VecMath::Length(plane) };

        if (state.IsMoving) state.IsMoving = speed >= k_FollowMotionMinSpeed;
        else state.IsMoving = speed > k_FollowMotionEnterSpeed;

        if (!state.IsMoving)
        {
            state.FlipSeconds = 0.0;
            return state.Heading;
        }

        const Vec3 direction{ VecMath::Normalize(plane) };
        if (!state.Heading || VecMath::Dot(direction, *state.Heading) >= k_FollowMotionFlipCosine)
        {
            state.Heading = direction;
            state.FlipSeconds = 0.0;
            return state.Heading;
        }

        state.FlipSeconds += dt;
        if (state.FlipSeconds >= k_FollowMotionFlipSeconds)
        {
            state.Heading = direction;
            state.FlipSeconds = 0.0;
        }

        return state.Heading;
    }

    auto SmoothAngle(std::optional<float> previous, float target, double dtSeconds, float halfLifeSeconds) -> float
    {
        if (!previous || !(halfLifeSeconds > 0.0f) || !std::isfinite(halfLifeSeconds)) return target;

        constexpr float k_Pi{ std::numbers::pi_v<float> };
        const float difference{ std::remainder(target - *previous, 2.0f * k_Pi) };

        const double step{ std::isfinite(dtSeconds) && dtSeconds > 0.0 ? (std::min)(dtSeconds, static_cast<double>(k_FollowMaxDeltaSeconds)) : 0.0 };
        const float fraction{ static_cast<float>(1.0 - std::exp2(-step / static_cast<double>(halfLifeSeconds))) };

        return *previous + difference * fraction;
    }

    auto FollowRoleSubject(const FollowSubject& agent, FollowRole role) -> std::optional<FollowSubject>
    {
        if (role == FollowRole::Agent) return agent;

        const std::size_t index{ static_cast<std::size_t>(role) - 1 };
        if (index >= agent.Objects.size() || !agent.Objects[index]) return std::nullopt;

        FollowSubject subject{ agent };
        subject.Eye = VecMath::Add(agent.Objects[index]->Position, VecMath::Scale(k_WorldUp, k_FollowObjectLift));
        subject.RenderOffset = Vec3{};
        subject.Velocity = agent.Objects[index]->Velocity;
        return subject;
    }

    auto FollowPose(const Shot& shot, const FollowSubject& subject, const Vec3& forward, double elapsedSeconds, const std::optional<Vec3>& second) -> FollowAim
    {
        const double seconds{ std::isfinite(elapsedSeconds) ? elapsedSeconds : 0.0 };

        // The remainder keeps the angle small, so a long run does not lose the precision of the float.
        const double degrees{ std::fmod(static_cast<double>(shot.FollowAzimuth) + static_cast<double>(shot.FollowSpin) * seconds, 360.0) };
        const float azimuth{ static_cast<float>(degrees) * k_RadiansPerDegree };
        const float elevation{ std::clamp(shot.FollowElevation, -k_FollowMaxElevation, k_FollowMaxElevation) * k_RadiansPerDegree };

        // note: Z is up and yaw zero goes along +X with +Y to the left, so turning the forward by a positive azimuth takes it to the left.
        const Vec3 toCamera{ forward.X * std::cos(azimuth) - forward.Y * std::sin(azimuth), forward.X * std::sin(azimuth) + forward.Y * std::cos(azimuth), 0.0f };

        // With a second subject the pivot is the middle point and the camera backs off as they spread apart (DA0419).
        const Vec3 pivot{ second ? VecMath::Scale(VecMath::Add(subject.Eye, *second), 0.5f) : subject.Eye };
        const float distance{ second ? (std::max)(shot.FollowDistance, (std::min)(shot.FollowDistance + VecMath::Distance(subject.Eye, *second) * k_FollowLineSpread, k_FollowMaxDistance))
            : shot.FollowDistance };
        const Vec3 offset{ VecMath::Scale(VecMath::Add(VecMath::Scale(toCamera, std::cos(elevation)), VecMath::Scale(k_WorldUp, std::sin(elevation))), distance) };

        // The camera looks along minus toCamera in the plane, so its right is that crossed with Z. Behind the aim (azimuth 180) it is the right of the aim.
        const Vec3 right{ VecMath::Cross(VecMath::Scale(toCamera, -1.0f), k_WorldUp) };
        const Vec3 side{ VecMath::Scale(right, shot.FollowSide) };

        const Vec3 eye{ VecMath::Add(VecMath::Add(pivot, offset), side) };

        const Vec3 ahead{ shot.FollowFrameKind == FollowFrame::Aim ? VecMath::Normalize(subject.Aim, forward) : forward };
        const float lookAhead{ second ? 0.0f : shot.FollowLookAhead };
        const Vec3 look{ VecMath::Add(VecMath::Add(pivot, VecMath::Scale(ahead, lookAhead)), side) };

        return FollowAim{ .Eye = eye, .Look = look };
    }

    auto FollowYawPitch(const Shot& shot, const FollowAim& pose, const Vec3& forward) -> ShotYawPitch
    {
        ShotYawPitch angles{ YawPitchOf(VecMath::Subtract(pose.Look, pose.Eye)) };

        if (std::abs(shot.FollowElevation) > k_FollowTopDownElevation) angles.Yaw = std::atan2(forward.Y, forward.X);

        return angles;
    }

    auto ApplyFollowPreset(Shot shot, const FollowPreset& preset) -> Shot
    {
        shot.FollowFrameKind = preset.Frame;
        shot.FollowAzimuth = preset.Azimuth;
        shot.FollowElevation = preset.Elevation;
        shot.FollowDistance = preset.Distance;
        shot.FollowSide = preset.Side;
        shot.FollowLookAhead = preset.LookAhead;
        shot.FollowSpin = preset.Spin;
        shot.FollowSubjectRole = preset.Subject;
        shot.FollowSecond = preset.Second;
        shot.FollowLagSeconds = k_DefaultFollowLagSeconds;
        shot.FollowFrameLagSeconds = k_DefaultFollowFrameLagSeconds;
        return shot;
    }

    auto SmoothFollow(const std::optional<FollowAim>& previous, const FollowAim& desired, double dtSeconds, float lagSeconds) -> FollowAim
    {
        if (!previous || !(lagSeconds > 0.0f) || !std::isfinite(lagSeconds)) return desired;
        if (!(VecMath::Distance(previous->Look, desired.Look) <= k_FollowSnapDistance)) return desired;

        const double step{ std::isfinite(dtSeconds) && dtSeconds > 0.0 ? (std::min)(dtSeconds, static_cast<double>(k_FollowMaxDeltaSeconds)) : 0.0 };
        const float fraction{ static_cast<float>(1.0 - std::exp2(-step / static_cast<double>(lagSeconds))) };

        return FollowAim{ .Eye = Lerp(previous->Eye, desired.Eye, fraction), .Look = Lerp(previous->Look, desired.Look, fraction) };
    }

    auto ClampToWall(const Vec3& pivot, const Vec3& eye, std::optional<float> hitDistance) -> Vec3
    {
        if (!hitDistance) return eye;

        const Vec3 offset{ VecMath::Subtract(eye, pivot) };
        const float length{ VecMath::Length(offset) };
        if (!(length > k_MinDirectionLength)) return eye;

        const float clamped{ (std::min)((std::max)(*hitDistance - k_FollowWallMargin, 0.0f), length) };
        return VecMath::Add(pivot, VecMath::Scale(offset, clamped / length));
    }

    auto CraneTarget(float clampedDistance) -> float
    {
        const float fraction{ 1.0f - clampedDistance / k_FollowMinDistance };
        return k_FollowCraneHeight * (std::clamp)(std::isfinite(fraction) ? fraction : 0.0f, 0.0f, 1.0f);
    }

    auto CraneCeiling(std::optional<float> upHit, float eyeRise) -> float
    {
        if (!upHit) return k_FollowCraneHeight;

        return (std::max)(*upHit - k_FollowWallMargin - (std::max)(eyeRise, 0.0f), 0.0f);
    }

    auto CraneLift(float clampedDistance, std::optional<float> upHit, float eyeRise) -> float
    {
        return (std::min)(CraneTarget(clampedDistance), CraneCeiling(upHit, eyeRise));
    }

    auto SmoothScalar(std::optional<float> previous, float target, double dtSeconds, float lagSeconds) -> float
    {
        if (!previous || !(lagSeconds > 0.0f) || !std::isfinite(lagSeconds)) return target;

        const double step{ std::isfinite(dtSeconds) && dtSeconds > 0.0 ? (std::min)(dtSeconds, static_cast<double>(k_FollowMaxDeltaSeconds)) : 0.0 };
        const float fraction{ static_cast<float>(1.0 - std::exp2(-step / static_cast<double>(lagSeconds))) };

        return *previous + (target - *previous) * fraction;
    }

    auto LimitEyeDistance(const Vec3& pivot, const Vec3& eye, float maxDistance) -> Vec3
    {
        const Vec3 offset{ VecMath::Subtract(eye, pivot) };
        const float length{ VecMath::Length(offset) };
        if (!(length > maxDistance) || !(length > k_MinDirectionLength)) return eye;

        return VecMath::Add(pivot, VecMath::Scale(offset, (std::max)(maxDistance, 0.0f) / length));
    }

    auto LiveSubject(std::uint32_t playerHandle) -> SubjectKey
    {
        return SubjectKey{ .Source = SubjectSource::Live, .Player = playerHandle };
    }

    auto LivePlayerOf(const SubjectKey& subject) -> std::uint32_t
    {
        return subject.Source == SubjectSource::Live ? subject.Player : k_NoHandle;
    }

    auto PickWallResult(const std::optional<WallResult>& last, const SubjectKey& subject, const Vec3& direction, float length,
        std::chrono::steady_clock::time_point now) -> std::optional<WallResult>
    {
        if (!last || last->Subject != subject) return std::nullopt;
        if (!(length <= last->Length)) return std::nullopt;
        if (!(VecMath::Dot(direction, last->Direction) > k_FollowWallMinCosine)) return std::nullopt;

        const double age{ std::chrono::duration<double>(now - last->Stamp).count() };
        if (!(age <= k_FollowWallResultSeconds)) return std::nullopt;

        return last;
    }

    auto BuildFollowSubjects(std::span<const RosterEntry> roster, const Players& players, const FramePoses& poses, const ObjectiveDetails* objectives,
        const Entities* entities) -> FollowSubjectList
    {
        FollowSubjectList subjects{};

        for (const RosterEntry& entry : roster)
        {
            if (!entry.BotNumber.has_value() || !entry.IsAlive) continue;

            const Player* player{ players.Find(entry.Handle) };
            if (!player || !player->Body) continue;

            const Vec3& camera{ player->CameraPosition };
            if (!VecMath::IsFinite(camera) || (camera.X == 0.0f && camera.Y == 0.0f && camera.Z == 0.0f)) continue;

            const Vec3 aim{ VecMath::Normalize(player->Body->Aim, VecMath::Normalize(player->CameraForward, Vec3{})) };
            if (!(VecMath::Length(aim) > k_MinDirectionLength)) continue;

            const Vec3 offset{ poses.OffsetOf(player->BipedHandle) };
            FollowSubject subject{ .Key = LiveSubject(entry.Handle), .Eye = VecMath::Add(camera, offset), .RenderOffset = offset, .Aim = aim,
                .Velocity = player->Body->OwnVelocity };

            // The objectives as the team of this agent sees them, from the same function the Views fill their flags with.
            if (objectives && entities)
            {
                const SideObjectives own{ SideObjectivesOf(*objectives, *entities, player->Team, true) };
                const SideObjectives enemy{ SideObjectivesOf(*objectives, *entities, player->Team, false) };
                const auto object = [](const std::optional<Vec3>& position, const Vec3& velocity) -> std::optional<FollowObject>
                {
                    if (!position) return std::nullopt;

                    return FollowObject{ .Position = *position, .Velocity = velocity };
                };

                subject.Objects[0] = object(own.Flag, own.FlagVelocity);
                subject.Objects[1] = object(enemy.Flag, enemy.FlagVelocity);
                subject.Objects[2] = object(own.Stand, Vec3{});
                subject.Objects[3] = object(enemy.Stand, Vec3{});
            }

            subjects.push_back(std::move(subject));
        }

        return subjects;
    }

    auto OrbitFromPose(const Vec3& eye, const Vec3& forward, const std::optional<Vec3>& hit) -> Shot
    {
        Vec3 center{};

        if (hit && VecMath::IsFinite(*hit))
        {
            center = *hit;
        }
        else
        {
            const Vec3 direction{ VecMath::Normalize(forward, Vec3{ 1.0f, 0.0f, 0.0f }) };

            float distance{ k_NoHitDistance };
            if (direction.Z < -1e-4f) distance = (std::min)(k_NoHitDrop / -direction.Z, k_MaxCenterDistance);

            center = VecMath::Add(eye, VecMath::Scale(direction, distance));
        }

        const Vec3 offset{ VecMath::Subtract(eye, center) };
        const float radius{ std::hypot(offset.X, offset.Y) };

        Shot shot{};
        shot.Kind = ShotKind::Orbit;
        shot.Center = center;
        shot.Radius = radius;
        shot.Height = offset.Z;
        shot.StartDegrees = radius > 1e-6f ? std::atan2(offset.Y, offset.X) * k_DegreesPerRadian : 0.0f;
        return shot;
    }

    auto IsRoundChange(const std::optional<RoundKey>& last, const RoundKey& now) -> bool
    {
        return last.has_value() && *last != now;
    }

    auto AddRoundChange(std::uint32_t counted, bool isRoundChanged, double elapsedSeconds) -> std::uint32_t
    {
        return isRoundChanged && elapsedSeconds >= k_NoDoubleCutSeconds ? counted + 1 : counted;
    }

    auto Advance(const AdvanceInput& input) -> std::optional<std::size_t>
    {
        if (input.Count == 0) return std::nullopt;
        if (input.Index >= input.Count) return std::size_t{ 0 };

        const std::size_t next{ (input.Index + 1) % input.Count };

        switch (input.End.Kind)
        {
        case ShotEndKind::Seconds:
        {
            const double seconds{ IsShotEndValid(input.End) ? static_cast<double>(input.End.Value) : static_cast<double>(k_DefaultShotSeconds) };
            return input.ElapsedSeconds >= seconds ? std::optional<std::size_t>{ next } : std::nullopt;
        }

        case ShotEndKind::Rounds:
        {
            const double rounds{ IsShotEndValid(input.End) ? static_cast<double>(input.End.Value) : static_cast<double>(k_DefaultShotRounds) };
            return static_cast<double>(input.RoundChanges) >= rounds ? std::optional<std::size_t>{ next } : std::nullopt;
        }

        case ShotEndKind::Hold:
            return std::nullopt;
        }

        return std::nullopt;
    }

    auto DescribeShotProgress(const ShotEnd& end, double elapsedSeconds, std::uint32_t roundChanges) -> std::string
    {
        switch (end.Kind)
        {
        case ShotEndKind::Seconds: return std::format("{:.1f}/{:g} s", elapsedSeconds, end.Value);
        case ShotEndKind::Rounds: return std::format("{:.1f} s, round {}/{:g}", elapsedSeconds, roundChanges, end.Value);
        case ShotEndKind::Hold: return std::format("{:.1f} s, hold", elapsedSeconds);
        }

        return {};
    }

    auto PickPovAgent(std::span<const RosterEntry> roster, std::uint32_t lastHandle) -> std::optional<std::uint32_t>
    {
        if (roster.empty()) return std::nullopt;

        std::size_t start{ 0 };
        for (std::size_t i{ 0 }; i < roster.size(); ++i)
        {
            if (roster[i].Handle == lastHandle)
            {
                start = i + 1;
                break;
            }
        }

        for (std::size_t offset{ 0 }; offset < roster.size(); ++offset)
        {
            const RosterEntry& entry{ roster[(start + offset) % roster.size()] };
            if (entry.BotNumber.has_value() && entry.IsAlive) return entry.Handle;
        }

        return std::nullopt;
    }

    auto NextPlayableShot(const ShotList& shots, const ShotIndexList& playlist, std::size_t first, int direction, const std::function<bool(const Shot&)>& hasAgent)
        -> std::optional<std::size_t>
    {
        if (playlist.empty()) return std::nullopt;

        const std::ptrdiff_t count{ static_cast<std::ptrdiff_t>(playlist.size()) };
        const std::ptrdiff_t step{ direction < 0 ? -1 : 1 };
        std::ptrdiff_t position{ first >= playlist.size() ? 0 : static_cast<std::ptrdiff_t>(first) };

        for (std::ptrdiff_t visited{ 0 }; visited < count; ++visited)
        {
            const std::size_t libraryIndex{ playlist[static_cast<std::size_t>(position)] };

            if (libraryIndex < shots.size())
            {
                const Shot& shot{ shots[libraryIndex] };
                if (IsShotValid(shot) && (!DoesShotNeedAgent(shot.Kind) || hasAgent(shot))) return static_cast<std::size_t>(position);
            }

            position = (position + step + count) % count;
        }

        return std::nullopt;
    }

    auto DecidePovRequest(bool isDirectorPlaying, std::uint32_t directedPlayer, bool isWatchPovOn, std::uint32_t observed, bool isLocalOut, std::uint32_t anchor)
        -> PovDecision
    {
        if (isDirectorPlaying)
        {
            if (directedPlayer != k_NoHandle) return PovDecision{ .Player = directedPlayer };
        }
        else if (isWatchPovOn && observed != k_NoHandle)
        {
            return PovDecision{ .Player = observed };
        }

        if (isLocalOut && anchor != k_NoHandle) return PovDecision{ .Player = anchor, .IsAnchor = true };

        return PovDecision{};
    }

    auto ResolveMapName(std::string_view mapVariantName, std::string_view startConfigName) -> std::string
    {
        return std::string{ mapVariantName.empty() ? startConfigName : mapVariantName };
    }

    auto IsSharedMapKey(std::string_view key) -> bool
    {
        const auto lower = [](char c) -> char { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        return key.empty() || std::ranges::equal(key, k_DefaultMapKey, {}, lower);
    }

    auto SanitizeMapKey(std::string_view name) -> std::string
    {
        std::string key{};

        for (const char c : name)
        {
            const bool isKept{ (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' };
            key += isKept ? c : '_';
            if (key.size() >= k_MaxKeyLength) break;
        }

        if (key.empty()) return std::string{ k_DefaultMapKey };

        std::size_t dots{ 0 };
        while (dots < key.size() && key[dots] == '.') ++dots;
        std::fill_n(key.begin(), dots, '_');

        return key;
    }
}
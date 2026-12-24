module Animation.Edit.System;
import :Poses;

import Common.Math.Type;
import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import std;

namespace
{
    using Animation::Skeleton::Type::NodeRole;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::ClipTrack;
    using Animation::Player::Type::NodePose;

    // The seconds of a pose as a clip. It is still, so any would do.
    constexpr double k_PoseSeconds{ 1.0 };

    // The sine of half the smallest turn that is written: the sixth decimal of a file does not hold less.
    constexpr double k_SmallestTurn{ 1e-6 };
    constexpr float k_SmallestMove{ 1e-6f };

    // return: A track with one key at the start.
    template <std::size_t N>
    auto HoldTrack(const std::array<double, N>& value) -> ClipTrack<N>
    {
        return ClipTrack<N>{ .Times = { 0.0 }, .Values = { value } };
    }
}

namespace Animation::Edit::System
{
    auto MakePoseClip(const Rig& rig, const NodePose& pose, std::string_view name, std::string_view skeleton) -> AnimationClip
    {
        AnimationClip clip{ .Name = std::string{ name }, .Description = "A pose of the editor of the Animator.", .Skeleton = std::string{ skeleton }, .IsLooping = true,
            .Duration = k_PoseSeconds };
        for (std::size_t node{ 0 }; node < (std::min)(pose.Turns.size(), rig.Roles.size()); ++node)
        {
            const std::array<double, 4>& turn{ pose.Turns[node] };
            if (rig.Roles[node] != NodeRole::Deform || std::hypot(turn[0], turn[1], turn[2]) < k_SmallestTurn) continue;

            clip.Bones.push_back(BoneTrack{ .Node = rig.Names[node], .Turns = HoldTrack(turn) });
        }

        const auto& [x, y, z]{ pose.HipsOffset };
        if ((std::max)({ std::abs(x), std::abs(y), std::abs(z) }) >= k_SmallestMove) clip.Hips = HoldTrack(std::array<double, 3>{ x, y, z });
        return clip;
    }

    auto PoseHistory::Keep(const NodePose& now) -> void
    {
        if (m_Before.size() >= k_MaxPoses) m_Before.erase(m_Before.begin());
        m_Before.push_back(now);
        m_After.clear();
    }

    auto PoseHistory::Undo(NodePose& now) -> void
    {
        if (m_Before.empty()) return;

        m_After.push_back(std::exchange(now, std::move(m_Before.back())));
        m_Before.pop_back();
    }

    auto PoseHistory::Redo(NodePose& now) -> void
    {
        if (m_After.empty()) return;

        m_Before.push_back(std::exchange(now, std::move(m_After.back())));
        m_After.pop_back();
    }

    auto PoseHistory::CanUndo() const -> bool
    {
        return !m_Before.empty();
    }

    auto PoseHistory::CanRedo() const -> bool
    {
        return !m_After.empty();
    }

    auto PoseHistory::Clear() -> void
    {
        m_Before.clear();
        m_After.clear();
    }
}
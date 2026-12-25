export module Animation.Correction.System;

import Animation.Skeleton.Type;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Correction.Type;
import std;

export namespace Animation::Correction::System
{
    // Reads the corrections of a clip from the text of their file. return: All of them, or only the problem.
    auto ParseCorrections(std::string_view text) -> Animation::Correction::Type::CorrectionReading;

    // return: The text ParseCorrections reads back.
    auto FormatCorrections(const Animation::Correction::Type::CorrectionList& list) -> std::string;

    // Joins the corrections to a model, once per list and model.
    auto BindCorrections(const Animation::Correction::Type::CorrectionList& list, const Animation::Skeleton::Type::Rig& rig) -> Animation::Correction::Type::BoundCorrections;

    // return: Where a correction is at a second of its clip. In a loop it can come in before the end and go out after the start.
    auto MomentOf(const Animation::Correction::Type::CorrectionSpan& span, const Animation::Clip::Type::AnimationClip& clip, double seconds)
        -> Animation::Correction::Type::CorrectionMoment;

    // Corrects the pose of a clip: first what takes the place of the clip, and over it what is added.
    // param seconds: The second of the clip (ClipTime).
    // param pose: The one SampleClip gave for that second and that rig.
    auto CorrectPose(const Animation::Correction::Type::BoundCorrections& corrections, const Animation::Clip::Type::AnimationClip& clip, double seconds,
        Animation::Player::Type::NodePose& pose) -> void;

    // Adds a correction that makes the clip have a pose at a second, over the corrections there are.
    // param correction: Its kind, name, and how long it takes to come in, holds and goes out. Its At and its keys are the ones of the pose.
    // return: The new list, or nothing when there is no room or the pose is the one there already was.
    auto AddCorrection(const Animation::Correction::Type::CorrectionList& list, Animation::Correction::Type::ClipCorrection correction,
        const Animation::Clip::Type::AnimationClip& clip, const Animation::Skeleton::Type::Rig& rig, double seconds, const Animation::Player::Type::NodePose& pose)
        -> std::optional<Animation::Correction::Type::CorrectionList>;

    // Gives one of the corrections a key that makes the clip have a pose at a second, in place of the key there was then. One that did not hold at that second holds
    // up to it, or from it on.
    // return: The new list, or nothing when there is no room.
    auto AddKey(const Animation::Correction::Type::CorrectionList& list, std::size_t index, const Animation::Clip::Type::AnimationClip& clip,
        const Animation::Skeleton::Type::Rig& rig, double seconds, const Animation::Player::Type::NodePose& pose)
        -> std::optional<Animation::Correction::Type::CorrectionList>;
}
export module DevTools.Viewer.Director.System:Tracks;

import Common.Math.Type;
import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.Type;
import DevTools.Viewer.Director.Type;
import std;

export namespace DevTools::Viewer::Director::System
{
    // return: The first second of the run from the given one on at which the ghost has a body, else the first of all. None when it never has.
    auto FirstBodySeconds(const Director::Type::SubjectTrack& track, double seconds) -> std::optional<double>;

    // return: The key of the ghost of a run.
    auto GhostSubject(const Blam::Runtime::Theater::Type::Index::IndexEntry& entry) -> Director::Type::SubjectKey;

    // return: An empty track of a run. Its blocks go in with AddBlock, in tick order, and FinishTrack ends it.
    auto MakeTrack(const Blam::Runtime::Theater::Type::Index::IndexEntry& entry) -> Director::Type::SubjectTrack;

    // return: Where a ghost looks: as far up or down as its head, with the heading of the forward of its heading node. The look of the head alone when that node
    // leans (k_MinUpright) or has no heading (DA0545).
    auto LookFrom(const Common::Math::Type::Vec3& head, const Common::Math::Type::Vec3& headingForward, const Common::Math::Type::Vec3& headingUp)
        -> Common::Math::Type::Vec3;

    // Takes from a block what the camera needs of the run: the biped of its player and both flags, whoever carries them, also at their stand (the objects of a
    // run in the theater only have the flag its agent carries).
    // param heads: The head of each biped, by its definition. The eye of a biped that is not here is its root, and it looks where it moves.
    // note: Only the ticks of the run and after the ones the track has, so what the block has of the episode before does not reach it. Pure, any thread.
    auto AddBlock(Director::Type::SubjectTrack& track, const Blam::Layout::Pose::Type::PoseBlock& block, const Director::Type::HeadNodeMap& heads) -> void;

    // Works out what needs the whole track: the velocities (zero over a jump, a new biped or a hole), the look of a body without one, where a flag that is
    // missing for up to k_MaxGapTicks was (the engine makes it again after a capture) and the stands.
    // note: Once, after the last block. The stand of a flag is the last place it rests before somebody takes it: it is created up to 0.28 wu over it and
    // falls. A flag is known by its team, because it has another handle after each capture. A run that starts with the flag taken has its stand from the next
    // time the flag is created. A dropped flag keeps its handle, so where it lies is never the stand.
    auto FinishTrack(Director::Type::SubjectTrack& track) -> void;

    // return: The ghost at these seconds of its run (0 at its first tick), blended between two samples as the theater blends its nodes: held before a jump, a
    // new biped or a new flag. Nothing out of the run, without a body or in a hole of the recording. The objectives are by role, as BuildFollowSubjects gives
    // the ones of an agent of the match, and RenderOffset is zero: the recording has the body where it is drawn.
    auto SubjectAt(const Director::Type::SubjectTrack& track, double seconds) -> std::optional<Director::Type::FollowSubject>;
}
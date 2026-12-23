export module Tests.Support.TheaterOracle;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Blam.Runtime.Theater.Type;
import std;

// The poses of the theater as commit 57ad8053 made them (TL2, DA0457): one run after the other, each pose copied into the ghosts. The tests of equality compare the
// product with it bit by bit, so its bodies are a copy that is never improved nor fixed.

// The types of the product of then, where they have changed since.
export namespace Tests::Support::TheaterOracle
{
    struct RunSample
    {
        std::uint32_t GameTick{};
        // The objects of the run as the format keeps them, without appearance (it is in RunRecording::Appearances).
        std::vector<::Blam::Layout::Pose::Type::QuantizedPoseObject> Objects{};
    };

    struct RunShare
    {
        ::Blam::Runtime::Theater::Type::Run::RunBlock Block{};
        // In tick order.
        std::vector<RunSample> Samples{};
        std::unordered_map<std::uint32_t, ::Blam::Layout::Pose::Type::PoseAppearance> Appearances{};
        // Why the block could not be read, empty when it was.
        std::string Error{};
    };

    struct RunRecording
    {
        ::Blam::Runtime::Theater::Type::Run::RunLocation Location{};
        std::vector<RunSample> Samples{};
        std::unordered_map<std::uint32_t, ::Blam::Layout::Pose::Type::PoseAppearance> Appearances{};
        std::vector<std::string> Errors{};
        bool IsWindow{};
        std::vector<::Blam::Runtime::Theater::Type::Run::RunBlock> Blocks{};
        std::vector<::Blam::Runtime::Theater::Type::Run::RunSpan> Covered{};
    };
}

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using ::Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using ::Blam::Layout::Pose::Type::PoseBlockInfo;
    using ::Blam::Layout::Pose::Type::PoseBlockResult;
    using ::Blam::Layout::Pose::Type::PoseObject;
    using ::Blam::Layout::Pose::Type::PosePart;
    using ::Blam::Layout::Pose::Type::PoseReaderState;
    using ::Blam::Layout::Pose::Type::PoseRole;
    using ::Blam::Layout::Pose::Type::QuantizedPoseObject;
    using ::Blam::Runtime::Theater::Type::Index::IndexEntry;
    using ::Blam::Runtime::Theater::Type::Run::PlayOptions;
    using ::Blam::Runtime::Theater::Type::Run::RunBlock;
    using ::Blam::Runtime::Theater::Type::Run::RunLocation;
    using ::Blam::Runtime::Theater::Type::Run::RunPhase;
    using ::Blam::Runtime::Theater::Type::Run::RunPose;
    using ::Tests::Support::TheaterOracle::RunRecording;
    using ::Tests::Support::TheaterOracle::RunSample;
    using ::Tests::Support::TheaterOracle::RunShare;
    using ::Blam::Runtime::Theater::Type::Run::RunSpan;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_TicksPerSecond;
    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using ::Blam::Layout::Pose::Type::k_PositionStepsPerUnit;

    // return: The objects of the agent in a frame: those its player owns (not World), the object its biped is attached to (a vehicle whose owner
    // is another player in it), and the World objects attached to one of them (the flag it carries).
    auto RunObjects(const std::vector<QuantizedPoseObject>& objects, std::uint32_t player) -> std::vector<const QuantizedPoseObject*>
    {
        std::vector<const QuantizedPoseObject*> kept{};
        std::unordered_set<std::uint32_t> handles{};
        std::unordered_set<std::uint32_t> parents{};
        for (const QuantizedPoseObject& object : objects)
        {
            if (object.Role == PoseRole::World || object.OwnerPlayer != player) continue;

            kept.push_back(&object);
            handles.insert(object.Handle);
            if (object.Role == PoseRole::Biped && object.ParentHandle != k_NoHandle) parents.insert(object.ParentHandle);
        }

        for (const QuantizedPoseObject& object : objects)
        {
            if (handles.contains(object.Handle)) continue;

            const bool isParent{ object.Role == PoseRole::Parent && parents.contains(object.Handle) };
            const bool isCarried{ object.Role == PoseRole::World && object.ParentHandle != k_NoHandle && handles.contains(object.ParentHandle) };
            if (isParent || isCarried) kept.push_back(&object);
        }

        return kept;
    }

    auto ScaleOf(const QuantizedPoseObject& object, std::size_t node) -> float
    {
        return object.Scales.empty() ? 1.0f : object.Scales[node];
    }

    auto PositionOf(const QuantizedPoseObject& object, std::size_t node, std::size_t axis) -> double
    {
        return static_cast<double>(object.Positions[node][axis]) / k_PositionStepsPerUnit;
    }

    auto Header(const QuantizedPoseObject& object) -> PoseObject
    {
        return PoseObject{ .Handle = object.Handle, .OwnerPlayer = object.OwnerPlayer, .ParentHandle = object.ParentHandle, .Role = object.Role,
            .Part = object.Part, .Team = object.Team, .DefinitionIndex = object.DefinitionIndex };
    }

    auto Held(const QuantizedPoseObject& object) -> PoseObject
    {
        PoseObject held{ Header(object) };
        held.Nodes.resize(object.Positions.size());
        for (std::size_t node{ 0 }; node < held.Nodes.size(); ++node)
        {
            BoneMatrix& matrix{ held.Nodes[node] };
            matrix.Scale = ScaleOf(object, node);
            matrix.Rotation = ::Blam::Layout::Pose::System::DequantizeRotation(object.Rotations[node]);
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Translation[axis] = ::Blam::Layout::Pose::System::DequantizePosition(object.Positions[node][axis]);
            }
        }

        return held;
    }

    auto Blended(const QuantizedPoseObject& a, const QuantizedPoseObject& b, double fraction) -> PoseObject
    {
        PoseObject blended{ Header(a) };
        blended.Nodes.resize(a.Positions.size());
        for (std::size_t node{ 0 }; node < blended.Nodes.size(); ++node)
        {
            BoneMatrix& matrix{ blended.Nodes[node] };
            matrix.Scale = static_cast<float>(std::lerp(static_cast<double>(ScaleOf(a, node)), static_cast<double>(ScaleOf(b, node)), fraction));
            const std::array<double, 4> from{ ::Blam::Layout::Pose::System::DequantizeQuaternion(a.Rotations[node]) };
            const std::array<double, 4> to{ ::Blam::Layout::Pose::System::DequantizeQuaternion(b.Rotations[node]) };
            matrix.Rotation = Common::Math::System::RotationOfQuaternion(Common::Math::System::Slerp(from, to, fraction));
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                matrix.Translation[axis] = static_cast<float>(std::lerp(PositionOf(a, node, axis), PositionOf(b, node, axis), fraction));
            }
        }

        return blended;
    }

    // return: The distance the root of an object moved between two samples, in world units.
    auto RootStep(const QuantizedPoseObject& a, const QuantizedPoseObject& b) -> double
    {
        double sum{ 0.0 };
        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            const double delta{ PositionOf(b, 0, axis) - PositionOf(a, 0, axis) };
            sum += delta * delta;
        }

        return std::sqrt(sum);
    }

    // return: The block of the run in the index of its file, null when the file is not among those given or has no such block.
    auto InfoOf(std::span<const PoseReaderState> files, const RunBlock& block) -> const PoseBlockInfo*
    {
        if (block.File >= files.size() || block.Block >= files[block.File].Blocks.size()) return nullptr;

        return &files[block.File].Blocks[block.Block];
    }

    // return: The position of a block in the blocks of the run, or the size when it is not there.
    auto PositionIn(const RunLocation& run, const RunBlock& block) -> std::size_t
    {
        return static_cast<std::size_t>(std::ranges::find(run.Blocks, block) - run.Blocks.begin());
    }

    // Sets the ticks a window answers: those of its blocks, the first block of the run reaching back to 0 and the last one on without end, and blocks
    // that follow each other joined (a pose between the last frame of one and the first of the next blends the two).
    auto Cover(RunRecording& window, std::span<const PoseReaderState> files) -> void
    {
        const RunLocation& run{ window.Location };
        window.Covered.clear();
        std::optional<std::size_t> previous{};
        for (const RunBlock& block : window.Blocks)
        {
            const std::size_t position{ PositionIn(run, block) };
            const PoseBlockInfo* info{ InfoOf(files, block) };
            if (info == nullptr) continue;

            const std::uint64_t first{ position == 0 ? 0 : info->FirstTick };
            const std::uint64_t last{ position + 1 == run.Blocks.size() ? (std::uint64_t{ 1 } << 32) : info->LastTick };
            if (previous && *previous + 1 == position && !window.Covered.empty())
            {
                window.Covered.back().Last = last;
            }
            else
            {
                window.Covered.push_back(RunSpan{ .First = first, .Last = last });
            }
            previous = position;
        }
    }

    auto IsCovered(const std::vector<RunSpan>& spans, double tick) -> bool
    {
        return std::ranges::any_of(spans, [tick](const RunSpan& span)
            {
                return static_cast<double>(span.First) <= tick && tick < static_cast<double>(span.Last);
            });
    }

    auto HoldSample(RunPose& pose, const RunSample& sample) -> void
    {
        pose.Phase = RunPhase::Playing;
        for (const QuantizedPoseObject& object : sample.Objects) pose.Objects.push_back(Held(object));
        pose.Held = pose.Objects.size();
    }

    auto ChooseGhostTeam(std::span<const PoseObject> objects) -> std::uint8_t
    {
        for (const PoseObject& object : objects)
        {
            if (object.Role == PoseRole::Biped) return object.Team;
        }

        return objects.empty() ? k_NoTeam : objects.front().Team;
    }

    // return: The part the ghost drops by. Only a Child can be dropped, and one with no part (a recording before version 3) is a weapon in hand.
    auto GhostPartOf(const PoseObject& object) -> PosePart
    {
        if (object.Role != PoseRole::Child) return PosePart::Unknown;

        return object.Part == PosePart::Unknown ? PosePart::EquippedWeapon : object.Part;
    }

    auto CopyOffsets(std::uint32_t copies, float spacing) -> std::vector<Vec3>
    {
        // The odd side of the smallest square around the runs that holds every copy.
        auto side{ static_cast<std::int32_t>(std::ceil(std::sqrt(static_cast<double>(copies)))) };
        if (side % 2 == 0) ++side;
        const std::int32_t half{ side / 2 };

        std::vector<std::array<std::int32_t, 2>> cells{};
        cells.reserve(static_cast<std::size_t>(side) * static_cast<std::size_t>(side));
        for (std::int32_t row{ -half }; row <= half; ++row)
        {
            for (std::int32_t column{ -half }; column <= half; ++column) cells.push_back({ row, column });
        }

        std::ranges::stable_sort(cells, {}, [](const std::array<std::int32_t, 2>& cell) { return (std::max)(std::abs(cell[0]), std::abs(cell[1])); });

        std::vector<Vec3> offsets{};
        offsets.reserve(copies);
        for (std::size_t copy{ 0 }; copy < copies && copy < cells.size(); ++copy)
        {
            offsets.push_back(Vec3{ .X = static_cast<float>(cells[copy][1]) * spacing, .Y = static_cast<float>(cells[copy][0]) * spacing, .Z = 0.0f });
        }

        return offsets;
    }
}

export namespace Tests::Support::TheaterOracle
{
    // return: What each run takes from a block, as DistributeBlock of the product did.
    auto DistributeBlock(const PoseBlockResult& block, const RunBlock& where,
        std::span<const RunLocation* const> runs) -> std::vector<RunShare>
    {
        std::vector<RunShare> shares(runs.size());
        for (RunShare& share : shares) share.Block = where;

        if (!block.Reason.empty())
        {
            for (RunShare& share : shares) share.Error = std::format("block {} of file {}: {}", where.Block, where.File, block.Reason);
            return shares;
        }

        for (std::size_t index{ 0 }; index < runs.size(); ++index)
        {
            const RunLocation& run{ *runs[index] };
            RunShare& share{ shares[index] };
            const std::uint64_t margin{ (std::max)(run.SampleEveryTicks, 1u) };
            const std::uint64_t first{ run.Entry.TickStart >= margin ? run.Entry.TickStart - margin : 0 };
            const std::uint64_t last{ run.Entry.TickEnd + margin };

            for (const auto& frame : block.Frames)
            {
                if (frame.MatchId != run.Entry.MatchId || frame.GameTick < first || frame.GameTick > last) continue;

                RunSample sample{ .GameTick = frame.GameTick };
                for (const QuantizedPoseObject* object : RunObjects(frame.Objects, run.Entry.Player))
                {
                    QuantizedPoseObject kept{ *object };
                    if (kept.Appearance && !share.Appearances.contains(kept.Handle))
                    {
                        share.Appearances.emplace(kept.Handle, *kept.Appearance);
                    }
                    kept.Appearance.reset();
                    sample.Objects.push_back(std::move(kept));
                }
                share.Samples.push_back(std::move(sample));
            }
        }

        return shares;
    }

    // Puts the share of a block into the window of its run, as ExtendWindow of the product did.
    auto ExtendWindow(RunRecording& window, std::span<const PoseReaderState> files, RunShare share) -> void
    {
        const RunLocation& run{ window.Location };
        const std::size_t position{ PositionIn(run, share.Block) };
        if (position >= run.Blocks.size() || std::ranges::find(window.Blocks, share.Block) != window.Blocks.end()) return;

        const auto next{ std::ranges::find_if(window.Blocks, [&](const RunBlock& block) { return PositionIn(run, block) > position; }) };
        window.Blocks.insert(next, share.Block);

        if (!share.Error.empty())
        {
            if (std::ranges::find(window.Errors, share.Error) == window.Errors.end()) window.Errors.push_back(std::move(share.Error));
        }
        else
        {
            // Blocks are in tick order, but two of them (or a clock that went back) can repeat a tick: the first one read stays.
            std::ranges::stable_sort(share.Samples, {}, &RunSample::GameTick);
            const std::ptrdiff_t middle{ static_cast<std::ptrdiff_t>(window.Samples.size()) };
            window.Samples.insert(window.Samples.end(), std::make_move_iterator(share.Samples.begin()), std::make_move_iterator(share.Samples.end()));
            std::ranges::inplace_merge(window.Samples.begin(), window.Samples.begin() + middle, window.Samples.end(), {}, &RunSample::GameTick);
            const auto repeated{ std::ranges::unique(window.Samples, {}, &RunSample::GameTick) };
            window.Samples.erase(repeated.begin(), repeated.end());

            for (auto& [handle, appearance] : share.Appearances) window.Appearances.emplace(handle, std::move(appearance));
        }

        Cover(window, files);
    }

    // return: The poses of a run at these seconds of its clock, as PoseAt of the product did.
    auto PoseAt(const RunRecording& recording, double seconds, const PlayOptions& options = {}) -> RunPose
    {
        const IndexEntry& entry{ recording.Location.Entry };
        const double elapsed{ std::isfinite(seconds) ? (std::max)(seconds, 0.0) : 0.0 };
        RunPose pose{ .GameTick = static_cast<double>(entry.TickStart) + (elapsed * static_cast<double>(k_TicksPerSecond)) };
        if (entry.TickEnd < entry.TickStart || pose.GameTick > static_cast<double>(entry.TickEnd))
        {
            pose.Phase = RunPhase::Ended;
            return pose;
        }

        if (recording.IsWindow && !IsCovered(recording.Covered, pose.GameTick))
        {
            pose.Phase = RunPhase::Pending;
            return pose;
        }

        const std::vector<RunSample>& samples{ recording.Samples };
        const auto later{ std::ranges::upper_bound(samples, pose.GameTick, {}, [](const RunSample& sample)
            {
                return static_cast<double>(sample.GameTick);
            }) };
        const double maxGap{ static_cast<double>(options.MaxGapTicks) };

        // Before the first sample (the recorder starts within a sample of the run): the first one is held.
        if (later == samples.begin())
        {
            if (later != samples.end() && static_cast<double>(later->GameTick) - pose.GameTick <= maxGap) HoldSample(pose, *later);
            return pose;
        }

        const RunSample& a{ *std::prev(later) };
        const double sinceA{ pose.GameTick - static_cast<double>(a.GameTick) };
        const bool isHole{ later == samples.end() || static_cast<double>(later->GameTick - a.GameTick) > maxGap };
        if (isHole)
        {
            if (sinceA <= maxGap) HoldSample(pose, a);
            return pose;
        }

        const RunSample& b{ *later };
        const double gap{ static_cast<double>(b.GameTick - a.GameTick) };
        const double fraction{ sinceA / gap };
        const double maxStep{ static_cast<double>(options.TeleportStepPerTick) * gap };

        std::unordered_map<std::uint32_t, const QuantizedPoseObject*> next{};
        for (const QuantizedPoseObject& object : b.Objects) next.emplace(object.Handle, &object);

        pose.Phase = RunPhase::Playing;
        for (const QuantizedPoseObject& object : a.Objects)
        {
            const auto found{ next.find(object.Handle) };
            const bool isBlended{ found != next.end() && found->second->Positions.size() == object.Positions.size() && !object.Positions.empty() &&
                found->second->Rotations.size() == object.Rotations.size() && RootStep(object, *found->second) <= maxStep };
            if (isBlended)
            {
                pose.Objects.push_back(Blended(object, *found->second, fraction));
                ++pose.Blended;
            }
            else
            {
                pose.Objects.push_back(Held(object));
                ++pose.Held;
            }
        }

        return pose;
    }

    // Fills the frame with the ghosts of the poses, as FillGhostFrame of the product did.
    auto FillGhostFrame(std::span<const RunPose> poses, std::uint32_t copies, float spacing, GhostFrame& frame) -> void
    {
        const auto isGhost{ [](const RunPose& pose) { return pose.Phase == RunPhase::Playing && !pose.Objects.empty(); } };
        const auto runs{ static_cast<std::size_t>(std::ranges::count_if(poses, isGhost)) };
        const std::vector<Vec3> offsets{ copies <= 1 || runs == 0 ? std::vector<Vec3>{ Vec3{} } : CopyOffsets(copies, spacing) };
        const std::size_t total{ copies <= 1 ? runs : (std::min)(runs * offsets.size(), k_MaxGhosts) };

        frame.Ghosts.resize(total);
        std::size_t index{ 0 };
        for (std::size_t copy{ 0 }; copy < offsets.size() && index < total; ++copy)
        {
            const Vec3& offset{ offsets[copy] };
            for (const RunPose& pose : poses)
            {
                if (!isGhost(pose)) continue;
                if (index >= total) break;

                GhostPose& ghost{ frame.Ghosts[index++] };
                ghost.Objects.resize(pose.Objects.size());
                for (std::size_t objectIndex{ 0 }; objectIndex < pose.Objects.size(); ++objectIndex)
                {
                    const PoseObject& object{ pose.Objects[objectIndex] };
                    GhostObject& made{ ghost.Objects[objectIndex] };
                    made.DefinitionTag = object.DefinitionIndex;
                    // note: The assignment keeps the memory the nodes already have.
                    made.Nodes = object.Nodes;
                    made.Team = object.Team;
                    made.IsBiped = object.Role == PoseRole::Biped;
                    made.Part = GhostPartOf(object);

                    // The first copy is the runs as recorded: its nodes are not touched, as RepeatGhosts leaves them.
                    if (copy == 0) continue;
                    for (BoneMatrix& node : made.Nodes)
                    {
                        node.Translation[0] += offset.X;
                        node.Translation[1] += offset.Y;
                        node.Translation[2] += offset.Z;
                    }
                }

                ghost.Team = ChooseGhostTeam(pose.Objects);
            }
        }
    }
}
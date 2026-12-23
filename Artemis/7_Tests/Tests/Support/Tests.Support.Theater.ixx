export module Tests.Support.Theater;

import Common.Engine.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Blam.Layout.Pose.System;
import Tests.Support.Pose;
import std;

// What the tests of the theater share: a folder of their own, runs of objects that move at random, and the .gpose and the .gidx that hold them.

namespace
{
    namespace Codec = ::Blam::Layout::Pose::System;

    using Engine::Render::DrawCapture::Type::GhostFrame;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using ::Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using ::Blam::Layout::Pose::Type::PoseBlock;
    using ::Blam::Layout::Pose::Type::PoseFileInfo;
    using ::Blam::Layout::Pose::Type::PoseFrame;
    using ::Blam::Layout::Pose::Type::PoseObject;
    using ::Blam::Layout::Pose::Type::PosePart;
    using ::Blam::Layout::Pose::Type::PoseReaderState;
    using ::Blam::Layout::Pose::Type::PoseRole;
    using ::Blam::Layout::Pose::Type::PoseWriterState;
    using ::Blam::Layout::Pose::Type::QuantizedPoseFrame;

    using Common::Engine::Type::k_NoHandle;
}

export namespace Tests::Support::Theater
{
    // The process and the match of the files, and the ticks between two samples.
    inline constexpr std::uint32_t k_ScenePid{ 4242 };
    inline constexpr std::uint32_t k_SceneMatch{ 7 };
    inline constexpr std::uint32_t k_ScenePeriod{ 2 };

    // A folder of its own under the temporary folder, removed at the end of the test.
    struct TemporaryFolder
    {
        std::filesystem::path Path{};

        explicit TemporaryFolder(std::string_view name)
            : Path{ std::filesystem::temp_directory_path() / std::format("ArtemisTheater_{}_{}", name, std::chrono::steady_clock::now().time_since_epoch().count()) }
        {
            std::filesystem::create_directories(this->Path);
        }

        ~TemporaryFolder()
        {
            std::error_code error{};
            std::filesystem::remove_all(this->Path, error);
        }

        auto Touch(std::string_view name, std::string_view text = {}) const -> std::filesystem::path
        {
            const std::filesystem::path file{ this->Path / name };
            std::ofstream{ file, std::ios::binary } << text;
            return file;
        }
    };

    // The blocks of a .gpose, each with its frames.
    struct SceneBlocks : std::vector<std::vector<QuantizedPoseFrame>>
    {
        using vector::vector;
    };

    // A .gpose in memory and what OpenReader says of it.
    struct SceneFile
    {
        std::string Bytes{};
        PoseReaderState State{};
    };

    auto WriteScene(const SceneBlocks& blocks) -> SceneFile
    {
        std::ostringstream stream{};
        PoseWriterState written{};
        Codec::WriteFileHeader(stream, written, PoseFileInfo{ .Pid = k_ScenePid, .StartUnixSeconds = 1, .SampleEveryTicks = k_ScenePeriod });
        for (const std::vector<QuantizedPoseFrame>& block : blocks)
        {
            for (const QuantizedPoseFrame& frame : block) Codec::WriteFrame(stream, written, frame);
            Codec::Flush(stream, written);
        }
        Codec::WriteFooter(stream, written);

        SceneFile file{ .Bytes = stream.str() };
        std::istringstream reader{ file.Bytes };
        Codec::OpenReader(reader, file.State);
        return file;
    }

    // return: A flat block with these frames, as ReadPoses gives one.
    auto MakePoseBlock(std::span<const QuantizedPoseFrame> frames) -> std::shared_ptr<const PoseBlock>
    {
        const std::shared_ptr<PoseBlock> block{ std::make_shared<PoseBlock>() };
        std::size_t objects{ 0 };
        std::size_t nodes{ 0 };
        std::size_t scales{ 0 };
        for (const auto& frame : frames)
        {
            objects += frame.Objects.size();
            for (const auto& object : frame.Objects)
            {
                nodes += object.Positions.size();
                scales += object.Scales.size();
            }
        }

        // Reserved whole first: the spans point into the arrays.
        block->Objects.reserve(objects);
        block->Positions.reserve(nodes);
        block->Rotations.reserve(nodes);
        block->Scales.reserve(scales);
        for (const auto& frame : frames)
        {
            const std::size_t firstObject{ block->Objects.size() };
            for (const auto& object : frame.Objects)
            {
                const std::size_t firstNode{ block->Positions.size() };
                const std::size_t firstScale{ block->Scales.size() };
                block->Positions.insert(block->Positions.end(), object.Positions.begin(), object.Positions.end());
                block->Rotations.insert(block->Rotations.end(), object.Rotations.begin(), object.Rotations.end());
                block->Scales.insert(block->Scales.end(), object.Scales.begin(), object.Scales.end());
                block->Objects.push_back({ .Handle = object.Handle, .OwnerPlayer = object.OwnerPlayer, .ParentHandle = object.ParentHandle, .Role = object.Role,
                    .Part = object.Part, .Team = object.Team, .DefinitionIndex = object.DefinitionIndex,
                    .Positions = { block->Positions.data() + firstNode, object.Positions.size() },
                    .Rotations = { block->Rotations.data() + firstNode, object.Rotations.size() },
                    .Scales = { block->Scales.data() + firstScale, object.Scales.size() } });
            }
            block->Frames.push_back({ .MatchId = frame.MatchId, .GameTick = frame.GameTick,
                .Objects = { block->Objects.data() + firstObject, frame.Objects.size() } });
        }
        return block;
    }

    // The player of a run and its biped. Each run has its own.
    auto PlayerOf(std::uint32_t run) -> std::uint32_t
    {
        return ((run + 1) << 16) | (run + 1);
    }

    auto BipedOf(std::uint32_t run) -> std::uint32_t
    {
        return 0xE0000000u + (run * 0x100u);
    }

    // How the objects of a scene move from one sample to the next.
    struct SceneMotion
    {
        // The most each axis of a node moves, in world units, and the most a node turns, in radians.
        float Step{ 0.1f };
        double Turn{ 0.05 };
        // Whether the nodes have a scale each.
        bool IsScaled{ false };
    };

    // The objects of a run in a match, which walk at random. The first object is its biped and the others are its children.
    class SceneRun
    {
    public:
        // param nodes: The nodes of each object of the run.
        SceneRun(std::uint32_t run, std::span<const std::size_t> nodes, std::mt19937& random) : m_Random(random)
        {
            std::uniform_real_distribution<float> spread{ -1.0f, 1.0f };
            for (std::size_t index{ 0 }; index < nodes.size(); ++index)
            {
                PoseObject object{ Tests::Support::Pose::MakeObject(BipedOf(run) + static_cast<std::uint32_t>(index), nodes[index], random, spread(random), spread(random),
                    spread(random)) };
                object.OwnerPlayer = PlayerOf(run);
                object.Role = index == 0 ? PoseRole::Biped : PoseRole::Child;
                object.ParentHandle = index == 0 ? k_NoHandle : BipedOf(run);
                object.Part = index == 0 ? PosePart::Unknown : (index % 2 == 0 ? PosePart::UnequippedWeapon : PosePart::EquippedWeapon);
                object.Team = static_cast<std::uint8_t>(run % 2);
                m_Objects.push_back(std::move(object));
            }
        }

        // The objects now. A test may add, drop and reorder them between two moves.
        std::vector<PoseObject> m_Objects{};

        // Moves every node of every object.
        auto Move(const SceneMotion& motion) -> void
        {
            std::uniform_real_distribution<float> step{ -motion.Step, motion.Step };
            std::uniform_real_distribution<double> turn{ -motion.Turn, motion.Turn };
            std::uniform_real_distribution<float> scale{ 0.5f, 2.0f };
            for (PoseObject& object : m_Objects)
            {
                for (BoneMatrix& node : object.Nodes)
                {
                    for (float& axis : node.Translation) axis += step(m_Random);

                    std::array<double, 4> quaternion{ Tests::Support::Pose::QuaternionOf(node.Rotation) };
                    for (double& component : quaternion) component += turn(m_Random);
                    node.Rotation = Tests::Support::Pose::RotationOf(quaternion[0], quaternion[1], quaternion[2], quaternion[3]);
                    if (motion.IsScaled) node.Scale = scale(m_Random);
                }
            }
        }

    private:
        std::mt19937& m_Random;
    };

    // return: The frame of the match at a tick, with the objects of the runs.
    auto SceneFrame(std::uint32_t tick, std::span<const SceneRun> runs) -> QuantizedPoseFrame
    {
        PoseFrame frame{ .MatchId = k_SceneMatch, .GameTick = tick, .MapId = 0x10 };
        for (const SceneRun& run : runs) frame.Objects.insert(frame.Objects.end(), run.m_Objects.begin(), run.m_Objects.end());
        return Codec::Quantize(frame);
    }

    // return: Blocks of frames from tick 0 where the runs move at random.
    auto WalkScene(std::vector<SceneRun>& runs, std::size_t blocks, std::size_t frames, const SceneMotion& motion) -> SceneBlocks
    {
        SceneBlocks scene(blocks);
        std::uint32_t tick{ 0 };
        for (std::vector<QuantizedPoseFrame>& block : scene)
        {
            for (std::size_t frame{ 0 }; frame < frames; ++frame)
            {
                block.push_back(SceneFrame(tick, runs));
                tick += k_ScenePeriod;
                for (SceneRun& run : runs) run.Move(motion);
            }
        }
        return scene;
    }

    // return: The text of a .gidx with a run per player, each from its first tick to its last one.
    auto SceneIndex(std::span<const std::array<std::uint32_t, 2>> ticks) -> std::string
    {
        std::string text{ "#gidx\t1\tscene\nepisode\tupdate\tpid\tmatch_id\ttick_start\ttick_end\tplayer\treturn\ttook\tcaptured\tterminated\n" };
        for (std::uint32_t run{ 0 }; run < ticks.size(); ++run)
        {
            text += std::format("{0}\t{0}\t{1}\t{2}\t{3}\t{4}\t0x{5:08X}\t1.0\t0\t0\t0\n", run + 1, k_ScenePid, k_SceneMatch, ticks[run][0], ticks[run][1], PlayerOf(run));
        }
        return text;
    }

    // return: Whether the nodes are the same, every byte of them.
    auto IsSameNodes(std::span<const BoneMatrix> a, std::span<const BoneMatrix> b) -> bool
    {
        static_assert(sizeof(BoneMatrix) == 13 * sizeof(float));
        return std::ranges::equal(std::as_bytes(a), std::as_bytes(b));
    }

    // return: Where the two frames differ, empty when they are the same.
    auto Difference(const GhostFrame& made, const GhostFrame& expected) -> std::string
    {
        if (made.Ghosts.size() != expected.Ghosts.size()) return std::format("{} ghosts and {}", made.Ghosts.size(), expected.Ghosts.size());

        for (std::size_t ghost{ 0 }; ghost < made.Ghosts.size(); ++ghost)
        {
            const GhostPose& a{ made.Ghosts[ghost] };
            const GhostPose& b{ expected.Ghosts[ghost] };
            if (a.Team != b.Team || a.Objects.size() != b.Objects.size()) return std::format("the team or the objects of ghost {}", ghost);

            for (std::size_t index{ 0 }; index < a.Objects.size(); ++index)
            {
                const GhostObject& c{ a.Objects[index] };
                const GhostObject& d{ b.Objects[index] };
                const bool isSame{ c.DefinitionTag == d.DefinitionTag && c.Team == d.Team && c.IsBiped == d.IsBiped && c.Part == d.Part };
                if (!isSame || !IsSameNodes(c.Nodes, d.Nodes)) return std::format("object {} of ghost {}", index, ghost);
            }
        }
        return {};
    }
}
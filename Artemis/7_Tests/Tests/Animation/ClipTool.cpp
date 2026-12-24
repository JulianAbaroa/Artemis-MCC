#include <gtest/gtest.h>

import Common.Json.Type;
import Common.Json.System;
import Common.Math.Type;
import Common.Math.System;
import Common.Text.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Bvh.Type;
import Animation.Bvh.System;
import Animation.Retarget.Type;
import Animation.Retarget.System;
import Animation.Feet.Type;
import Animation.Feet.System;
import Tests.Support.Animation;
import std;

// The part of Tools/clip.py that needs the code of the player: it turns a .bvh into a .gclip and gives the places of the nodes of a clip to draw them. Not a
// test: DISABLED_, and the tool starts it with the path of its request (JSON) in ARTEMIS_CLIP_REQUEST. The answer is a JSON file next to it.

namespace
{
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Common::Math::Type::Vec3;
    using Animation::Clip::Type::BoneTrack;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::NodeRole;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::ClipReading;
    using Animation::Player::Type::BodyPart;
    using Animation::Player::Type::ClipBinding;
    using Animation::Player::Type::NodePose;
    using Animation::Bvh::Type::BvhReading;
    using Animation::Retarget::Type::NamesReading;
    using Animation::Retarget::Type::RetargetOptions;
    using Animation::Retarget::Type::RetargetResult;
    using Animation::Retarget::Type::UpAxis;
    using Animation::Feet::Type::PlantResult;
    using Tests::Support::Animation::LoadedRig;

    using Common::Math::System::Distance;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Text::System::JsonEscape;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::ParseClip;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::BlendPoses;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeMask;
    using Animation::Player::System::MakeRestPose;
    using Animation::Player::System::SampleClip;
    using Animation::Bvh::System::ParseBvh;
    using Animation::Retarget::System::CloseLoop;
    using Animation::Retarget::System::ParseNames;
    using Animation::Retarget::System::RemoveTravel;
    using Animation::Retarget::System::Retarget;
    using Animation::Feet::System::PlantFeet;
    using Tests::Support::Animation::DataFolder;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::ReadText;
    using Tests::Support::Animation::SpartanRig;
    using Tests::Support::Animation::Variable;

    // Seconds a gesture takes to come in over the clip under it and to go out, as the actors play it.
    constexpr double k_GestureEnter{ 0.25 };
    constexpr double k_GestureExit{ 0.35 };

    auto TextOf(const JsonNode& request, std::string_view name) -> std::string
    {
        const JsonNode* const item{ FindItem(request, name) };
        return item != nullptr ? item->Text : std::string{};
    }

    auto NumberOf(const JsonNode& request, std::string_view name) -> std::optional<double>
    {
        const JsonNode* const item{ FindItem(request, name) };
        return item != nullptr ? std::optional{ item->Number } : std::nullopt;
    }

    auto FrameOf(const JsonNode& request, std::string_view name) -> std::optional<std::size_t>
    {
        const std::optional<double> number{ NumberOf(request, name) };
        return number ? std::optional{ static_cast<std::size_t>(*number) } : std::nullopt;
    }

    auto IsAsked(const JsonNode& request, std::string_view name) -> bool
    {
        const JsonNode* const item{ FindItem(request, name) };
        return item != nullptr && item->IsTrue;
    }

    auto WriteText(const std::filesystem::path& path, std::string_view text) -> void
    {
        std::ofstream file{ path, std::ios::binary };
        file << text;
        EXPECT_TRUE(file.good()) << path;
    }

    auto ListOf(std::span<const std::string> names) -> std::string
    {
        std::string text{ "[" };
        for (const std::string& name : names) text += std::format("{}\"{}\"", text.size() > 1 ? "," : "", JsonEscape(name));
        return text + "]";
    }

    auto ProblemOf(std::string_view problem) -> std::string
    {
        return std::format("{{\"problem\":\"{}\"}}", JsonEscape(problem));
    }

    // The most a bone turns (degrees) and a node moves (world units) from one frame of a clip to the next.
    struct FrameStep
    {
        double Turn{};
        std::string TurnBone{};
        double Move{};
        std::string MoveNode{};
    };

    // param from, to: Frames of the clip. The step of a loop from its last one to the first is its seam.
    auto StepOf(const AnimationClip& clip, const Rig& rig, std::size_t from, std::size_t to) -> FrameStep
    {
        FrameStep step{};
        for (const BoneTrack& bone : clip.Bones)
        {
            if (bone.Turns.Values.size() <= (std::max)(from, to)) continue;
            const std::array<double, 4> between{ MultiplyQuaternions(bone.Turns.Values[to], InverseQuaternion(bone.Turns.Values[from])) };
            const double turn{ 2.0 * std::atan2(std::hypot(between[0], between[1], between[2]), std::abs(between[3])) * 180.0 / std::numbers::pi };
            if (turn > step.Turn) step = FrameStep{ .Turn = turn, .TurnBone = bone.Node, .Move = step.Move, .MoveNode = step.MoveNode };
        }

        const ClipBinding binding{ BindClip(clip, rig) };
        std::vector<BoneMatrix> before(rig.Names.size());
        std::vector<BoneMatrix> after(rig.Names.size());
        EXPECT_TRUE(ComposePose(rig, SampleClip(clip, binding, rig, static_cast<double>(from) / clip.Fps), Origin(), before));
        EXPECT_TRUE(ComposePose(rig, SampleClip(clip, binding, rig, static_cast<double>(to) / clip.Fps), Origin(), after));
        for (std::size_t node{ 0 }; node < after.size(); ++node)
        {
            const double move{ Distance(PositionOf(before[node]), PositionOf(after[node])) };
            if (move > step.Move) step = FrameStep{ .Turn = step.Turn, .TurnBone = step.TurnBone, .Move = move, .MoveNode = rig.Names[node] };
        }
        return step;
    }

    // return: The seam of a loop and its fastest step anywhere else, as JSON. Null for a clip that is not a loop.
    auto SeamText(const AnimationClip& clip, const Rig& rig) -> std::string
    {
        const std::size_t frames{ clip.Hips.Values.size() };
        if (!clip.IsLooping || frames < 2) return "null";

        FrameStep fastest{};
        for (std::size_t frame{ 0 }; frame + 1 < frames; ++frame)
        {
            const FrameStep step{ StepOf(clip, rig, frame, frame + 1) };
            if (step.Turn > fastest.Turn) fastest = FrameStep{ .Turn = step.Turn, .TurnBone = step.TurnBone, .Move = fastest.Move, .MoveNode = fastest.MoveNode };
            if (step.Move > fastest.Move) fastest = FrameStep{ .Turn = fastest.Turn, .TurnBone = fastest.TurnBone, .Move = step.Move, .MoveNode = step.MoveNode };
        }
        const auto textOf = [](const FrameStep& step) -> std::string
        {
            return std::format("{{\"turn\":{},\"bone\":\"{}\",\"move\":{},\"node\":\"{}\"}}", step.Turn, step.TurnBone, step.Move, step.MoveNode);
        };
        return std::format("{{\"seam\":{},\"fastest\":{}}}", textOf(StepOf(clip, rig, frames - 1, 0)), textOf(fastest));
    }

    auto Convert(const JsonNode& request, const Rig& rig) -> std::string
    {
        const BvhReading source{ ParseBvh(ReadText(TextOf(request, "in"))) };
        if (!source.Motion) return ProblemOf(source.Problem);

        const NamesReading names{ ParseNames(ReadText(DataFolder("Skeletons") / "humanoid_names.json")) };
        if (names.Conventions.empty()) return ProblemOf(names.Problem);

        const std::string up{ TextOf(request, "up") };
        RetargetOptions options{ .Name = TextOf(request, "name"), .Skeleton = "spartan_reach", .IsLooping = IsAsked(request, "loop") };
        options.MaxFps = NumberOf(request, "fps").value_or(options.MaxFps);
        options.Up = up == "y" ? UpAxis::Y : (up == "z" ? UpAxis::Z : UpAxis::Auto);
        options.RestFrame = FrameOf(request, "rest");
        options.FirstFrame = FrameOf(request, "first");
        options.LastFrame = FrameOf(request, "last");
        RetargetResult result{ Retarget(*source.Motion, names.Conventions, rig, options) };
        if (!result.Clip) return ProblemOf(result.Problem);

        CloseLoop(*result.Clip);
        PlantResult planted{};
        if (IsAsked(request, "feet"))
        {
            planted = PlantFeet(*result.Clip, rig, {});
            if (!planted.Clip) return ProblemOf(planted.Problem);
            result.Clip = std::move(planted.Clip);
        }

        // After the feet: they stand on a floor the body goes over.
        const Vec3 travel{ IsAsked(request, "in_place") ? RemoveTravel(*result.Clip) : Vec3{} };
        WriteText(TextOf(request, "out"), FormatClip(*result.Clip));
        return std::format("{{\"problem\":\"\",\"convention\":\"{}\",\"scale\":{},\"frames\":{},\"fps\":{},\"ignored\":{},\"empty\":{},\"stands\":{},\"lifted\":{},\"travel\":[{},{}],\"loop\":{}}}", result.Convention, result.Scale,
            result.Clip->Hips.Values.size(), result.Clip->Fps, ListOf(result.IgnoredJoints), ListOf(result.EmptySlots), planted.Stands, planted.Lifted, travel.X, travel.Y, SeamText(*result.Clip, rig));
    }

    // return: Where the nodes are and where the head looks.
    auto FrameText(const Rig& rig, std::span<const BoneMatrix> nodes) -> std::string
    {
        std::string text{ "{\"nodes\":[" };
        for (std::size_t node{ 0 }; node < nodes.size(); ++node)
        {
            const std::array<float, 3>& place{ nodes[node].Translation };
            text += std::format("{}[{:.5f},{:.5f},{:.5f}]", node > 0 ? "," : "", place[0], place[1], place[2]);
        }

        // The axes of the node at rest say how much of each one is forward in the model.
        const auto head{ static_cast<std::size_t>(FindSlot(rig, "head")) };
        std::array<float, 3> look{};
        for (std::size_t basis{ 0 }; basis < 3; ++basis)
        {
            for (std::size_t axis{ 0 }; axis < 3; ++axis) look[axis] += rig.Rest[head].Rotation[basis * 3] * nodes[head].Rotation[basis * 3 + axis];
        }
        return text + std::format("],\"look\":[{:.5f},{:.5f},{:.5f}]}}", look[0], look[1], look[2]);
    }

    auto Pose(const JsonNode& request, const Rig& rig) -> std::string
    {
        const ClipReading reading{ ParseClip(ReadText(TextOf(request, "in"))) };
        if (!reading.Clip) return ProblemOf(reading.Problem);

        const AnimationClip& clip{ *reading.Clip };
        const ClipBinding binding{ BindClip(clip, rig) };

        // Another clip that goes on under this one, which then moves only from the waist up.
        const std::string under{ TextOf(request, "under") };
        const ClipReading base{ under.empty() ? ClipReading{} : ParseClip(ReadText(under)) };
        if (!under.empty() && !base.Clip) return ProblemOf(base.Problem);
        const ClipBinding baseBinding{ base.Clip ? BindClip(*base.Clip, rig) : ClipBinding{} };
        const std::vector<float> mask{ MakeMask(rig, BodyPart::WaistUp) };

        std::string parents{};
        std::string deform{};
        for (std::size_t node{ 0 }; node < rig.Names.size(); ++node)
        {
            parents += std::format("{}{}", node > 0 ? "," : "", rig.Parents[node]);
            if (rig.Roles[node] == NodeRole::Deform) deform += std::format("{}{}", deform.empty() ? "" : ",", node);
        }

        std::vector<BoneMatrix> nodes(rig.Names.size());
        EXPECT_TRUE(ComposePose(rig, MakeRestPose(rig), Origin(), nodes));
        std::string text{ std::format("{{\"problem\":\"\",\"duration\":{},\"loop\":{},\"missing\":{},\"names\":{},\"parents\":[{}],\"deform\":[{}],\"rest\":{},\"frames\":[", clip.Duration, clip.IsLooping,
            ListOf(binding.Missing), ListOf(rig.Names), parents, deform, FrameText(rig, nodes)) };

        const double fps{ NumberOf(request, "fps").value_or(30.0) };
        const auto count{ static_cast<std::size_t>(std::round(clip.Duration * fps)) + (clip.IsLooping ? 0 : 1) };
        for (std::size_t frame{ 0 }; frame < count; ++frame)
        {
            const double time{ (std::min)(static_cast<double>(frame) / fps, clip.Duration) };
            NodePose pose{ SampleClip(clip, binding, rig, time) };
            if (base.Clip)
            {
                const double share{ std::clamp((std::min)(time / k_GestureEnter, (clip.Duration - time) / k_GestureExit), 0.0, 1.0) };
                const NodePose below{ SampleClip(*base.Clip, baseBinding, rig, ClipTime(*base.Clip, time, 1.0)) };
                pose = BlendPoses(rig, below, pose, static_cast<float>(share * share * (3.0 - (2.0 * share))), mask);
            }
            EXPECT_TRUE(ComposePose(rig, pose, Origin(), nodes));
            text += (frame > 0 ? "," : "") + FrameText(rig, nodes);
        }
        return text + "]}";
    }
}

TEST(DISABLED_ClipTool, Run)
{
    const std::filesystem::path path{ Variable("ARTEMIS_CLIP_REQUEST") };
    const JsonReading request{ ReadJson(ReadText(path)) };
    ASSERT_TRUE(request.Root) << "run it with Tools/clip.py: " << request.Problem;

    const LoadedRig& spartan{ SpartanRig() };
    std::string answer{ ProblemOf(spartan.Reason) };
    if (spartan.Reason.empty()) answer = TextOf(*request.Root, "mode") == "convert" ? Convert(*request.Root, spartan.Body) : Pose(*request.Root, spartan.Body);
    WriteText(path.parent_path() / "answer.json", answer);
}
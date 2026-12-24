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
import Animation.Contact.Type;
import Animation.Contact.System;
import Tests.Support.Animation;
import Tests.Support.SolidView;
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
    using Animation::Contact::Type::ContactBody;
    using Animation::Contact::Type::ContactReading;
    using Animation::Contact::Type::PartContact;
    using Animation::Contact::Type::SkinVertex;
    using Tests::Support::Animation::LoadedRig;
    using Tests::Support::SolidView::Color;
    using Tests::Support::SolidView::View;

    using Common::Math::System::Add;
    using Common::Math::System::Distance;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Subtract;
    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Text::System::JsonEscape;
    using Animation::Skeleton::System::FindNode;
    using Animation::Skeleton::System::FindSlot;
    using Animation::Clip::System::FormatClip;
    using Animation::Clip::System::ParseClip;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::BlendPoses;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::MakeMask;
    using Animation::Player::System::SampleClip;
    using Animation::Bvh::System::ParseBvh;
    using Animation::Retarget::System::CloseLoop;
    using Animation::Retarget::System::ParseNames;
    using Animation::Retarget::System::RemoveTravel;
    using Animation::Retarget::System::Retarget;
    using Animation::Feet::System::PlantFeet;
    using Animation::Contact::System::FindContacts;
    using Animation::Contact::System::PartName;
    using Animation::Contact::System::SkinMesh;
    using Tests::Support::Animation::DataFolder;
    using Tests::Support::Animation::Origin;
    using Tests::Support::Animation::PositionOf;
    using Tests::Support::Animation::ReadText;
    using Tests::Support::Animation::SpartanBody;
    using Tests::Support::Animation::SpartanRig;
    using Tests::Support::Animation::Variable;
    using Tests::Support::SolidView::DrawSolid;
    using Tests::Support::SolidView::TowardAt;
    using Animation::Skeleton::Type::k_NoNode;

    // Seconds a gesture takes to come in over the clip under it and to go out, as the actors play it.
    constexpr double k_GestureEnter{ 0.25 };
    constexpr double k_GestureExit{ 0.35 };

    // A contact less deep than this says nothing (3 mm), and from this on it is painted red (1 cm), in world units.
    constexpr float k_LeastDepth{ 0.001f };
    constexpr float k_ShownDepth{ 0.0033f };

    // The height in the middle of an image of the whole body, and how far the hips go before it follows them.
    constexpr float k_MiddleHeight{ 0.36f };
    constexpr float k_FollowedTravel{ 0.2f };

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

    // return: Where the nodes are.
    auto PlacesText(std::span<const BoneMatrix> nodes) -> std::string
    {
        std::string text{ "[" };
        for (std::size_t node{ 0 }; node < nodes.size(); ++node)
        {
            const std::array<float, 3>& place{ nodes[node].Translation };
            text += std::format("{}[{:.5f},{:.5f},{:.5f}]", node > 0 ? "," : "", place[0], place[1], place[2]);
        }
        return text + "]";
    }

    auto ContactsText(std::span<const PartContact> contacts) -> std::string
    {
        std::string text{ "[" };
        for (const PartContact& contact : contacts)
        {
            if (contact.Depth < k_LeastDepth) break;
            text += std::format("{}{{\"first\":\"{}\",\"second\":\"{}\",\"depth\":{:.5f}}}", text.size() > 1 ? "," : "", PartName(contact.First), PartName(contact.Second), contact.Depth);
        }
        return text + "]";
    }

    // return: The view of a name: from the front, from its right, from its front and left, or from above with the front down.
    auto ViewOf(std::string_view name) -> View
    {
        if (name == "side") return View{ .Toward = TowardAt(-90.0) };
        if (name == "quarter") return View{ .Toward = TowardAt(50.0) };
        if (name == "top") return View{ .Toward = Vec3{ 0.0f, 0.0f, 1.0f }, .Up = Vec3{ -1.0f, 0.0f, 0.0f } };
        return View{ .Toward = TowardAt(0.0) };
    }

    // return: The left side bluish, the right one like sand and the rest gray, redder the deeper a triangle is in another part.
    auto ColorsOf(const Rig& rig, const ContactBody& body, std::span<const float> depths) -> std::vector<Color>
    {
        std::vector<Color> colors{};
        for (std::size_t index{ 0 }; index < body.Triangles.size(); ++index)
        {
            if (depths[index] >= k_ShownDepth)
            {
                colors.push_back(Color{ 235, 30, 30 });
                continue;
            }
            const SkinVertex& corner{ body.Vertices[body.Triangles[index][0]] };
            const std::string_view name{ rig.Names[corner.Nodes[static_cast<std::size_t>(std::ranges::max_element(corner.Weights) - corner.Weights.begin())]] };
            colors.push_back(name.starts_with("b_l_") ? Color{ 120, 160, 215 } : (name.starts_with("b_r_") ? Color{ 222, 180, 120 } : Color{ 200, 200, 204 }));
        }
        return colors;
    }

    // Draws the body in a pose from each of the views asked for, one image after another.
    // param middle: What is in the middle of the image.
    auto DrawBody(std::ostream& pixels, const JsonNode& request, const Rig& rig, std::span<const BoneMatrix> nodes, std::span<const float> depths, const Vec3& middle) -> void
    {
        const ContactBody& body{ SpartanBody() };
        const std::vector<Vec3> places{ SkinMesh(rig, body.Vertices, nodes) };
        const std::vector<Color> colors{ ColorsOf(rig, body, depths) };
        for (const JsonNode& name : FindItem(request, "views")->Items)
        {
            View view{ ViewOf(name.Text) };
            view.Middle = middle;
            view.Shown = static_cast<float>(NumberOf(request, "shown").value_or(view.Shown));
            view.Width = FrameOf(request, "width").value_or(0);
            view.Height = FrameOf(request, "height").value_or(0);
            const std::vector<std::uint8_t> image{ DrawSolid(view, places, body.Triangles, colors, name.Text != "top" && TextOf(request, "near").empty()) };
            pixels.write(reinterpret_cast<const char*>(image.data()), static_cast<std::streamsize>(image.size()));
        }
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

        const auto poseAt = [&](double time) -> NodePose
        {
            NodePose pose{ SampleClip(clip, binding, rig, time) };
            if (!base.Clip) return pose;

            const double share{ std::clamp((std::min)(time / k_GestureEnter, (clip.Duration - time) / k_GestureExit), 0.0, 1.0) };
            const NodePose below{ SampleClip(*base.Clip, baseBinding, rig, ClipTime(*base.Clip, time, 1.0)) };
            return BlendPoses(rig, below, pose, static_cast<float>(share * share * (3.0 - (2.0 * share))), mask);
        };

        // Every frame, or some moments spread over the clip. The last one of a loop is its beginning and is left out.
        const double fps{ NumberOf(request, "fps").value_or(30.0) };
        const auto count{ static_cast<std::size_t>(std::round(clip.Duration * fps)) + (clip.IsLooping ? 0 : 1) };
        const std::size_t moments{ (std::min)(FrameOf(request, "moments").value_or(count), count) };
        std::vector<double> times{};
        for (std::size_t moment{ 0 }; moment < moments; ++moment)
        {
            const std::size_t frame{ moments == count ? moment : (moment * (clip.IsLooping ? count : count - 1)) / (clip.IsLooping ? moments : (std::max<std::size_t>)(moments - 1, 1)) };
            times.push_back((std::min)(static_cast<double>(frame) / fps, clip.Duration));
        }

        std::vector<std::vector<BoneMatrix>> frames{};
        for (const double time : times)
        {
            std::vector<BoneMatrix>& nodes{ frames.emplace_back(rig.Names.size()) };
            EXPECT_TRUE(ComposePose(rig, poseAt(time), Origin(), nodes));
        }

        const std::string pixelsPath{ TextOf(request, "pixels") };
        const bool isMeasured{ !pixelsPath.empty() || IsAsked(request, "check") };
        if (isMeasured && SpartanBody().Triangles.empty()) return ProblemOf("The mesh of the spartan could not be read from the maps.");

        std::vector<ContactReading> contacts(frames.size());
        if (isMeasured)
        {
            std::vector<std::size_t> order(frames.size());
            std::iota(order.begin(), order.end(), std::size_t{ 0 });
            std::for_each(std::execution::par, order.begin(), order.end(), [&](std::size_t frame) { contacts[frame] = FindContacts(rig, SpartanBody(), frames[frame]); });
        }

        if (!pixelsPath.empty())
        {
            // A clip whose hips go far is followed: the marks of the floor show how it goes.
            const auto hips{ static_cast<std::size_t>(FindSlot(rig, "hips")) };
            const auto goneIn = [&](std::span<const BoneMatrix> nodes) -> Vec3
            {
                const Vec3 gone{ Subtract(PositionOf(nodes[hips]), PositionOf(rig.Rest[hips])) };
                return Vec3{ gone.X, gone.Y, 0.0f };
            };
            const bool isFollowed{ std::ranges::any_of(frames, [&](const auto& nodes) { return Length(goneIn(nodes)) > k_FollowedTravel; }) };
            const std::int16_t nearest{ FindNode(rig, TextOf(request, "near")) };
            std::ofstream pixels{ pixelsPath, std::ios::binary };
            for (std::size_t frame{ 0 }; frame < frames.size(); ++frame)
            {
                Vec3 middle{ Add(isFollowed ? goneIn(frames[frame]) : Vec3{}, Vec3{ 0.0f, 0.0f, k_MiddleHeight }) };
                if (nearest != k_NoNode) middle = PositionOf(frames[frame][static_cast<std::size_t>(nearest)]);
                DrawBody(pixels, request, rig, frames[frame], contacts[frame].TriangleDepths, middle);
            }
            EXPECT_TRUE(pixels.good()) << pixelsPath;
        }

        std::string text{ std::format("{{\"problem\":\"\",\"duration\":{},\"loop\":{},\"missing\":{},\"names\":{},\"frames\":[", clip.Duration, clip.IsLooping, ListOf(binding.Missing), ListOf(rig.Names)) };
        for (std::size_t frame{ 0 }; frame < frames.size(); ++frame)
        {
            text += std::format("{}{{\"time\":{},\"nodes\":{},\"contacts\":{}}}", frame > 0 ? "," : "", times[frame], PlacesText(frames[frame]), ContactsText(contacts[frame].Contacts));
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
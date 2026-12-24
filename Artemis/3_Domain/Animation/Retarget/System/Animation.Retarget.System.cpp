module Animation.Retarget.System;

import Common.Json.Type;
import Common.Json.System;
import Common.Math.Type;
import Common.Math.System;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Bvh.Type;
import Animation.Bvh.System;
import Animation.Retarget.Type;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::BoneTrack;
    using Animation::Clip::Type::TrackCurve;
    using Animation::Player::Type::ClipBinding;
    using Animation::Bvh::Type::BvhJoint;
    using Animation::Bvh::Type::BvhMotion;
    using Animation::Bvh::Type::BvhPose;
    using Animation::Retarget::Type::NameConvention;
    using Animation::Retarget::Type::NamesReading;
    using Animation::Retarget::Type::RetargetOptions;
    using Animation::Retarget::Type::RetargetResult;
    using Animation::Retarget::Type::UpAxis;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Math::System::Add;
    using Common::Math::System::Cross;
    using Common::Math::System::Distance;
    using Common::Math::System::Dot;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Normalize;
    using Common::Math::System::QuaternionAbout;
    using Common::Math::System::QuaternionBetween;
    using Common::Math::System::QuaternionOfRotation;
    using Common::Math::System::Scale;
    using Common::Math::System::Slerp;
    using Common::Math::System::Subtract;
    using Common::Math::System::Turn;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ComposePose;
    using Animation::Player::System::SampleClip;
    using Animation::Bvh::System::FramePose;
    using Animation::Bvh::System::OffsetPose;
    using Animation::Skeleton::System::FindSlot;
    using Common::Math::Type::k_WorldUp;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Skeleton::Type::k_NoTurn;

    // The joint of the file in each slot.
    struct SourceSlots : std::map<std::string, std::size_t, std::less<>>
    {
        using map::map;
    };

    // A direction of the performer this close to an axis of the file is that axis (25 degrees).
    constexpr float k_AxisCosine{ 0.9f };
    constexpr float k_Tiny{ 1e-6f };
    constexpr double k_MinFps{ 1.0 };

    // The length of the mean of the directions the hips face, from 0 to 1: over this the performer keeps facing one way (about 25 degrees to each side).
    constexpr double k_SameFacing{ 0.9 };

    // Without these there is no floor, no scale and no body.
    constexpr std::array<std::string_view, 7> k_NeededSlots{ "hips", "left_upper_leg", "left_lower_leg", "left_foot", "right_upper_leg", "right_lower_leg",
        "right_foot" };
    constexpr std::array<std::string_view, 3> k_FingerEnds{ "_proximal", "_intermediate", "_distal" };
    constexpr std::array<std::string_view, 4> k_FloorSlots{ "left_foot", "right_foot", "left_toes", "right_toes" };

    // The bones whose direction may differ between two rest poses, each one from its joint to the next. Without the second joint in both bodies the bone takes the
    // correction of the one before it, which is above it in the list.
    struct LimbBone
    {
        std::string_view From{};
        std::string_view To{};
        std::string_view Before{};
    };

    constexpr std::array<LimbBone, 20> k_LimbBones{ {
        { "upper_leg", "lower_leg", "" },
        { "lower_leg", "foot", "upper_leg" },
        { "upper_arm", "lower_arm", "" },
        { "lower_arm", "hand", "upper_arm" },
        { "hand", "middle_proximal", "lower_arm" },
        { "thumb_proximal", "thumb_intermediate", "hand" },
        { "thumb_intermediate", "thumb_distal", "thumb_proximal" },
        { "thumb_distal", "", "thumb_intermediate" },
        { "index_proximal", "index_intermediate", "hand" },
        { "index_intermediate", "index_distal", "index_proximal" },
        { "index_distal", "", "index_intermediate" },
        { "middle_proximal", "middle_intermediate", "hand" },
        { "middle_intermediate", "middle_distal", "middle_proximal" },
        { "middle_distal", "", "middle_intermediate" },
        { "ring_proximal", "ring_intermediate", "hand" },
        { "ring_intermediate", "ring_distal", "ring_proximal" },
        { "ring_distal", "", "ring_intermediate" },
        { "little_proximal", "little_intermediate", "hand" },
        { "little_intermediate", "little_distal", "little_proximal" },
        { "little_distal", "", "little_intermediate" } } };

    // return: The form names are compared in: without the namespace, only letters and digits, in lower case.
    auto Plain(std::string_view name) -> std::string
    {
        const std::size_t colon{ name.rfind(':') };
        if (colon != std::string_view::npos) name.remove_prefix(colon + 1);

        std::string plain{};
        for (const char c : name)
        {
            if (c >= 'A' && c <= 'Z') plain += static_cast<char>(c - 'A' + 'a');
            else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) plain += c;
        }
        return plain;
    }

    // return: The slot of a joint in a convention, or null.
    auto SlotOf(const NameConvention& convention, std::string_view joint) -> const std::string*
    {
        const std::string plain{ Plain(joint) };
        if (const auto found{ convention.Joints.find(plain) }; found != convention.Joints.end()) return &found->second;
        for (const std::string& prefix : convention.Prefixes)
        {
            if (!plain.starts_with(prefix)) continue;
            if (const auto found{ convention.Joints.find(plain.substr(prefix.size())) }; found != convention.Joints.end()) return &found->second;
        }
        return nullptr;
    }

    // The first joint of the file takes a slot two of them name.
    auto MatchJoints(const BvhMotion& motion, const NameConvention& convention) -> SourceSlots
    {
        SourceSlots slots{};
        for (std::size_t joint{ 0 }; joint < motion.Joints.size(); ++joint)
        {
            const std::string* const slot{ SlotOf(convention, motion.Joints[joint].Name) };
            if (slot != nullptr) slots.try_emplace(*slot, joint);
        }
        return slots;
    }

    // return: The axis of the file next to a direction, or the direction itself (unit) when none is.
    auto NearAxis(const Vec3& direction) -> Vec3
    {
        const Vec3 unit{ Normalize(direction, Vec3{}) };
        for (const Vec3& axis : { Vec3{ 1.0f, 0.0f, 0.0f }, Vec3{ 0.0f, 1.0f, 0.0f }, Vec3{ 0.0f, 0.0f, 1.0f } })
        {
            const float cosine{ Dot(unit, axis) };
            if (std::abs(cosine) > k_AxisCosine) return Scale(axis, cosine > 0.0f ? 1.0f : -1.0f);
        }
        return unit;
    }

    auto RestOf(const Rig& rig, std::string_view slot) -> Vec3
    {
        const std::array<float, 3>& place{ rig.Rest[static_cast<std::size_t>(FindSlot(rig, slot))].Translation };
        return Vec3{ place[0], place[1], place[2] };
    }

    // A performer in the axes of the model: its rest pose and what takes the frames of the file there.
    class Performer
    {
    public:
        Performer(const BvhMotion& motion, SourceSlots slots) : m_Motion(motion), m_Slots(std::move(slots)) {}

        // Finds the axes of the performer in its rest pose.
        // return: False when it does not stand.
        auto Stand(UpAxis asked, const std::optional<std::size_t>& restFrame) -> bool
        {
            m_Rest = restFrame ? FramePose(m_Motion, *restFrame) : OffsetPose(m_Motion);
            const auto at = [&](std::string_view slot) -> const Vec3& { return m_Rest.Positions[m_Slots.find(slot)->second]; };

            const Vec3 feet{ Scale(Add(at("left_foot"), at("right_foot")), 0.5f) };
            Vec3 up{ NearAxis(Subtract(at("hips"), feet)) };
            if (asked == UpAxis::Y) up = Vec3{ 0.0f, 1.0f, 0.0f };
            if (asked == UpAxis::Z) up = Vec3{ 0.0f, 0.0f, 1.0f };

            const Vec3 across{ NearAxis(Subtract(at("left_upper_leg"), at("right_upper_leg"))) };
            const Vec3 left{ Normalize(Subtract(across, Scale(up, Dot(across, up))), Vec3{}) };
            if (Length(up) < k_AxisCosine || Length(left) < k_AxisCosine) return false;

            // The images of the three axes of the file, one after the other.
            const Vec3 forward{ Cross(left, up) };
            m_Axes = QuaternionOfRotation({ forward.X, left.X, up.X, forward.Y, left.Y, up.Y, forward.Z, left.Z, up.Z });
            return true;
        }

        auto Has(std::string_view slot) const -> bool
        {
            return m_Slots.contains(slot);
        }

        auto IsMapped(std::size_t joint) const -> bool
        {
            return std::ranges::contains(m_Slots, joint, &SourceSlots::value_type::second);
        }

        auto RestPose() const -> const BvhPose&
        {
            return m_Rest;
        }

        // return: Where the joint of a slot is in a pose of the file, in the axes of the model.
        auto At(const BvhPose& pose, std::string_view slot) const -> Vec3
        {
            return Turn(m_Axes, pose.Positions[m_Slots.find(slot)->second]);
        }

        // return: The turn of the joint of a slot from the rest pose, in the axes of the model.
        auto TurnOf(const BvhPose& pose, std::string_view slot) const -> std::array<double, 4>
        {
            const std::size_t joint{ m_Slots.find(slot)->second };
            const std::array<double, 4> turn{ MultiplyQuaternions(pose.Turns[joint], InverseQuaternion(m_Rest.Turns[joint])) };
            return MultiplyQuaternions(MultiplyQuaternions(m_Axes, turn), InverseQuaternion(m_Axes));
        }

        auto LegLength() const -> float
        {
            return Distance(this->At(m_Rest, "left_upper_leg"), this->At(m_Rest, "left_lower_leg")) +
                Distance(this->At(m_Rest, "left_lower_leg"), this->At(m_Rest, "left_foot"));
        }

    private:
        const BvhMotion& m_Motion;
        SourceSlots m_Slots{};
        BvhPose m_Rest{};
        std::array<double, 4> m_Axes{ k_NoTurn };
    };

    // return: By slot, the turn from the direction of each limb bone in the rest of the model to its direction in the rest of the performer.
    auto CorrectLimbs(const Performer& performer, const Rig& rig) -> std::map<std::string, std::array<double, 4>, std::less<>>
    {
        std::map<std::string, std::array<double, 4>, std::less<>> corrections{};
        for (const std::string_view side : { "left_", "right_" })
        {
            const auto named = [&](std::string_view part) -> std::string { return std::string{ side } + std::string{ part }; };
            const auto isInBoth = [&](const std::string& slot) -> bool { return performer.Has(slot) && FindSlot(rig, slot) != k_NoNode; };
            for (const LimbBone& bone : k_LimbBones)
            {
                const std::string from{ named(bone.From) };
                const std::string to{ named(bone.To) };
                const auto before{ corrections.find(named(bone.Before)) };
                std::array<double, 4>& correction{ corrections[from] };
                correction = before != corrections.end() ? before->second : k_NoTurn;
                if (bone.To.empty() || !isInBoth(from) || !isInBoth(to)) continue;

                const Vec3 target{ Subtract(RestOf(rig, to), RestOf(rig, from)) };
                const Vec3 source{ Subtract(performer.At(performer.RestPose(), to), performer.At(performer.RestPose(), from)) };
                if (Length(source) > k_Tiny) correction = QuaternionBetween(Normalize(target), Normalize(source));
            }
        }
        return corrections;
    }

    // return: The turn about up that makes the performer look forward: on average, or in the first frame when it does not keep facing one way.
    auto FaceForward(const Performer& performer, const BvhMotion& motion, std::size_t first, std::size_t last, std::size_t step) -> std::array<double, 4>
    {
        std::array<double, 2> start{};
        std::array<double, 2> sum{};
        double count{ 0.0 };
        for (std::size_t frame{ first }; frame <= last; frame += step)
        {
            const Vec3 facing{ Turn(performer.TurnOf(FramePose(motion, frame), "hips"), Vec3{ 1.0f, 0.0f, 0.0f }) };
            const double length{ (std::max)(std::hypot(facing.X, facing.Y), k_Tiny) };
            const std::array<double, 2> level{ facing.X / length, facing.Y / length };
            if (frame == first) start = level;
            sum = { sum[0] + level[0], sum[1] + level[1] };
            count += 1.0;
        }
        const std::array<double, 2>& way{ std::hypot(sum[0], sum[1]) > k_SameFacing * count ? sum : start };
        return QuaternionAbout(k_WorldUp, -std::atan2(way[1], way[0]));
    }

    // return: How far the lowest foot of a clip is over the height it has when the model rests.
    auto LowestFoot(const AnimationClip& clip, const Rig& rig) -> float
    {
        const ClipBinding binding{ BindClip(clip, rig) };
        const BoneMatrix origin{ .Scale = 1.0f, .Rotation = { 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f } };
        std::vector<BoneMatrix> nodes(rig.Names.size());
        float lowest{ std::numeric_limits<float>::infinity() };
        for (std::size_t frame{ 0 }; frame < clip.Hips.Values.size(); ++frame)
        {
            if (!ComposePose(rig, SampleClip(clip, binding, rig, static_cast<double>(frame) / clip.Fps), origin, nodes)) return 0.0f;
            for (const std::string_view slot : k_FloorSlots)
            {
                const std::int16_t node{ FindSlot(rig, slot) };
                if (node != k_NoNode) lowest = (std::min)(lowest, nodes[static_cast<std::size_t>(node)].Translation[2] - RestOf(rig, slot).Z);
            }
        }
        return lowest;
    }

    // return: How many slots of a file are of the body and how many it has in all. A lone finger does not tell one convention from another.
    auto RankOf(const SourceSlots& slots) -> std::pair<std::size_t, std::size_t>
    {
        const auto isBody = [](const SourceSlots::value_type& slot) -> bool
        {
            return std::ranges::none_of(k_FingerEnds, [&](std::string_view end) -> bool { return slot.first.ends_with(end); });
        };
        return { static_cast<std::size_t>(std::ranges::count_if(slots, isBody)), slots.size() };
    }

    auto Fail(RetargetResult result, std::string problem) -> RetargetResult
    {
        result.Problem = std::move(problem);
        return result;
    }
}

namespace Animation::Retarget::System
{
    auto ParseNames(std::string_view text) -> NamesReading
    {
        const JsonReading reading{ ReadJson(text) };
        if (!reading.Root) return NamesReading{ .Problem = reading.Problem };

        const JsonNode* const list{ FindItem(*reading.Root, "conventions") };
        if (list == nullptr || list->Items.empty()) return NamesReading{ .Problem = "the table of names needs its list \"conventions\"" };

        NamesReading names{};
        for (const JsonNode& item : list->Items)
        {
            const JsonNode* const name{ FindItem(item, "name") };
            const JsonNode* const prefixes{ FindItem(item, "prefixes") };
            const JsonNode* const joints{ FindItem(item, "joints") };
            if (name == nullptr || prefixes == nullptr || joints == nullptr || joints->Kind != JsonKind::Object)
            {
                return NamesReading{ .Problem = "a convention needs its name, its prefixes and its joints" };
            }

            NameConvention& convention{ names.Conventions.emplace_back(NameConvention{ .Name = name->Text }) };
            if (const JsonNode* const rest{ FindItem(item, "rest_frame") }; rest != nullptr) convention.RestFrame = static_cast<std::size_t>(rest->Number);
            for (const JsonNode& prefix : prefixes->Items) convention.Prefixes.push_back(Plain(prefix.Text));
            for (std::size_t joint{ 0 }; joint < joints->Items.size(); ++joint) convention.Joints.emplace(Plain(joints->Names[joint]), joints->Items[joint].Text);
        }
        return names;
    }

    auto Retarget(const BvhMotion& motion, std::span<const NameConvention> conventions, const Rig& rig, const RetargetOptions& options) -> RetargetResult
    {
        RetargetResult result{};
        if (!rig.IsValid) return Fail(std::move(result), std::format("the model cannot be posed: {}", rig.Reason));

        SourceSlots slots{};
        std::optional<std::size_t> addedFrame{};
        for (const NameConvention& convention : conventions)
        {
            SourceSlots matched{ MatchJoints(motion, convention) };
            if (RankOf(matched) <= RankOf(slots)) continue;
            slots = std::move(matched);
            result.Convention = convention.Name;
            addedFrame = convention.RestFrame;
        }

        std::string missing{};
        for (const std::string_view slot : k_NeededSlots)
        {
            if (!slots.contains(slot) || FindSlot(rig, slot) == k_NoNode) missing += std::format(" {}", slot);
        }
        for (const auto& [slot, node] : rig.Humanoid)
        {
            if (!slots.contains(slot)) result.EmptySlots.push_back(slot);
        }

        const std::size_t last{ (std::min)(options.LastFrame.value_or(motion.FrameCount - 1), motion.FrameCount - 1) };
        if (!missing.empty()) return Fail(std::move(result), std::format("no joint of the file, or no node of the model, for:{}", missing));

        // A file with nothing after the frame the convention adds does not have it.
        if (addedFrame.value_or(0) + 1 >= motion.FrameCount) addedFrame.reset();
        const std::optional<std::size_t> restFrame{ options.RestFrame ? options.RestFrame : addedFrame };
        const std::size_t first{ options.FirstFrame.value_or(addedFrame ? *addedFrame + 1 : 0) };
        if (first > last || restFrame.value_or(0) >= motion.FrameCount)
        {
            return Fail(std::move(result), std::format("a frame that is not in the {} of the file", motion.FrameCount));
        }

        Performer performer{ motion, slots };
        for (std::size_t joint{ 0 }; joint < motion.Joints.size(); ++joint)
        {
            const std::string& name{ motion.Joints[joint].Name };
            if (!name.empty() && !performer.IsMapped(joint)) result.IgnoredJoints.push_back(name);
        }
        if (!performer.Stand(options.Up, restFrame)) return Fail(std::move(result), "the rest pose of the file does not stand: give a frame that does");

        const float sourceLeg{ performer.LegLength() };
        const float targetLeg{ Distance(RestOf(rig, "left_upper_leg"), RestOf(rig, "left_lower_leg")) + Distance(RestOf(rig, "left_lower_leg"), RestOf(rig, "left_foot")) };
        if (sourceLeg < k_Tiny || targetLeg < k_Tiny) return Fail(std::move(result), "a leg without length");
        result.Scale = static_cast<double>(targetLeg) / sourceLeg;

        const double sourceFps{ 1.0 / motion.FrameSeconds };
        const auto step{ static_cast<std::size_t>((std::max)(std::round(sourceFps / (std::max)(options.MaxFps, k_MinFps)), 1.0)) };
        AnimationClip clip{ .Name = options.Name, .Skeleton = options.Skeleton, .IsLooping = options.IsLooping };
        clip.Fps = std::round(sourceFps / static_cast<double>(step) * 1000.0) / 1000.0;
        if (clip.Fps < k_MinFps) return Fail(std::move(result), std::format("{} frames per second are too few", clip.Fps));

        // The nodes the file moves, and the slot and the track of each one.
        std::vector<const std::string*> slotOfNode(rig.Names.size(), nullptr);
        std::vector<std::size_t> trackOfNode(rig.Names.size(), 0);
        for (const auto& [slot, node] : rig.Humanoid)
        {
            if (performer.Has(slot)) slotOfNode[static_cast<std::size_t>(node)] = &slot;
        }
        for (const std::int16_t node : rig.Order)
        {
            if (slotOfNode[static_cast<std::size_t>(node)] == nullptr) continue;
            trackOfNode[static_cast<std::size_t>(node)] = clip.Bones.size();
            clip.Bones.push_back(BoneTrack{ .Node = rig.Names[static_cast<std::size_t>(node)], .Turns = { .Curve = TrackCurve::Linear, .IsSampled = true } });
        }
        clip.Hips.Curve = TrackCurve::Linear;
        clip.Hips.IsSampled = true;

        const std::map<std::string, std::array<double, 4>, std::less<>> corrections{ CorrectLimbs(performer, rig) };
        std::vector<Vec3> hips{};
        const std::array<double, 4> facing{ FaceForward(performer, motion, first, last, step) };
        std::vector<std::array<double, 4>> turns(rig.Names.size(), k_NoTurn);
        for (std::size_t frame{ first }; frame <= last; frame += step)
        {
            const BvhPose pose{ FramePose(motion, frame) };
            hips.push_back(Turn(facing, performer.At(pose, "hips")));

            // The turn of each node in the model, and from it the one relative to its parent, whatever the joints either body has in between.
            for (const std::int16_t index : rig.Order)
            {
                const auto node{ static_cast<std::size_t>(index) };
                const std::int16_t parent{ rig.Parents[node] };
                const std::array<double, 4> above{ parent != k_NoNode ? turns[static_cast<std::size_t>(parent)] : k_NoTurn };
                turns[node] = above;
                if (slotOfNode[node] == nullptr) continue;

                const auto correction{ corrections.find(*slotOfNode[node]) };
                const std::array<double, 4> turn{ MultiplyQuaternions(facing, performer.TurnOf(pose, *slotOfNode[node])) };
                turns[node] = correction != corrections.end() ? MultiplyQuaternions(turn, correction->second) : turn;
                clip.Bones[trackOfNode[node]].Turns.Values.push_back(MultiplyQuaternions(InverseQuaternion(above), turns[node]));
            }
        }

        for (const Vec3& place : hips)
        {
            clip.Hips.Values.push_back({ (place.X - hips.front().X) * result.Scale, (place.Y - hips.front().Y) * result.Scale,
                (place.Z - hips.front().Z) * result.Scale });
        }

        const std::size_t frames{ hips.size() };
        clip.Duration = static_cast<double>(clip.IsLooping ? frames : (std::max)(frames - 1, std::size_t{ 1 })) / clip.Fps;

        // The floor is found with the legs of the model: the ones of the performer bend in another way in its rest pose.
        const double lowest{ LowestFoot(clip, rig) };
        for (std::array<double, 3>& offset : clip.Hips.Values) offset[2] -= lowest;
        result.Clip = std::move(clip);
        return result;
    }

    auto RemoveTravel(AnimationClip& clip) -> Vec3
    {
        std::vector<std::array<double, 3>>& hips{ clip.Hips.Values };
        if (!clip.Hips.IsSampled || hips.size() < 2) return Vec3{};

        const auto steps{ static_cast<double>(hips.size() - 1) };
        const std::array<double, 2> travel{ (hips.back()[0] - hips.front()[0]) / steps, (hips.back()[1] - hips.front()[1]) / steps };
        for (std::size_t frame{ 0 }; frame < hips.size(); ++frame)
        {
            for (std::size_t axis{ 0 }; axis < travel.size(); ++axis) hips[frame][axis] -= travel[axis] * static_cast<double>(frame);
        }
        return Vec3{ static_cast<float>(travel[0] * clip.Fps), static_cast<float>(travel[1] * clip.Fps), 0.0f };
    }

    auto CloseLoop(AnimationClip& clip) -> void
    {
        if (!clip.IsLooping) return;

        // From half of what is missing taken away in the first frame to half of it added past the last one.
        const auto shareOf = [](std::size_t frame, std::size_t count) -> double { return (static_cast<double>(frame) / static_cast<double>(count)) - 0.5; };
        for (BoneTrack& bone : clip.Bones)
        {
            std::vector<std::array<double, 4>>& turns{ bone.Turns.Values };
            const std::size_t count{ turns.size() };
            if (!bone.Turns.IsSampled || count < 3) continue;

            const std::array<double, 4> step{ MultiplyQuaternions(turns[count - 1], InverseQuaternion(turns[count - 2])) };
            const std::array<double, 4> next{ MultiplyQuaternions(step, turns[count - 1]) };
            const std::array<double, 4> missing{ MultiplyQuaternions(turns.front(), InverseQuaternion(next)) };
            for (std::size_t frame{ 0 }; frame < count; ++frame)
            {
                const double share{ shareOf(frame, count) };
                turns[frame] = MultiplyQuaternions(Slerp(k_NoTurn, share < 0.0 ? InverseQuaternion(missing) : missing, std::abs(share)), turns[frame]);
            }
        }

        std::vector<std::array<double, 3>>& hips{ clip.Hips.Values };
        const std::size_t count{ hips.size() };
        if (!clip.Hips.IsSampled || count < 3) return;
        const double missing{ hips.front()[2] - ((2.0 * hips[count - 1][2]) - hips[count - 2][2]) };
        for (std::size_t frame{ 0 }; frame < count; ++frame) hips[frame][2] += missing * shareOf(frame, count);
    }
}
module Animation.Correction.System;

import Common.Json.Type;
import Common.Json.System;
import Common.Math.Type;
import Common.Math.System;
import Common.Text.System;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Player.Type;
import Animation.Player.System;
import Animation.Limb.Type;
import Animation.Limb.System;
import Animation.Correction.Type;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Common::Math::Type::Vec3;
    using Animation::Skeleton::Type::Rig;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Player::Type::ClipBinding;
    using Animation::Player::Type::NodePose;
    using Animation::Limb::Type::LimbFrame;
    using Animation::Limb::Type::ModelPose;
    using Animation::Correction::Type::BoundCorrection;
    using Animation::Correction::Type::BoundCorrections;
    using Animation::Correction::Type::BoundKey;
    using Animation::Correction::Type::ClipCorrection;
    using Animation::Correction::Type::ContactLimb;
    using Animation::Correction::Type::ContactMiss;
    using Animation::Correction::Type::ContactPlace;
    using Animation::Correction::Type::CorrectionKey;
    using Animation::Correction::Type::CorrectionKind;
    using Animation::Correction::Type::CorrectionList;
    using Animation::Correction::Type::CorrectionMoment;
    using Animation::Correction::Type::CorrectionReading;
    using Animation::Correction::Type::CorrectionSpan;
    using Animation::Correction::Type::NodeTurn;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Common::Math::System::Add;
    using Common::Math::System::Distance;
    using Common::Math::System::InverseQuaternion;
    using Common::Math::System::Length;
    using Common::Math::System::MultiplyQuaternions;
    using Common::Math::System::Scale;
    using Common::Math::System::Slerp;
    using Common::Math::System::Subtract;
    using Common::Text::System::JsonEscape;
    using Animation::Skeleton::System::FindNode;
    using Animation::Player::System::BindClip;
    using Animation::Player::System::ClipTime;
    using Animation::Player::System::MakeRestPose;
    using Animation::Player::System::SampleClip;
    using Animation::Limb::System::FindLimb;
    using Animation::Limb::System::LimbOf;
    using Animation::Limb::System::LocalTurnsOf;
    using Animation::Limb::System::MeasurePose;
    using Animation::Limb::System::ReachLimb;
    using Animation::Correction::System::BindCorrections;
    using Animation::Correction::System::MomentOf;
    using Animation::Skeleton::Type::k_MinNorm;
    using Animation::Skeleton::Type::k_NoNode;
    using Animation::Skeleton::Type::k_NoTurn;
    using Animation::Correction::Type::k_ContactLimbs;
    using Animation::Correction::Type::k_CorrectionVersion;
    using Animation::Correction::Type::k_MaxCorrectionKeys;
    using Animation::Correction::Type::k_MaxCorrections;
    using Animation::Correction::Type::k_MaxCorrectionSeconds;

    // The farthest the hips are moved, and the farthest place of a contact on an axis, in world units.
    constexpr double k_MaxHips{ 1000.0 };

    // How often the hold of a contact is looked at, in seconds, and the most times.
    constexpr double k_MissStep{ 1.0 / 30.0 };
    constexpr int k_MaxMissSteps{ 60 };

    // Two moments closer than this are the same one, in seconds: the panel holds the time with a float, and the file rounds it.
    constexpr double k_SameMoment{ 1e-3 };

    // The sine of half of the smallest turn that counts, and the shortest way of the hips, which is what the file rounds to.
    constexpr double k_LeastTurn{ 1e-6 };
    constexpr float k_LeastStep{ 1e-6f };

    constexpr std::array<std::pair<std::string_view, CorrectionKind>, 3> k_KindNames{ std::pair{ std::string_view{ "add" }, CorrectionKind::Add },
        std::pair{ std::string_view{ "replace" }, CorrectionKind::Replace }, std::pair{ std::string_view{ "contact" }, CorrectionKind::Contact } };

    constexpr std::array<std::string_view, 4> k_ListFields{ "version", "clip", "skeleton", "corrections" };
    constexpr std::array<std::string_view, 8> k_ItemFields{ "kind", "name", "on", "at", "enter", "hold", "exit", "keys" };
    constexpr std::array<std::string_view, 10> k_ContactFields{ "kind", "name", "on", "at", "enter", "hold", "exit", "limb", "place", "turn" };
    constexpr std::array<std::string_view, 3> k_KeyFields{ "at", "hips", "turns" };

    // Reads the tree of a file. Every method gives false when a value is wrong, with the problem set.
    class CorrectionParser
    {
    public:
        auto Read(const JsonNode& root) -> CorrectionReading
        {
            if (!this->ReadList(root)) return CorrectionReading{ .Problem = std::move(m_Problem) };
            return CorrectionReading{ .List = std::move(m_List) };
        }

    private:
        CorrectionList m_List{};
        std::string m_Problem{};

        auto Fail(std::string problem) -> bool
        {
            m_Problem = std::move(problem);
            return false;
        }

        auto CheckFields(const JsonNode& object, std::span<const std::string_view> known, std::string_view where) -> bool
        {
            if (object.Kind != JsonKind::Object) return this->Fail(std::format("{} is not an object", where));
            for (const std::string& name : object.Names)
            {
                if (!std::ranges::contains(known, name)) return this->Fail(std::format("{} has a field that is not known: \"{}\"", where, name));
            }
            return true;
        }

        auto TakeText(const JsonNode& object, std::string_view name, std::string_view where, std::string& value) -> bool
        {
            const JsonNode* const item{ FindItem(object, name) };
            if (item == nullptr) return true;
            if (item->Kind != JsonKind::Text) return this->Fail(std::format("\"{}\" of {} is not a text", name, where));

            value = item->Text;
            return true;
        }

        auto TakeSeconds(const JsonNode& object, std::string_view name, std::string_view where, double& value) -> bool
        {
            const JsonNode* const item{ FindItem(object, name) };
            if (item == nullptr) return true;
            if (item->Kind != JsonKind::Number || !(item->Number >= 0.0 && item->Number <= k_MaxCorrectionSeconds))
            {
                return this->Fail(std::format("\"{}\" of {} is not a number of seconds from 0 to {}", name, where, k_MaxCorrectionSeconds));
            }

            value = item->Number;
            return true;
        }

        template <std::size_t N>
        auto TakeValues(const JsonNode& list, std::string_view where, double most, std::array<double, N>& values) -> bool
        {
            const auto isWrong{ [most](const JsonNode& item) { return item.Kind != JsonKind::Number || !(std::abs(item.Number) <= most); } };
            if (list.Kind != JsonKind::List || list.Items.size() != N || std::ranges::any_of(list.Items, isWrong))
            {
                return this->Fail(std::format("{} is not a list of {} numbers up to {}", where, N, most));
            }

            for (std::size_t index{ 0 }; index < N; ++index) values[index] = list.Items[index].Number;
            return true;
        }

        auto TakeTurn(const JsonNode& list, std::string_view where, std::array<double, 4>& turn) -> bool
        {
            if (!this->TakeValues(list, where, 1.0 + k_MinNorm, turn)) return false;

            const double norm{ std::sqrt(std::inner_product(turn.begin(), turn.end(), turn.begin(), 0.0)) };
            if (norm < k_MinNorm) return this->Fail(std::format("{} is a quaternion with no length", where));

            for (double& value : turn) value /= norm;
            return true;
        }

        auto ReadList(const JsonNode& root) -> bool
        {
            // The version goes first: a newer file may have fields this code does not know.
            const JsonNode* const version{ FindItem(root, "version") };
            if (version == nullptr || version->Kind != JsonKind::Number) return this->Fail("the corrections need their \"version\"");
            if (version->Number != k_CorrectionVersion) return this->Fail(std::format("version {} is not known (this build reads {})", version->Number, k_CorrectionVersion));

            if (!this->CheckFields(root, k_ListFields, "the file") || !this->TakeText(root, "clip", "the file", m_List.Clip) ||
                !this->TakeText(root, "skeleton", "the file", m_List.Skeleton))
            {
                return false;
            }

            const JsonNode* const items{ FindItem(root, "corrections") };
            if (items == nullptr || items->Kind != JsonKind::List || items->Items.size() > k_MaxCorrections)
            {
                return this->Fail(std::format("\"corrections\" is not a list of up to {}", k_MaxCorrections));
            }
            for (const JsonNode& item : items->Items)
            {
                if (!this->ReadItem(item, std::format("correction {}", m_List.Items.size() + 1), m_List.Items.emplace_back())) return false;
            }
            return true;
        }

        auto ReadItem(const JsonNode& node, const std::string& where, ClipCorrection& item) -> bool
        {
            std::string kind{};
            if (!this->TakeText(node, "kind", where, kind)) return false;

            const auto known{ std::ranges::find(k_KindNames, kind, &std::pair<std::string_view, CorrectionKind>::first) };
            if (known == k_KindNames.end()) return this->Fail(std::format("the \"kind\" of {} is not add, replace or contact", where));
            item.Kind = known->second;

            const bool isContact{ item.Kind == CorrectionKind::Contact };
            const std::span<const std::string_view> fields{ isContact ? std::span<const std::string_view>{ k_ContactFields } : std::span<const std::string_view>{ k_ItemFields } };
            if (!this->CheckFields(node, fields, where) || !this->TakeText(node, "name", where, item.Name)) return false;

            if (const JsonNode* const on{ FindItem(node, "on") }; on != nullptr)
            {
                if (on->Kind != JsonKind::Bool) return this->Fail(std::format("\"on\" of {} is not true or false", where));
                item.IsOn = on->IsTrue;
            }
            if (FindItem(node, "at") == nullptr) return this->Fail(std::format("{} needs its \"at\" in seconds", where));
            if (!this->TakeSeconds(node, "at", where, item.Span.At) || !this->TakeSeconds(node, "enter", where, item.Span.Enter) ||
                !this->TakeSeconds(node, "hold", where, item.Span.Hold) || !this->TakeSeconds(node, "exit", where, item.Span.Exit))
            {
                return false;
            }

            if (isContact) return this->ReadContact(node, where, item.Contact);

            const JsonNode* const keys{ FindItem(node, "keys") };
            if (keys == nullptr || keys->Kind != JsonKind::List || keys->Items.empty() || keys->Items.size() > k_MaxCorrectionKeys)
            {
                return this->Fail(std::format("\"keys\" of {} is not a list of 1 to {}", where, k_MaxCorrectionKeys));
            }
            for (const JsonNode& key : keys->Items)
            {
                const std::string place{ std::format("key {} of {}", item.Keys.size() + 1, where) };
                CorrectionKey read{};
                if (!this->ReadKey(key, place, read)) return false;
                if (!item.Keys.empty() && read.At <= item.Keys.back().At) return this->Fail(std::format("{} is not after the one before it", place));
                item.Keys.push_back(std::move(read));
            }
            return true;
        }

        auto ReadContact(const JsonNode& node, const std::string& where, ContactPlace& contact) -> bool
        {
            if (!this->TakeText(node, "limb", where, contact.Limb)) return false;
            if (!std::ranges::contains(k_ContactLimbs, contact.Limb, &ContactLimb::Name)) return this->Fail(std::format("the \"limb\" of {} is not a hand or a foot", where));

            const JsonNode* const place{ FindItem(node, "place") };
            if (place == nullptr) return this->Fail(std::format("{} needs its \"place\"", where));

            std::array<double, 3> position{};
            if (!this->TakeValues(*place, std::format("\"place\" of {}", where), k_MaxHips, position)) return false;
            contact.Position = Vec3{ static_cast<float>(position[0]), static_cast<float>(position[1]), static_cast<float>(position[2]) };

            const JsonNode* const turn{ FindItem(node, "turn") };
            return turn == nullptr || this->TakeTurn(*turn, std::format("\"turn\" of {}", where), contact.Turn.emplace());
        }

        auto ReadKey(const JsonNode& node, const std::string& where, CorrectionKey& key) -> bool
        {
            if (!this->CheckFields(node, k_KeyFields, where) || !this->TakeSeconds(node, "at", where, key.At)) return false;

            if (const JsonNode* const hips{ FindItem(node, "hips") }; hips != nullptr)
            {
                std::array<double, 3> offset{};
                if (!this->TakeValues(*hips, std::format("\"hips\" of {}", where), k_MaxHips, offset)) return false;
                key.Hips = Vec3{ static_cast<float>(offset[0]), static_cast<float>(offset[1]), static_cast<float>(offset[2]) };
            }

            const JsonNode* const turns{ FindItem(node, "turns") };
            if (turns == nullptr) return true;
            if (turns->Kind != JsonKind::Object) return this->Fail(std::format("\"turns\" of {} is not an object", where));
            for (std::size_t index{ 0 }; index < turns->Items.size(); ++index)
            {
                NodeTurn& turn{ key.Turns.emplace_back(NodeTurn{ .Node = turns->Names[index] }) };
                if (!this->TakeTurn(turns->Items[index], std::format("{} in {}", turn.Node, where), turn.Turn)) return false;
            }
            return true;
        }
    };

    auto FormatValues(std::span<const double> values) -> std::string
    {
        std::string text{ "[" };
        for (std::size_t index{ 0 }; index < values.size(); ++index)
        {
            // The rounding takes the sign off a value that rounds to zero.
            const double rounded{ std::round(values[index] * 1e6) / 1e6 };
            text += std::format("{}{}", index == 0 ? "" : ", ", rounded == 0.0 ? 0.0 : rounded);
        }
        return text + "]";
    }

    auto FormatSeconds(double seconds) -> double
    {
        return std::round(seconds * 1e6) / 1e6;
    }

    auto FormatKey(const CorrectionKey& key) -> std::string
    {
        std::string text{ std::format("{{ \"at\": {}, \"hips\": {}, \"turns\": {{", FormatSeconds(key.At),
            FormatValues(std::array<double, 3>{ key.Hips.X, key.Hips.Y, key.Hips.Z })) };
        for (std::size_t index{ 0 }; index < key.Turns.size(); ++index)
        {
            text += std::format("{}\n                \"{}\": {}", index == 0 ? "" : ",", JsonEscape(key.Turns[index].Node), FormatValues(key.Turns[index].Turn));
        }
        return text + " } }";
    }

    // return: What a contact has in its file and the others do not.
    auto FormatContact(const ContactPlace& contact) -> std::string
    {
        const std::array<double, 3> place{ contact.Position.X, contact.Position.Y, contact.Position.Z };
        std::string text{ std::format("\"limb\": \"{}\", \"place\": {}", JsonEscape(contact.Limb), FormatValues(place)) };
        if (contact.Turn) text += std::format(", \"turn\": {}", FormatValues(*contact.Turn));
        return text;
    }

    // return: How far something is, from 0 to 1, slow at both ends. Something that takes no time is done.
    auto Ease(double seconds, double length) -> double
    {
        if (length <= 0.0) return 1.0;

        const double share{ std::clamp(seconds / length, 0.0, 1.0) };
        return share * share * (3.0 - (2.0 * share));
    }

    auto WeightAt(const CorrectionSpan& span, double offset) -> double
    {
        if (offset < -k_SameMoment) return offset > -span.Enter ? Ease(offset + span.Enter, span.Enter) : 0.0;

        const double after{ offset - span.Hold };
        if (after <= k_SameMoment) return 1.0;
        return after < span.Exit ? Ease(span.Exit - after, span.Exit) : 0.0;
    }

    // return: A second of a loop, or the same one a turn before or after, the nearest to the hold of a correction.
    auto NearestTurn(const CorrectionSpan& span, double duration, double seconds) -> double
    {
        const auto away{ [&span](double second) { return (std::max)({ span.At - second, second - span.At - span.Hold, 0.0 }); } };
        double nearest{ seconds };
        for (const double turned : { seconds - duration, seconds + duration })
        {
            if (away(turned) < away(nearest)) nearest = turned;
        }
        return nearest;
    }

    auto IsTurned(const std::array<double, 4>& turn) -> bool
    {
        return (std::max)({ std::abs(turn[0]), std::abs(turn[1]), std::abs(turn[2]) }) > k_LeastTurn;
    }

    // Goes some of the way from a pose to another of the same rig.
    auto MoveToward(NodePose& pose, const NodePose& other, double share) -> void
    {
        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node) pose.Turns[node] = Slerp(pose.Turns[node], other.Turns[node], share);
        pose.HipsOffset = Add(pose.HipsOffset, Scale(Subtract(other.HipsOffset, pose.HipsOffset), static_cast<float>(share)));
    }

    // return: What a correction does at some seconds from its At: its keys, one after the other.
    auto KeyAt(const BoundCorrection& correction, double offset) -> NodePose
    {
        const double now{ std::clamp(offset, 0.0, correction.Span.Hold) };
        const auto next{ std::ranges::upper_bound(correction.Keys, now, {}, &BoundKey::At) };
        if (next == correction.Keys.begin()) return next->Pose;

        NodePose pose{ std::prev(next)->Pose };
        if (next != correction.Keys.end()) MoveToward(pose, next->Pose, Ease(now - std::prev(next)->At, next->At - std::prev(next)->At));
        return pose;
    }

    // Puts one correction over a pose, as much of it as there is at a second.
    auto PutOn(const BoundCorrection& correction, const AnimationClip& clip, double seconds, NodePose& pose) -> void
    {
        if (!correction.IsOn || correction.Keys.empty() || correction.Keys.front().Pose.Turns.size() != pose.Turns.size()) return;

        const CorrectionMoment moment{ MomentOf(correction.Span, clip, seconds) };
        if (moment.Weight <= 0.0) return;

        const NodePose own{ KeyAt(correction, moment.Offset) };
        if (correction.Kind == CorrectionKind::Replace)
        {
            MoveToward(pose, own, moment.Weight);
            return;
        }

        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node)
        {
            if (IsTurned(own.Turns[node])) pose.Turns[node] = MultiplyQuaternions(Slerp(k_NoTurn, own.Turns[node], moment.Weight), pose.Turns[node]);
        }
        pose.HipsOffset = Add(pose.HipsOffset, Scale(own.HipsOffset, static_cast<float>(moment.Weight)));
    }

    // Takes the limb of a contact to its place, as much of the way as there is of it at a second.
    auto PutContact(const Rig& rig, const BoundCorrection& contact, const AnimationClip& clip, double seconds, NodePose& pose) -> void
    {
        if (!contact.IsOn || !contact.Joints) return;

        const double weight{ MomentOf(contact.Span, clip, seconds).Weight };
        if (weight <= 0.0) return;

        const ModelPose measured{ MeasurePose(rig, pose) };
        if (measured.Places.empty()) return;

        LimbFrame limb{ LimbOf(rig, measured, *contact.Joints) };
        const Vec3 from{ limb.Places[2] };
        const std::array<double, 4> end{ contact.Contact.Turn ? Slerp(limb.Turns[2], *contact.Contact.Turn, weight) : limb.Turns[2] };
        ReachLimb(limb, Add(from, Scale(Subtract(contact.Contact.Position, from), static_cast<float>(weight))), contact.Front);
        const std::array<std::array<double, 4>, 3> turns{ LocalTurnsOf(limb, end) };
        for (std::size_t joint{ 0 }; joint < turns.size(); ++joint) pose.Turns[(*contact.Joints)[joint]] = turns[joint];
    }

    // Puts on the contacts before one of the list.
    auto PutContacts(const Rig& rig, const BoundCorrections& corrections, std::size_t last, const AnimationClip& clip, double seconds, NodePose& pose) -> void
    {
        for (std::size_t index{ 0 }; index < (std::min)(last, corrections.Items.size()); ++index)
        {
            if (corrections.Items[index].Kind == CorrectionKind::Contact) PutContact(rig, corrections.Items[index], clip, seconds, pose);
        }
    }

    // Puts on the corrections of a kind from one up to another one.
    auto PutOnAll(const BoundCorrections& corrections, CorrectionKind kind, std::size_t first, std::size_t last, const AnimationClip& clip, double seconds, NodePose& pose) -> void
    {
        for (std::size_t index{ first }; index < (std::min)(last, corrections.Items.size()); ++index)
        {
            if (corrections.Items[index].Kind == kind) PutOn(corrections.Items[index], clip, seconds, pose);
        }
    }

    // return: The turns a pose has to have before the contacts are put on, so it is seen as it was edited after them. What only a contact turned is left as it was
    // under it, and a hand or a foot whose turn is not held keeps in the model the one it was given.
    // param free: The pose of that second without the contacts.
    auto UnderContacts(const Rig& rig, const BoundCorrections& bound, const AnimationClip& clip, double seconds, const NodePose& free, const NodePose& pose) -> NodePose
    {
        NodePose shown{ free };
        PutContacts(rig, bound, bound.Items.size(), clip, seconds, shown);
        NodePose wanted{ pose };
        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node)
        {
            if (!IsTurned(MultiplyQuaternions(InverseQuaternion(shown.Turns[node]), pose.Turns[node]))) wanted.Turns[node] = free.Turns[node];
        }

        for (const BoundCorrection& contact : bound.Items)
        {
            if (contact.Kind != CorrectionKind::Contact || !contact.IsOn || !contact.Joints || contact.Contact.Turn || MomentOf(contact.Span, clip, seconds).Weight <= 0.0) continue;

            const ModelPose edited{ MeasurePose(rig, pose) };
            const ModelPose under{ MeasurePose(rig, wanted) };
            if (edited.Turns.empty() || under.Turns.empty()) return wanted;

            const auto& [root, middle, end]{ *contact.Joints };
            wanted.Turns[end] = MultiplyQuaternions(InverseQuaternion(under.Turns[middle]), edited.Turns[end]);
        }
        return wanted;
    }

    // return: The key that, all in, makes the clip have a pose at a second, for a correction with a kind at a place of the list. The others stay as they are.
    auto CaptureKey(const CorrectionList& list, std::size_t index, CorrectionKind kind, const AnimationClip& clip, const Rig& rig, double seconds, const NodePose& pose)
        -> CorrectionKey
    {
        // The pose is over * key * under for what is added, and over * key for what takes the place of the clip.
        const BoundCorrections bound{ BindCorrections(list, rig) };
        const bool isAdded{ kind == CorrectionKind::Add };
        const NodePose played{ SampleClip(clip, BindClip(clip, rig), rig, seconds) };
        NodePose free{ played };
        PutOnAll(bound, CorrectionKind::Replace, 0, bound.Items.size(), clip, seconds, free);
        PutOnAll(bound, CorrectionKind::Add, 0, bound.Items.size(), clip, seconds, free);
        const NodePose wanted{ UnderContacts(rig, bound, clip, seconds, free, pose) };
        NodePose under{ MakeRestPose(rig) };
        NodePose over{ MakeRestPose(rig) };
        if (isAdded)
        {
            under = played;
            PutOnAll(bound, CorrectionKind::Replace, 0, bound.Items.size(), clip, seconds, under);
            PutOnAll(bound, CorrectionKind::Add, 0, index, clip, seconds, under);
        }
        PutOnAll(bound, CorrectionKind::Add, isAdded ? index + 1 : 0, bound.Items.size(), clip, seconds, over);

        CorrectionKey key{ .Hips = Subtract(Subtract(pose.HipsOffset, over.HipsOffset), under.HipsOffset) };
        for (std::size_t node{ 0 }; node < pose.Turns.size(); ++node)
        {
            const std::array<double, 4> turn{ MultiplyQuaternions(MultiplyQuaternions(InverseQuaternion(over.Turns[node]), wanted.Turns[node]),
                InverseQuaternion(under.Turns[node])) };
            if (IsTurned(turn)) key.Turns.push_back(NodeTurn{ .Node = rig.Names[node], .Turn = turn });
        }
        return key;
    }
}

namespace Animation::Correction::System
{
    auto ParseCorrections(std::string_view text) -> CorrectionReading
    {
        const JsonReading reading{ ReadJson(text) };
        return reading.Root ? CorrectionParser{}.Read(*reading.Root) : CorrectionReading{ .Problem = reading.Problem };
    }

    auto FormatCorrections(const CorrectionList& list) -> std::string
    {
        std::string text{ std::format("{{\n    \"version\": {},\n    \"clip\": \"{}\",\n    \"skeleton\": \"{}\",\n    \"corrections\": [", k_CorrectionVersion,
            JsonEscape(list.Clip), JsonEscape(list.Skeleton)) };
        for (std::size_t index{ 0 }; index < list.Items.size(); ++index)
        {
            const ClipCorrection& item{ list.Items[index] };
            const auto kind{ std::ranges::find(k_KindNames, item.Kind, &std::pair<std::string_view, CorrectionKind>::second) };
            text += std::format("{}\n        {{ \"kind\": \"{}\", \"name\": \"{}\", \"on\": {}, \"at\": {}, \"enter\": {}, \"hold\": {}, \"exit\": {}, ",
                index == 0 ? "" : ",", kind->first, JsonEscape(item.Name), item.IsOn, FormatSeconds(item.Span.At), FormatSeconds(item.Span.Enter),
                FormatSeconds(item.Span.Hold), FormatSeconds(item.Span.Exit));
            if (item.Kind == CorrectionKind::Contact)
            {
                text += FormatContact(item.Contact) + " }";
                continue;
            }

            text += "\"keys\": [";
            for (std::size_t key{ 0 }; key < item.Keys.size(); ++key) text += std::format("{}\n            {}", key == 0 ? "" : ",", FormatKey(item.Keys[key]));
            text += " ] }";
        }
        return text + "\n    ]\n}\n";
    }

    auto BindCorrections(const CorrectionList& list, const Rig& rig) -> BoundCorrections
    {
        BoundCorrections bound{};
        for (const ClipCorrection& item : list.Items)
        {
            BoundCorrection& correction{ bound.Items.emplace_back(BoundCorrection{ .Kind = item.Kind, .IsOn = item.IsOn, .Span = item.Span, .Contact = item.Contact }) };
            if (item.Kind == CorrectionKind::Contact)
            {
                const auto limb{ std::ranges::find(k_ContactLimbs, item.Contact.Limb, &ContactLimb::Name) };
                if (limb != k_ContactLimbs.end())
                {
                    correction.Joints = FindLimb(rig, limb->Slots);
                    correction.Front = limb->Front;
                }
                if (!correction.Joints) correction.Missing.push_back(item.Contact.Limb);
            }
            for (const CorrectionKey& key : item.Keys)
            {
                BoundKey& joined{ correction.Keys.emplace_back(BoundKey{ .At = key.At, .Pose = MakeRestPose(rig) }) };
                joined.Pose.HipsOffset = key.Hips;
                for (const NodeTurn& turn : key.Turns)
                {
                    const std::int16_t node{ FindNode(rig, turn.Node) };
                    if (node != k_NoNode) joined.Pose.Turns[static_cast<std::size_t>(node)] = turn.Turn;
                    else if (!std::ranges::contains(correction.Missing, turn.Node)) correction.Missing.push_back(turn.Node);
                }
            }
        }
        return bound;
    }

    auto MomentOf(const CorrectionSpan& span, const AnimationClip& clip, double seconds) -> CorrectionMoment
    {
        const double offset{ seconds - span.At };
        CorrectionMoment moment{ .Offset = offset, .Weight = WeightAt(span, offset) };
        if (!clip.IsLooping) return moment;

        for (const double turned : { offset - clip.Duration, offset + clip.Duration })
        {
            const double weight{ WeightAt(span, turned) };
            if (weight > moment.Weight) moment = CorrectionMoment{ .Offset = turned, .Weight = weight };
        }
        return moment;
    }

    auto CorrectPose(const Rig& rig, const BoundCorrections& corrections, const AnimationClip& clip, double seconds, NodePose& pose) -> void
    {
        for (const CorrectionKind kind : { CorrectionKind::Replace, CorrectionKind::Add }) PutOnAll(corrections, kind, 0, corrections.Items.size(), clip, seconds, pose);
        PutContacts(rig, corrections, corrections.Items.size(), clip, seconds, pose);
    }

    auto AddCorrection(const CorrectionList& list, ClipCorrection correction, const AnimationClip& clip, const Rig& rig, double seconds, const NodePose& pose)
        -> std::optional<CorrectionList>
    {
        if (list.Items.size() >= k_MaxCorrections || correction.Kind == CorrectionKind::Contact || pose.Turns.size() != rig.Names.size()) return std::nullopt;

        CorrectionKey key{ CaptureKey(list, list.Items.size(), correction.Kind, clip, rig, seconds, pose) };
        if (correction.Kind == CorrectionKind::Add && key.Turns.empty() && Length(key.Hips) < k_LeastStep) return std::nullopt;

        correction.Span.At = seconds;
        correction.Keys = { std::move(key) };
        CorrectionList added{ list };
        added.Items.push_back(std::move(correction));
        return added;
    }

    auto AddKey(const CorrectionList& list, std::size_t index, const AnimationClip& clip, const Rig& rig, double seconds, const NodePose& pose) -> std::optional<CorrectionList>
    {
        if (index >= list.Items.size() || list.Items[index].Kind == CorrectionKind::Contact || pose.Turns.size() != rig.Names.size()) return std::nullopt;

        // note: What is replaced by another one over it cannot be seen as it was edited.
        for (std::size_t over{ index + 1 }; list.Items[index].Kind == CorrectionKind::Replace && over < list.Items.size(); ++over)
        {
            const ClipCorrection& other{ list.Items[over] };
            if (other.Kind == CorrectionKind::Replace && other.IsOn && MomentOf(other.Span, clip, seconds).Weight > 0.0) return std::nullopt;
        }

        CorrectionKey key{ CaptureKey(list, index, list.Items[index].Kind, clip, rig, seconds, pose) };
        CorrectionList changed{ list };
        ClipCorrection& item{ changed.Items[index] };
        item.IsOn = true;

        // In a loop the second can be nearer to it a turn before or after.
        const double asked{ clip.IsLooping ? NearestTurn(item.Span, clip.Duration, seconds) : seconds };
        if (const double before{ item.Span.At - asked }; before > 0.0)
        {
            item.Span.At = asked;
            item.Span.Hold += before;
            for (CorrectionKey& kept : item.Keys) kept.At += before;
        }
        key.At = asked - item.Span.At;
        item.Span.Hold = (std::max)(item.Span.Hold, key.At);
        if (item.Span.At < 0.0) item.Span.At += clip.Duration;
        if (item.Span.Hold > k_MaxCorrectionSeconds || (!item.Keys.empty() && item.Keys.back().At > k_MaxCorrectionSeconds)) return std::nullopt;

        std::erase_if(item.Keys, [&key](const CorrectionKey& kept) { return std::abs(kept.At - key.At) <= k_SameMoment; });
        if (item.Keys.size() >= k_MaxCorrectionKeys) return std::nullopt;
        item.Keys.insert(std::ranges::upper_bound(item.Keys, key.At, {}, &CorrectionKey::At), std::move(key));
        return changed;
    }

    auto PlaceOf(const Rig& rig, const NodePose& pose, std::string_view limb, bool isTurned) -> std::optional<ContactPlace>
    {
        const auto known{ std::ranges::find(k_ContactLimbs, limb, &ContactLimb::Name) };
        const std::optional<std::array<std::size_t, 3>> joints{ known != k_ContactLimbs.end() ? FindLimb(rig, known->Slots) : std::nullopt };
        const ModelPose measured{ MeasurePose(rig, pose) };
        if (!joints || measured.Places.empty()) return std::nullopt;

        ContactPlace place{ .Limb = std::string{ limb }, .Position = measured.Places[(*joints)[2]] };
        if (isTurned) place.Turn = measured.Turns[(*joints)[2]];
        return place;
    }

    auto FindMiss(const Rig& rig, const BoundCorrections& corrections, std::size_t index, const AnimationClip& clip, const ClipBinding& binding) -> std::optional<ContactMiss>
    {
        if (index >= corrections.Items.size() || !corrections.Items[index].IsOn || !corrections.Items[index].Joints) return std::nullopt;

        const BoundCorrection& contact{ corrections.Items[index] };
        const double hold{ clip.IsLooping ? (std::min)(contact.Span.Hold, clip.Duration) : std::clamp(clip.Duration - contact.Span.At, 0.0, contact.Span.Hold) };
        const int steps{ static_cast<int>(std::clamp(std::ceil(hold / k_MissStep), 1.0, static_cast<double>(k_MaxMissSteps))) };
        ContactMiss worst{ .Seconds = ClipTime(clip, contact.Span.At, 1.0) };
        for (int step{ 0 }; step <= steps; ++step)
        {
            const double seconds{ ClipTime(clip, contact.Span.At + (hold * step / steps), 1.0) };
            NodePose pose{ SampleClip(clip, binding, rig, seconds) };
            for (const CorrectionKind kind : { CorrectionKind::Replace, CorrectionKind::Add }) PutOnAll(corrections, kind, 0, corrections.Items.size(), clip, seconds, pose);
            PutContacts(rig, corrections, index + 1, clip, seconds, pose);

            const ModelPose measured{ MeasurePose(rig, pose) };
            if (measured.Places.empty()) return std::nullopt;

            const float distance{ Distance(measured.Places[(*contact.Joints)[2]], contact.Contact.Position) };
            if (distance > worst.Distance) worst = ContactMiss{ .Seconds = seconds, .Distance = distance };
        }
        return worst;
    }
}
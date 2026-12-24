module Animation.Skeleton.System;

import Common.Json.Type;
import Common.Json.System;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import Animation.Skeleton.Type;
import std;

namespace
{
    using Common::Json::Type::JsonKind;
    using Common::Json::Type::JsonNode;
    using Common::Json::Type::JsonReading;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::NodeRole;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Skeleton::Type::SkeletonNode;
    using Animation::Skeleton::Type::SkeletonReading;
    using Animation::Skeleton::Type::TwistLink;

    using Common::Json::System::FindItem;
    using Common::Json::System::ReadJson;
    using Blam::Layout::Pose::Type::k_MaxPoseNodes;
    using Animation::Skeleton::Type::k_NoNode;

    constexpr std::array<std::pair<std::string_view, NodeRole>, 6> k_RoleNames{ std::pair{ std::string_view{ "deform" }, NodeRole::Deform },
        std::pair{ std::string_view{ "twist" }, NodeRole::Twist }, std::pair{ std::string_view{ "jiggle" }, NodeRole::Jiggle },
        std::pair{ std::string_view{ "armor" }, NodeRole::Armor }, std::pair{ std::string_view{ "attachment" }, NodeRole::Attachment },
        std::pair{ std::string_view{ "engine_control" }, NodeRole::EngineControl } };

    // The twist nodes of a forearm turn with its hand.
    constexpr std::array<std::pair<std::string_view, std::string_view>, 2> k_TwistSlots{
        std::pair{ std::string_view{ "left_lower_arm" }, std::string_view{ "left_hand" } },
        std::pair{ std::string_view{ "right_lower_arm" }, std::string_view{ "right_hand" } } };

    auto Fail(std::string problem) -> SkeletonReading
    {
        return SkeletonReading{ .Problem = std::move(problem) };
    }

    auto Refuse(Rig rig, std::string reason) -> Rig
    {
        rig.IsValid = false;
        rig.Reason = std::move(reason);
        return rig;
    }

    // return: The value of an object with a name and a kind, or null.
    auto Take(const JsonNode& object, std::string_view name, JsonKind kind) -> const JsonNode*
    {
        const JsonNode* const item{ FindItem(object, name) };
        return item != nullptr && item->Kind == kind ? item : nullptr;
    }

    // Every node after its parent, or fewer nodes than the model has when the parents loop.
    auto OrderOf(std::span<const std::int16_t> parents) -> std::vector<std::int16_t>
    {
        std::vector<std::int16_t> order{};
        std::vector<bool> isPlaced(parents.size(), false);
        for (std::size_t before{ parents.size() + 1 }; order.size() < parents.size() && order.size() != before;)
        {
            before = order.size();
            for (std::size_t node{ 0 }; node < parents.size(); ++node)
            {
                if (isPlaced[node] || (parents[node] != k_NoNode && !isPlaced[static_cast<std::size_t>(parents[node])])) continue;

                isPlaced[node] = true;
                order.push_back(static_cast<std::int16_t>(node));
            }
        }
        return order;
    }
}

namespace Animation::Skeleton::System
{
    auto ParseSkeleton(std::string_view text) -> SkeletonReading
    {
        const JsonReading reading{ ReadJson(text) };
        if (!reading.Root) return Fail(reading.Problem);

        const JsonNode* const nodes{ Take(*reading.Root, "nodes", JsonKind::List) };
        const JsonNode* const humanoid{ Take(*reading.Root, "humanoid", JsonKind::Object) };
        if (nodes == nullptr || humanoid == nullptr) return Fail("a skeleton needs the list \"nodes\" and the object \"humanoid\"");
        if (nodes->Items.empty() || nodes->Items.size() > k_MaxPoseNodes) return Fail(std::format("a skeleton of {} nodes", nodes->Items.size()));

        SkeletonDefinition definition{};
        for (const JsonNode& item : nodes->Items)
        {
            const std::size_t index{ definition.Nodes.size() };
            const JsonNode* const name{ Take(item, "name", JsonKind::Text) };
            const JsonNode* const parent{ Take(item, "parent", JsonKind::Number) };
            const JsonNode* const role{ Take(item, "role", JsonKind::Text) };
            if (name == nullptr || parent == nullptr || role == nullptr) return Fail(std::format("node {} needs a name, a parent and a role", index));
            if (std::ranges::contains(definition.Nodes, name->Text, &SkeletonNode::Name)) return Fail(std::format("the node {} is there twice", name->Text));

            const auto known{ std::ranges::find(k_RoleNames, role->Text, &std::pair<std::string_view, NodeRole>::first) };
            if (known == k_RoleNames.end()) return Fail(std::format("the role {} of {} is not known", role->Text, name->Text));
            if (parent->Number < k_NoNode || parent->Number >= static_cast<double>(index) || parent->Number != std::floor(parent->Number))
            {
                return Fail(std::format("the parent of {} does not come before it", name->Text));
            }
            definition.Nodes.push_back(SkeletonNode{ .Name = name->Text, .Parent = static_cast<std::int16_t>(parent->Number), .Role = known->second });
        }

        for (std::size_t slot{ 0 }; slot < humanoid->Items.size(); ++slot)
        {
            const std::string& node{ humanoid->Items[slot].Text };
            if (!std::ranges::contains(definition.Nodes, node, &SkeletonNode::Name))
            {
                return Fail(std::format("the slot {} names no node", humanoid->Names[slot]));
            }
            definition.Humanoid.emplace(humanoid->Names[slot], node);
        }
        return SkeletonReading{ .Definition = std::move(definition) };
    }

    auto BindSkeleton(const SkeletonDefinition& definition, std::span<const std::string> names, std::span<const std::int16_t> parents,
        std::span<const BoneMatrix> rest) -> Rig
    {
        Rig rig{};
        const std::size_t count{ names.size() };
        if (count == 0 || count > k_MaxPoseNodes || parents.size() != count || rest.size() != count)
        {
            return Refuse(std::move(rig), std::format("{} names, {} parents and {} rest matrices", count, parents.size(), rest.size()));
        }
        if (std::ranges::any_of(parents, [&](std::int16_t parent) { return parent < k_NoNode || parent >= static_cast<std::int32_t>(count); }))
        {
            return Refuse(std::move(rig), "a parent is not in the model");
        }

        rig.Names.assign(names.begin(), names.end());
        rig.Parents.assign(parents.begin(), parents.end());
        rig.Rest.assign(rest.begin(), rest.end());
        rig.Roles.assign(count, NodeRole::Unknown);
        rig.Order = OrderOf(parents);
        if (rig.Order.size() != count) return Refuse(std::move(rig), "the parents of the model loop");

        for (const SkeletonNode& node : definition.Nodes)
        {
            const std::int16_t index{ FindNode(rig, node.Name) };
            if (index == k_NoNode) rig.Missing.push_back(node.Name);
            else rig.Roles[static_cast<std::size_t>(index)] = node.Role;
        }
        for (const auto& [slot, name] : definition.Humanoid)
        {
            const std::int16_t index{ FindNode(rig, name) };
            if (index != k_NoNode) rig.Humanoid.emplace(slot, index);
        }
        for (const auto& [limb, end] : k_TwistSlots)
        {
            const std::int16_t parent{ FindSlot(rig, limb) };
            const std::int16_t source{ FindSlot(rig, end) };
            if (parent == k_NoNode || source == k_NoNode || rig.Parents[static_cast<std::size_t>(source)] != parent) continue;

            for (std::size_t node{ 0 }; node < count; ++node)
            {
                if (rig.Roles[node] == NodeRole::Twist && rig.Parents[node] == parent)
                {
                    rig.Twists.push_back(TwistLink{ .Node = static_cast<std::int16_t>(node), .Source = source });
                }
            }
        }

        if (FindSlot(rig, "hips") == k_NoNode) return Refuse(std::move(rig), "the model has no hips node of the skeleton");

        rig.IsValid = true;
        return rig;
    }

    auto FindNode(const Rig& rig, std::string_view name) -> std::int16_t
    {
        const auto found{ std::ranges::find(rig.Names, name) };
        return found != rig.Names.end() ? static_cast<std::int16_t>(found - rig.Names.begin()) : k_NoNode;
    }

    auto FindSlot(const Rig& rig, std::string_view slot) -> std::int16_t
    {
        const auto found{ rig.Humanoid.find(slot) };
        return found != rig.Humanoid.end() ? found->second : k_NoNode;
    }
}
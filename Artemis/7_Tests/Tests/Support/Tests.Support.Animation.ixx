module;

#include <stdlib.h>

export module Tests.Support.Animation;

import Common.Log.System;
import Common.Math.Type;
import Common.Math.System;
import Blam.Map.Layer;
import Blam.Layout.Object.Type;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Contact.Type;
import Animation.Contact.System;
import Engine.Render.DrawCapture.System;
import Tests.Support.Log;
import Tests.Support.Maps;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Animation::Skeleton::Type::Rig;
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Skeleton::Type::SkeletonReading;
    using Animation::Contact::Type::ContactBody;
    using Animation::Contact::Type::SkinVertex;
    using Tests::Support::Log::CollectingSink;
    using Tests::Support::Maps::LocatedFile;

    using Animation::Skeleton::System::BindSkeleton;
    using Animation::Skeleton::System::ParseSkeleton;
    using Animation::Contact::System::MakeContactBody;
    using Tests::Support::Maps::k_ForgeHalo;
    using Tests::Support::Maps::k_Shared;

    constexpr std::string_view k_SpartanTag{ "objects\\characters\\spartans\\spartans" };
}

export namespace Tests::Support::Animation
{
    // return: The value of a variable of the environment, empty without it.
    auto Variable(const char* name) -> std::string
    {
        char* value{ nullptr };
        std::size_t length{ 0 };
        if (_dupenv_s(&value, &length, name) != 0 || value == nullptr) return {};

        const std::string text{ value };
        std::free(value);
        return text;
    }

    auto ReadText(const std::filesystem::path& path) -> std::string
    {
        std::ifstream file{ path, std::ios::binary };
        return std::string{ std::istreambuf_iterator<char>{ file }, std::istreambuf_iterator<char>{} };
    }

    // return: A folder of Data, found from the folder of this source file.
    auto DataFolder(std::string_view name) -> std::filesystem::path
    {
        std::filesystem::path folder{ std::source_location::current().file_name() };
        while (!folder.empty() && !std::filesystem::exists(folder / "Artemis-MCC.slnx") && folder != folder.parent_path()) folder = folder.parent_path();
        return folder / "Data" / name;
    }

    // return: The skeleton of the spartan as Data/Skeletons has it.
    auto SpartanDefinition() -> SkeletonDefinition
    {
        return ParseSkeleton(ReadText(DataFolder("Skeletons") / "spartan_reach.json")).Definition.value_or(SkeletonDefinition{});
    }

    // A rig, or why there is none, for GTEST_SKIP.
    struct LoadedRig
    {
        Rig Body{};
        std::string Reason{};
    };

    // Opens forge_halo with the maps it takes things from.
    // return: Why it could not, empty when it did.
    auto OpenForge(::Blam::Map::Layer& map) -> std::string
    {
        const LocatedFile forge{ Maps::Locate(k_ForgeHalo) };
        const LocatedFile shared{ Maps::Locate(k_Shared) };
        if (forge.Path.empty() || shared.Path.empty()) return forge.Path.empty() ? forge.Reason : shared.Reason;

        map.m_MapLoaderService.OpenFile(shared.Path.string());
        map.m_MapLoaderService.OpenFile((forge.Path.parent_path() / "campaign.map").string());
        map.m_MapLoaderService.OpenFile(forge.Path.string());
        map.m_MapBuilderService.LoadForMap();
        return {};
    }

    // return: The 82 nodes of the spartan with the rest pose of its render model in forge_halo, read once.
    auto SpartanRig() -> const LoadedRig&
    {
        static const LoadedRig s_Rig{ []() -> LoadedRig {
            CollectingSink sink{};
            ::Common::Log::System::Log log{ sink };
            ::Blam::Map::Layer map{ log };
            if (const std::string reason{ OpenForge(map) }; !reason.empty()) return LoadedRig{ .Reason = reason };

            const auto* const mode{ map.m_TagCatalog.Mode.Get(std::string{ k_SpartanTag }) };
            if (mode == nullptr) return LoadedRig{ .Reason = "forge_halo has no render model of the spartan." };

            std::vector<std::string> names{};
            std::vector<std::int16_t> parents{};
            std::vector<BoneMatrix> inverses{};
            for (const auto& node : mode->Nodes)
            {
                names.push_back(map.m_StringIdService.Resolve(node.Name));
                parents.push_back(node.ParentNodeIndex);
                inverses.push_back(BoneMatrix{ .Scale = node.InverseScale,
                    .Rotation = { node.InverseForward.X, node.InverseForward.Y, node.InverseForward.Z, node.InverseLeft.X, node.InverseLeft.Y, node.InverseLeft.Z,
                        node.InverseUp.X, node.InverseUp.Y, node.InverseUp.Z },
                    .Translation = { node.InversePosition.X, node.InversePosition.Y, node.InversePosition.Z } });
            }
            return LoadedRig{ .Body = BindSkeleton(SpartanDefinition(), names, parents, ::Engine::Render::DrawCapture::System::RestPose(inverses)) };
        }() };
        return s_Rig;
    }

    // return: The mesh of the spartan with the armor nobody chose ("default" of each region) in forge_halo, read once and ready to look for contacts. Without
    // triangles when the map is not there.
    auto SpartanBody() -> const ContactBody&
    {
        static const ContactBody s_Body{ []() -> ContactBody {
            CollectingSink sink{};
            ::Common::Log::System::Log log{ sink };
            ::Blam::Map::Layer map{ log };
            if (!SpartanRig().Reason.empty() || !OpenForge(map).empty()) return {};

            std::vector<SkinVertex> vertices{};
            std::vector<std::array<std::uint32_t, 3>> triangles{};
            for (const auto& part : map.m_GeometryLoaderService.ReadModel(std::string{ k_SpartanTag }))
            {
                const std::string region{ map.m_StringIdService.Resolve(part.Region) };
                if (map.m_StringIdService.Resolve(part.Permutation) != "default" || region == "decals") continue;

                const auto first{ static_cast<std::uint32_t>(vertices.size()) };
                for (const auto& vertex : part.Mesh.Vertices) vertices.push_back(SkinVertex{ .Position = vertex.Position, .Nodes = vertex.Nodes, .Weights = vertex.Weights });
                for (const auto& [a, b, c] : part.Mesh.Triangles) triangles.push_back({ first + a, first + b, first + c });
            }
            return MakeContactBody(SpartanRig().Body, std::move(vertices), std::move(triangles));
        }() };
        return s_Body;
    }

    // A node turned about up by its index, so the axes of the nodes are never the ones of the model.
    auto MakeNode(std::size_t index, const Vec3& position) -> BoneMatrix
    {
        const std::array<double, 4> turn{ Common::Math::System::QuaternionAbout(Vec3{ 0.3f, 0.2f, 1.0f }, 0.4 * static_cast<double>(index)) };
        return BoneMatrix{ .Scale = 1.0f, .Rotation = Common::Math::System::RotationOfQuaternion(turn), .Translation = { position.X, position.Y, position.Z } };
    }

    // A small body in an A pose (the arms 45 degrees down) with the names of the spartan: the nodes the humanoid map needs, a twist node per forearm and a
    // finger per hand. The ankles are 0.02 over the floor.
    auto SmallRig() -> Rig
    {
        struct Joint
        {
            std::string_view Name{};
            std::string_view Parent{};
            Vec3 Position{};
        };
        constexpr std::array<Joint, 30> k_Joints{ {
            { "b_pedestal", "", { 0.0f, 0.0f, 0.0f } },
            { "b_pelvis", "b_pedestal", { 0.0f, 0.0f, 0.34f } },
            { "b_l_thigh", "b_pelvis", { 0.0f, 0.03f, 0.32f } },
            { "b_r_thigh", "b_pelvis", { 0.0f, -0.03f, 0.32f } },
            { "b_l_calf", "b_l_thigh", { 0.004f, 0.03f, 0.17f } },
            { "b_r_calf", "b_r_thigh", { 0.004f, -0.03f, 0.17f } },
            { "b_l_foot", "b_l_calf", { 0.0f, 0.03f, 0.02f } },
            { "b_r_foot", "b_r_calf", { 0.0f, -0.03f, 0.02f } },
            { "b_l_toe", "b_l_foot", { 0.04f, 0.03f, 0.005f } },
            { "b_r_toe", "b_r_foot", { 0.04f, -0.03f, 0.005f } },
            { "b_spine1", "b_pelvis", { 0.0f, 0.0f, 0.38f } },
            { "b_spine2", "b_spine1", { 0.0f, 0.0f, 0.43f } },
            { "b_spine3", "b_spine2", { 0.0f, 0.0f, 0.48f } },
            { "b_neck0", "b_spine3", { 0.0f, 0.0f, 0.56f } },
            { "b_head", "b_neck0", { 0.0f, 0.0f, 0.60f } },
            { "b_helmet", "b_head", { 0.0f, 0.0f, 0.66f } },
            { "b_l_clav", "b_spine3", { 0.0f, 0.02f, 0.54f } },
            { "b_r_clav", "b_spine3", { 0.0f, -0.02f, 0.54f } },
            { "b_l_upperarm", "b_l_clav", { 0.0f, 0.07f, 0.54f } },
            { "b_r_upperarm", "b_r_clav", { 0.0f, -0.07f, 0.54f } },
            { "b_l_forearm", "b_l_upperarm", { 0.0f, 0.14f, 0.47f } },
            { "b_r_forearm", "b_r_upperarm", { 0.0f, -0.14f, 0.47f } },
            { "b_l_forearm_fixup", "b_l_forearm", { 0.0f, 0.17f, 0.44f } },
            { "b_r_forearm_fixup", "b_r_forearm", { 0.0f, -0.17f, 0.44f } },
            { "b_l_hand", "b_l_forearm", { 0.0f, 0.20f, 0.41f } },
            { "b_r_hand", "b_r_forearm", { 0.0f, -0.20f, 0.41f } },
            { "b_l_middle1", "b_l_hand", { 0.0f, 0.22f, 0.39f } },
            { "b_r_middle1", "b_r_hand", { 0.0f, -0.22f, 0.39f } },
            { "b_l_middle2", "b_l_middle1", { 0.0f, 0.23f, 0.38f } },
            { "b_r_middle2", "b_r_middle1", { 0.0f, -0.23f, 0.38f } } } };

        std::vector<std::string> names{};
        std::vector<std::int16_t> parents{};
        std::vector<BoneMatrix> rest{};
        for (const Joint& joint : k_Joints)
        {
            const auto parent{ std::ranges::find(names, joint.Parent) };
            parents.push_back(parent == names.end() ? std::int16_t{ -1 } : static_cast<std::int16_t>(parent - names.begin()));
            rest.push_back(MakeNode(names.size(), joint.Position));
            names.emplace_back(joint.Name);
        }
        return BindSkeleton(SpartanDefinition(), names, parents, rest);
    }

    auto PositionOf(const BoneMatrix& node) -> Vec3
    {
        return Vec3{ node.Translation[0], node.Translation[1], node.Translation[2] };
    }

    // The place that leaves model space as it is.
    auto Origin() -> BoneMatrix
    {
        return BoneMatrix{ .Scale = 1.0f, .Rotation = { 1, 0, 0, 0, 1, 0, 0, 0, 1 } };
    }
}
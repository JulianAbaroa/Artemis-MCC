module DevTools.Viewer.Director.System;
import :Heads;

import Common.Engine.Type;
import Common.Math.Type;
import Blam.Map.Reader.Type;
import Blam.Map.Reader.State;
import Blam.MapModel.Definitions.Type;
import Blam.MapModel.Definitions.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import std;

namespace
{
    using Common::Math::Type::Node;
    using Blam::Map::Reader::State::TagIndexStore;
    using Blam::MapModel::Definitions::State::DefinitionsStore;
    using DevTools::Viewer::Director::Type::HeadNode;
    using DevTools::Viewer::Director::Type::MapHeads;

    using Common::Engine::Type::k_SaltShift;
    using Blam::Map::Reader::Type::Magic::Tag::k_Bipd;
    using DevTools::Viewer::Director::Type::k_SpartanHeadingNode;
    using DevTools::Viewer::Director::Type::k_SpartanParents;
}

namespace DevTools::Viewer::Director::System
{
    auto HeadOf(std::int16_t headNodeIndex, std::span<const Node> nodes) -> std::optional<HeadNode>
    {
        if (headNodeIndex < 0) return std::nullopt;

        HeadNode head{ .Node = static_cast<std::size_t>(headNodeIndex) };
        if (std::ranges::equal(nodes, k_SpartanParents, {}, &Node::ParentIndex)) head.Heading = k_SpartanHeadingNode;
        return head;
    }

    auto FindHeads(const TagIndexStore& tagIndex, const DefinitionsStore& definitions) -> MapHeads
    {
        MapHeads heads{ .MapId = static_cast<std::uint32_t>(definitions.GetMapId()) };

        const std::size_t tags{ tagIndex.GetTagsSize() };
        for (std::size_t index{ 0 }; index < tags; ++index)
        {
            const auto tagIndexOf{ static_cast<std::int32_t>(index) };
            const auto& tag{ tagIndex.GetTag(tagIndexOf) };
            if (tagIndex.GetGroupMagic(tag.TagGroupIndex) != k_Bipd) continue;

            const auto* biped{ definitions.m_Bipd.Get(tagIndex.GetTagName(tagIndexOf)) };
            if (!biped) continue;

            const auto* model{ definitions.m_Hlmt.Get(biped->Base.ModelTagName) };
            const auto* render{ model ? definitions.m_Mode.Get(model->RenderModelTagName) : nullptr };
            const std::optional<HeadNode> head{ HeadOf(biped->HeadNodeIndex, render ? std::span<const Node>{ render->Nodes } : std::span<const Node>{}) };
            if (head) heads.Nodes[(static_cast<std::uint32_t>(tag.DatumIndexSalt) << k_SaltShift) | static_cast<std::uint32_t>(index)] = *head;
        }

        return heads;
    }

    auto HeadNodeService::Update(bool isFirstAfterLoad) -> void
    {
        if (isFirstAfterLoad) this->Cleanup();
        if (m_IsFound.load(std::memory_order_acquire) || !m_DefinitionsStore.m_Bipd.IsFrozen()) return;

        m_IsFound.store(true, std::memory_order_release);
        m_TrackStore.SetHeads(std::make_shared<const MapHeads>(FindHeads(m_TagIndexStore, m_DefinitionsStore)));
    }

    auto HeadNodeService::Cleanup() -> void
    {
        m_IsFound.store(false, std::memory_order_release);
        m_TrackStore.SetHeads(nullptr);
    }
}
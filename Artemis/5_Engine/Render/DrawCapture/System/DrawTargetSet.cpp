module Engine.Render.DrawCapture.System;
import :TargetSet;
import :PaletteMap;

import Common.Engine.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;

    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Render::DrawCapture::Type::ModeEntry;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::ObjectLinks;
    using Engine::Render::DrawCapture::Type::SetObject;
    using Engine::Render::DrawCapture::Type::TargetSet;
    using Engine::Render::DrawCapture::Type::TargetSources;

    using Engine::Render::DrawCapture::Type::k_ModeRetryFrames;

    // Reads an object into the slot of the set it takes (the next of Count).
    // return: Its links. Not read when the mirror does not have it.
    auto ReadSetObject(TargetSet& set, const TargetSources& sources, std::uint32_t handle, const RenderContextView* context) -> ObjectLinks
    {
        if (set.Count >= set.Objects.size()) set.Objects.emplace_back();

        SetObject& object{ set.Objects[set.Count] };
        object.Handle = handle;
        object.Mode = nullptr;
        object.IsSkinned = false;
        object.HasSlot = false;
        const bool isRead{ context != nullptr ? sources.ReadMatricesIn(*context, handle, object.Mirror) : sources.ReadMatrices(handle, object.Mirror) };
        if (!isRead || !object.Mirror.IsRead) return ObjectLinks{};

        ++set.Count;
        return ObjectLinks{ .IsRead = true, .Child = object.Mirror.ChildHandle, .NextSibling = object.Mirror.NextSiblingHandle };
    }

    // return: The model of a tag. It is read the first time, and again every k_ModeRetryFrames frames while it does not read.
    auto AcquireMode(TargetSet& set, const TargetSources& sources, std::uint32_t tag) -> const ModeLayout&
    {
        const auto found{ set.Modes.find(tag) };
        if (found == set.Modes.end()) return set.Modes.emplace(tag, ModeEntry{ .Mode = Engine::Render::DrawCapture::System::ReadModeLayout(sources, tag) }).first->second.Mode;

        ModeEntry& entry{ found->second };
        if (entry.Mode.Status != ModeStatus::Ok && ++entry.Age >= k_ModeRetryFrames)
        {
            entry.Mode = Engine::Render::DrawCapture::System::ReadModeLayout(sources, tag);
            entry.Age = 0;
        }
        return entry.Mode;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto RefreshTargetSet(TargetSet& set, const TargetSources& sources, std::uint32_t source, const RenderContextView* context) -> void
    {
        set.Count = 0;
        set.IsSkinned = false;
        if (!sources.ReadMatrices) return;

        CollectSetObjects(source, [&set, &sources, context](std::uint32_t handle) { return ReadSetObject(set, sources, handle, context); });
        for (std::size_t index{ 0 }; index < set.Count; ++index)
        {
            SetObject& object{ set.Objects[index] };
            object.Mode = &AcquireMode(set, sources, object.Mirror.ModelTag);
            ComputeObjectSkins(object);
            set.IsSkinned = set.IsSkinned || object.IsSkinned;
        }
    }

    auto ClearTargetSet(TargetSet& set) -> void
    {
        set.Count = 0;
        set.IsSkinned = false;
    }

    auto StashTargetSet(TargetSet& set) -> void
    {
        std::swap(set.Objects, set.Aside);
        set.AsideCount = set.Count;
        set.IsAsideSkinned = set.IsSkinned;
        set.Count = 0;
        set.IsSkinned = false;
    }

    auto RestoreTargetSet(TargetSet& set) -> void
    {
        std::swap(set.Objects, set.Aside);
        set.Count = set.AsideCount;
        set.IsSkinned = set.IsAsideSkinned;
    }
}
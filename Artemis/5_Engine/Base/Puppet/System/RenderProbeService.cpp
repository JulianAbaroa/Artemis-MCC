module;

#include <windows.h>

module Engine.Base.Puppet.System;
import :RenderProbe;

import Common.Engine.Type;
import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_NoHandle;
    using Blam::Layout::Object::Type::Constant::k_ObjectDataTableOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextObjectDataOffset;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Memory::Type::FrameClock::k_ThreadContextRenderStateOffset;
    using Engine::Base::Memory::Type::Signature::k_InterpolationBufferRva;
    using Engine::Base::Puppet::Type::ContextRelation;
    using Engine::Base::Puppet::Type::RenderCacheSample;
    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Base::Puppet::Type::RenderFrameRecord;
    using Engine::Base::Puppet::Type::RenderFrameWindow;
    using Engine::Base::Puppet::Type::RenderGlobalsView;
    using Engine::Base::Puppet::Type::RenderProbePoint;
    using Engine::Base::Puppet::Type::RenderProbeReading;
    using Engine::Base::Puppet::Type::RenderPuppetView;
    using Engine::Base::Puppet::Type::RenderWindowSummary;
    using Engine::Base::Puppet::Type::k_FrameCacheExtendedLimit;
    using Engine::Base::Puppet::Type::k_FrameCacheGenerationRva;
    using Engine::Base::Puppet::Type::k_FrameCacheHighWaterRva;
    using Engine::Base::Puppet::Type::k_FrameCacheNormalLimit;
    using Engine::Base::Puppet::Type::k_FrameCacheUsedRva;
    using Engine::Base::Puppet::Type::k_InterpolationFrameCount;
    using Engine::Base::Puppet::Type::k_InterpolationSlotHandleOffset;
    using Engine::Base::Puppet::Type::k_NearLimitMargin;
    using Engine::Base::Puppet::Type::k_PoseInterpolationEnabledRva;
    using Engine::Base::Puppet::Type::k_RenderObjectCapacityRva;
    using Engine::Base::Puppet::Type::k_RenderObjectCountRva;
    using Engine::Base::Puppet::Type::k_RenderWindowFrames;
    using Engine::Base::Puppet::Type::k_SkinningCacheStampRva;
    using Engine::Base::Puppet::Type::k_SlotFlagsRva;
    using Engine::Base::Puppet::Type::k_SlotFlagsSecondRva;

    constexpr auto k_PuppetLogInterval{ std::chrono::seconds(1) };
    constexpr auto k_CacheLogInterval{ std::chrono::seconds(5) };

    // return: The game module, or 0.
    auto FindGameModule() -> std::uintptr_t
    {
        return reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_GameModuleName));
    }

    // Reads the render state, the object data and the table of a thread context.
    auto ReadContext(Engine::Base::Memory::System::MemoryReaderService& reader, std::uintptr_t context) -> RenderContextView
    {
        RenderContextView view{ .Address = context };
        if (context == 0) return view;

        std::uint64_t state{ 0 };
        if (!reader.ReadRaw(context + k_ThreadContextRenderStateOffset, &state, sizeof(state)) || state == 0) return view;
        if (!reader.ReadRaw(state, view.State.data(), view.State.size())) return view;
        if (!reader.ReadRaw(context + k_ThreadContextObjectDataOffset, &view.Data, sizeof(view.Data))) return view;

        // note: A context with no object data still has its state: the table stays 0.
        if (view.Data != 0) reader.ReadRaw(view.Data + k_ObjectDataTableOffset, &view.Table, sizeof(view.Table));

        view.IsRead = true;
        return view;
    }

    auto ReadGlobals(Engine::Base::Memory::System::MemoryReaderService& reader, std::uintptr_t module) -> RenderGlobalsView
    {
        RenderGlobalsView view{};
        std::uint64_t buffer{ 0 };

        const bool isEnabled{ reader.ReadRaw(module + k_PoseInterpolationEnabledRva, &view.PoseInterpolation, sizeof(view.PoseInterpolation)) };
        const bool isStamp{ reader.ReadRaw(module + k_SkinningCacheStampRva, &view.SkinningStamp, sizeof(view.SkinningStamp)) };
        const bool isBuffer{ reader.ReadRaw(module + k_InterpolationBufferRva, &buffer, sizeof(buffer)) };

        view.HasInterpolationBuffer = isBuffer && buffer != 0;
        view.IsRead = isEnabled && isStamp && isBuffer;
        return view;
    }

    auto ReadPuppet(Engine::Base::Memory::System::MemoryReaderService& reader, std::uintptr_t module, std::uint32_t handle) -> RenderPuppetView
    {
        RenderPuppetView view{ .Handle = handle };
        const std::uint32_t index{ handle & k_HandleIndexMask };
        if (handle == k_NoHandle || index >= k_MaxObjects) return view;

        const bool isFlags{ reader.ReadRaw(module + k_SlotFlagsRva + (index * sizeof(std::uint32_t)), &view.Flags, sizeof(view.Flags)) };
        const bool isSecond{ reader.ReadRaw(module + k_SlotFlagsSecondRva + (index * sizeof(std::uint32_t)), &view.FlagsSecond, sizeof(view.FlagsSecond)) };

        std::uint64_t buffer{ 0 };
        if (reader.ReadRaw(module + k_InterpolationBufferRva, &buffer, sizeof(buffer)) && buffer != 0)
        {
            for (std::size_t frame{ 0 }; frame < k_InterpolationFrameCount; ++frame)
            {
                const std::optional<std::uintptr_t> slot{ Engine::Base::Puppet::System::FindInterpolationSlot(buffer, frame, handle) };
                if (slot) view.HasOwner[frame] = reader.ReadRaw(*slot + k_InterpolationSlotHandleOffset, &view.Owner[frame], sizeof(std::uint32_t));
            }
        }

        view.IsRead = isFlags && isSecond;
        return view;
    }
}

namespace Engine::Base::Puppet::System
{
    auto CompareContexts(const RenderContextView& render, const RenderContextView& game) -> ContextRelation
    {
        if (!render.IsRead || !game.IsRead) return ContextRelation::Unknown;
        if (render.Address == game.Address) return ContextRelation::Same;
        if (render.Table != 0 && render.Table == game.Table) return ContextRelation::SameTable;

        return ContextRelation::Different;
    }

    auto IsNearCacheLimit(std::int32_t used, std::int32_t limit, std::int32_t margin) -> bool
    {
        return used >= limit - margin;
    }

    auto MakeFrameRecord(const RenderCacheSample& sample) -> RenderFrameRecord
    {
        return RenderFrameRecord{ .Used = sample.Used, .ObjectCount = sample.ObjectCount,
            .IsListFull = sample.ObjectCapacity > 0 && sample.ObjectCount >= sample.ObjectCapacity };
    }

    auto MergeFrameRecords(const RenderFrameRecord& first, const RenderFrameRecord& second) -> RenderFrameRecord
    {
        return RenderFrameRecord{ .Used = (std::max)(first.Used, second.Used), .ObjectCount = (std::max)(first.ObjectCount, second.ObjectCount),
            .IsListFull = first.IsListFull || second.IsListFull };
    }

    auto PushRenderFrame(RenderFrameWindow& window, const RenderFrameRecord& record) -> void
    {
        window.Frames[window.Next] = record;
        window.Next = (window.Next + 1) % k_RenderWindowFrames;
        window.Count = (std::min)(window.Count + 1, k_RenderWindowFrames);
    }

    auto IsFrameNearLimit(const RenderFrameRecord& record) -> bool
    {
        return record.IsListFull || IsNearCacheLimit(record.Used, k_FrameCacheNormalLimit, k_NearLimitMargin);
    }

    auto SummarizeRenderWindow(const RenderFrameWindow& window) -> RenderWindowSummary
    {
        RenderWindowSummary summary{ .Frames = window.Count };

        // note: Until the ring is full only the first Count entries were written.
        for (std::size_t index{ 0 }; index < window.Count; ++index)
        {
            const RenderFrameRecord& record{ window.Frames[index] };
            summary.MaxUsed = (std::max)(summary.MaxUsed, record.Used);
            summary.MaxObjects = (std::max)(summary.MaxObjects, record.ObjectCount);
            if (IsFrameNearLimit(record)) ++summary.NearLimitFrames;
            if (record.IsListFull) ++summary.ListFullFrames;
        }

        return summary;
    }

    auto RenderProbeService::ReadModule() -> std::uintptr_t
    {
        const std::uintptr_t module{ FindGameModule() };

        // note: The game module is loaded again for every match: the warning is once per match.
        if (module != m_Module)
        {
            m_Module = module;
            m_IsWarned = false;
        }

        return module;
    }

    auto RenderProbeService::ReadCache(std::uintptr_t module) -> RenderCacheSample
    {
        RenderCacheSample sample{};
        std::int16_t count{ 0 };
        std::int16_t capacity{ 0 };

        const bool isUsed{ m_Reader.ReadRaw(module + k_FrameCacheUsedRva, &sample.Used, sizeof(sample.Used)) };
        const bool isHigh{ m_Reader.ReadRaw(module + k_FrameCacheHighWaterRva, &sample.HighWater, sizeof(sample.HighWater)) };
        const bool isGeneration{ m_Reader.ReadRaw(module + k_FrameCacheGenerationRva, &sample.Generation, sizeof(sample.Generation)) };
        const bool isCount{ m_Reader.ReadRaw(module + k_RenderObjectCountRva, &count, sizeof(count)) };
        const bool isCapacity{ m_Reader.ReadRaw(module + k_RenderObjectCapacityRva, &capacity, sizeof(capacity)) };

        sample.ObjectCount = count;
        sample.ObjectCapacity = capacity;
        sample.IsRead = isUsed && isHigh && isGeneration && isCount && isCapacity;
        return sample;
    }

    auto RenderProbeService::Sample(RenderProbePoint point, std::uintptr_t ownContext, std::uintptr_t gameContext) -> void
    {
        std::lock_guard<std::mutex> lock(m_Mutex);

        const std::uintptr_t module{ this->ReadModule() };
        m_Reading.HasModule = module != 0;

        if (module == 0)
        {
            if (point == RenderProbePoint::Present) this->CloseFrame();
            return;
        }

        m_Reading.Render = ReadContext(m_Reader, ownContext);
        m_Reading.Game = ReadContext(m_Reader, gameContext);
        m_Reading.Relation = CompareContexts(m_Reading.Render, m_Reading.Game);
        m_Reading.Globals = ReadGlobals(m_Reader, module);
        m_Reading.Puppet = ReadPuppet(m_Reader, module, m_PuppetStatusStore.Get().FirstHandle);

        const RenderCacheSample cache{ this->ReadCache(module) };
        (point == RenderProbePoint::Scene ? m_Reading.Scene : m_Reading.Present) = cache;

        if (cache.IsRead)
        {
            const RenderFrameRecord record{ MakeFrameRecord(cache) };
            m_FrameRecord = m_IsFrameRecorded ? MergeFrameRecords(m_FrameRecord, record) : record;
            m_IsFrameRecorded = true;
        }

        if (point == RenderProbePoint::Present) this->CloseFrame();
    }

    auto RenderProbeService::CloseFrame() -> void
    {
        if (m_IsFrameRecorded)
        {
            PushRenderFrame(m_Window, m_FrameRecord);
            m_Reading.Last = m_FrameRecord;
            ++m_Reading.Frames;
        }

        m_Reading.Window = SummarizeRenderWindow(m_Window);
        m_IsFrameRecorded = false;
        m_FrameRecord = RenderFrameRecord{};

        m_Store.Publish(m_Reading);

        // note: The scene read of a frame that had no scene point must not stay as the one of the next frame.
        m_Reading.Scene = RenderCacheSample{};

        const auto now{ steady_clock::now() };
        const RenderProbeReading& reading{ m_Reading };

        if (reading.Puppet.Handle != k_NoHandle && now - m_LastPuppetLog >= k_PuppetLogInterval)
        {
            m_LastPuppetLog = now;
            this->LogReading(reading, true);
        }

        if (now - m_LastCacheLog >= k_CacheLogInterval)
        {
            m_LastCacheLog = now;
            this->LogReading(reading, false);
        }

        if (!m_IsWarned && m_Reading.Frames > 0 && IsFrameNearLimit(reading.Last))
        {
            m_IsWarned = true;
            m_Log.Message("[PuppetProbe] WARNING: Render frame cache reached the limit: used {} of {}, objects {} of {}.", reading.Last.Used,
                k_FrameCacheNormalLimit, reading.Last.ObjectCount, reading.Present.ObjectCapacity);
        }
    }

    auto RenderProbeService::LogReading(const RenderProbeReading& reading, bool isPuppetLine) -> void
    {
        if (isPuppetLine)
        {
            const auto& puppet{ reading.Puppet };
            m_Log.Message("[PuppetProbe] INFO: Render context {:016X} state {}{}{}, game context {:016X} state {}{}{}, relation {}, table {:016X} / {:016X}. "
                "Interpolation {} stamp {} buffer {}. Puppet {:08X} flags {:08X} {:08X}, slot owners {:08X} {:08X} {:08X} {:08X}.",
                reading.Render.Address, reading.Render.State[0], reading.Render.State[1], reading.Render.State[2],
                reading.Game.Address, reading.Game.State[0], reading.Game.State[1], reading.Game.State[2],
                static_cast<int>(reading.Relation), reading.Render.Table, reading.Game.Table,
                reading.Globals.PoseInterpolation, reading.Globals.SkinningStamp, reading.Globals.HasInterpolationBuffer ? "yes" : "no",
                puppet.Handle, puppet.Flags, puppet.FlagsSecond,
                puppet.HasOwner[0] ? puppet.Owner[0] : 0u, puppet.HasOwner[1] ? puppet.Owner[1] : 0u, puppet.HasOwner[2] ? puppet.Owner[2] : 0u, puppet.HasOwner[3] ? puppet.Owner[3] : 0u);
            return;
        }

        m_Log.Message("[PuppetProbe] INFO: Render cache used {} (scene {}, present {}), high water {}, generation {}, objects {} of {}. "
            "Last {} frames: max used {}, max objects {}, near limit {}, list full {}. Limits {} / {}.",
            reading.Last.Used, reading.Scene.Used, reading.Present.Used, reading.Present.HighWater, reading.Present.Generation,
            reading.Last.ObjectCount, reading.Present.ObjectCapacity,
            reading.Window.Frames, reading.Window.MaxUsed, reading.Window.MaxObjects, reading.Window.NearLimitFrames, reading.Window.ListFullFrames,
            k_FrameCacheNormalLimit, k_FrameCacheExtendedLimit);
    }
}
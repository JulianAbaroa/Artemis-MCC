module;

#include <windows.h>

module Engine.Base.Puppet.System;
import :RenderProbe;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;

    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_SaltShift;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Object::Type::Constant::k_DataArrayCapacity;
    using Blam::Layout::Object::Type::Constant::k_EntryAddressOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryDatumSizeOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySaltOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySize;
    using Blam::Layout::Object::Type::Constant::k_ObjectDataTableOffset;
    using Common::Math::Type::Vec3;
    using Engine::Base::Puppet::Type::MirrorDistances;
    using Engine::Base::Puppet::Type::NodeTranslations;
    using Engine::Base::Puppet::Type::PuppetStatus;
    using Engine::Base::Puppet::Type::RenderMirrorView;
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

    auto IsEntrySaltValid(std::uint32_t handle, std::int32_t capacity, std::uint16_t entrySalt) -> bool
    {
        return capacity > 0 && (handle & k_HandleIndexMask) < static_cast<std::uint32_t>(capacity) && entrySalt != 0 && entrySalt == (handle >> k_SaltShift);
    }

    auto ComputeMirrorDistances(const NodeTranslations& mirror, const NodeTranslations& game, const NodeTranslations& source, const Vec3& delta) -> MirrorDistances
    {
        MirrorDistances distances{};

        if (mirror.IsRead && game.IsRead)
        {
            distances.HasMirrorGame = true;
            distances.MirrorGameFirst = Common::Math::System::Distance(mirror.First, game.First);
            distances.MirrorGameHead = Common::Math::System::Distance(mirror.Head, game.Head);
        }

        if (game.IsRead && source.IsRead)
        {
            distances.HasGameExpected = true;
            distances.GameExpectedFirst = Common::Math::System::Distance(game.First, Common::Math::System::Add(source.First, delta));
            distances.GameExpectedHead = Common::Math::System::Distance(game.Head, Common::Math::System::Add(source.Head, delta));
        }

        return distances;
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

    auto RenderProbeService::ReadNodes(const RenderContextView& context, std::uint32_t handle) -> NodeTranslations
    {
        NodeTranslations nodes{};
        if (!context.IsRead || context.Data == 0 || context.Table == 0 || handle == k_NoHandle) return nodes;

        std::int32_t capacity{ 0 };
        if (!m_Reader.ReadRaw(context.Data + k_DataArrayCapacity, &capacity, sizeof(capacity))) return nodes;

        // note: The entry is looked up by the index of the handle in the table of THIS context, and its salt is checked there.
        const std::uint32_t index{ handle & k_HandleIndexMask };
        if (capacity <= 0 || index >= static_cast<std::uint32_t>(capacity)) return nodes;

        const std::uintptr_t entry{ context.Table + (index * k_EntrySize) };
        std::uint16_t salt{ 0 };
        std::uint16_t size{ 0 };
        std::uint64_t address{ 0 };
        if (!m_Reader.ReadRaw(entry + k_EntrySaltOffset, &salt, sizeof(salt)) || !IsEntrySaltValid(handle, capacity, salt)) return nodes;
        if (!m_Reader.ReadRaw(entry + k_EntryAddressOffset, &address, sizeof(address)) || !m_Reader.ReadRaw(entry + k_EntryDatumSizeOffset, &size, sizeof(size)) || address == 0) return nodes;

        std::uint16_t blockSize{ 0 };
        std::uint16_t blockOffset{ 0 };
        if (!m_Reader.ReadRaw(address + ObjeOffset::k_NodeMatricesSize, &blockSize, sizeof(blockSize)) ||
            !m_Reader.ReadRaw(address + ObjeOffset::k_NodeMatricesOffset, &blockOffset, sizeof(blockOffset))) return nodes;

        const std::size_t count{ blockSize / sizeof(BoneMatrix) };
        if (count == 0 || blockOffset + (count * sizeof(BoneMatrix)) > size) return nodes;

        BoneMatrix first{};
        BoneMatrix head{};
        if (!m_Reader.ReadRaw(address + blockOffset, &first, sizeof(first)) ||
            !m_Reader.ReadRaw(address + blockOffset + ((count - 1) * sizeof(BoneMatrix)), &head, sizeof(head))) return nodes;

        nodes.IsRead = true;
        nodes.Nodes = static_cast<std::uint32_t>(count);
        nodes.First = Vec3{ first.Translation[0], first.Translation[1], first.Translation[2] };
        nodes.Head = Vec3{ head.Translation[0], head.Translation[1], head.Translation[2] };
        return nodes;
    }

    auto RenderProbeService::ReadMirror(const PuppetStatus& status) -> RenderMirrorView
    {
        RenderMirrorView view{ .Delta = status.FirstDelta };
        if (status.FirstHandle == k_NoHandle) return view;

        view.Mirror = this->ReadNodes(m_Reading.Render, status.FirstHandle);
        view.Game = this->ReadNodes(m_Reading.Game, status.FirstHandle);
        view.Source = this->ReadNodes(m_Reading.Game, status.SourceHandle);
        view.Distances = ComputeMirrorDistances(view.Mirror, view.Game, view.Source, view.Delta);
        return view;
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
        const PuppetStatus puppetStatus{ m_PuppetStatusStore.Get() };
        m_Reading.Puppet = ReadPuppet(m_Reader, module, puppetStatus.FirstHandle);

        // note: The mirror is read at the scene point only: the render uses it there.
        if (point == RenderProbePoint::Scene) m_Reading.Mirror = this->ReadMirror(puppetStatus);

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

            const auto& mirror{ reading.Mirror };
            m_Log.Message("[PuppetProbe] INFO: Mirror nodes of puppet {:08X} ({} nodes), first and head. Mirror {} ({:.3f} {:.3f} {:.3f}) ({:.3f} {:.3f} {:.3f}), game {} ({:.3f} {:.3f} {:.3f}) ({:.3f} {:.3f} {:.3f}), "
                "source {} ({:.3f} {:.3f} {:.3f}) ({:.3f} {:.3f} {:.3f}), delta ({:.3f} {:.3f} {:.3f}). Mirror to game {:.3f} / {:.3f}, game to source + delta {:.3f} / {:.3f}.",
                puppet.Handle, mirror.Game.Nodes,
                mirror.Mirror.IsRead ? "read" : "none", mirror.Mirror.First.X, mirror.Mirror.First.Y, mirror.Mirror.First.Z, mirror.Mirror.Head.X, mirror.Mirror.Head.Y, mirror.Mirror.Head.Z,
                mirror.Game.IsRead ? "read" : "none", mirror.Game.First.X, mirror.Game.First.Y, mirror.Game.First.Z, mirror.Game.Head.X, mirror.Game.Head.Y, mirror.Game.Head.Z,
                mirror.Source.IsRead ? "read" : "none", mirror.Source.First.X, mirror.Source.First.Y, mirror.Source.First.Z, mirror.Source.Head.X, mirror.Source.Head.Y, mirror.Source.Head.Z,
                mirror.Delta.X, mirror.Delta.Y, mirror.Delta.Z,
                mirror.Distances.MirrorGameFirst, mirror.Distances.MirrorGameHead, mirror.Distances.GameExpectedFirst, mirror.Distances.GameExpectedHead);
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
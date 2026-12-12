module;

#include <windows.h>

module Engine.Base.Puppet.System;
import :RenderProbe;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;

    using Common::Engine::Type::k_HandleIndexMask;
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
    using Engine::Base::Puppet::Type::MirrorBlock;
    using Engine::Base::Puppet::Type::MirrorMatrices;
    using Engine::Base::Puppet::Type::NodeTranslations;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextObjectDataOffset;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Memory::Type::FrameClock::k_ThreadContextRenderStateOffset;
    using Engine::Base::Memory::Type::Signature::k_InterpolationBufferRva;
    using Engine::Base::Puppet::Type::ContextRelation;
    using Engine::Base::Puppet::Type::k_InterpolationFrameStride;
    using Engine::Base::Puppet::Type::k_InterpolationFrameValidOffset;
    using Engine::Base::Puppet::Type::k_DefinitionModelOffset;
    using Engine::Base::Puppet::Type::k_ModelRenderModelOffset;
    using Engine::Base::Puppet::Type::k_ObjectDefinitionTagOffset;
    using Engine::Base::Puppet::Type::k_TagReferenceTagOffset;
    using Engine::Base::Memory::Type::Signature::k_TagFlagTest;
    using Engine::Base::Memory::Type::TagMemory::DecodeTagGlobals;
    using Engine::Base::Memory::Type::TagMemory::TagDirAddress;
    using Engine::Base::Memory::Type::TagMemory::TagGlobals;
    using Engine::Base::Memory::Type::TagMemory::TagMapDirAddress;
    using Engine::Base::Memory::Type::TagMemory::k_TagLoadSize;
    using Engine::Base::Memory::Type::TagMemory::k_TagSegmentShift;
    using Engine::Base::Memory::Type::TagMemory::k_TagSegmentsLoadOffset;
    using Engine::Base::Puppet::Type::RenderCacheSample;
    using Engine::Base::Puppet::Type::RenderContextView;
    using Engine::Base::Puppet::Type::RenderFrameRecord;
    using Engine::Base::Puppet::Type::RenderFrameWindow;
    using Engine::Base::Puppet::Type::RenderGlobalsView;
    using Engine::Base::Puppet::Type::RenderProbePoint;
    using Engine::Base::Puppet::Type::RenderProbeReading;
    using Engine::Base::Puppet::Type::RenderWindowSummary;
    using Engine::Base::Puppet::Type::k_FrameCacheExtendedLimit;
    using Engine::Base::Puppet::Type::k_FrameCacheGenerationRva;
    using Engine::Base::Puppet::Type::k_FrameCacheHighWaterRva;
    using Engine::Base::Puppet::Type::k_FrameCacheNormalLimit;
    using Engine::Base::Puppet::Type::k_FrameCacheUsedRva;
    using Engine::Base::Puppet::Type::k_InterpolationFrameCount;
    using Engine::Base::Puppet::Type::k_InterpolationSlotHandleOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotMatricesOffset;
    using Engine::Base::Puppet::Type::k_InterpolationSlotMaxNodes;
    using Engine::Base::Puppet::Type::k_RenderStateCurrentFrameOffset;
    using Engine::Base::Puppet::Type::k_RenderStatePreviousFrameOffset;
    using Engine::Base::Puppet::Type::k_NearLimitMargin;
    using Engine::Base::Puppet::Type::k_PoseInterpolationEnabledRva;
    using Engine::Base::Puppet::Type::k_RenderObjectCapacityRva;
    using Engine::Base::Puppet::Type::k_RenderObjectCountRva;
    using Engine::Base::Puppet::Type::k_RenderWindowFrames;
    using Engine::Base::Puppet::Type::k_SkinningCacheStampRva;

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

    auto RenderProbeService::FindMirrorBlock(const RenderContextView& context, std::uint32_t handle) -> std::optional<MirrorBlock>
    {
        if (!context.IsRead || context.Data == 0 || context.Table == 0 || handle == k_NoHandle) return std::nullopt;

        std::int32_t capacity{ 0 };
        if (!m_Reader.ReadRaw(context.Data + k_DataArrayCapacity, &capacity, sizeof(capacity))) return std::nullopt;

        // note: The entry is looked up by the index of the handle in the table of THIS context, and its salt is checked there.
        const std::uint32_t index{ handle & k_HandleIndexMask };
        if (capacity <= 0 || index >= static_cast<std::uint32_t>(capacity)) return std::nullopt;

        const std::uintptr_t entry{ context.Table + (index * k_EntrySize) };
        std::uint16_t salt{ 0 };
        std::uint16_t size{ 0 };
        std::uint64_t address{ 0 };
        if (!m_Reader.ReadRaw(entry + k_EntrySaltOffset, &salt, sizeof(salt)) || !IsEntrySaltValid(handle, capacity, salt)) return std::nullopt;
        if (!m_Reader.ReadRaw(entry + k_EntryAddressOffset, &address, sizeof(address)) || !m_Reader.ReadRaw(entry + k_EntryDatumSizeOffset, &size, sizeof(size)) || address == 0) return std::nullopt;

        std::uint16_t blockSize{ 0 };
        std::uint16_t blockOffset{ 0 };
        if (!m_Reader.ReadRaw(address + ObjeOffset::k_NodeMatricesSize, &blockSize, sizeof(blockSize)) ||
            !m_Reader.ReadRaw(address + ObjeOffset::k_NodeMatricesOffset, &blockOffset, sizeof(blockOffset))) return std::nullopt;

        const std::size_t count{ blockSize / sizeof(BoneMatrix) };
        if (count == 0 || blockOffset + (count * sizeof(BoneMatrix)) > size) return std::nullopt;

        return MirrorBlock{ .Address = address + blockOffset, .Count = count, .Datum = address };
    }

    auto RenderProbeService::ReadNodes(const RenderContextView& context, std::uint32_t handle) -> NodeTranslations
    {
        NodeTranslations nodes{};
        const std::optional<MirrorBlock> block{ this->FindMirrorBlock(context, handle) };
        if (!block) return nodes;

        const std::size_t count{ block->Count };
        BoneMatrix first{};
        BoneMatrix head{};
        if (!m_Reader.ReadRaw(block->Address, &first, sizeof(first)) ||
            !m_Reader.ReadRaw(block->Address + ((count - 1) * sizeof(BoneMatrix)), &head, sizeof(head))) return nodes;

        nodes.IsRead = true;
        nodes.Nodes = static_cast<std::uint32_t>(count);
        nodes.First = Vec3{ first.Translation[0], first.Translation[1], first.Translation[2] };
        nodes.Head = Vec3{ head.Translation[0], head.Translation[1], head.Translation[2] };
        return nodes;
    }

    auto RenderProbeService::ReadMirrorNodes(std::uint32_t handle) -> NodeTranslations
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return this->ReadNodes(m_Reading.Render, handle);
    }

    auto RenderProbeService::ReadMirrorMatrices(std::uint32_t handle, MirrorMatrices& output) -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return this->ReadMirrorMatricesIn(m_Reading.Render, handle, output);
    }

    auto RenderProbeService::ReadContextView(std::uintptr_t context) -> RenderContextView
    {
        return ReadContext(m_Reader, context);
    }

    auto RenderProbeService::ReadMirrorMatricesIn(const RenderContextView& context, std::uint32_t handle, MirrorMatrices& output) -> bool
    {
        output.ContextTable = context.Table;
        output.ContextState = context.State;
        output.IsRead = false;
        output.ModelTag = 0;
        output.DefinitionTag = 0;
        output.ChildHandle = k_NoHandle;
        output.NextSiblingHandle = k_NoHandle;
        output.HasSlot = false;
        output.SlotCurrent.clear();
        output.SlotPrevious.clear();

        const std::optional<MirrorBlock> block{ this->FindMirrorBlock(context, handle) };
        if (!block) return false;

        output.Matrices.resize(block->Count);
        if (!m_Reader.ReadRaw(block->Address, output.Matrices.data(), block->Count * sizeof(BoneMatrix))) return false;
        output.IsRead = true;

        m_Reader.ReadRaw(block->Datum + ObjeOffset::k_ChildHandle, &output.ChildHandle, sizeof(output.ChildHandle));
        m_Reader.ReadRaw(block->Datum + ObjeOffset::k_NextSiblingHandle, &output.NextSiblingHandle, sizeof(output.NextSiblingHandle));
        this->ReadSlotFrames(context, handle, output);

        // note: The render model is reached from the definition of the object (A23 sec. 6): definition -> model (hlmt) -> render model.
        std::uint32_t definition{ 0 };
        std::uint32_t model{ 0 };
        std::uint32_t renderModel{ 0 };
        if (!m_Reader.ReadRaw(block->Datum + k_ObjectDefinitionTagOffset, &definition, sizeof(definition))) return true;
        output.DefinitionTag = definition;

        const std::uintptr_t definitionAddress{ this->ResolveTag(definition) };
        if (definitionAddress == 0 ||
            !m_Reader.ReadRaw(definitionAddress + k_DefinitionModelOffset + k_TagReferenceTagOffset, &model, sizeof(model))) return true;

        const std::uintptr_t modelAddress{ this->ResolveTag(model) };
        if (modelAddress == 0 ||
            !m_Reader.ReadRaw(modelAddress + k_ModelRenderModelOffset + k_TagReferenceTagOffset, &renderModel, sizeof(renderModel))) return true;

        output.ModelTag = renderModel;
        return true;
    }

    auto RenderProbeService::ReadSlotFrames(const RenderContextView& render, std::uint32_t handle, MirrorMatrices& output) -> void
    {
        const std::uintptr_t module{ this->ReadModule() };
        const std::size_t count{ output.Matrices.size() };
        if (module == 0 || !render.IsRead || handle == k_NoHandle || count == 0 || count > k_InterpolationSlotMaxNodes) return;

        // note: Both frames must be valid and hold the object, as LookupAndVerifyEntryConsistency asks before it interpolates.
        std::uint64_t buffer{ 0 };
        if (!m_Reader.ReadRaw(module + k_InterpolationBufferRva, &buffer, sizeof(buffer)) || buffer == 0) return;

        const std::array<std::size_t, 2> frames{ render.State[k_RenderStateCurrentFrameOffset], render.State[k_RenderStatePreviousFrameOffset] };
        std::array<std::vector<BoneMatrix>*, 2> targets{ &output.SlotCurrent, &output.SlotPrevious };
        for (std::size_t frame{ 0 }; frame < frames.size(); ++frame)
        {
            std::uint8_t mark{ 0 };
            std::array<std::uint32_t, 2> owner{};
            if (frames[frame] >= k_InterpolationFrameCount ||
                !m_Reader.ReadRaw(buffer + (frames[frame] * k_InterpolationFrameStride) + k_InterpolationFrameValidOffset, &mark, sizeof(mark)) || mark != 1) return;

            const std::optional<std::uintptr_t> slot{ FindInterpolationSlot(buffer, frames[frame], handle) };
            if (!slot || !m_Reader.ReadRaw(*slot + k_InterpolationSlotHandleOffset, owner.data(), sizeof(owner)) || owner[0] != handle) return;

            targets[frame]->resize(count);
            if (!m_Reader.ReadRaw(*slot + k_InterpolationSlotMatricesOffset, targets[frame]->data(), count * sizeof(BoneMatrix)))
            {
                output.SlotCurrent.clear();
                output.SlotPrevious.clear();
                return;
            }
        }
        output.HasSlot = true;
    }

    auto RenderProbeService::ReadTagGlobals() -> TagGlobals
    {
        const std::uintptr_t module{ FindGameModule() };
        if (module != m_TagModule)
        {
            m_TagModule = module;
            m_TagGlobals = TagGlobals{};
            m_IsTagLookedUp = false;
        }
        if (module == 0 || m_IsTagLookedUp) return m_TagGlobals;

        // note: Looked up once per game module, found or not.
        m_IsTagLookedUp = true;
        std::array<std::uint8_t, k_TagSegmentsLoadOffset + k_TagLoadSize> bytes{};
        const std::uintptr_t tagTest{ m_AOBService.FindPattern(k_TagFlagTest) };
        if (tagTest != 0 && m_Reader.ReadRaw(tagTest, bytes.data(), bytes.size()))
        {
            if (const std::optional<TagGlobals> tags{ DecodeTagGlobals(tagTest, bytes) }) m_TagGlobals = *tags;
        }

        if (m_TagGlobals.Map == 0) m_Log.Message("[RenderProbeService] WARNING: The tag globals were not found. The model of the target cannot be read.");
        return m_TagGlobals;
    }

    auto RenderProbeService::ResolveTagData(std::uint32_t dir) -> std::uintptr_t
    {
        const TagGlobals tags{ this->ReadTagGlobals() };
        if (tags.Segments == 0 || dir == 0 || dir == k_NoHandle) return 0;

        std::uint64_t segment{ 0 };
        if (!m_Reader.ReadRaw(tags.Segments + ((dir >> k_TagSegmentShift) * sizeof(segment)), &segment, sizeof(segment))) return 0;
        return TagDirAddress(static_cast<std::uintptr_t>(segment), dir);
    }

    auto RenderProbeService::ResolveTag(std::uint32_t tag) -> std::uintptr_t
    {
        const TagGlobals tags{ this->ReadTagGlobals() };
        if (tags.Map == 0 || tag == 0 || tag == k_NoHandle) return 0;

        std::uint64_t map{ 0 };
        std::uint32_t dir{ 0 };
        if (!m_Reader.ReadRaw(tags.Map, &map, sizeof(map)) || map == 0) return 0;
        if (!m_Reader.ReadRaw(TagMapDirAddress(static_cast<std::uintptr_t>(map), tag), &dir, sizeof(dir))) return 0;
        return this->ResolveTagData(dir);
    }

    auto RenderProbeService::ReadMemory(std::uintptr_t address, void* destination, std::size_t bytes) -> bool
    {
        return address != 0 && m_Reader.ReadRaw(address, destination, bytes);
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

        if (now - m_LastCacheLog >= k_CacheLogInterval)
        {
            m_LastCacheLog = now;
            this->LogReading(reading);
        }

        if (!m_IsWarned && m_Reading.Frames > 0 && IsFrameNearLimit(reading.Last))
        {
            m_IsWarned = true;
            m_Log.Message("[PuppetProbe] WARNING: Render frame cache reached the limit: used {} of {}, objects {} of {}.", reading.Last.Used,
                k_FrameCacheNormalLimit, reading.Last.ObjectCount, reading.Present.ObjectCapacity);
        }
    }

    auto RenderProbeService::LogReading(const RenderProbeReading& reading) -> void
    {
        m_Log.Message("[PuppetProbe] INFO: Render cache used {} (scene {}, present {}), high water {}, generation {}, objects {} of {}. "
            "Last {} frames: max used {}, max objects {}, near limit {}, list full {}. Limits {} / {}.",
            reading.Last.Used, reading.Scene.Used, reading.Present.Used, reading.Present.HighWater, reading.Present.Generation,
            reading.Last.ObjectCount, reading.Present.ObjectCapacity,
            reading.Window.Frames, reading.Window.MaxUsed, reading.Window.MaxObjects, reading.Window.NearLimitFrames, reading.Window.ListFullFrames,
            k_FrameCacheNormalLimit, k_FrameCacheExtendedLimit);
    }
}
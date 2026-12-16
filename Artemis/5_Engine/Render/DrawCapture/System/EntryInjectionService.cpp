module;

#include <windows.h>
#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :InjectionService;
import :GhostGpuMeter;
import :PaletteMap;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Host.Type;
import Engine.Base.Hook.System;
import Engine.Base.Memory.Type;
import Engine.Base.Puppet.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::EntryCandidate;
    using Engine::Render::DrawCapture::Type::EntryTemplate;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::GhostGpuTimings;
    using Engine::Render::DrawCapture::Type::GhostInstanceCounts;
    using Engine::Render::DrawCapture::Type::GhostLodCounts;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceMember;
    using Engine::Render::DrawCapture::Type::InstanceMode;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::GhostLodMeshNote;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::LodSampleBin;

    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::TargetSources;
    using Engine::Render::DrawCapture::Type::TheaterModel;
    using Engine::Render::DrawCapture::Type::TheaterModelState;
    using Engine::Render::DrawCapture::Type::EntryTableReading;
    using Engine::Render::DrawCapture::Type::InjectionPass;
    using Engine::Render::DrawCapture::Type::ModelDrawOptions;
    using Engine::Render::DrawCapture::Type::PassKind;
    using Engine::Render::DrawCapture::Type::PreparedSlot;
    using Engine::Render::DrawCapture::Type::PreparedSlotKey;
    using Engine::Render::DrawCapture::Type::RenderModelFunction;
    using std::chrono::duration;
    using std::chrono::steady_clock;
    using std::micro;

    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_ModelRenderExtra;
    using Common::Engine::Type::k_NoPalette;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Puppet::Type::k_DefinitionModelOffset;
    using Engine::Base::Puppet::Type::k_ModelRenderModelOffset;
    using Engine::Base::Puppet::Type::k_TagReferenceTagOffset;
    using Engine::Base::Memory::Type::Signature::k_EntryInjectionWindow;
    using Engine::Base::Memory::Type::Signature::k_RenderModelPrologue;
    using Engine::Base::Memory::Type::Signature::k_RenderModelRva;
    using Engine::Render::DrawCapture::Type::PrepareEntryFunction;
    using Engine::Render::DrawCapture::Type::k_AlbedoPass;
    using Engine::Render::DrawCapture::Type::k_DataArrayHeaderBytes;
    using Engine::Render::DrawCapture::Type::k_DataArrayNextIndexOffset;
    using Engine::Render::DrawCapture::Type::k_DataArrayUsedBitsOffset;
    using Engine::Render::DrawCapture::Type::k_EntryObjectHandleOffset;
    using Engine::Render::DrawCapture::Type::k_FakeDatumBytes;
    using Engine::Render::DrawCapture::Type::k_ObjectHeaderBytes;
    using Engine::Render::DrawCapture::Type::k_FakeObjectCount;
    using Engine::Render::DrawCapture::Type::k_FakeObjectIndex;
    using Engine::Render::DrawCapture::Type::k_FakeObjectSalt;
    using Engine::Render::DrawCapture::Type::k_FakePoolCapacity;
    using Engine::Render::DrawCapture::Type::k_MaxFakeObjects;
    using Engine::Render::DrawCapture::Type::k_UnitKindMask;
    using Engine::Render::DrawCapture::Type::k_TeamColors;
    using Engine::Render::DrawCapture::Type::TeamColor;
    using Engine::Render::DrawCapture::Type::DatumSource;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::k_SavedDatumFile;
    using Engine::Render::DrawCapture::Type::k_SavedDatumMagic;
    using Engine::Render::DrawCapture::Type::k_SavedDatumVersion;
    using Common::Engine::Type::k_NoHandle;
    using Engine::Render::DrawCapture::Type::k_ChangeColorBytes;
    using Engine::Render::DrawCapture::Type::k_ChangeColorTolerance;
    using Engine::Render::DrawCapture::Type::k_PrepareEntryRva;
    using Engine::Render::DrawCapture::Type::k_ThreadContextPoolMapOffset;
    using Engine::Render::DrawCapture::Type::k_ThreadContextQueueFlagOffset;
    using Engine::Render::DrawCapture::Type::k_ThreadContextObjectMessagesOffset;
    using Engine::Render::DrawCapture::Type::k_ObjectMessageCountOffset;
    using Engine::Render::DrawCapture::Type::k_ObjectMessageBudget;
    using Engine::Render::DrawCapture::Type::k_MaxSharedPaletteBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteAlignment;
    using Engine::Render::DrawCapture::Type::k_PaletteFrameShift;
    using Engine::Render::DrawCapture::Type::k_PaletteHeadroom;
    using Engine::Render::DrawCapture::Type::k_PaletteLimit;
    using Engine::Render::DrawCapture::Type::k_TimingWindowSeconds;
    using Engine::Render::DrawCapture::Type::k_ThreadContextRenderPoolOffset;
    using Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
    using Blam::Layout::Object::Type::Constant::k_DataArrayCapacity;
    using Blam::Layout::Object::Type::Constant::k_DataArrayData;
    using Blam::Layout::Object::Type::Constant::k_DataArrayElementSize;
    using Blam::Layout::Object::Type::Constant::k_DataArrayFirstUnusedIndex;
    using Blam::Layout::Object::Type::Constant::k_DataArrayLiveCount;
    using Blam::Layout::Object::Type::Constant::k_EntryAddressOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryDatumSizeOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryKindOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySaltOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextObjectDataOffset;
    namespace ObjeOffset = Blam::Layout::Object::Type::Obje::Offset;
    namespace UnitOffset = Blam::Layout::Object::Type::Unit::Offset;
    namespace ObjectConstant = Blam::Layout::Object::Type::Constant;
    using Engine::Render::DrawCapture::Type::k_ColorPass;
    using Engine::Render::DrawCapture::Type::k_DepthPass;
    using Engine::Render::DrawCapture::Type::k_EntryDrawFlagsOffset;
    using Engine::Render::DrawCapture::Type::k_EntryModelOffset;
    using Engine::Render::DrawCapture::Type::k_EntryPaletteOffset;
    using Engine::Render::DrawCapture::Type::k_EntryRegionCountOffset;
    using Engine::Render::DrawCapture::Type::k_EntryRenderStateOffset;
    using Engine::Render::DrawCapture::Type::k_EntrySecondPaletteOffset;
    using Engine::Render::DrawCapture::Type::k_EntryVisibleOffset;
    using Engine::Render::DrawCapture::Type::k_FarPartReferenceFocal;
    using Engine::Render::DrawCapture::Type::k_GhostCullRadius;
    using Engine::Render::DrawCapture::Type::k_ReuseMaxMove;
    using Engine::Render::DrawCapture::Type::k_MaxEntryTemplates;
    using Engine::Render::DrawCapture::Type::k_MaxListedModels;
    using Engine::Render::DrawCapture::Type::k_LoggedPrologueBytes;
    using Engine::Render::DrawCapture::Type::k_MaxEntryCandidates;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteMatrices;
    using Engine::Render::DrawCapture::Type::k_ObjectScaleRva;
    using Engine::Render::DrawCapture::Type::k_PaletteCacheRva;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteRegions;
    using Engine::Render::DrawCapture::Type::k_PaletteCountOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionsOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteFrameRva;
    using Engine::Render::DrawCapture::Type::k_PaletteIndexMask;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteOffsetRva;
    using Engine::Render::DrawCapture::Type::k_PalettePeakRva;
    using Engine::Render::DrawCapture::Type::k_PalettePriorityLimit;
    using Engine::Render::DrawCapture::Type::k_PaletteTranslationFloats;
    using Engine::Render::DrawCapture::Type::k_RenderEntryCapacityRva;
    using Engine::Render::DrawCapture::Type::k_RenderEntryMarkDepthRva;
    using Engine::Render::DrawCapture::Type::k_RenderEntryStride;
    using Engine::Render::DrawCapture::Type::k_RenderEntryTableRva;
    using Engine::Render::DrawCapture::Type::k_RenderEntryUsedRva;
    using Engine::Render::DrawCapture::Type::k_RenderStateScaleOffset;
    using Engine::Render::DrawCapture::Type::k_ShadowPass;
    using Engine::Render::DrawCapture::Type::k_VisibleListCapacityRva;
    using Engine::Render::DrawCapture::Type::k_VisibleListUsedRva;

    // Bits of m_SlotHalfRate: the ghost of the object is far, and it is its turn to be prepared.
    constexpr std::uint8_t k_SlotFar{ 1 };
    constexpr std::uint8_t k_SlotTurn{ 2 };

    // The distance 0x24A588 is given: a negative one makes it measure the distance of the object to the LOD camera (0x24B2F4), which picks the LOD and
    // whether the object is visible (0x24B84C). It is read from xmm1, so the parameter must be a float.
    constexpr float k_ComputeDistance{ -1.0f };

    // Returns the key of a ghost object. The object has nodes.
    auto MakeSlotKey(const GhostObject& object) -> PreparedSlotKey
    {
        const std::array<float, 3>& root{ object.Nodes.front().Translation };
        return PreparedSlotKey{ .DefinitionTag = object.DefinitionTag, .Team = object.Team, .Root = Vec3{ .X = root[0], .Y = root[1], .Z = root[2] } };
    }

    // Reads a value of the game module by its address.
    template <typename T>
    auto ReadValue(std::uintptr_t address) -> T
    {
        T value{};
        std::memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
        return value;
    }

    template <typename T>
    auto WriteValue(std::uintptr_t address, T value) -> void
    {
        std::memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
    }

    // return: The matrices of the palette at the address of an entry of that many regions: the end of the last range of matrices of its regions, or the
    // count at +0 for an entry with no region.
    auto PaletteMatrices(std::uintptr_t palette, std::int32_t regions) -> std::uint32_t
    {
        if (regions <= 0) return ReadValue<std::uint16_t>(palette + k_PaletteCountOffset);

        std::int32_t matrices{ 0 };
        for (std::int32_t region{ 0 }; region < (std::min)(regions, k_MaxPaletteRegions); ++region)
        {
            const std::uintptr_t range{ palette + k_PaletteRegionsOffset + static_cast<std::uintptr_t>(region) * k_PaletteRegionBytes };
            const auto first{ ReadValue<std::int16_t>(range) };
            const auto count{ ReadValue<std::uint16_t>(range + sizeof(std::int16_t)) };
            if (first >= 0 && count > 0) matrices = (std::max)(matrices, first + static_cast<std::int32_t>(count));
        }

        return static_cast<std::uint32_t>(matrices);
    }

    // return: The bytes of a palette of that many matrices.
    auto PaletteBytes(std::uint32_t matrices) -> std::uint32_t
    {
        return k_PaletteMatricesOffset + k_PaletteMatrixBytes * matrices;
    }

    // return: The model an entry of that render model carries at +4: the index of the tag (its low half).
    auto EntryModelOf(std::uint32_t modeTag) -> std::uint16_t
    {
        return static_cast<std::uint16_t>(modeTag & k_HandleIndexMask);
    }

    // return: The tag of the render model (mode) of a definition of an object: definition -> model (hlmt) -> render model (A23 sec. 6), or 0 when a step does not
    // resolve.
    auto ReadModeTag(const TargetSources& sources, std::uint32_t definition) -> std::uint32_t
    {
        if (!sources.ResolveTag || !sources.Read || definition == 0) return 0;

        const std::uintptr_t definitionAddress{ sources.ResolveTag(definition) };
        std::uint32_t model{ 0 };
        if (definitionAddress == 0 || !sources.Read(definitionAddress + k_DefinitionModelOffset + k_TagReferenceTagOffset, &model, sizeof(model))) return 0;

        const std::uintptr_t modelAddress{ model != 0 ? sources.ResolveTag(model) : 0 };
        std::uint32_t renderModel{ 0 };
        if (modelAddress == 0 || !sources.Read(modelAddress + k_ModelRenderModelOffset + k_TagReferenceTagOffset, &renderModel, sizeof(renderModel))) return 0;

        return renderModel;
    }

    // Keeps where the engine faulted: the code of the exception, the address of the instruction and, for an access violation, the address it read or wrote.
    auto KeepFault(const EXCEPTION_POINTERS* pointers, std::array<std::uintptr_t, 3>& fault) -> int
    {
        const EXCEPTION_RECORD& record{ *pointers->ExceptionRecord };
        fault[0] = record.ExceptionCode;
        fault[1] = reinterpret_cast<std::uintptr_t>(record.ExceptionAddress);
        fault[2] = record.NumberParameters >= 2 ? static_cast<std::uintptr_t>(record.ExceptionInformation[1]) : 0;
        return EXCEPTION_EXECUTE_HANDLER;
    }

    // Points the three slots of the thread context at the fake tables for one call of the entry preparation, and puts them back even when the engine faults.
    // Gives 1 when the engine built the entry, 0 when it did not and -1 when it faulted.
    auto CallPrepareEntry(PrepareEntryFunction prepare, std::uintptr_t context, const std::array<std::uintptr_t, 3>& tables, std::uint32_t handle, void* entry, std::array<std::uintptr_t, 3>& fault) -> std::int32_t
    {
        const std::array<std::uintptr_t, 3> offsets{ k_ThreadContextObjectDataOffset, k_ThreadContextRenderPoolOffset, k_ThreadContextPoolMapOffset };
        std::array<std::uintptr_t, 3> saved{};
        for (std::size_t index{ 0 }; index < offsets.size(); ++index) saved[index] = *reinterpret_cast<std::uintptr_t*>(context + offsets[index]);

        std::int32_t result{ -1 };
        __try
        {
            for (std::size_t index{ 0 }; index < offsets.size(); ++index) *reinterpret_cast<std::uintptr_t*>(context + offsets[index]) = tables[index];
            std::uint8_t extra{ 0 };
            result = prepare(handle, k_ComputeDistance, 0, entry, &extra) != 0 ? 1 : 0;
        }
        __except (KeepFault(GetExceptionInformation(), fault))
        {
            result = -1;
        }

        for (std::size_t index{ 0 }; index < offsets.size(); ++index) *reinterpret_cast<std::uintptr_t*>(context + offsets[index]) = saved[index];
        return result;
    }

    // Writes the fields of a data array the lookups read: how many elements fit, the next one, the first unused one, how many live, the elements and their bits.
    auto SetDataArray(std::vector<std::uint8_t>& dataArray, std::int32_t capacity, std::int32_t used, void* data, void* bits) -> void
    {
        const auto write{ [&dataArray](std::uintptr_t offset, const auto value) { std::memcpy(dataArray.data() + offset, &value, sizeof(value)); } };
        write(k_DataArrayCapacity, capacity);
        write(k_DataArrayNextIndexOffset, used);
        write(k_DataArrayFirstUnusedIndex, used);
        write(k_DataArrayLiveCount, used > 0 ? std::int32_t{ 1 } : std::int32_t{ 0 });
        write(k_DataArrayData, reinterpret_cast<std::uintptr_t>(data));
        write(k_DataArrayUsedBitsOffset, reinterpret_cast<std::uintptr_t>(bits));
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto EntryInjectionService::FormatCodeBytes(std::uintptr_t address, std::size_t count) -> std::string
    {
        std::string text{};
        const auto* bytes{ reinterpret_cast<const std::uint8_t*>(address) };

        for (std::size_t index{ 0 }; index < count; ++index)
        {
            if (index != 0) text += ' ';
            text += std::format("{:02X}", bytes[index]);
        }

        return text;
    }

    auto EntryInjectionService::ToInjectionPass(std::uint32_t pass) -> std::optional<InjectionPass>
    {
        if (pass == k_DepthPass) return InjectionPass::Depth;
        if (pass == k_AlbedoPass) return InjectionPass::Albedo;
        if (pass == k_ColorPass) return InjectionPass::Color;
        if (pass == k_ShadowPass) return InjectionPass::Shadow;
        return std::nullopt;
    }

    auto EntryInjectionService::IsWorldPass(PassKind outer) -> bool
    {
        return outer == PassKind::None || outer == PassKind::Opaque;
    }

    auto EntryInjectionService::BuildOptions(std::uint8_t drawFlags, std::uint32_t flags, std::uint32_t pass) -> ModelDrawOptions
    {
        const auto isFlagSet{ static_cast<std::uint8_t>((flags >> 2) & 1u) };

        ModelDrawOptions options{};
        options.Switches[0] = isFlagSet;
        options.Switches[1] = static_cast<std::uint8_t>(drawFlags & 1u);
        options.Switches[2] = static_cast<std::uint8_t>((drawFlags >> 1) & 1u);
        options.Switches[3] = pass == k_DepthPass ? static_cast<std::uint8_t>(drawFlags >> 7) : std::uint8_t{ 1 };

        if (isFlagSet == 0 && ((drawFlags >> 2) & 1u) != 0) options.Mode = 2;

        return options;
    }

    auto EntryInjectionService::FindFunction(const char* name, const Signature& prologue, std::uint32_t rva) -> std::uintptr_t
    {
        const std::uintptr_t address{ m_AOBService.FindFunctionAtRva(prologue, rva, k_EntryInjectionWindow) };

        if (address == 0)
        {
            m_Log.Message("[EntryInjectionService] ERROR: The {} was not found at rva {:X}, the injection is off.", name, rva);
            return 0;
        }

        m_Log.Message("[EntryInjectionService] INFO: The {} is at rva {:X}, first bytes: {}.", name, rva, EntryInjectionService::FormatCodeBytes(address, k_LoggedPrologueBytes));
        return address;
    }

    auto EntryInjectionService::ResolveFunctions() -> bool
    {
        m_Module.store(reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_GameModuleName)));

        const std::uintptr_t renderModel{ this->FindFunction("model render", k_RenderModelPrologue, k_RenderModelRva) };

        m_RenderModel.store(renderModel != 0 ? reinterpret_cast<RenderModelFunction>(renderModel) : nullptr);

        // The ghosts as objects of the engine: the entry preparation is taken only when the unwind table of the module says a function starts at its rva.
        const std::uintptr_t module{ m_Module.load() };
        std::uintptr_t prepare{ 0 };
        if (module != 0)
        {
            DWORD64 imageBase{ 0 };
            const PRUNTIME_FUNCTION function{ RtlLookupFunctionEntry(module + k_PrepareEntryRva, &imageBase, nullptr) };
            if (function != nullptr && imageBase == module && function->BeginAddress == k_PrepareEntryRva) prepare = module + k_PrepareEntryRva;
        }

        m_PrepareEntry.store(prepare);
        m_TlsIndex = Engine::Base::Hook::System::FindTlsIndex(m_AOBService);
        if (prepare != 0) m_Log.Message("[EntryInjectionService] INFO: The entry preparation is at rva {:X}, first bytes: {}.", k_PrepareEntryRva, EntryInjectionService::FormatCodeBytes(prepare, k_LoggedPrologueBytes));
        else m_Log.Message("[EntryInjectionService] WARNING: No function starts at rva {:X} (the entry preparation), no ghost can be drawn.", k_PrepareEntryRva);

        return renderModel != 0;
    }

    auto EntryInjectionService::Stop() -> void
    {
        m_Store.SetDrawingGhosts(false);
        m_RenderModel.store(nullptr);
        m_Module.store(0);

        m_OuterMarkDepth.reset();
        m_GpuMeter.Release();
        m_GhostLod.Release();
        m_GhostInstancing.Release();
        m_LoggedSettings.clear();

        this->ResetTheater();


        m_Status = EntryInjectionStatus{};
        m_Frame = 0;
        m_Store.PublishStatus(m_Status);
    }

    auto EntryInjectionService::SetHooked(bool isHooked) -> void
    {
        m_IsHooked.store(isHooked);
    }

    auto EntryInjectionService::ReadTables(std::uintptr_t module) const -> EntryTableReading
    {
        return EntryTableReading{
            .EntriesUsed = ReadValue<std::uint16_t>(module + k_RenderEntryUsedRva),
            .EntriesCapacity = ReadValue<std::uint16_t>(module + k_RenderEntryCapacityRva),
            .ListsUsed = ReadValue<std::uint16_t>(module + k_VisibleListUsedRva),
            .ListsCapacity = ReadValue<std::uint16_t>(module + k_VisibleListCapacityRva),
            .PaletteOffset = ReadValue<std::int32_t>(module + k_PaletteOffsetRva),
            .PalettePeak = ReadValue<std::int32_t>(module + k_PalettePeakRva),
            .PaletteFrame = ReadValue<std::uint32_t>(module + k_PaletteFrameRva) };
    }

    auto EntryInjectionService::StartFrame(std::uint32_t frame) -> void
    {
        if (m_Store.TakeResetRequest())
        {
            m_PeakEntriesUsed = 0;
            m_PeakListsUsed = 0;
            m_PeakPaletteOffset = 0;
        }

        const steady_clock::time_point now{ steady_clock::now() };
        if (m_FrameStart) m_Status.FrameMicroseconds = duration<float, micro>(now - *m_FrameStart).count();
        m_FrameStart = now;

        // The frame boundary of the GPU meter: it measures while the times are logged, on the thread that owns the immediate context.
        if (this->IsRenderThread())
        {
            m_GpuMeter.OnFrame(m_RenderStore.GetDevice(), m_RenderStore.GetContext(), m_Store.IsLoggingTimings() && m_Store.IsDrawingGhosts());
            m_GhostLod.OnDevice(m_RenderStore.GetDevice());
            m_GhostInstancing.OnDevice(m_RenderStore.GetDevice());
        }

        this->AddTimings(now);

        m_Status.IsHooked = m_IsHooked.load();
        m_Status.AreFunctionsFound = m_RenderModel.load() != nullptr;
        m_Status.PeakEntriesUsed = m_PeakEntriesUsed;
        m_Status.PeakListsUsed = m_PeakListsUsed;
        m_Status.PeakPaletteOffset = m_PeakPaletteOffset;
        m_Store.PublishStatus(m_Status);

        // The candidates stay until the next color pass replaces them, the rest is counted again.
        std::vector<EntryCandidate> candidates{ std::move(m_Status.Candidates) };
        const std::uint16_t visible{ m_Status.VisibleEntries };
        m_Status = EntryInjectionStatus{};
        m_Status.Candidates = std::move(candidates);
        m_Status.VisibleEntries = visible;
        m_Frame = frame;
    }

    auto EntryInjectionService::AddTimings(steady_clock::time_point now) -> void
    {
        // The first frame has no frame before it to be timed from.
        if (m_Status.FrameMicroseconds > 0.0f)
        {
            ++m_TimingSum.Frames;
            m_TimingSum.FrameMilliseconds += m_Status.FrameMicroseconds / 1000.0f;
            m_TimingSum.DatumMilliseconds += m_Status.DatumMicroseconds / 1000.0f;
            m_TimingSum.EngineMilliseconds += m_Status.EngineMicroseconds / 1000.0f;
            m_TimingSum.DrawMilliseconds += m_Status.Microseconds / 1000.0f;
            m_TimingSum.ModelCalls += static_cast<float>(m_Status.ModelCalls);
            m_TimingSum.Ghosts += static_cast<float>(m_Status.TheaterGhosts);
            m_TimingSum.BuiltObjects += static_cast<float>(m_Status.BuiltObjects);
            m_TimingSum.DroppedObjects += static_cast<float>(m_Status.DroppedObjects);
            m_TimingSum.ReusedObjects += static_cast<float>(m_Status.ReusedObjects);
            if (m_Status.Distances.Count > 0)
            {
                ++m_TimingSum.DistanceFrames;
                m_TimingSum.NearestGhost += m_Status.Distances.Nearest;
                m_TimingSum.MedianGhost += m_Status.Distances.Median;
                m_TimingSum.FarthestGhost += m_Status.Distances.Farthest;
            }
        }

        if (!m_TimingWindowStart) m_TimingWindowStart = now;
        if (duration<double>(now - *m_TimingWindowStart).count() >= k_TimingWindowSeconds)
        {
            m_Averages = EntryInjectionService::AverageTimings(m_TimingSum);
            m_TimingSum = EntryInjectionTimings{};
            m_TimingWindowStart = now;

            if (m_Store.IsLoggingTimings() && m_Averages.Frames > 0) this->LogTimings();
        }

        m_Status.Averages = m_Averages;
    }

    auto EntryInjectionService::LogTimings() -> void
    {
        const std::string settings{ this->FormatSettings() };
        if (settings != m_LoggedSettings)
        {
            m_Log.Message("[EntryInjectionService] INFO: Ghost settings: {}.", settings);
            m_LoggedSettings = settings;
        }

        m_Log.Message("[EntryInjectionService] INFO: Timings per frame over {} frames: frame {:.2f} ms, {:.0f} ghosts with {:.0f} objects built and {:.0f} far parts left out, {:.0f} far objects reused, datums "
            "{:.2f} ms, engine preparation {:.2f} ms, draw {:.2f} ms in {:.0f} model renders, ghosts from the camera nearest {:.1f} median {:.1f} farthest {:.1f} wu.",
            m_Averages.Frames, m_Averages.FrameMilliseconds, m_Averages.Ghosts, m_Averages.BuiltObjects, m_Averages.DroppedObjects, m_Averages.ReusedObjects,
            m_Averages.DatumMilliseconds, m_Averages.EngineMilliseconds, m_Averages.DrawMilliseconds, m_Averages.ModelCalls, m_Averages.NearestGhost,
            m_Averages.MedianGhost, m_Averages.FarthestGhost);
        this->LogGhostLod();
        this->LogGhostInstancing();

        const GhostGpuTimings gpu{ m_GpuMeter.TakeTimings() };
        if (gpu.Frames == 0)
        {
            m_Log.Message("[EntryInjectionService] INFO: GPU of the ghosts: no frame answered in this window ({} discarded{}).", gpu.Discarded,
                this->IsRenderThread() ? "" : ", not on the thread of Present");
            this->LogLodSample();
            return;
        }

        const auto pass{ [&gpu](InjectionPass kind)
        {
            const auto& p{ gpu.Passes[GhostGpuMeter::ToPassIndex(kind)] };
            return std::format("{:.3f} ms {:.0f} vertices {:.0f} triangles {:.0f} vs {:.0f} ps", p.Milliseconds, p.Vertices, p.Primitives, p.VertexShaderRuns,
                p.PixelShaderRuns);
        } };
        m_Log.Message("[EntryInjectionService] INFO: GPU of the ghosts per frame over {} frames ({} discarded): frame {:.2f} ms, depth {}, albedo {}, color {}, "
            "shadow {}.", gpu.Frames, gpu.Discarded, gpu.FrameMilliseconds, pass(InjectionPass::Depth), pass(InjectionPass::Albedo), pass(InjectionPass::Color),
            pass(InjectionPass::Shadow));
        this->LogLodSample();

    }

    auto EntryInjectionService::LogLodSample() -> void
    {
        const std::vector<LodSampleBin> bins{ m_GpuMeter.TakeObjectSamples() };
        m_GpuMeter.RequestObjectSample();

        std::size_t first{ 0 };
        while (first < bins.size())
        {
            const GhostSampleKind kind{ bins[first].Kind };
            std::size_t last{ first };
            std::uint32_t objects{ 0 };
            std::string text{};
            for (; last < bins.size() && bins[last].Kind == kind; ++last)
            {
                const LodSampleBin& bin{ bins[last] };
                objects += bin.Count;
                text += std::format("{}{} triangles x {} at {:.1f}-{:.1f} wu", text.empty() ? "" : "; ", bin.Triangles, bin.Count, bin.Nearest, bin.Farthest);
            }

            m_Log.Message("[EntryInjectionService] INFO: LOD sample of the {} in the color pass over {} objects: {}.", EntryInjectionService::SampleKindName(kind),
                objects, text);
            first = last;
        }
    }

    auto EntryInjectionService::LogGhostLod() -> void
    {
        if (!this->IsRenderThread()) return;

        const GhostLodCounts counts{ m_GhostLod.TakeCounts() };
        m_Log.Message("[EntryInjectionService] INFO: Own LOD of the ghosts in this window: draws asked at level 0 {}, 1 {}, 2 {}, 3 {}; drawn simplified at "
            "level 1 {}, 2 {}, 3 {}; {} drawn as one triangle (test); {} meshes kept, {} not simplified.", counts.Asked[0], counts.Asked[1], counts.Asked[2],
            counts.Asked[3], counts.Swapped[1], counts.Swapped[2], counts.Swapped[3], counts.OneTriangle, counts.Meshes, counts.Failures);

        for (const GhostLodMeshNote& note : m_GhostLod.TakeNotes())
        {
            if (!note.Note.empty())
            {
                m_Log.Message("[EntryInjectionService] WARNING: Own LOD mesh not simplified ({} triangles, {} vertices): {}.", note.Triangles, note.Vertices,
                    note.Note);
                continue;
            }

            m_Log.Message("[EntryInjectionService] INFO: Own LOD mesh of {} triangles over {} vertices of size {:.4f}: level 1 {} (error {:.4f}), level 2 {} "
                "(error {:.4f}), level 3 {} (error {:.4f}), made in {:.2f} ms.", note.Triangles, note.Vertices, note.Scale, note.LevelTriangles[0],
                note.LevelErrors[0], note.LevelTriangles[1], note.LevelErrors[1], note.LevelTriangles[2], note.LevelErrors[2], note.Milliseconds);
        }
    }

    auto EntryInjectionService::LogGhostInstancing() -> void
    {
        if (!this->IsRenderThread()) return;

        const GhostInstanceCounts counts{ m_GhostInstancing.TakeCounts() };
        std::string fallbacks{};
        for (std::size_t reason{ 1 }; reason < counts.Fallbacks.size(); ++reason)
        {
            if (counts.Fallbacks[reason] == 0) continue;
            fallbacks += std::format("{}{} x {}", fallbacks.empty() ? "" : "; ", GhostInstancing::DescribeFallback(static_cast<InstanceFallback>(reason)), counts.Fallbacks[reason]);
        }

        m_Log.Message("[EntryInjectionService] INFO: Instanced ghosts in this window: {} groups drawn as one with {} objects, {} objects drawn one by one; {} draws "
            "of first objects, {} made instanced in {} batches that drew {} objects, {} palette rows moved from the first object, {:.1f} MB of palettes written; "
            "definitions instanced {}, drawn one by one {}; {} shader variants, {} refused; {} game shaders kept, {} not kept, CreateVertexShader {}; draws "
            "drawn alone: {}.", counts.Groups, counts.GroupObjects, counts.SingleObjects, counts.TemplateDraws, counts.InstancedDraws, counts.Batches,
            counts.InstancesDrawn, counts.MovedRows, static_cast<double>(counts.CopiedBytes) / (1024.0 * 1024.0), counts.TagsWorking, counts.TagsFailing,
            counts.Variants, counts.VariantsRefused, counts.ShadersKept, counts.ShadersDropped, counts.IsShaderHooked ? "hooked" : "not hooked",
            fallbacks.empty() ? "none" : fallbacks);

        for (const std::string& note : m_GhostInstancing.TakeNotes()) m_Log.Message("[EntryInjectionService] INFO: Instanced ghosts, {}.", note);
    }

    auto EntryInjectionService::ToSampleKind(const GhostObject& object) -> GhostSampleKind
    {
        if (object.IsBiped) return GhostSampleKind::Biped;

        switch (object.Part)
        {
        case PosePart::EquippedWeapon:
            return GhostSampleKind::EquippedWeapon;
        case PosePart::UnequippedWeapon:
            return GhostSampleKind::UnequippedWeapon;
        case PosePart::ArmorAbility:
            return GhostSampleKind::ArmorAbility;
        case PosePart::OtherChild:
            return GhostSampleKind::OtherChild;
        default:
            return GhostSampleKind::Other;
        }
    }

    auto EntryInjectionService::SampleKindName(GhostSampleKind kind) -> std::string_view
    {
        switch (kind)
        {
        case GhostSampleKind::Biped:
            return "bipeds";
        case GhostSampleKind::EquippedWeapon:
            return "equipped weapons";
        case GhostSampleKind::UnequippedWeapon:
            return "unequipped weapons";
        case GhostSampleKind::ArmorAbility:
            return "armor abilities";
        case GhostSampleKind::OtherChild:
            return "other children";
        default:
            return "other objects";
        }
    }

    auto EntryInjectionService::FormatSettings() const -> std::string

    {
        const auto onOff{ [](bool isOn)
        {
            return isOn ? "on" : "off";
        } };
        std::string passes{};
        for (const auto& [kind, name] : { std::pair{ InjectionPass::Depth, "depth" }, std::pair{ InjectionPass::Albedo, "albedo" },
            std::pair{ InjectionPass::Color, "color" }, std::pair{ InjectionPass::Shadow, "shadow" } })
        {
            if (!m_Store.IsPassEnabled(kind)) continue;
            if (!passes.empty()) passes += ' ';
            passes += name;
        }

        const FarPartLimits limits{ m_Store.GetFarPartLimits() };
        const GhostLodLimits lod{ m_Store.GetGhostLodLimits() };
        return std::format("passes {}, shared palette {}, culling {}, far parts {} (other {:.0f}, ability {:.0f}, unequipped {:.0f}, equipped {:.0f} wu), half "
            "rate {} beyond {:.0f} wu, own LOD {} (level 1 from {:.0f}, 2 from {:.0f}, 3 from {:.0f} wu), one triangle per draw {}, instancing {} (cells of {:.0f} wu)", passes.empty() ? "none" : passes,
            onOff(m_Store.IsSharingPalette()), onOff(m_Store.IsCulling()), onOff(m_Store.IsDroppingFarParts()), limits.OtherChild, limits.ArmorAbility,
            limits.UnequippedWeapon, limits.EquippedWeapon, onOff(m_Store.IsHalvingFarGhosts()), m_Store.GetHalfRateDistance(), onOff(m_Store.IsUsingGhostLod()),
            lod.Half, lod.Fifth, lod.Twelfth, onOff(m_Store.IsDrawingOneTriangle()), onOff(m_Store.IsInstancing()), m_Store.GetInstanceCellSize());
    }

    auto EntryInjectionService::IsRenderThread() const -> bool
    {
        return GetCurrentThreadId() == m_RenderStore.GetPresentThread();
    }

    auto EntryInjectionService::SummarizeDistances(std::vector<float> distances) -> GhostDistances
    {
        if (distances.empty()) return GhostDistances{};

        const auto middle{ distances.begin() + static_cast<std::ptrdiff_t>(distances.size() / 2) };
        std::ranges::nth_element(distances, middle);
        const auto [nearest, farthest]{ std::ranges::minmax(distances) };
        return GhostDistances{ .Count = static_cast<std::uint32_t>(distances.size()), .Nearest = nearest, .Median = *middle, .Farthest = farthest };
    }


    auto EntryInjectionService::AverageTimings(const EntryInjectionTimings& sum) -> EntryInjectionTimings
    {
        if (sum.Frames == 0) return EntryInjectionTimings{};

        const auto frames{ static_cast<float>(sum.Frames) };
        const auto distanceFrames{ static_cast<float>((std::max)(sum.DistanceFrames, 1u)) };
        return EntryInjectionTimings{ .Frames = sum.Frames, .DistanceFrames = sum.DistanceFrames, .NearestGhost = sum.NearestGhost / distanceFrames,
            .MedianGhost = sum.MedianGhost / distanceFrames, .FarthestGhost = sum.FarthestGhost / distanceFrames,
            .FrameMilliseconds = sum.FrameMilliseconds / frames, .DatumMilliseconds = sum.DatumMilliseconds / frames,
            .EngineMilliseconds = sum.EngineMilliseconds / frames, .DrawMilliseconds = sum.DrawMilliseconds / frames, .ModelCalls = sum.ModelCalls / frames,
            .Ghosts = sum.Ghosts / frames, .BuiltObjects = sum.BuiltObjects / frames, .DroppedObjects = sum.DroppedObjects / frames,
            .ReusedObjects = sum.ReusedObjects / frames };
    }

    auto EntryInjectionService::EffectiveDistance(float distance, float m11, float referenceFocal) -> float
    {
        return m11 > 0.0f ? distance * (referenceFocal / m11) : 0.0f;
    }

    auto EntryInjectionService::IsPartDrawn(PosePart part, float effectiveDistance, const FarPartLimits& limits) -> bool
    {
        switch (part)
        {
        case PosePart::OtherChild: return effectiveDistance <= limits.OtherChild;
        case PosePart::ArmorAbility: return effectiveDistance <= limits.ArmorAbility;
        case PosePart::UnequippedWeapon: return effectiveDistance <= limits.UnequippedWeapon;
        case PosePart::EquippedWeapon: return effectiveDistance <= limits.EquippedWeapon;
        case PosePart::Unknown: break;
        }
        return true;
    }

    auto EntryInjectionService::DistanceToCamera(const std::array<float, 3>& point, const GameCamera& camera) -> float
    {
        const float dx{ point[0] - camera.Position.X };
        const float dy{ point[1] - camera.Position.Y };
        const float dz{ point[2] - camera.Position.Z };
        return std::sqrt((dx * dx) + (dy * dy) + (dz * dz));
    }

    auto EntryInjectionService::IsFarPartDropped(const GhostObject& object, const GameCamera& camera, const FarPartLimits& limits) -> bool
    {
        if (object.Part == PosePart::Unknown || object.Nodes.empty()) return false;

        // The same point the culling by camera uses: the root of the object.
        const float distance{ EntryInjectionService::DistanceToCamera(object.Nodes.front().Translation, camera) };
        return !EntryInjectionService::IsPartDrawn(object.Part, EntryInjectionService::EffectiveDistance(distance, camera.M11, k_FarPartReferenceFocal), limits);
    }

    auto EntryInjectionService::IsGhostFar(const std::array<float, 3>& root, const GameCamera& camera, float threshold) -> bool
    {
        const float distance{ EntryInjectionService::DistanceToCamera(root, camera) };
        return EntryInjectionService::EffectiveDistance(distance, camera.M11, k_FarPartReferenceFocal) > threshold;
    }

    auto EntryInjectionService::IsGhostTurn(std::size_t ghostIndex, std::uint32_t frame) -> bool
    {
        return ((ghostIndex + frame) & 1u) == 0;
    }

    auto EntryInjectionService::CanReuseSlot(const PreparedSlotKey& key, const PreparedSlot& kept, std::uint32_t frame, bool isHalving, bool isPaletteShared,
        bool isFar, bool isTurn) -> bool
    {
        if (!isHalving || !isPaletteShared || !isFar || isTurn) return false;
        if (!kept.Frame || *kept.Frame + 1 != frame) return false;
        if (kept.Key.DefinitionTag != key.DefinitionTag || kept.Key.Team != key.Team) return false;

        const float dx{ key.Root.X - kept.Key.Root.X };
        const float dy{ key.Root.Y - kept.Key.Root.Y };
        const float dz{ key.Root.Z - kept.Key.Root.Z };
        return (dx * dx) + (dy * dy) + (dz * dz) < k_ReuseMaxMove * k_ReuseMaxMove;
    }

    auto EntryInjectionService::RebasePalette(std::uint32_t index, std::uint32_t base, std::uint32_t slot) -> std::uint32_t
    {
        if (index == k_NoPalette || (index & k_PaletteIndexMask) < base) return k_NoPalette;

        return slot + ((index & k_PaletteIndexMask) - base);
    }

    auto EntryInjectionService::ScanCandidates(std::uintptr_t module, std::uint16_t used) const -> std::vector<EntryCandidate>
    {
        std::vector<EntryCandidate> candidates{};
        const std::uintptr_t table{ module + k_RenderEntryTableRva };
        const std::uintptr_t cache{ module + k_PaletteCacheRva };

        for (std::uint16_t index{ 0 }; index < used; ++index)
        {
            const std::uintptr_t entry{ table + static_cast<std::uintptr_t>(index) * k_RenderEntryStride };
            if (ReadValue<std::uint8_t>(entry + k_EntryVisibleOffset) == 0) continue;

            const auto palette{ ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) };
            if (palette == k_NoPalette) continue;

            const std::uint32_t offset{ palette & k_PaletteIndexMask };
            if (offset + k_PaletteMatricesOffset > k_PalettePriorityLimit) continue;

            const std::int32_t regions{ ReadValue<std::int32_t>(entry + k_EntryRegionCountOffset) };
            const std::uint32_t matrices{ PaletteMatrices(cache + offset, regions) };
            if (matrices == 0 || matrices > k_MaxPaletteMatrices || offset + PaletteBytes(matrices) > k_PalettePriorityLimit) continue;

            const std::uintptr_t first{ cache + offset + k_PaletteMatricesOffset };
            candidates.push_back(EntryCandidate{
                .Index = index,
                .Model = ReadValue<std::uint16_t>(entry + k_EntryModelOffset),
                .Regions = regions,
                .Matrices = static_cast<std::uint16_t>(matrices),
                .HasSecondPalette = ReadValue<std::uint32_t>(entry + k_EntrySecondPaletteOffset) != k_NoPalette,
                .Position = Vec3{
                    .X = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[0]),
                    .Y = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[1]),
                    .Z = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[2]) } });
        }

        std::ranges::stable_sort(candidates, std::greater{}, &EntryCandidate::Matrices);
        return candidates;
    }

    auto EntryInjectionService::LogEntries(std::uintptr_t module, const EntryTableReading& reading, std::int32_t markDepth) const -> void
    {
        m_Log.Message("[EntryInjectionService] INFO: Entries of a color pass: {} used of {}, {} visible lists, mark depth {}, palette frame {}.",
            reading.EntriesUsed, reading.EntriesCapacity, reading.ListsUsed, markDepth, reading.PaletteFrame);

        const std::uintptr_t table{ module + k_RenderEntryTableRva };
        const std::uintptr_t cache{ module + k_PaletteCacheRva };
        const std::uint16_t used{ (std::min)(reading.EntriesUsed, reading.EntriesCapacity) };

        for (std::uint16_t index{ 0 }; index < used; ++index)
        {
            const std::uintptr_t entry{ table + static_cast<std::uintptr_t>(index) * k_RenderEntryStride };
            const auto palette{ ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) };
            std::string place{ "no palette" };

            if (palette != k_NoPalette && (palette & k_PaletteIndexMask) + k_PaletteMatricesOffset <= k_PalettePriorityLimit)
            {
                const std::uintptr_t first{ cache + (palette & k_PaletteIndexMask) + k_PaletteMatricesOffset };
                place = std::format("{} matrices at {:.2f} {:.2f} {:.2f}", PaletteMatrices(cache + (palette & k_PaletteIndexMask),
                    ReadValue<std::int32_t>(entry + k_EntryRegionCountOffset)),
                    ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[0]), ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[1]),
                    ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[2]));
            }

            m_Log.Message("[EntryInjectionService] INFO: Entry {}: model {}, regions {}, visible {}, draw flags {:02X}, palette {:08X} ({}), second palette {:08X}.",
                index, ReadValue<std::uint16_t>(entry + k_EntryModelOffset), ReadValue<std::int32_t>(entry + k_EntryRegionCountOffset),
                ReadValue<std::uint8_t>(entry + k_EntryVisibleOffset), ReadValue<std::uint8_t>(entry + k_EntryDrawFlagsOffset), palette, place,
                ReadValue<std::uint32_t>(entry + k_EntrySecondPaletteOffset));
        }
    }

    auto EntryInjectionService::IsInView(const GameCamera& camera, const Vec3& point, float radius) -> bool
    {
        const Vec3 toPoint{ .X = point.X - camera.Position.X, .Y = point.Y - camera.Position.Y, .Z = point.Z - camera.Position.Z };
        const auto dot{ [&toPoint](const Vec3& axis) { return toPoint.X * axis.X + toPoint.Y * axis.Y + toPoint.Z * axis.Z; } };

        const float depth{ dot(camera.Forward) };
        if (depth < -radius) return false;

        // A side of the projection is the plane focal * across = depth: the sphere is outside when its distance to that plane passes its radius.
        const float across{ std::abs(dot(camera.Right)) };
        const float upward{ std::abs(dot(camera.Up)) };
        if (camera.M00 * across - depth > radius * std::sqrt(camera.M00 * camera.M00 + 1.0f)) return false;
        if (camera.M11 * upward - depth > radius * std::sqrt(camera.M11 * camera.M11 + 1.0f)) return false;

        return true;
    }

    auto EntryInjectionService::Inject(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags, const std::vector<EntryCandidate>& candidates) -> void
    {
        if (m_Store.TakeTemplateResetRequest()) this->ResetTheater();

        this->CountGhosts();
        this->CaptureTemplates(module, candidates);

        m_Status.Templates = static_cast<std::uint32_t>(m_Templates.size());
        m_Status.TheaterGhosts = m_TheaterCounts.Ghosts;
        m_Status.TheaterObjects = m_TheaterCounts.Objects;
        m_Status.UnresolvedObjects = m_TheaterCounts.Unresolved;
        m_Status.ObjectsWithoutTemplate = m_TheaterCounts.WithoutTemplate;
        m_Status.BipedsWithoutTemplate = m_TheaterCounts.BipedsWithoutTemplate;
        m_Status.MissingModels = m_TheaterCounts.Missing;

        if (m_RenderModel.load() == nullptr)
        {
            m_Status.Note = "The model render of the engine was not found (see the log).";
            return;
        }

        if (m_GhostFrame.Ghosts.empty())
        {
            m_Status.Note = "No ghosts: load a theater and show its ghosts.";
            return;
        }

        this->DrawFakeObjects(module, pass, flags);
    }

    auto EntryInjectionService::ClearObjectHandles(std::span<std::uint8_t> datum, std::span<const std::uint8_t> headers) -> std::vector<std::size_t>
    {
        std::vector<std::size_t> cleared{};
        const std::size_t count{ headers.size() / k_ObjectHeaderBytes };
        for (std::size_t offset{ 0 }; offset + sizeof(std::uint32_t) <= datum.size(); offset += sizeof(std::uint32_t))
        {
            std::uint32_t value{ 0 };
            std::memcpy(&value, datum.data() + offset, sizeof(value));
            const std::size_t index{ value & 0xFFFF };
            const auto salt{ static_cast<std::uint16_t>(value >> 16) };
            if (value == k_NoHandle || salt == 0 || index >= count) continue;

            std::uint16_t headerSalt{ 0 };
            std::uintptr_t address{ 0 };
            const std::uint8_t* header{ headers.data() + index * k_ObjectHeaderBytes };
            std::memcpy(&headerSalt, header + k_EntrySaltOffset, sizeof(headerSalt));
            std::memcpy(&address, header + k_EntryAddressOffset, sizeof(address));
            if (headerSalt != salt || address == 0) continue;

            std::memcpy(datum.data() + offset, &k_NoHandle, sizeof(k_NoHandle));
            cleared.push_back(offset);
        }

        return cleared;
    }

    auto EntryInjectionService::EncodeSavedDatums(std::span<const SavedDatum> saved) -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> bytes{};
        const auto append{ [&bytes](const void* data, std::size_t size) {
            const auto* first{ static_cast<const std::uint8_t*>(data) };
            bytes.insert(bytes.end(), first, first + size); } };
        const auto appendValue{ [&append](const std::uint32_t value) { append(&value, sizeof(value)); } };

        appendValue(k_SavedDatumMagic);
        appendValue(k_SavedDatumVersion);
        appendValue(static_cast<std::uint32_t>(saved.size()));
        for (const SavedDatum& datum : saved)
        {
            appendValue(datum.ModeTag);
            appendValue(datum.NodeCount);
            appendValue(datum.MeshCount);
            append(datum.Header.Bytes.data(), datum.Header.Bytes.size());
            appendValue(static_cast<std::uint32_t>(datum.Datum.size()));
            append(datum.Datum.data(), datum.Datum.size());
        }

        return bytes;
    }

    auto EntryInjectionService::DecodeSavedDatums(std::span<const std::uint8_t> bytes) -> std::optional<std::vector<SavedDatum>>
    {
        std::size_t position{ 0 };
        const auto take{ [&bytes, &position](void* data, std::size_t size) {
            if (size > bytes.size() - position) return false;
            std::memcpy(data, bytes.data() + position, size);
            position += size;
            return true; } };

        std::uint32_t magic{ 0 };
        std::uint32_t version{ 0 };
        std::uint32_t count{ 0 };
        if (!take(&magic, sizeof(magic)) || !take(&version, sizeof(version)) || !take(&count, sizeof(count))) return std::nullopt;
        if (magic != k_SavedDatumMagic || version != k_SavedDatumVersion || count > k_MaxEntryTemplates) return std::nullopt;

        std::vector<SavedDatum> saved(count);
        for (SavedDatum& datum : saved)
        {
            std::uint32_t size{ 0 };
            if (!take(&datum.ModeTag, sizeof(datum.ModeTag)) || !take(&datum.NodeCount, sizeof(datum.NodeCount)) || !take(&datum.MeshCount, sizeof(datum.MeshCount))
                || !take(datum.Header.Bytes.data(), datum.Header.Bytes.size()) || !take(&size, sizeof(size))) return std::nullopt;
            // The header keeps the size of a datum in a u16.
            if (size < ObjectConstant::k_MinDatumSize || size > (std::numeric_limits<std::uint16_t>::max)()) return std::nullopt;

            datum.Datum.resize(size);
            if (!take(datum.Datum.data(), size)) return std::nullopt;
        }

        if (position != bytes.size()) return std::nullopt;
        return saved;
    }

    auto EntryInjectionService::ResetTheater() -> void
    {
        m_TheaterModels.clear();
        m_Templates.clear();
        m_GhostFrame = GhostFrame{};
        m_BuiltGhostVersion = 0;
        m_BuiltTemplates = 0;
        m_TheaterCounts = TheaterCounts{};
        this->ResetFakeObject();
    }

    auto EntryInjectionService::ResetFakeObject() -> void
    {
        m_FakeHeaderArray.clear();
        m_FakeHeaders.clear();
        m_FakeHeaderBits.clear();
        m_FakePoolArray.clear();
        m_FakePool.clear();
        m_FakePoolBits.clear();
        m_FakePoolMap.clear();
        m_FakeDatums.clear();
        m_FakePalettes.clear();
        m_IsPaletteShared = false;
        m_SharedPalette = k_NoPalette;
        m_FakeEntries.clear();
        m_PreviousEntries.clear();
        m_PreparedSlots.clear();
        m_SlotHalfRate.clear();
        m_FakeRoots.clear();
        m_FakeEntryFrame = 0;
        m_IsFakeObjectFaulted = false;
        m_IsFakeObjectLogged = false;
        m_Status.FakeObjectNote.clear();
    }

    auto EntryInjectionService::LoadSavedDatums() -> void
    {
        m_IsSavedDatumsLoaded = true;
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty()) return;

        const std::filesystem::path file{ std::filesystem::path(storage) / k_SavedDatumFile };
        std::error_code error{};
        if (!std::filesystem::exists(file, error)) return;

        const std::uintmax_t size{ std::filesystem::file_size(file, error) };
        std::vector<std::uint8_t> bytes(error ? 0 : static_cast<std::size_t>(size));
        std::ifstream stream{ file, std::ios::binary };
        if (!stream || !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) bytes.clear();
        const std::optional<std::vector<SavedDatum>> saved{ EntryInjectionService::DecodeSavedDatums(bytes) };
        if (!saved)
        {
            m_Log.Message("[EntryInjectionService] WARNING: The saved datums {} do not read (another version or cut), they are not used.", file.string());
            return;
        }

        for (const SavedDatum& datum : *saved) m_SavedDatums.insert_or_assign(datum.ModeTag, datum);
        m_Log.Message("[EntryInjectionService] INFO: {} saved datums read from {}.", m_SavedDatums.size(), file.string());
    }

    auto EntryInjectionService::SaveDatum(const EntryTemplate& entryTemplate) -> void
    {
        if (entryTemplate.Datum.empty()) return;
        if (!m_IsSavedDatumsLoaded) this->LoadSavedDatums();

        const auto model{ std::ranges::find_if(m_TheaterModels, [&entryTemplate](const auto& resolved) {
            return resolved.second.Mode.Status == ModeStatus::Ok && EntryModelOf(resolved.second.ModeTag) == entryTemplate.Model; }) };
        if (model == m_TheaterModels.end()) return;

        const TheaterModel& resolved{ model->second };
        m_SavedDatums.insert_or_assign(resolved.ModeTag, SavedDatum{ .ModeTag = resolved.ModeTag, .NodeCount = resolved.Mode.NodeCount,
            .MeshCount = resolved.Mode.MeshCount, .Header = entryTemplate.DatumHeader, .Datum = entryTemplate.Datum });

        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            m_Log.Message("[EntryInjectionService] ERROR: There is no Artemis folder in LOCALAPPDATA, the datum of mode {:08X} is not saved.", resolved.ModeTag);
            return;
        }

        std::vector<SavedDatum> saved{};
        for (const auto& kept : m_SavedDatums) saved.push_back(kept.second);
        const std::vector<std::uint8_t> bytes{ EntryInjectionService::EncodeSavedDatums(saved) };

        const std::filesystem::path file{ std::filesystem::path(storage) / k_SavedDatumFile };
        std::error_code error{};
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream stream{ file, std::ios::binary | std::ios::trunc };
        if (!error && stream && stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())))
        {
            m_Log.Message("[EntryInjectionService] INFO: Datum of mode {:08X} saved ({} bytes), {} datums in {}.", resolved.ModeTag, entryTemplate.Datum.size(),
                saved.size(), file.string());
        }
        else
        {
            m_Log.Message("[EntryInjectionService] ERROR: The saved datums file {} could not be written.", file.string());
        }
    }

    auto EntryInjectionService::FindDatum(std::uint32_t definition) const -> DatumSource
    {
        const auto model{ m_TheaterModels.find(definition) };
        if (model == m_TheaterModels.end()) return DatumSource{};

        const TheaterModel& resolved{ model->second };
        if (resolved.Template != nullptr && !resolved.Template->Datum.empty())
        {
            return DatumSource{ .Datum = &resolved.Template->Datum, .Header = &resolved.Template->DatumHeader };
        }

        // A saved datum of another map can have the same mode tag: the counts of the layout must match too.
        const auto saved{ m_SavedDatums.find(resolved.ModeTag) };
        if (resolved.Mode.Status != ModeStatus::Ok || saved == m_SavedDatums.end() || saved->second.NodeCount != resolved.Mode.NodeCount ||
            saved->second.MeshCount != resolved.Mode.MeshCount) return DatumSource{};

        return DatumSource{ .Datum = &saved->second.Datum, .Header = &saved->second.Header, .IsSaved = true };
    }

    auto EntryInjectionService::CopyDatum(std::uint32_t handle, ObjectHeader& header) const -> std::vector<std::uint8_t>
    {
        std::vector<std::uint8_t> datum{};
        if (m_TlsIndex == nullptr || handle == 0xFFFFFFFF) return datum;

        const std::uintptr_t context{ Engine::Base::Hook::System::ReadThreadContext(*m_TlsIndex) };
        std::uintptr_t headers{ 0 };
        std::uintptr_t data{ 0 };
        if (context == 0 || !m_Sources.Read(context + k_ThreadContextObjectDataOffset, &headers, sizeof(headers)) || headers == 0 ||
            !m_Sources.Read(headers + k_DataArrayData, &data, sizeof(data)) || data == 0) return datum;

        if (!m_Sources.Read(data + static_cast<std::uintptr_t>(handle & 0xFFFF) * ObjectConstant::k_EntrySize, header.Bytes.data(), header.Bytes.size())) return datum;

        std::uint16_t salt{ 0 };
        std::uint16_t size{ 0 };
        std::uintptr_t address{ 0 };
        std::memcpy(&salt, header.Bytes.data() + k_EntrySaltOffset, sizeof(salt));
        std::memcpy(&size, header.Bytes.data() + k_EntryDatumSizeOffset, sizeof(size));
        std::memcpy(&address, header.Bytes.data() + k_EntryAddressOffset, sizeof(address));
        if (salt != (handle >> 16) || address == 0 || size < ObjectConstant::k_MinDatumSize) return datum;

        datum.resize(size);
        if (!m_Sources.Read(address, datum.data(), size))
        {
            datum.clear();
            return datum;
        }

        // The handles of other objects belong to this match: the copy is kept on disk and used in other matches, so they are cleared (every live datum is
        // below the first unused index of the table).
        std::int32_t used{ 0 };
        if (!m_Sources.Read(headers + k_DataArrayFirstUnusedIndex, &used, sizeof(used)) || used <= 0) return datum;

        std::vector<std::uint8_t> table(static_cast<std::size_t>((std::min)(used, static_cast<std::int32_t>(k_FakeObjectIndex))) * k_ObjectHeaderBytes);
        if (!m_Sources.Read(data, table.data(), table.size())) return datum;

        const std::vector<std::size_t> cleared{ EntryInjectionService::ClearObjectHandles(datum, table) };
        std::string offsets{};
        for (const std::size_t offset : cleared) offsets += std::format(" {:X}", offset);
        m_Log.Message("[EntryInjectionService] INFO: Datum of object {:08X} ({} bytes) copied, {} handles of live objects cleared at:{}.", handle, size,
            cleared.size(), offsets.empty() ? " none" : offsets);
        return datum;
    }

    auto EntryInjectionService::BuildFakeTables(std::uintptr_t context) -> bool
    {
        const auto realHeaders{ ReadValue<std::uintptr_t>(context + k_ThreadContextObjectDataOffset) };
        const auto realPool{ ReadValue<std::uintptr_t>(context + k_ThreadContextRenderPoolOffset) };
        if (realHeaders == 0 || realPool == 0)
        {
            m_Status.FakeObjectNote = "The tables of objects of the engine were not found on this thread.";
            return false;
        }

        // The pool and the arrays are made once from the real ones (their element sizes and the fields the ghosts do not set).
        if (m_FakeHeaderArray.empty())
        {
            m_FakeHeaderArray.assign(k_DataArrayHeaderBytes, 0);
            m_FakePoolArray.assign(k_DataArrayHeaderBytes, 0);
            std::memcpy(m_FakeHeaderArray.data(), reinterpret_cast<const void*>(realHeaders), k_DataArrayHeaderBytes);
            std::memcpy(m_FakePoolArray.data(), reinterpret_cast<const void*>(realPool), k_DataArrayHeaderBytes);

            std::uint32_t poolElementSize{ 0 };
            std::memcpy(&poolElementSize, m_FakePoolArray.data() + k_DataArrayElementSize, sizeof(poolElementSize));
            if (poolElementSize == 0 || poolElementSize > k_FakeDatumBytes)
            {
                m_FakeHeaderArray.clear();
                return false;
            }

            m_FakeHeaders.assign(static_cast<std::size_t>(k_FakeObjectCount) * ObjectConstant::k_EntrySize, 0);
            m_FakeHeaderBits.assign((k_FakeObjectCount + 31) / 32, 0);
            m_FakePool.assign(static_cast<std::size_t>(k_FakePoolCapacity) * poolElementSize, 0);
            m_FakePoolBits.assign((k_FakePoolCapacity + 31) / 32, 0);
            m_FakePoolMap.assign(k_FakeObjectCount, 0xFFFFFFFF);
            m_FakeDatums.resize(k_MaxFakeObjects);
            m_FakePalettes.resize(k_MaxFakeObjects);
            m_PreparedSlots.resize(k_MaxFakeObjects);

            SetDataArray(m_FakeHeaderArray, static_cast<std::int32_t>(k_FakeObjectCount), static_cast<std::int32_t>(k_FakeObjectCount), m_FakeHeaders.data(), m_FakeHeaderBits.data());
            SetDataArray(m_FakePoolArray, static_cast<std::int32_t>(k_FakePoolCapacity), 0, m_FakePool.data(), m_FakePoolBits.data());
        }

        // The headers of the real objects of this frame come first, so a handle of a copied datum still finds its object (or not, as in the game).
        const auto realData{ ReadValue<std::uintptr_t>(realHeaders + k_DataArrayData) };
        const auto realBits{ ReadValue<std::uintptr_t>(realHeaders + k_DataArrayUsedBitsOffset) };
        const auto realUsed{ static_cast<std::uint32_t>(std::clamp(ReadValue<std::int32_t>(realHeaders + k_DataArrayFirstUnusedIndex), 0,
            static_cast<std::int32_t>(k_FakeObjectIndex))) };
        std::ranges::fill(m_FakeHeaderBits, 0u);
        std::ranges::fill(m_FakeHeaders, std::uint8_t{ 0 });
        if (realData != 0 && realBits != 0)
        {
            std::memcpy(m_FakeHeaders.data(), reinterpret_cast<const void*>(realData), static_cast<std::size_t>(realUsed) * ObjectConstant::k_EntrySize);
            std::memcpy(m_FakeHeaderBits.data(), reinterpret_cast<const void*>(realBits), (realUsed + 31) / 32 * sizeof(std::uint32_t));
        }

        return true;
    }

    auto EntryInjectionService::BuildFakeObject(std::uint32_t slot, const GhostObject& ghost) -> bool
    {
        // The datum is a copy of the datum of the object the template of this model was taken from (every field the engine expects is valid), with the nodes of
        // the ghost, its sphere moved with it and no parent, child, sibling or player.
        const DatumSource found{ this->FindDatum(ghost.DefinitionTag) };
        if (found.Datum == nullptr || ghost.Nodes.empty()) return false;

        const std::vector<std::uint8_t>& source{ *found.Datum };
        std::int16_t nodeSize{ 0 };
        std::int16_t nodeOffset{ 0 };
        std::memcpy(&nodeSize, source.data() + ObjeOffset::k_NodeMatricesSize, sizeof(nodeSize));
        std::memcpy(&nodeOffset, source.data() + ObjeOffset::k_NodeMatricesOffset, sizeof(nodeOffset));
        const std::size_t nodeBytes{ ghost.Nodes.size() * sizeof(BoneMatrix) };
        if (nodeOffset <= 0 || static_cast<std::size_t>(nodeSize) != nodeBytes || static_cast<std::size_t>(nodeOffset) + nodeBytes > source.size()) return false;

        std::vector<std::uint8_t>& copy{ m_FakeDatums[slot] };
        copy = source;
        std::uint8_t* datum{ copy.data() };
        const auto write{ [datum](std::size_t offset, const auto value) { std::memcpy(datum + offset, &value, sizeof(value)); } };
        const std::uint32_t none{ 0xFFFFFFFF };
        write(ObjeOffset::k_NextSiblingHandle, none);
        write(ObjeOffset::k_ChildHandle, none);
        write(ObjeOffset::k_ParentHandle, none);

        const std::uint8_t kind{ found.Header->Bytes[k_EntryKindOffset] };
        if (kind < 32 && (k_UnitKindMask >> kind & 1u) != 0)
        {
            write(UnitOffset::k_ControllingPlayerHandle, none);
            write(UnitOffset::k_Handle1d0, none);
            write(UnitOffset::k_Unknown984, none);
        }

        // The team color: each change color of the copy that has the color of a measured team gets the color of the team of the ghost.
        const auto teamColor{ std::ranges::find(k_TeamColors, ghost.Team, &TeamColor::Team) };
        std::int16_t colorSize{ 0 };
        std::int16_t colorOffset{ 0 };
        std::memcpy(&colorSize, datum + ObjeOffset::k_Block188Size, sizeof(colorSize));
        std::memcpy(&colorOffset, datum + ObjeOffset::k_Block188Offset, sizeof(colorOffset));
        if (teamColor != k_TeamColors.end() && colorSize > 0 && colorOffset > 0 && static_cast<std::size_t>(colorOffset) + colorSize <= copy.size())
        {
            for (std::size_t offset{ 0 }; offset + k_ChangeColorBytes <= static_cast<std::size_t>(colorSize); offset += k_ChangeColorBytes)
            {
                std::array<float, 3> color{};
                std::memcpy(color.data(), datum + colorOffset + offset, sizeof(color));
                const bool isTeamColor{ std::ranges::any_of(k_TeamColors, [&color](const TeamColor& known) {
                    return std::abs(known.Rgb[0] - color[0]) <= k_ChangeColorTolerance && std::abs(known.Rgb[1] - color[1]) <= k_ChangeColorTolerance &&
                        std::abs(known.Rgb[2] - color[2]) <= k_ChangeColorTolerance; }) };
                if (isTeamColor) std::memcpy(datum + colorOffset + offset, teamColor->Rgb.data(), sizeof(color));
            }
        }

        write(ObjeOffset::k_BoundingCenter, ghost.Nodes.front().Translation);
        std::memcpy(datum + nodeOffset, ghost.Nodes.data(), nodeBytes);

        const std::uint32_t index{ k_FakeObjectIndex + slot };
        std::uint8_t* header{ m_FakeHeaders.data() + static_cast<std::size_t>(index) * ObjectConstant::k_EntrySize };
        const auto salt{ static_cast<std::uint16_t>(k_FakeObjectSalt) };
        const auto datumSize{ static_cast<std::uint16_t>(copy.size()) };
        const auto datumAddress{ reinterpret_cast<std::uintptr_t>(datum) };
        std::memcpy(header, found.Header->Bytes.data(), ObjectConstant::k_EntrySize);
        std::memcpy(header + k_EntrySaltOffset, &salt, sizeof(salt));
        std::memcpy(header + k_EntryDatumSizeOffset, &datumSize, sizeof(datumSize));
        std::memcpy(header + k_EntryAddressOffset, &datumAddress, sizeof(datumAddress));
        m_FakeHeaderBits[index / 32] |= 1u << (index % 32);

        const std::array<float, 3>& root{ ghost.Nodes.front().Translation };
        m_FakeRoots[slot] = Vec3{ .X = root[0], .Y = root[1], .Z = root[2] };
        if (found.IsSaved) ++m_SavedDatumUses;
        return true;
    }

    auto EntryInjectionService::PrepareFakeObjects(std::uintptr_t module) -> void
    {
        const steady_clock::time_point start{ steady_clock::now() };
        m_FakeEntryFrame = m_Frame;
        std::swap(m_FakeEntries, m_PreviousEntries);
        m_FakeEntries.clear();
        m_FakeRoots.clear();
        m_IsPaletteShared = m_Store.IsSharingPalette();
        m_SharedPalette = k_NoPalette;

        const auto prepare{ reinterpret_cast<PrepareEntryFunction>(m_PrepareEntry.load()) };
        if (prepare == nullptr || m_TlsIndex == nullptr)
        {
            m_Status.FakeObjectNote = "The entry preparation or the thread context of the engine was not found (see the log).";
            return;
        }

        if (m_IsFakeObjectFaulted)
        {
            m_Status.FakeObjectNote = "The engine faulted inside the preparation, the ghosts are stopped (untick and tick Draw theater ghosts to try again).";
            return;
        }

        const std::uintptr_t context{ Engine::Base::Hook::System::ReadThreadContext(*m_TlsIndex) };
        if (context == 0)
        {
            m_Status.FakeObjectNote = "The thread context of the engine was not found.";
            return;
        }

        if (!this->BuildFakeTables(context)) return;
        if (!m_IsSavedDatumsLoaded) this->LoadSavedDatums();
        m_SavedDatumUses = 0;

        const std::optional<GameCamera> camera{ m_GameCamera.Read() };

        // Every object of every ghost gets a slot of its own in this frame. A far ghost (its biped, or its first object) is prepared in one frame of every two,
        // and its objects are told apart by the bits of m_SlotHalfRate (GL2).
        const bool isHalving{ m_Store.IsHalvingFarGhosts() };
        const float halfRateDistance{ m_Store.GetHalfRateDistance() };
        std::vector<const GhostObject*> objects{};
        std::vector<float> distances{};
        m_SlotHalfRate.clear();
        for (std::size_t ghostIndex{ 0 }; ghostIndex < m_GhostFrame.Ghosts.size(); ++ghostIndex)
        {
            const GhostPose& ghost{ m_GhostFrame.Ghosts[ghostIndex] };
            std::uint8_t halfRate{ 0 };
            if (camera && !ghost.Objects.empty())
            {
                const auto biped{ std::ranges::find_if(ghost.Objects, &GhostObject::IsBiped) };
                const GhostObject& lead{ biped != ghost.Objects.end() ? *biped : ghost.Objects.front() };
                if (!lead.Nodes.empty())
                {
                    distances.push_back(EntryInjectionService::DistanceToCamera(lead.Nodes.front().Translation, *camera));
                    if (isHalving && m_IsPaletteShared && EntryInjectionService::IsGhostFar(lead.Nodes.front().Translation, *camera, halfRateDistance))
                    {
                        halfRate = k_SlotFar;
                        if (EntryInjectionService::IsGhostTurn(ghostIndex, m_Frame)) halfRate |= k_SlotTurn;
                    }
                }
            }

            for (const GhostObject& object : ghost.Objects)
            {
                if (objects.size() >= k_MaxFakeObjects) continue;
                objects.push_back(&object);
                m_SlotHalfRate.push_back(halfRate);
            }
        }

        m_Status.Distances = EntryInjectionService::SummarizeDistances(std::move(distances));
        m_FakeRoots.resize(objects.size());
        m_FakeKinds.resize(objects.size());
        m_FakeTags.resize(objects.size());
        m_FakeTeams.resize(objects.size());
        for (std::size_t slot{ 0 }; slot < objects.size(); ++slot)
        {
            m_FakeKinds[slot] = EntryInjectionService::ToSampleKind(*objects[slot]);
            m_FakeTags[slot] = objects[slot]->DefinitionTag;
            m_FakeTeams[slot] = objects[slot]->Team;
        }
        m_FakeEntries.assign(objects.size() * k_RenderEntryStride, 0);

        // A far part keeps its slot: it is not built nor prepared and its entry stays empty, so the slots of the other objects (and the block of render state
        // of the pool each one keeps) do not move when an object crosses its limit.
        const bool isDropping{ camera && m_Store.IsDroppingFarParts() };
        const FarPartLimits limits{ m_Store.GetFarPartLimits() };
        std::array<std::uint32_t, 5> dropped{};
        std::uint32_t droppedCount{ 0 };
        std::uint32_t reusedCount{ 0 };
        std::uint32_t sharedBytes{ 0 };
        std::vector<std::uint32_t> slots{};
        for (std::uint32_t slot{ 0 }; slot < objects.size(); ++slot)
        {
            if (isDropping && EntryInjectionService::IsFarPartDropped(*objects[slot], *camera, limits))
            {
                ++dropped[static_cast<std::size_t>(objects[slot]->Part)];
                ++droppedCount;
                continue;
            }

            // A far ghost on its off frame keeps the entry and the palette of the frame before: nothing is built nor prepared for it. The entry of the frame
            // before still has its render state in the pool and no handle, and the palette is the copy kept in m_FakePalettes.
            const std::uint8_t halfRate{ m_SlotHalfRate[slot] };
            const bool hasPreviousEntry{ m_PreviousEntries.size() >= (static_cast<std::size_t>(slot) + 1) * k_RenderEntryStride };
            if (hasPreviousEntry && !objects[slot]->Nodes.empty() && EntryInjectionService::CanReuseSlot(MakeSlotKey(*objects[slot]), m_PreparedSlots[slot], m_Frame,
                isHalving, m_IsPaletteShared, (halfRate & k_SlotFar) != 0, (halfRate & k_SlotTurn) != 0))
            {
                const std::size_t offset{ static_cast<std::size_t>(slot) * k_RenderEntryStride };
                std::memcpy(m_FakeEntries.data() + offset, m_PreviousEntries.data() + offset, k_RenderEntryStride);
                m_FakeRoots[slot] = m_PreparedSlots[slot].Key.Root;
                sharedBytes = (std::max)(sharedBytes, static_cast<std::uint32_t>(m_FakePalettes[slot].Bytes.size()));
                ++reusedCount;
                continue;
            }

            if (this->BuildFakeObject(slot, *objects[slot])) slots.push_back(slot);
        }
        m_Status.ReusedObjects = reusedCount;
        m_Status.DroppedObjects = droppedCount;
        m_Status.DroppedParts = dropped;
        m_Status.CameraM11 = camera ? camera->M11 : 0.0f;

        const steady_clock::time_point engineStart{ steady_clock::now() };
        m_Status.DatumMicroseconds = duration<float, micro>(engineStart - start).count();

        const std::array<std::uintptr_t, 3> tables{ reinterpret_cast<std::uintptr_t>(m_FakeHeaderArray.data()), reinterpret_cast<std::uintptr_t>(m_FakePoolArray.data()),
            reinterpret_cast<std::uintptr_t>(m_FakePoolMap.data()) };
        const auto messages{ ReadValue<std::uintptr_t>(context + k_ThreadContextObjectMessagesOffset) };
        std::uint32_t built{ 0 };
        std::uint32_t refused{ 0 };
        std::uint32_t hidden{ 0 };
        std::uint32_t waiting{ 0 };
        for (const std::uint32_t slot : slots)
        {
            std::uint8_t* entry{ m_FakeEntries.data() + static_cast<std::size_t>(slot) * k_RenderEntryStride };

            // An object whose block of render state is not taken yet adds an entry to the object messaging queue, which has no check of its count: past the
            // budget it waits for a next frame (the queue is emptied by the game thread).
            const bool isNewBlock{ m_FakePoolMap[k_FakeObjectIndex + slot] == k_NoHandle };
            if (isNewBlock && messages != 0 && ReadValue<std::int32_t>(messages + k_ObjectMessageCountOffset) >= k_ObjectMessageBudget)
            {
                ++waiting;
                continue;
            }

            std::array<std::uintptr_t, 3> fault{};
            const std::uint32_t handle{ k_FakeObjectSalt << 16 | (k_FakeObjectIndex + slot) };
            const auto paletteOffset{ ReadValue<std::int32_t>(module + k_PaletteOffsetRva) };
            const std::int32_t result{ CallPrepareEntry(prepare, context, tables, handle, entry, fault) };

            // An object the engine sees as not visible (+0x89 off) gets no first palette: the pass list of the engine never draws such an entry, and the model
            // render reads that palette with no check (0x29A0E4), so it is not drawn either.
            std::uint32_t firstPalette{ k_NoPalette };
            std::memcpy(&firstPalette, entry + k_EntryPaletteOffset, sizeof(firstPalette));
            const bool isHidden{ result > 0 && firstPalette == k_NoPalette };
            const bool isPaletteKept{ result > 0 && !isHidden && (!m_IsPaletteShared || this->TakePalette(module, slot, paletteOffset, entry)) };
            // A refused entry may have reserved a palette before it failed: the shared ghosts give it back too.
            if (m_IsPaletteShared && result >= 0) WriteValue<std::int32_t>(module + k_PaletteOffsetRva, paletteOffset);

            // What was prepared in this frame can be reused by the next one, built or not (refused and not visible entries stay empty). The reuse needs the palette
            // copy of the slot, so only the shared palette keeps it.
            if (m_IsPaletteShared && result >= 0) m_PreparedSlots[slot] = PreparedSlot{ .Key = MakeSlotKey(*objects[slot]), .Frame = m_Frame };

            if (isPaletteKept)
            {
                const std::uint32_t none{ 0xFFFFFFFF };
                std::memcpy(entry + k_EntryObjectHandleOffset, &none, sizeof(none));
                if (m_IsPaletteShared) sharedBytes = (std::max)(sharedBytes, static_cast<std::uint32_t>(m_FakePalettes[slot].Bytes.size()));
                ++built;
                continue;
            }

            // An entry the engine did not build is left empty (no render state), so it is not drawn.
            std::memset(entry, 0, k_RenderEntryStride);
            if (isHidden)
            {
                ++hidden;
                continue;
            }

            if (result >= 0)
            {
                ++refused;
                continue;
            }

            m_IsFakeObjectFaulted = true;
            m_Log.Message("[EntryInjectionService] ERROR: fake object {} (definition {:X}): the engine faulted, code {:X} at rva {:X} reading {:X}, datum {:X}.",
                slot, objects[slot]->DefinitionTag, fault[0], fault[1] - module, fault[2], reinterpret_cast<std::uintptr_t>(m_FakeDatums[slot].data()));
            break;
        }

        // The slot holds the largest palettes of the frame, each object copies its own into it before it is drawn.
        if (m_IsPaletteShared && sharedBytes > 0)
        {
            m_SharedPalette = this->ReservePalette(module, sharedBytes);
            if (m_SharedPalette != k_NoPalette) m_Status.SharedPaletteBytes = sharedBytes;
        }

        const steady_clock::time_point end{ steady_clock::now() };
        m_Status.EngineMicroseconds = duration<float, micro>(end - engineStart).count();
        m_Status.PrepareMicroseconds = duration<float, micro>(end - start).count();
        m_Status.BuiltObjects = built;
        m_Status.RefusedObjects = refused;
        m_Status.HiddenObjects = hidden;
        m_Status.WaitingObjects = waiting;
        m_Status.FakeObjectNote = std::format("{} of {} ghost objects built by the engine ({} with a datum saved on disk), {} without a datum copy or with nodes "
            "that do not fit, {} far parts left out, {} far objects reused, {} refused, {} not visible to the engine, {} waiting for the object messaging queue{}{}.",
            built, objects.size(), m_SavedDatumUses, objects.size() - slots.size() - droppedCount - reusedCount, droppedCount, reusedCount, refused, hidden, waiting, m_IsPaletteShared && sharedBytes > 0 && m_SharedPalette == k_NoPalette ? ", no room in the palette cache for the shared slot" : "",
            m_IsFakeObjectFaulted ? ", stopped by a fault (see the log)" : "");

        if (m_IsFakeObjectLogged) return;
        m_IsFakeObjectLogged = true;

        for (const std::uint32_t slot : slots)
        {
            const std::vector<std::uint8_t>& copy{ m_FakeDatums[slot] };
            std::int16_t colorSize{ 0 };
            std::int16_t colorOffset{ 0 };
            std::memcpy(&colorSize, copy.data() + ObjeOffset::k_Block188Size, sizeof(colorSize));
            std::memcpy(&colorOffset, copy.data() + ObjeOffset::k_Block188Offset, sizeof(colorOffset));
            if (colorSize <= 0 || colorOffset <= 0 || static_cast<std::size_t>(colorOffset) + colorSize > copy.size()) continue;

            m_Log.Message("[EntryInjectionService] INFO: change colors of fake object {} (definition {:X}, team {}): {}.", slot, objects[slot]->DefinitionTag,
                objects[slot]->Team, EntryInjectionService::FormatCodeBytes(reinterpret_cast<std::uintptr_t>(copy.data() + colorOffset), static_cast<std::size_t>(colorSize)));
            break;
        }
        m_Log.Message("[EntryInjectionService] INFO: ghosts as objects: thread {}, queue flag {}, {}", GetCurrentThreadId(),
            ReadValue<std::uint8_t>(context + k_ThreadContextQueueFlagOffset), m_Status.FakeObjectNote);
    }

    auto EntryInjectionService::DrawFakeObjects(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags) -> void
    {
        if (m_FakeEntryFrame != m_Frame) this->PrepareFakeObjects(module);

        const RenderModelFunction renderModel{ m_RenderModel.load() };
        if (renderModel == nullptr || m_FakeEntries.empty()) return;

        // The model render reads the scale of the object from a global that the engine sets from the render state before each object.
        const std::optional<GameCamera> camera{ m_Store.IsCulling() ? m_GameCamera.Read() : std::nullopt };
        const std::uintptr_t scale{ module + k_ObjectScaleRva };
        const std::array<float, 2> engineScale{ ReadValue<float>(scale), ReadValue<float>(scale + sizeof(float)) };
        const steady_clock::time_point start{ steady_clock::now() };
        std::uint32_t drawn{ 0 };
        std::uint32_t culled{ 0 };

        // The GPU meter times the draws of the ghosts of this pass (it does nothing without an open frame).
        const std::optional<InjectionPass> injectionPass{ EntryInjectionService::ToInjectionPass(pass) };
        const bool isTimingGpu{ injectionPass && this->IsRenderThread() };
        if (isTimingGpu) m_GpuMeter.BeginPass(m_RenderStore.GetContext(), *injectionPass);

        // The sample of the LOD: the triangles of each object of the color pass of one frame per window, with its distance to the camera.
        const bool isSampling{ isTimingGpu && *injectionPass == InjectionPass::Color && m_GpuMeter.IsSamplingObjects() };
        const std::optional<GameCamera> sampleCamera{ isSampling ? (camera ? camera : m_GameCamera.Read()) : std::nullopt };

        // The own LOD: the level of each object from its effective distance (like the far parts), on the thread that owns the immediate context.
        const bool isUsingLod{ m_Store.IsUsingGhostLod() && this->IsRenderThread() };
        const std::optional<GameCamera> lodCamera{ isUsingLod ? (camera ? camera : m_GameCamera.Read()) : std::nullopt };
        const GhostLodLimits lodLimits{ m_Store.GetGhostLodLimits() };
        const bool isOneTriangle{ m_Store.IsDrawingOneTriangle() && this->IsRenderThread() };

        // The instanced ghosts: the objects of one definition, team and cell are drawn as one, which needs their palettes in the shared slot. Only the albedo
        // and color passes, the ones whose draws were checked (in another pass the group would not be drawn at all if the draws go another way).
        const bool isInstancing{ m_Store.IsInstancing() && this->IsRenderThread() && m_IsPaletteShared && m_SharedPalette != k_NoPalette &&
            (pass == k_AlbedoPass || pass == k_ColorPass) };
        const float cellSize{ m_Store.GetInstanceCellSize() };

        // Draws one object with the engine. In a group (Probe or Instance) its draws go to GhostInstancing and the own LOD is not used.
        // return: For a Probe, whether the definition can be instanced.
        const auto drawSlot = [&](std::size_t slot, InstanceMode mode, std::span<const InstanceMember> members) -> bool
        {
            std::uint8_t* entry{ m_FakeEntries.data() + slot * k_RenderEntryStride };
            std::uintptr_t renderState{ 0 };
            std::memcpy(&renderState, entry + k_EntryRenderStateOffset, sizeof(renderState));

            // The shared ghosts: the palettes of the object go back into the slot of the frame, and the entry points at them there.
            if (m_IsPaletteShared)
            {
                const FakePalette& palette{ m_FakePalettes[slot] };
                if (!palette.Bytes.empty())
                {
                    std::memcpy(reinterpret_cast<void*>(module + k_PaletteCacheRva + (m_SharedPalette & k_PaletteIndexMask)), palette.Bytes.data(), palette.Bytes.size());
                }

                const std::array<std::uint32_t, 2> indices{ EntryInjectionService::RebasePalette(palette.First, palette.Base, m_SharedPalette),
                    EntryInjectionService::RebasePalette(palette.Second, palette.Base, m_SharedPalette) };
                std::memcpy(entry + k_EntryPaletteOffset, &indices[0], sizeof(indices[0]));
                std::memcpy(entry + k_EntrySecondPaletteOffset, &indices[1], sizeof(indices[1]));
            }

            WriteValue<float>(scale, ReadValue<float>(renderState + k_RenderStateScaleOffset));
            WriteValue<float>(scale + sizeof(float), ReadValue<float>(renderState + k_RenderStateScaleOffset + sizeof(float)));

            const ModelDrawOptions options{ EntryInjectionService::BuildOptions(entry[k_EntryDrawFlagsOffset], flags, pass) };
            std::uint8_t level{ 0 };
            if (lodCamera && mode == InstanceMode::None)
            {
                const Vec3& root{ m_FakeRoots[slot] };
                const float distance{ EntryInjectionService::DistanceToCamera({ root.X, root.Y, root.Z }, *lodCamera) };
                level = GhostLod::ChooseLevel(EntryInjectionService::EffectiveDistance(distance, lodCamera->M11, k_FarPartReferenceFocal), lodLimits);
            }

            if (sampleCamera) m_GpuMeter.BeginObject(m_RenderStore.GetContext());
            const bool isGrouped{ mode != InstanceMode::None };
            const bool isScoped{ !isGrouped && (lodCamera || isOneTriangle) };
            if (isScoped) m_GhostLod.Begin(level, isOneTriangle);
            if (isGrouped) m_GhostInstancing.Begin(mode, m_FakeTags[slot], members);
            renderModel(entry, &options, 0, flags, static_cast<std::int32_t>(pass), k_ModelRenderExtra);
            const bool isWorking{ isGrouped && m_GhostInstancing.End() };
            if (isScoped) m_GhostLod.End();
            if (sampleCamera)
            {
                const Vec3& root{ m_FakeRoots[slot] };
                m_GpuMeter.EndObject(m_RenderStore.GetContext(), m_FakeKinds[slot], EntryInjectionService::DistanceToCamera({ root.X, root.Y, root.Z }, *sampleCamera));
            }

            ++m_Status.ModelCalls;
            ++drawn;
            return isWorking;
        };

        m_VisibleSlots.clear();
        for (std::size_t slot{ 0 }; slot < m_FakeRoots.size(); ++slot)
        {
            std::uintptr_t renderState{ 0 };
            std::memcpy(&renderState, m_FakeEntries.data() + slot * k_RenderEntryStride + k_EntryRenderStateOffset, sizeof(renderState));
            if (renderState == 0) continue;
            if (camera && !EntryInjectionService::IsInView(*camera, m_FakeRoots[slot], k_GhostCullRadius))
            {
                ++culled;
                continue;
            }
            if (m_IsPaletteShared && !m_FakePalettes[slot].Bytes.empty() && m_SharedPalette == k_NoPalette) continue;
            m_VisibleSlots.push_back(static_cast<std::uint32_t>(slot));
        }

        if (!isInstancing)
        {
            for (const std::uint32_t slot : m_VisibleSlots) drawSlot(slot, InstanceMode::None, {});
        }
        else
        {
            // The groups in the order of their first object. An object with no palette is drawn alone.
            for (auto& [key, group] : m_InstanceGroups) group.clear();
            m_InstanceOrder.clear();
            std::size_t singles{ 0 };
            for (const std::uint32_t slot : m_VisibleSlots)
            {
                if (m_FakePalettes[slot].Bytes.empty())
                {
                    drawSlot(slot, InstanceMode::None, {});
                    ++singles;
                    continue;
                }

                const InstanceGroupKey key{ .DefinitionTag = m_FakeTags[slot], .Team = m_FakeTeams[slot], .Cell = GhostInstancing::MakeCell(m_FakeRoots[slot], cellSize) };
                std::vector<std::uint32_t>& group{ m_InstanceGroups[key] };
                if (group.empty()) m_InstanceOrder.push_back(key);
                group.push_back(slot);
            }

            for (const InstanceGroupKey& key : m_InstanceOrder)
            {
                const std::vector<std::uint32_t>& group{ m_InstanceGroups[key] };
                const InstanceTagState state{ m_GhostInstancing.GetState(key.DefinitionTag) };
                if (group.size() < 2 || state == InstanceTagState::Fails)
                {
                    for (const std::uint32_t slot : group) drawSlot(slot, InstanceMode::None, {});
                    singles += group.size();
                    continue;
                }

                m_InstanceMembers.clear();
                for (const std::uint32_t slot : group) m_InstanceMembers.push_back(InstanceMember{ .Palette = &m_FakePalettes[slot].Bytes, .Root = m_FakeRoots[slot] });

                // The first group of a definition checks it: its first object is drawn while its draws are tried, then the others are drawn one by one.
                if (state == InstanceTagState::Unknown)
                {
                    drawSlot(group.front(), InstanceMode::Probe, m_InstanceMembers);
                    for (std::size_t index{ 1 }; index < group.size(); ++index) drawSlot(group[index], InstanceMode::None, {});
                    singles += group.size();
                    continue;
                }

                drawSlot(group.front(), InstanceMode::Instance, m_InstanceMembers);
                drawn += static_cast<std::uint32_t>(group.size() - 1);
                m_GhostInstancing.CountGroup(group.size());
            }
            m_GhostInstancing.CountSingles(singles);
        }

        if (isTimingGpu) m_GpuMeter.EndPass(m_RenderStore.GetContext());
        WriteValue<float>(scale, engineScale[0]);
        WriteValue<float>(scale + sizeof(float), engineScale[1]);
        m_Status.Microseconds += duration<float, micro>(steady_clock::now() - start).count();
        m_Status.TheaterObjectsDrawn = (std::max)(m_Status.TheaterObjectsDrawn, drawn);
        m_Status.CulledObjects = culled;
        m_Status.LodMeshes = m_GhostLod.GetMeshCount();
        m_Status.LodFailures = m_GhostLod.GetFailureCount();
    }

    auto EntryInjectionService::TakePalette(std::uintptr_t module, std::uint32_t slot, std::int32_t before, const std::uint8_t* entry) -> bool
    {
        FakePalette& palette{ m_FakePalettes[slot] };
        std::uint32_t first{ 0 };
        std::uint32_t second{ 0 };
        std::memcpy(&first, entry + k_EntryPaletteOffset, sizeof(first));
        std::memcpy(&second, entry + k_EntrySecondPaletteOffset, sizeof(second));
        if (first == k_NoPalette && second == k_NoPalette)
        {
            palette = FakePalette{};
            return true;
        }

        // The render state keeps the palettes it reserved in this frame of the engine: the engine reused them and reserved nothing, so the copy taken when they were
        // reserved still holds them.
        const auto after{ ReadValue<std::int32_t>(module + k_PaletteOffsetRva) };
        if (after == before) return !palette.Bytes.empty() && palette.First == first && palette.Second == second;
        if (before < 0 || after < before || static_cast<std::uint32_t>(after - before) > k_MaxSharedPaletteBytes) return false;

        palette.Base = static_cast<std::uint32_t>(before);
        palette.First = first;
        palette.Second = second;
        palette.Bytes.resize(static_cast<std::size_t>(after - before));
        std::memcpy(palette.Bytes.data(), reinterpret_cast<const void*>(module + k_PaletteCacheRva + palette.Base), palette.Bytes.size());
        return true;
    }

    auto EntryInjectionService::ReservePalette(std::uintptr_t module, std::uint32_t bytes) const -> std::uint32_t
    {
        const std::uint32_t aligned{ (bytes + k_PaletteAlignment - 1) & ~(k_PaletteAlignment - 1) };
        const auto offset{ ReadValue<std::int32_t>(module + k_PaletteOffsetRva) };
        if (offset < 0 || static_cast<std::uint32_t>(offset) + aligned + k_PaletteHeadroom > k_PaletteLimit) return k_NoPalette;

        const std::uint32_t slot{ (ReadValue<std::uint32_t>(module + k_PaletteFrameRva) << k_PaletteFrameShift) | static_cast<std::uint32_t>(offset) };
        const std::int32_t next{ offset + static_cast<std::int32_t>(aligned) };
        WriteValue<std::int32_t>(module + k_PaletteOffsetRva, next);
        if (ReadValue<std::int32_t>(module + k_PalettePeakRva) < next) WriteValue<std::int32_t>(module + k_PalettePeakRva, next);
        return slot;
    }

    auto EntryInjectionService::ResolveTheaterModel(std::uint32_t definition) -> TheaterModel&
    {
        const auto [found, isNew]{ m_TheaterModels.try_emplace(definition) };
        TheaterModel& model{ found->second };
        if (!isNew) return model;

        // note: Each definition is resolved once, so the tag lookups of the render thread stay few.
        model.ModeTag = ReadModeTag(m_Sources, definition);
        if (model.ModeTag == 0)
        {
            m_Log.Message("[EntryInjectionService] WARNING: The render model of definition {:08X} did not resolve, its ghost objects are not drawn.", definition);
            return model;
        }

        model.Mode = ReadModeLayout(m_Sources, model.ModeTag);
        if (model.Mode.Status != ModeStatus::Ok)
        {
            m_Log.Message("[EntryInjectionService] WARNING: The render model {:08X} of definition {:08X} did not read (status {}), its ghost objects are not drawn.",
                model.ModeTag, definition, static_cast<std::uint32_t>(model.Mode.Status));
            return model;
        }

        model.State = TheaterModelState::NoTemplate;
        const auto entryTemplate{ std::ranges::find(m_Templates, EntryModelOf(model.ModeTag),
            [](const std::unique_ptr<EntryTemplate>& kept) { return kept->Model; }) };
        if (entryTemplate != m_Templates.end())
        {
            model.Template = entryTemplate->get();
            model.State = TheaterModelState::Ready;
        }

        return model;
    }

    auto EntryInjectionService::CaptureTemplates(std::uintptr_t module, const std::vector<EntryCandidate>& candidates) -> void
    {
        if (m_Templates.size() >= k_MaxEntryTemplates || !m_Sources.Read) return;

        std::vector<std::uint16_t> needed{};
        for (const auto& resolved : m_TheaterModels)
        {
            const TheaterModel& model{ resolved.second };
            const std::uint16_t entryModel{ EntryModelOf(model.ModeTag) };
            if (model.State == TheaterModelState::NoTemplate && std::ranges::find(needed, entryModel) == needed.end()) needed.push_back(entryModel);
        }

        if (needed.empty()) return;

        for (const EntryCandidate& candidate : candidates)
        {
            if (m_Templates.size() >= k_MaxEntryTemplates) return;

            const auto wanted{ std::ranges::find(needed, candidate.Model) };
            if (wanted == needed.end()) continue;

            // The datum of the object of the entry: a copy of every field the engine expects, with the header that finds it.
            const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(candidate.Index) * k_RenderEntryStride };
            auto entryTemplate{ std::make_unique<EntryTemplate>() };
            entryTemplate->Model = candidate.Model;
            entryTemplate->Datum = this->CopyDatum(ReadValue<std::uint32_t>(entry + k_EntryObjectHandleOffset), entryTemplate->DatumHeader);
            if (entryTemplate->Datum.empty()) continue;

            m_Log.Message("[EntryInjectionService] INFO: Template of model {} taken from entry {}: a datum of {} bytes.", candidate.Model, candidate.Index,
                entryTemplate->Datum.size());

            const EntryTemplate& kept{ *m_Templates.emplace_back(std::move(entryTemplate)) };
            needed.erase(wanted);

            for (auto& resolved : m_TheaterModels)
            {
                TheaterModel& model{ resolved.second };
                if (model.State != TheaterModelState::NoTemplate || EntryModelOf(model.ModeTag) != kept.Model) continue;

                model.Template = &kept;
                model.State = TheaterModelState::Ready;
            }

            this->SaveDatum(kept);

            if (needed.empty()) return;
        }
    }

    auto EntryInjectionService::CountGhosts() -> void
    {
        const bool isNewFrame{ m_GhostFrameStore.CopyIfNewer(m_GhostFrame.Version, m_GhostFrame) };
        if (!isNewFrame && m_BuiltGhostVersion == m_GhostFrame.Version && m_BuiltTemplates == m_Templates.size()) return;

        m_BuiltGhostVersion = m_GhostFrame.Version;
        m_BuiltTemplates = m_Templates.size();
        m_TheaterCounts = TheaterCounts{ .Ghosts = static_cast<std::uint32_t>(m_GhostFrame.Ghosts.size()) };

        for (const GhostPose& ghost : m_GhostFrame.Ghosts)
        {
            for (const GhostObject& object : ghost.Objects)
            {
                ++m_TheaterCounts.Objects;
                const TheaterModel& model{ this->ResolveTheaterModel(object.DefinitionTag) };

                if (model.State == TheaterModelState::Unresolved)
                {
                    ++m_TheaterCounts.Unresolved;
                    continue;
                }

                if (model.State != TheaterModelState::NoTemplate) continue;

                ++m_TheaterCounts.WithoutTemplate;
                if (object.IsBiped) ++m_TheaterCounts.BipedsWithoutTemplate;
                const std::uint16_t entryModel{ EntryModelOf(model.ModeTag) };
                if (m_TheaterCounts.Missing.size() < k_MaxListedModels && std::ranges::find(m_TheaterCounts.Missing, entryModel) == m_TheaterCounts.Missing.end())
                {
                    m_TheaterCounts.Missing.push_back(entryModel);
                }
            }
        }
    }

    auto EntryInjectionService::OnPassList(std::uint32_t pass, std::uint32_t flags, PassKind outer) -> void
    {
        const std::uintptr_t module{ m_Module.load() };
        if (module == 0) return;

        const EntryTableReading reading{ this->ReadTables(module) };
        if (reading.PaletteFrame != m_Frame) this->StartFrame(reading.PaletteFrame);

        m_Status.Frame.EntriesUsed = (std::max)(m_Status.Frame.EntriesUsed, reading.EntriesUsed);
        m_Status.Frame.EntriesCapacity = reading.EntriesCapacity;
        m_Status.Frame.ListsUsed = (std::max)(m_Status.Frame.ListsUsed, reading.ListsUsed);
        m_Status.Frame.ListsCapacity = reading.ListsCapacity;
        m_Status.Frame.PaletteOffset = (std::max)(m_Status.Frame.PaletteOffset, reading.PaletteOffset);
        m_Status.Frame.PalettePeak = reading.PalettePeak;
        m_Status.Frame.PaletteFrame = reading.PaletteFrame;

        m_PeakEntriesUsed = (std::max)(m_PeakEntriesUsed, reading.EntriesUsed);
        m_PeakListsUsed = (std::max)(m_PeakListsUsed, reading.ListsUsed);
        m_PeakPaletteOffset = (std::max)(m_PeakPaletteOffset, reading.PaletteOffset);

        // Inside a batch drawn apart the indices are other objects: only the outer depth (the lowest seen) is the scene of the view.
        const auto markDepth{ ReadValue<std::int32_t>(module + k_RenderEntryMarkDepthRva) };
        if (!m_OuterMarkDepth || markDepth < *m_OuterMarkDepth) m_OuterMarkDepth = markDepth;
        const bool isOuter{ markDepth == *m_OuterMarkDepth };
        m_Status.OuterMarkDepth = *m_OuterMarkDepth;

        const std::optional<InjectionPass> injectionPass{ EntryInjectionService::ToInjectionPass(pass) };
        const bool isDrawingGhosts{ m_Store.IsDrawingGhosts() };
        // Turning the ghosts off forgets the fake tables, so a fault of the engine is tried again the next time.
        if (!isDrawingGhosts && (!m_FakeHeaderArray.empty() || m_IsFakeObjectFaulted)) this->ResetFakeObject();

        const bool isWanted{ isDrawingGhosts && injectionPass && m_Store.IsPassEnabled(*injectionPass) && EntryInjectionService::IsWorldPass(outer) };
        if (isWanted && !isOuter) ++m_Status.BatchCalls;

        const bool isDrawing{ isWanted && isOuter };
        const bool isListed{ pass == k_ColorPass && isOuter };
        if (!isListed && !isDrawing) return;

        const std::uint16_t used{ (std::min)(reading.EntriesUsed, reading.EntriesCapacity) };
        std::vector<EntryCandidate> candidates{ this->ScanCandidates(module, used) };

        if (isListed)
        {
            m_Status.VisibleEntries = static_cast<std::uint16_t>(candidates.size());
            m_Status.Candidates.assign(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>((std::min)(candidates.size(), k_MaxEntryCandidates)));
            if (m_Store.TakeEntryLogRequest()) this->LogEntries(module, reading, markDepth);
        }

        if (isDrawing) this->Inject(module, pass, flags, candidates);
    }
}
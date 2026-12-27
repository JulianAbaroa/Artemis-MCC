module;

#include <windows.h>
#include <d3d11.h>

module Engine.Render.DrawCapture.System;
import :InjectionService;
import :GhostGpuMeter;
import :PaletteMap;
import :GhostPaletteSkin;
import :GhostPose;
import :GhostLooks;

import Common.Engine.Type;
import Common.Math.Type;
import Common.Math.System;
import Common.Time.System;
import Engine.Base.Host.Type;
import Engine.Base.Hook.System;
import Engine.Base.Memory.Type;
import Engine.Base.Puppet.Type;
import Engine.Render.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::System::GhostVertexDump;
    using Engine::Render::DrawCapture::Type::EntryCandidate;
    using Engine::Render::DrawCapture::Type::GhostVertexPart;
    using Engine::Render::DrawCapture::Type::EntryTemplate;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::GhostGpuTimings;
    using Engine::Render::DrawCapture::Type::GhostInstanceCounts;
    using Engine::Render::DrawCapture::Type::GhostMapMiss;
    using Engine::Render::DrawCapture::Type::GhostLodCounts;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostPlanGroup;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::GhostSkinEntry;
    using Engine::Render::DrawCapture::Type::GhostSkinLayout;
    using Engine::Render::DrawCapture::Type::GhostSlotState;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceMember;
    using Engine::Render::DrawCapture::Type::InstanceMode;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::GhostLodMeshNote;
    using Engine::Render::DrawCapture::Type::ActorFrame;
    using Engine::Render::DrawCapture::Type::ActorClipRequest;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::PropPlace;
    using Engine::Render::DrawCapture::Type::PropPlacement;
    using Engine::Render::DrawCapture::Type::PropRequest;
    using Engine::Render::DrawCapture::Type::PropStatus;
    using Engine::Render::DrawCapture::Type::PropTally;
    using Engine::Render::DrawCapture::Type::ActorStatus;
    using Engine::Render::DrawCapture::Type::GhostLook;
    using Engine::Render::DrawCapture::Type::GhostSource;
    using Engine::Render::DrawCapture::Type::GhostLookRequest;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::LooseObject;
    using Engine::Render::DrawCapture::Type::ReadMemoryFunction;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::PoseKind;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;

    using Engine::Render::DrawCapture::Type::ModeLayout;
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
    using Engine::Render::DrawCapture::Type::BlockColorExample;
    using Engine::Render::DrawCapture::Type::BlockColorFormat;
    using Engine::Render::DrawCapture::Type::BlockColorReport;
    using Engine::Render::DrawCapture::Type::BlockColors;
    using Engine::Render::DrawCapture::Type::BlockOwner;
    using Engine::Render::DrawCapture::Type::PreparedBlock;
    using Engine::Render::DrawCapture::Type::RenderModelFunction;
    using Engine::Render::Type::PresentTimes;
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
    using Engine::Render::DrawCapture::Type::k_NoTableIndex;
    using Engine::Render::DrawCapture::Type::k_CrateKind;
    using Engine::Render::DrawCapture::Type::k_DefinitionCenterOffset;
    using Engine::Render::DrawCapture::Type::k_DefinitionRadiusOffset;
    using Engine::Render::DrawCapture::Type::k_UnitKindMask;
    using Engine::Render::DrawCapture::Type::k_TeamColors;
    using Engine::Render::DrawCapture::Type::TeamColor;
    using Engine::Render::DrawCapture::Type::DatumSource;
    using Engine::Render::DrawCapture::Type::ObjectHeader;
    using Engine::Render::DrawCapture::Type::ObjectSphere;
    using Engine::Render::DrawCapture::Type::SavedDatum;
    using Engine::Render::DrawCapture::Type::k_LookExtension;
    using Engine::Render::DrawCapture::Type::k_LookFolder;
    using Engine::Render::DrawCapture::Type::k_MaxLookBytes;
    using Engine::Render::DrawCapture::Type::k_MaxLooks;
    using Engine::Render::DrawCapture::Type::k_NoLook;
    using Engine::Render::DrawCapture::Type::k_SavedDatumFile;
    using Engine::Render::DrawCapture::Type::k_CapturesFolder;
    using Engine::Render::DrawCapture::Type::k_VertexDumpPrefix;
    using Engine::Render::DrawCapture::Type::k_SavedDatumMagic;
    using Engine::Render::DrawCapture::Type::k_SavedDatumVersion;
    using Common::Engine::Type::k_NoHandle;
    using Engine::Render::DrawCapture::Type::k_ChangeColorBytes;
    using Engine::Render::DrawCapture::Type::k_ChangeColorTolerance;
    using Engine::Render::DrawCapture::Type::k_PrepareEntryRva;
    using Engine::Render::DrawCapture::Type::k_ThreadContextPoolMapOffset;
    using Engine::Render::DrawCapture::Type::k_ThreadContextRegionOffset;
    using Engine::Render::DrawCapture::Type::k_MaxBlockColorExamples;
    using Engine::Render::DrawCapture::Type::k_MaxBlockColors;
    using Engine::Render::DrawCapture::Type::k_RenderStateChangeColorCountOffset;
    using Engine::Render::DrawCapture::Type::k_RenderStateChangeColorsOffset;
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
    using Blam::Layout::Pose::Type::PoseAppearance;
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
    using Engine::Render::DrawCapture::Type::k_LooseLookFrames;
    using Engine::Render::DrawCapture::Type::k_LooseDatumFile;
    using Engine::Render::DrawCapture::Type::k_MaxEntryTemplates;
    using Engine::Render::DrawCapture::Type::k_MaxSavedDatums;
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
    using Engine::Render::DrawCapture::Type::k_SkinArmsPerFrame;
    using Engine::Render::DrawCapture::Type::k_SkinChecksPerDefinition;
    using Engine::Render::DrawCapture::Type::k_MaxSkinLayouts;
    using Engine::Render::DrawCapture::Type::k_NoSkinLayout;
    using Engine::Render::DrawCapture::Type::k_SkinRetryFrames;
    using Engine::Render::DrawCapture::Type::k_PaletteOffsetRva;
    using Engine::Render::DrawCapture::Type::k_PalettePeakRva;
    using Engine::Render::DrawCapture::Type::k_PalettePriorityLimit;
    using Engine::Render::DrawCapture::Type::k_PaletteTranslationFloats;
    using Engine::Render::DrawCapture::Type::k_RenderEntryCapacityRva;
    using Engine::Render::DrawCapture::Type::k_RenderEntryMarkDepthRva;
    using Engine::Render::DrawCapture::Type::k_RenderEntryStride;
    using Engine::Render::DrawCapture::Type::k_RenderEntryTableRva;
    using Engine::Render::DrawCapture::Type::k_RenderEntryUsedRva;
    using Engine::Render::DrawCapture::Type::k_LightJump;
    using Engine::Render::DrawCapture::Type::k_MaxLightResets;
    using Engine::Render::DrawCapture::Type::k_MaxOwnLightObjects;
    using Engine::Render::DrawCapture::Type::k_LightVelocity;
    using Engine::Render::DrawCapture::Type::k_RenderStateSampledOffset;
    using Engine::Render::DrawCapture::Type::k_RenderStateScaleOffset;
    using Engine::Render::DrawCapture::Type::k_RestingFlag;
    using Engine::Render::DrawCapture::Type::k_RenderStateMaterialObjectOffset;
    using Engine::Render::DrawCapture::Type::k_VisibleListCapacityRva;
    using Engine::Render::DrawCapture::Type::k_VisibleListUsedRva;

    // Bits of m_SlotHalfRate: the ghost of the object is far, and it is its turn to be prepared.
    constexpr std::uint8_t k_SlotFar{ 1 };
    constexpr std::uint8_t k_SlotTurn{ 2 };

    // The distance 0x24A588 is given: a negative one makes it measure the distance of the object to the LOD camera (0x24B2F4), which picks the LOD and
    // whether the object is visible (0x24B84C). It is read from xmm1, so the parameter must be a float.
    constexpr float k_ComputeDistance{ -1.0f };

    // Returns the key of a ghost object. The object has nodes.
    // The palettes built from nodes in one frame from which they are built in threads (fewer are not worth the cost of starting them).
    constexpr std::size_t k_ParallelPalettes{ 256 };

    auto MakeSlotKey(const GhostObject& object) -> PreparedSlotKey
    {
        const std::array<float, 3>& root{ object.Nodes.front().Translation };
        return PreparedSlotKey{ .DefinitionTag = object.DefinitionTag, .Team = object.Team, .Root = Vec3{ .X = root[0], .Y = root[1], .Z = root[2] },
            .Look = Engine::Render::DrawCapture::System::LookKeyOf(object) };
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

    // return: The bounding sphere the definition of an object says, at its first node and with no radius when it does not read.
    auto ReadSphere(const TargetSources& sources, std::uint32_t definition) -> ObjectSphere
    {
        const std::uintptr_t address{ sources.ResolveTag && sources.Read ? sources.ResolveTag(definition) : 0 };
        ObjectSphere sphere{};
        if (address == 0 || !sources.Read(address + k_DefinitionRadiusOffset, &sphere.Radius, sizeof(sphere.Radius)) ||
            !sources.Read(address + k_DefinitionCenterOffset, &sphere.Center, sizeof(sphere.Center)) || !std::isfinite(sphere.Radius) ||
            !Common::Math::System::IsFinite(sphere.Center)) return ObjectSphere{};

        return sphere;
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

    // return: The channels of a color of a block, 0 to 1.
    auto UnpackColor(std::uint32_t color) -> std::array<float, 3>
    {
        return { static_cast<float>(color >> 16 & 0xFF) / 255.0f, static_cast<float>(color >> 8 & 0xFF) / 255.0f, static_cast<float>(color & 0xFF) / 255.0f };
    }

    // return: The count and the four colors, also the ones past the count: a new block is compared by all of them.
    auto FormatBlockColors(const BlockColors& colors) -> std::string
    {
        std::string text{ std::format("{} colors", colors.Count) };
        for (const std::uint32_t color : colors.Colors) text += std::format(" {:08X}", color);
        return text;
    }

    // return: The median (the upper one of an even count) and the largest of the values, both 0 when empty.
    template <typename T>
    auto MedianAndWorst(std::vector<T> values) -> std::pair<T, T>
    {
        if (values.empty()) return {};

        const auto middle{ values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2) };
        std::ranges::nth_element(values, middle);
        return { *middle, (std::ranges::max)(values) };
    }

    // return: The counts of the levels from first on as "<level> <count>" joined by commas, with prefix before each level (for the lines of the own LOD).
    auto JoinLevels(std::span<const std::uint64_t> counts, std::size_t first, std::string_view prefix) -> std::string
    {
        std::string text{};
        for (std::size_t level{ first }; level < counts.size(); ++level)
        {
            text += std::format("{}{}{} {}", text.empty() ? "" : ", ", prefix, level, counts[level]);
        }

        return text;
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
        if (pass == k_AlbedoPass) return InjectionPass::Albedo;
        if (pass == k_ColorPass) return InjectionPass::Color;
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

    auto EntryInjectionService::SetNodeNameSource(ResolveNameFunction source) -> void
    {
        m_ResolveNodeName = std::move(source);
    }

    auto EntryInjectionService::SetClipPlayer(PlayClipFunction play) -> void
    {
        m_PlayClip = std::move(play);
    }

    auto EntryInjectionService::SetPropPlacer(PlacePropFunction place) -> void
    {
        m_PlaceProp = std::move(place);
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
            if (m_GhostInstancing.HasVertexParts()) this->WriteVertexDump();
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

        this->SettleLooks();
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
            m_TimingSum.UnseenObjects += static_cast<float>(m_Status.UnseenObjects);
            m_TimingSum.EngineCalls += static_cast<float>(m_Status.EngineCalls);
            m_TimingSum.NodePalettes += static_cast<float>(m_Status.NodePalettes);
            m_TimingSum.NodeMilliseconds += m_Status.NodeMicroseconds / 1000.0f;

            // The last Present falls inside the interval timed here (between two frame starts).
            const PresentTimes present{ m_RenderStore.GetPresentTimes() };
            m_TimingSum.PresentMilliseconds += present.PresentMicroseconds / 1000.0f;
            m_TimingSum.ArtemisPresentMilliseconds += present.ArtemisMicroseconds / 1000.0f;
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

        m_Log.Message("[EntryInjectionService] INFO: Timings per frame over {} frames: frame {:.2f} ms, {:.0f} ghosts with {:.0f} objects built and {:.0f} far parts left out, {:.0f} far objects reused, {:.0f} out of view left unbuilt, datums "
            "{:.2f} ms, engine preparation {:.2f} ms, draw {:.2f} ms in {:.0f} model renders, {:.0f} objects prepared by the engine, {:.0f} palettes built from nodes in {:.2f} ms, "
            "ghosts from the camera nearest {:.1f} median {:.1f} farthest {:.1f} wu, Present {:.2f} ms, Artemis at Present {:.2f} ms.",
            m_Averages.Frames, m_Averages.FrameMilliseconds, m_Averages.Ghosts, m_Averages.BuiltObjects, m_Averages.DroppedObjects, m_Averages.ReusedObjects, m_Averages.UnseenObjects,
            m_Averages.DatumMilliseconds, m_Averages.EngineMilliseconds, m_Averages.DrawMilliseconds, m_Averages.ModelCalls, m_Averages.EngineCalls, m_Averages.NodePalettes,
            m_Averages.NodeMilliseconds, m_Averages.NearestGhost, m_Averages.MedianGhost, m_Averages.FarthestGhost, m_Averages.PresentMilliseconds,
            m_Averages.ArtemisPresentMilliseconds);
        this->LogPlanDifference();
        this->LogGhostLod();
        this->LogGhostInstancing();
        this->LogGhostSkins();
        this->LogGhostPrepare();
        this->LogBlockColors();

        const GhostGpuTimings gpu{ m_GpuMeter.TakeTimings() };
        if (gpu.Frames == 0)
        {
            m_Log.Message("[EntryInjectionService] INFO: GPU of the ghosts: no frame answered in this window ({} discarded{}).", gpu.Discarded,
                this->IsRenderThread() ? "" : ", not on the thread of Present");
            return;
        }

        const auto pass{ [&gpu](InjectionPass kind)
        {
            const auto& p{ gpu.Passes[GhostGpuMeter::ToPassIndex(kind)] };
            return std::format("{:.3f} ms {:.0f} vertices {:.0f} triangles {:.0f} vs {:.0f} ps", p.Milliseconds, p.Vertices, p.Primitives, p.VertexShaderRuns,
                p.PixelShaderRuns);
        } };
        m_Log.Message("[EntryInjectionService] INFO: GPU of the ghosts per frame over {} frames ({} discarded): frame {:.2f} ms, albedo {}, color {}; prepare over {} frames "
            "(palettes {}): palette copy {:.3f} ms, skin {:.3f} ms over {} frames, rows {:.3f} ms.", gpu.Frames, gpu.Discarded, gpu.FrameMilliseconds, pass(InjectionPass::Albedo),
            pass(InjectionPass::Color), gpu.PrepareFrames, m_Store.IsCopyingGhostPalettes() ? "copied to video memory" : "read from the cpu buffer", gpu.PaletteCopyMilliseconds,
            gpu.SkinMilliseconds, gpu.SkinFrames, gpu.RowsMilliseconds);
    }

    auto EntryInjectionService::LogGhostLod() -> void
    {
        if (!this->IsRenderThread()) return;

        const GhostLodCounts counts{ m_GhostLod.TakeCounts() };
        m_Log.Message("[EntryInjectionService] INFO: Own LOD of the ghosts in this window: draws asked at level {}; drawn simplified at level {}; instanced "
            "draws drawn simplified at level {}; {} meshes kept, {} not simplified.", JoinLevels(counts.Asked, 0, ""), JoinLevels(counts.Swapped, 1, ""),
            JoinLevels(counts.Instanced, 1, ""), counts.Meshes, counts.Failures);

        for (const GhostLodMeshNote& note : m_GhostLod.TakeNotes())
        {
            if (!note.Note.empty())
            {
                m_Log.Message("[EntryInjectionService] WARNING: Own LOD mesh not simplified ({} triangles, {} vertices): {}.", note.Triangles, note.Vertices,
                    note.Note);
                continue;
            }

            std::string levels{};
            for (std::size_t level{ 0 }; level < k_GhostLodLevels; ++level)
            {
                levels += std::format("{}level {} {} (error {:.4f})", levels.empty() ? "" : ", ", level + 1, note.LevelTriangles[level], note.LevelErrors[level]);
            }

            m_Log.Message("[EntryInjectionService] INFO: Own LOD mesh of {} triangles over {} vertices of size {:.4f}: {}, made in {:.2f} ms.", note.Triangles,
                note.Vertices, note.Scale, levels, note.Milliseconds);
        }
    }

    auto EntryInjectionService::LogGhostInstancing() -> void
    {
        if (!this->IsRenderThread()) return;

        const GhostInstanceCounts counts{ m_GhostInstancing.TakeCounts() };
        const auto uploadFrames{ static_cast<double>((std::max<std::uint64_t>)(counts.UploadFrames, 1)) };
        std::string fallbacks{};
        for (std::size_t reason{ 1 }; reason < counts.Fallbacks.size(); ++reason)
        {
            if (counts.Fallbacks[reason] == 0) continue;
            fallbacks += std::format("{}{} x {}", fallbacks.empty() ? "" : "; ", GhostInstancing::DescribeFallback(static_cast<InstanceFallback>(reason)), counts.Fallbacks[reason]);
        }

        m_Log.Message("[EntryInjectionService] INFO: Instanced ghosts in this window: {} groups drawn as one ({}) with {} objects, {} objects drawn one by one; {} draws "
            "of first objects, {} made instanced in {} batches that drew {} objects, {} palette rows copied from the first object, {:.1f} MB of palettes uploaded once per frame ({} objects, {:.3f} ms of cpu per frame over {} frames: offsets {:.3f}, copy {:.3f}, map and unmap {:.3f}), "
            "{:.0f} jobs and {:.1f} MB of rows built on the gpu per frame ({} rows in the window) in {} dispatches ({:.3f} ms of cpu per frame to list and launch them, {} jobs left out, {} map uploads, {} map resets), "
            "{} draws served by the list, map cache {} hits {} misses; "
            "definitions instanced {}, drawn one by one {}; {} shader variants, {} refused; {} game shaders kept, {} not kept, CreateVertexShader {}; draws "
            "drawn alone or rows built on the cpu: {}.", counts.Groups, JoinLevels(counts.GroupsByLevel, 0, "G"), counts.GroupObjects, counts.SingleObjects, counts.TemplateDraws, counts.InstancedDraws, counts.Batches,
            counts.InstancesDrawn, counts.LeadRows, static_cast<double>(counts.UploadedBytes) / (1024.0 * 1024.0), counts.UploadedObjects,
            counts.UploadMilliseconds / uploadFrames, counts.UploadFrames, counts.UploadOffsetMilliseconds / uploadFrames, counts.UploadCopyMilliseconds / uploadFrames,
            counts.UploadMapMilliseconds / uploadFrames,
            static_cast<double>(counts.FrameJobs) / uploadFrames, static_cast<double>(counts.FrameFloat4s) * 16.0 / (1024.0 * 1024.0) / uploadFrames, counts.RowsBuilt, counts.Dispatches,
            counts.JobMilliseconds / uploadFrames, counts.JobsDropped, counts.MapUploads, counts.MapResets, counts.ServedDraws, counts.MapHits, counts.MapMisses, counts.TagsWorking, counts.TagsFailing,
            counts.Variants, counts.VariantsRefused, counts.ShadersKept, counts.ShadersDropped, counts.IsShaderHooked ? "hooked" : "not hooked",
            fallbacks.empty() ? "none" : fallbacks);

        const auto missed{ [&counts](GhostMapMiss reason) { return counts.MapMissReasons[static_cast<std::size_t>(reason)]; } };
        m_Log.Message("[EntryInjectionService] INFO: Instanced ghosts, map misses: new key {}, other size {}, found row moved {}, row in no palette changed {} (zeros to data {}, data to zeros {}, "
            "data to other data {}), bytes after the rows changed {}; {} full checks, {} of them failed after the samples passed; draws of first objects: {} (definition, index) slots, "
            "{} geometries, {} slots with more than one geometry; maps kept: {} by key, {} different data, {} (definition, index) slots, the most data of one slot {}, {} slots with more than one.",
            missed(GhostMapMiss::NewKey), missed(GhostMapMiss::Size), missed(GhostMapMiss::FoundRowMoved), missed(GhostMapMiss::FixedRowChanged), counts.FixedChanges[0],
            counts.FixedChanges[1], counts.FixedChanges[2], missed(GhostMapMiss::TailChanged), counts.MapFullChecks, counts.MapSamplesMissed, counts.DrawIndexSlots,
            counts.DrawGeometries, counts.DrawIndexesWithSeveralGeometries, counts.MapEntries, counts.MapDataKinds, counts.MapIndexSlots, counts.MapMostPerIndex,
            counts.MapIndexesWithSeveral);

        for (const std::string& note : m_GhostInstancing.TakeNotes()) m_Log.Message("[EntryInjectionService] INFO: Instanced ghosts, {}.", note);
        for (const std::string& warning : m_GhostInstancing.TakeWarnings()) m_Log.Message("[EntryInjectionService] WARNING: Instanced ghosts, {}.", warning);
        for (const std::string& line : GhostInstancing::DescribeSources(m_GhostInstancing.TakeSources())) m_Log.Message("[EntryInjectionService] INFO: {}.", line);
        for (const std::string& line : GhostInstancing::DescribeParts(m_GhostInstancing.TakeParts(), counts.UploadFrames)) m_Log.Message("[EntryInjectionService] INFO: {}.", line);
    }

    auto EntryInjectionService::LogGhostPrepare() -> void
    {
        for (const auto& [definition, report] : m_PrepareReports)
        {
            m_Log.Message("[EntryInjectionService] INFO: Ghost objects of definition {:08X} in this window: {} prepared by the engine ({} built, {} not visible, {} refused, {} waiting for the "
                "object messaging queue), {} palettes built from nodes in {} groups; groups left to the engine: {} with no valid layout, {} with a first object that has no entry, {} with a "
                "second palette, {} whose palette does not fit the layout ({} objects prepared by the engine for it), {} with a first object chosen among those that hold a block; {} groups hidden with their first object ({} objects not prepared).",
                definition, report.Prepared, report.Built, report.Hidden, report.Refused, report.Waiting, report.NodePalettes, report.NodeGroups, report.NoLayout, report.NoEntry,
                report.SecondPalette, report.NoFit, report.DemotedObjects, report.LeadsChanged, report.HiddenGroups, report.HiddenObjects);
        }
        m_PrepareReports.clear();
    }

    auto EntryInjectionService::LogBlockColors() -> void
    {
        const BlockColorReport report{ std::exchange(m_ColorReport, BlockColorReport{}) };
        if (report.WrongPerFrame.empty()) return;

        std::string examples{};
        for (const BlockColorExample& example : report.Examples)
        {
            examples += std::format("{}[slot {}, colors taken from definition {:08X} team {}, now definition {:08X} team {}, colors of {}]", examples.empty() ? "" : " ", example.Slot,
                example.Before.DefinitionTag, example.Before.Team, example.Now.DefinitionTag, example.Now.Team,
                example.ColorTeam ? std::format("team {}", *example.ColorTeam) : std::string{ "no measured team" });
        }

        const auto [wrongMedian, wrongWorst]{ MedianAndWorst(report.WrongPerFrame) };
        const auto [timeMedian, timeWorst]{ MedianAndWorst(report.MicrosecondsPerFrame) };
        const std::string colors{ m_BlockColorFormat == BlockColorFormat::Confirmed
            ? std::format("{} of them with change colors of another object ({} the color of another team, {} corrected), {} groups drawn as one, {} of them from an object with the colors of another ({} objects)",
                report.Wrong, report.WrongTeam, report.Corrected, report.Groups, report.WrongGroups, report.WrongGroupObjects)
            : std::string{ "colors not read (format not confirmed)" } };
        m_Log.Message("[EntryInjectionService] INFO: Render state of the ghosts in this window over {} frames: {} times a slot with a block passed to another kind of object ({} another "
            "definition, {} another team); {} objects prepared with a block taken before, {} of them taken by another kind; {}; blocks with colors of another object per frame: median {}, "
            "worst {}, time of the check with the correction {} per frame: median {:.1f} us, worst {:.1f} us; first examples: {}.", report.WrongPerFrame.size(), report.SlotsChanged, report.DefinitionsChanged,
            report.TeamsChanged, report.OldBlocks, report.OtherOwners, colors, wrongMedian, wrongWorst,
            m_Store.IsCorrectingBlockColors() ? "on" : "off", timeMedian, timeWorst, examples.empty() ? "none" : examples);
    }

    auto EntryInjectionService::LogGhostSkins() -> void
    {
        for (const auto& [definition, report] : m_SkinReports)
        {
            m_Log.Message("[EntryInjectionService] INFO: Own palettes of the ghost objects in this window: definition {:08X}: {} of {} matrices matched to nodes, max error {:.2e} (rotation) "
                "{:.2e} wu (position), layout {}, {} objects checked, {} layouts armed again.", definition, report.Matched, report.Matrices, report.RotationError, report.PositionError,
                report.IsValid ? std::format("ok{}", EntryInjectionService::FormatAmbiguity(report)) : std::format("invalid ({})", report.Reason), report.Objects, report.Rebuilds);

            // GR7: the headers the definition kept in this window, which groups were built from each and how many were refused for a full list.
            const auto found{ m_TheaterModels.find(definition) };
            if (found == m_TheaterModels.end()) continue;

            TheaterModel& model{ found->second };
            const auto valid{ std::ranges::count_if(model.Skins, [](const GhostSkinEntry& entry) { return entry.Layout.IsValid; }) };
            m_Log.Message("[EntryInjectionService] INFO: Own palette headers of definition {:08X} in this window: {} layouts ({} valid, {} deducing){}: {}; {} groups refused for a full list.",
                definition, model.Skins.size(), valid, std::ranges::count_if(model.Skins, [](const GhostSkinEntry& entry) { return !entry.Layout.Pending.empty(); }),
                model.Skins.size() >= k_MaxSkinLayouts ? ", layouts full" : "", DescribeSkinLayouts(model.Skins), model.SkinsRefused);
            for (GhostSkinEntry& entry : model.Skins) entry.Groups = 0;
            model.SkinsRefused = 0;
        }
        m_SkinReports.clear();
    }

    auto EntryInjectionService::FormatAmbiguity(const GhostSkinReport& report) -> std::string
    {
        std::string text{};
        if (report.ByPoses == 1) text = std::format("matrix {} resolved by {} poses", report.PoseMatrix, report.Poses);
        else if (report.ByPoses > 1) text = std::format("{} matrices resolved by {} poses, the first {}", report.ByPoses, report.Poses, report.PoseMatrix);

        if (report.EqualNodes > 0) text += std::format("{}{} matrices with equal nodes, first taken", text.empty() ? "" : ", ", report.EqualNodes);
        return text.empty() ? std::string{} : std::format(" ({})", text);
    }

    auto EntryInjectionService::ArmSkins() -> void
    {
        const bool isLogging{ m_Store.IsLoggingTimings() };
        std::vector<std::pair<std::uint32_t, std::uint32_t>> armed{};
        for (const GhostPlanGroup& group : m_FramePlan.Groups)
        {
            if (group.Slots.empty()) continue;

            // The first object of the group, when the engine prepared it in this frame and kept its palette (an object that is reused, not visible, refused or waiting
            // holds the palette of an earlier pose, which is the one of no node of the pose of now).
            const std::uint32_t slot{ group.Slots.front() };
            if (slot >= m_FakeObjects.size() || slot >= m_FakePalettes.size() || slot >= m_IsKept.size() || m_IsKept[slot] == 0) continue;

            const GhostObject& object{ *m_FakeObjects[slot] };
            const FakePalette& palette{ m_FakePalettes[slot] };
            const std::uint32_t offset{ (palette.First & k_PaletteIndexMask) - palette.Base };
            if (palette.First == k_NoPalette || (palette.First & k_PaletteIndexMask) < palette.Base || offset >= palette.Bytes.size()) continue;

            TheaterModel& model{ this->ResolveTheaterModel(object.DefinitionTag) };
            const std::span<const std::uint8_t> bytes{ std::span<const std::uint8_t>{ palette.Bytes }.subspan(offset) };
            const auto found{ m_SkinReports.find(object.DefinitionTag) };
            const bool isChecking{ isLogging && (found == m_SkinReports.end() || found->second.Objects < k_SkinChecksPerDefinition) };

            // GR7: each header of the palette has its own layout. The one of this object's header that is not valid is deduced from it, or refined with its pose
            // when only some matrices are still ambiguous. A header with no layout gets a new one while the list is not full, and a valid layout is never replaced.
            std::size_t index{ FindSkinHeader(model.Skins, bytes) };
            const bool isNew{ index == k_NoSkinLayout };
            if (isNew && model.Skins.size() >= k_MaxSkinLayouts)
            {
                ++model.SkinsRefused;
                continue;
            }

            const bool isArming{ isNew || (!model.Skins[index].Layout.IsValid && (!model.Skins[index].Layout.Pending.empty() || m_Frame >= model.Skins[index].RetryFrame)) };
            if (!isChecking && !isArming) continue;

            const auto count{ std::ranges::find(armed, object.DefinitionTag, &std::pair<std::uint32_t, std::uint32_t>::first) };
            if (count != armed.end() && count->second >= k_SkinArmsPerFrame) continue;

            if (count == armed.end()) armed.emplace_back(object.DefinitionTag, 1u);
            else ++count->second;

            if (isNew)
            {
                model.Skins.emplace_back();
                index = model.Skins.size() - 1;
            }

            GhostSkinEntry& entry{ model.Skins[index] };
            GhostSkinReport scratch{};
            CheckGhostSkin(entry.Layout, model.Mode, object.Nodes, bytes, isChecking ? m_SkinReports[object.DefinitionTag] : scratch);
            // note: A deduction that failed before it read the header has no header to find it by, so it is not kept and the next object tries again.
            if (isNew && entry.Layout.Header.empty()) model.Skins.pop_back();
            else if (!entry.Layout.IsValid && entry.Layout.Pending.empty()) entry.RetryFrame = m_Frame + k_SkinRetryFrames;
        }
    }

    auto EntryInjectionService::LogPlanDifference() -> void
    {
        const GhostPlanDifference& difference{ m_PlanDifference };
        m_IsPlanCompared = false;
        if (difference.Frames == 0) return;

        m_Log.Message("[EntryInjectionService] INFO: List of the frame decided before the engine preparation, compared with the camera read after it in {} frames: of {} objects, {} "
            "would change if they are seen, {} their level and {} their group.", difference.Frames, difference.Objects, difference.Visible, difference.Level, difference.Group);
        m_PlanDifference = GhostPlanDifference{};
    }

    auto EntryInjectionService::FormatSettings() const -> std::string
    {
        const auto onOff{ [](bool isOn)
        {
            return isOn ? "on" : "off";
        } };
        const FarPartLimits limits{ m_Store.GetFarPartLimits() };
        const GhostLodLimits lod{ m_Store.GetGhostLodLimits() };
        std::string lodLevels{};
        for (std::size_t level{ 1 }; level <= k_GhostLodLevels; ++level)
        {
            lodLevels += std::format("{}{:.0f}", lodLevels.empty() ? "" : ", ", GhostLod::GetLevelDistance(level, lod));
        }

        return std::format("far parts {} (other {:.0f}, ability {:.0f}, unequipped {:.0f}, equipped {:.0f} wu), half rate {} beyond {:.0f} wu, own LOD {} "
            "(at most {:.1f} px, levels from {} wu), instancing {} (cells of {:.0f} wu), one bone {}, out of view unbuilt {}, palette copy {}, palettes from nodes on the gpu {}, block colors corrected {}{}", onOff(m_Store.IsDroppingFarParts()), limits.OtherChild,
            limits.ArmorAbility, limits.UnequippedWeapon, limits.EquippedWeapon, onOff(m_Store.IsHalvingFarGhosts()), m_Store.GetHalfRateDistance(),
            onOff(m_Store.IsUsingGhostLod()), lod.MaxPixels, lodLevels, onOff(m_Store.IsInstancing()), m_Store.GetInstanceCellSize(),
            onOff(m_Store.IsOneBoneSkinning()), onOff(m_Store.IsSkippingUnseenGhosts()), onOff(m_Store.IsCopyingGhostPalettes()),
            onOff(m_Store.IsSkinningGhostPalettes()), onOff(m_Store.IsCorrectingBlockColors()),
            m_Store.IsCorrectingBlockColors() && m_BlockColorFormat != BlockColorFormat::Confirmed ? " (not written, format not confirmed)" : "");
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
            .ReusedObjects = sum.ReusedObjects / frames, .UnseenObjects = sum.UnseenObjects / frames, .EngineCalls = sum.EngineCalls / frames, .NodePalettes = sum.NodePalettes / frames,
            .NodeMilliseconds = sum.NodeMilliseconds / frames, .PresentMilliseconds = sum.PresentMilliseconds / frames,
            .ArtemisPresentMilliseconds = sum.ArtemisPresentMilliseconds / frames };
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

    auto EntryInjectionService::CanReuseSlot(const PreparedSlotKey& key, const PreparedSlot& kept, std::uint32_t frame, bool isHalving, bool isFar,
        bool isTurn) -> bool
    {
        if (!isHalving || !isFar || isTurn) return false;
        if (!kept.Frame || *kept.Frame + 1 != frame) return false;
        if (kept.Key.DefinitionTag != key.DefinitionTag || kept.Key.Team != key.Team || kept.Key.Look != key.Look) return false;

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
        this->CaptureLooseTemplates();
        this->CaptureWantedBiped();
        this->WriteSavedDatums();

        m_Status.Templates = static_cast<std::uint32_t>(m_Templates.size());
        m_Status.TheaterGhosts = m_TheaterCounts.Ghosts;
        m_Status.TheaterObjects = m_TheaterCounts.Objects;
        m_Status.UnresolvedObjects = m_TheaterCounts.Unresolved;
        m_Status.ObjectsWithoutTemplate = m_TheaterCounts.WithoutTemplate;
        m_Status.BipedsWithoutTemplate = m_TheaterCounts.BipedsWithoutTemplate;
        m_Status.BipedsWithoutDatum = m_TheaterCounts.BipedsWithoutDatum;
        m_Status.Wanted = m_Wanted;
        m_Status.IsWantedReady = m_IsWantedReady;
        m_Status.MissingModels = m_TheaterCounts.Missing;

        if (m_RenderModel.load() == nullptr)
        {
            m_Status.Note = "The model render of the engine was not found (see the log).";
            return;
        }

        if (m_GhostFrame->Ghosts.empty())
        {
            m_Status.Note = "No ghosts: load a theater and show its ghosts, or add actors in the Animator.";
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
        m_LooseObjects.clear();
        m_BlockedLoose.clear();
        m_PlainDatums.clear();
        m_LooseLookFrame.reset();
        m_GhostFrame = std::make_shared<const GhostFrame>();
        m_SourceGhostFrame = m_GhostFrame;
        m_TheaterFrame = m_GhostFrame;
        m_ActorFrame = std::make_shared<const ActorFrame>();
        m_ActorGhosts = m_GhostFrame;
        m_PlacedActors.clear();
        m_PropTallies.clear();
        ++m_ClipMatch;
        m_LastClipTime.reset();
        m_ActorStatus = ActorStatus{};
        m_BuiltActorVersion = 0;
        m_PoseNote.clear();
        m_PoseClockStart.reset();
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
        m_BlockOwners.clear();
        m_IsLightStale.clear();
        m_SlotKinds.clear();
        m_IsWrongColor.clear();
        m_BlockColorFormat = BlockColorFormat::Unknown;
        m_ColorReport = BlockColorReport{};
        m_FakeDatums.clear();
        m_FakeObjects.clear();
        m_FakeObjectFrame.reset();
        m_SkinReports.clear();
        m_FakePalettes.clear();
        m_SharedPalette = k_NoPalette;
        m_FakeEntries.clear();
        m_PreviousEntries.clear();
        m_PreparedSlots.clear();
        m_SlotHalfRate.clear();
        m_FramePlan.IsBuilt = false;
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

        const auto read = [this, &storage](std::string_view name) -> std::vector<SavedDatum>
        {
            const std::filesystem::path file{ std::filesystem::path(storage) / name };
            std::optional<std::vector<SavedDatum>> saved{ EntryInjectionService::ReadDatumFile(file) };
            if (!saved)
            {
                m_Log.Message("[EntryInjectionService] WARNING: The saved datums {} do not read (another version or cut), they are not used.", file.string());
                return {};
            }

            if (!saved->empty()) m_Log.Message("[EntryInjectionService] INFO: {} saved datums read from {}.", saved->size(), file.string());
            return std::move(*saved);
        };

        for (SavedDatum& datum : read(k_SavedDatumFile)) m_SavedDatums.insert_or_assign(datum.ModeTag, std::move(datum));
        for (SavedDatum& datum : read(k_LooseDatumFile)) m_LooseDatums.insert_or_assign(DefinitionOfDatum(datum.Datum), std::move(datum));
    }

    auto EntryInjectionService::ReadDatumFile(const std::filesystem::path& file) -> std::optional<std::vector<SavedDatum>>
    {
        std::error_code error{};
        if (!std::filesystem::exists(file, error)) return std::vector<SavedDatum>{};

        const std::uintmax_t size{ std::filesystem::file_size(file, error) };
        std::vector<std::uint8_t> bytes(error ? 0 : static_cast<std::size_t>(size));
        std::ifstream stream{ file, std::ios::binary };
        if (!stream || !stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) bytes.clear();
        return EntryInjectionService::DecodeSavedDatums(bytes);
    }

    auto EntryInjectionService::ReadSavedNodeCounts(const std::filesystem::path& storage) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> counts{};
        for (const std::string_view name : { k_SavedDatumFile, k_LooseDatumFile })
        {
            const std::optional<std::vector<SavedDatum>> saved{ EntryInjectionService::ReadDatumFile(storage / name) };
            if (saved) counts.append_range(*saved | std::views::transform(&SavedDatum::NodeCount));
        }

        return counts;
    }

    auto EntryInjectionService::SaveDatum(const EntryTemplate& entryTemplate) -> void
    {
        if (entryTemplate.Datum.empty()) return;
        if (!m_IsSavedDatumsLoaded) this->LoadSavedDatums();

        const auto isOfTemplate = [&entryTemplate](const auto& resolved) -> bool
        {
            return resolved.second.Mode.Status == ModeStatus::Ok && EntryModelOf(resolved.second.ModeTag) == entryTemplate.Model;
        };
        const auto model{ std::ranges::find_if(m_TheaterModels, isOfTemplate) };
        if (model == m_TheaterModels.end()) return;
        // note: The one of an object is never read back (FindDatum), and there are too many models for the file.
        if (m_ActorFrame && std::ranges::find(m_ActorFrame->Props, model->first, &PropPlacement::Definition) != m_ActorFrame->Props.end()) return;

        const TheaterModel& resolved{ model->second };
        const bool isLoose{ std::ranges::any_of(m_TheaterModels, [&isOfTemplate](const auto& other) { return other.second.IsLoose && isOfTemplate(other); }) };
        std::unordered_map<std::uint32_t, SavedDatum>& datums{ isLoose ? m_LooseDatums : m_SavedDatums };
        const std::uint32_t key{ isLoose ? DefinitionOfDatum(entryTemplate.Datum) : resolved.ModeTag };
        if (datums.size() >= (isLoose ? k_MaxEntryTemplates : k_MaxSavedDatums) && !datums.contains(key))
        {
            // note: A file with more is not read, and all of it would be lost. One that nothing of this match asks for leaves its place.
            const auto unused{ std::ranges::find_if(datums, [this](const auto& kept) {
                return std::ranges::none_of(m_TheaterModels, [&kept](const auto& other) { return other.second.ModeTag == kept.second.ModeTag; }); }) };
            if (unused == datums.end())
            {
                m_Log.Message("[EntryInjectionService] WARNING: There are {} saved datums, the one of mode {:08X} is not added.", datums.size(), resolved.ModeTag);
                return;
            }

            datums.erase(unused);
        }

        datums.insert_or_assign(key, SavedDatum{ .ModeTag = resolved.ModeTag, .NodeCount = resolved.Mode.NodeCount, .MeshCount = resolved.Mode.MeshCount,
            .Header = entryTemplate.DatumHeader, .Datum = entryTemplate.Datum });
        (isLoose ? m_IsLooseChanged : m_IsSavedChanged) = true;
    }

    auto EntryInjectionService::WriteSavedDatums() -> void
    {
        // note: One that cannot be written waits for the next change, not for the next frame.
        if (std::exchange(m_IsSavedChanged, false)) this->WriteDatumFile(k_SavedDatumFile, m_SavedDatums);
        if (std::exchange(m_IsLooseChanged, false)) this->WriteDatumFile(k_LooseDatumFile, m_LooseDatums);
    }

    auto EntryInjectionService::WriteDatumFile(std::string_view name, const std::unordered_map<std::uint32_t, SavedDatum>& datums) -> bool
    {
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            m_Log.Message("[EntryInjectionService] ERROR: There is no Artemis folder in LOCALAPPDATA, the datums of {} are not saved.", name);
            return false;
        }

        std::vector<SavedDatum> saved{};
        for (const auto& kept : datums) saved.push_back(kept.second);
        const std::vector<std::uint8_t> bytes{ EntryInjectionService::EncodeSavedDatums(saved) };

        const std::filesystem::path file{ std::filesystem::path(storage) / name };
        const std::filesystem::path part{ std::filesystem::path(storage) / std::format("{}.part", name) };
        std::error_code error{};
        std::filesystem::create_directories(file.parent_path(), error);
        std::ofstream stream{ part, std::ios::binary | std::ios::trunc };
        bool isWritten{ !error && stream && stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size())) };
        stream.close();
        isWritten = isWritten && !stream.fail();
        if (isWritten) std::filesystem::rename(part, file, error);
        if (!isWritten || error)
        {
            m_Log.Message("[EntryInjectionService] ERROR: The saved datums file {} could not be written.", file.string());
            return false;
        }

        m_Log.Message("[EntryInjectionService] INFO: {} datums saved in {} ({} bytes).", saved.size(), file.string(), bytes.size());
        return true;
    }

    auto EntryInjectionService::BlockLoose(const GhostObject& object) -> void
    {
        const std::uint32_t definition{ object.DefinitionTag };
        m_BlockedLoose.insert(definition);
        m_Log.Message("[EntryInjectionService] WARNING: The objects of definition {:08X} are not drawn again in this match.", definition);
        // note: The players may be drawn well with the datums of the biped of a body.
        if (object.IsBiped) return;

        if (m_LooseDatums.erase(definition) > 0) m_IsLooseChanged = true;

        const auto model{ m_TheaterModels.find(definition) };
        if (model != m_TheaterModels.end())
        {
            const auto saved{ m_SavedDatums.find(model->second.ModeTag) };
            if (saved != m_SavedDatums.end() && DefinitionOfDatum(saved->second.Datum) == definition)
            {
                m_SavedDatums.erase(saved);
                m_IsSavedChanged = true;
            }

            // The template goes too, with every model that points at it, or a player with an object of the model would fault as well.
            if (const EntryTemplate* bad{ model->second.Template })
            {
                for (auto& resolved : m_TheaterModels)
                {
                    if (resolved.second.Template != bad) continue;

                    resolved.second.Template = nullptr;
                    resolved.second.State = TheaterModelState::NoTemplate;
                }
                std::erase_if(m_Templates, [bad](const std::unique_ptr<EntryTemplate>& kept) { return kept.get() == bad; });
            }
        }
    }

    auto EntryInjectionService::IsBlocked(const GhostObject& object) const -> bool
    {
        return (object.IsLoose || !object.IsBiped) && m_BlockedLoose.contains(object.DefinitionTag);
    }

    auto EntryInjectionService::FindDatum(const GhostObject& object, std::shared_ptr<const GhostLook>& held) const -> DatumSource
    {
        const auto model{ m_TheaterModels.find(object.DefinitionTag) };
        if (model == m_TheaterModels.end() || this->IsBlocked(object)) return DatumSource{};

        const bool hasLook{ object.Look != k_NoLook };
        if (hasLook) held = m_LookStore.Find(object.Look);

        // note: The tag of a mode is another model in another map, so a loose object only takes a datum of its own definition.
        const auto saved{ m_SavedDatums.find(model->second.ModeTag) };
        const auto loose{ m_LooseDatums.find(object.DefinitionTag) };
        const SavedDatum* ofMode{ saved != m_SavedDatums.end() ? &saved->second : nullptr };
        const SavedDatum* ofDefinition{ loose != m_LooseDatums.end() ? &loose->second : nullptr };
        if (object.IsLoose && ofMode != nullptr && DefinitionOfDatum(ofMode->Datum) != object.DefinitionTag) ofMode = nullptr;

        const SavedDatum* first{ object.IsLoose ? ofDefinition : ofMode };
        const SavedDatum* second{ object.IsLoose ? ofMode : ofDefinition };
        return ChooseDatum(model->second, hasLook, held.get(), object.Prop != 0 ? nullptr : first != nullptr && IsDatumOfModel(*first, model->second) ? first : second);
    }

    auto EntryInjectionService::LoadLooks() -> void
    {
        m_IsLooksLoaded = true;
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty()) return;

        const std::filesystem::path folder{ std::filesystem::path(storage) / k_LookFolder };
        std::error_code error{};
        std::vector<std::filesystem::path> files{};
        for (std::filesystem::directory_iterator entry{ folder, error }; !error && entry != std::filesystem::directory_iterator{}; entry.increment(error))
        {
            if (entry->path().extension() == k_LookExtension) files.push_back(entry->path());
        }
        std::ranges::sort(files);
        if (files.size() > k_MaxLooks)
        {
            m_Log.Message("[EntryInjectionService] WARNING: {} looks in {}, only the first {} are read.", files.size(), PathText(folder), k_MaxLooks);
            files.resize(k_MaxLooks);
        }

        for (const std::filesystem::path& file : files)
        {
            const std::uintmax_t size{ std::filesystem::file_size(file, error) };
            if (error || size > k_MaxLookBytes)
            {
                m_Log.Message("[EntryInjectionService] WARNING: The look {} is not there or is too big, it is not used.", PathText(file));
                continue;
            }

            std::ifstream stream{ file, std::ios::binary };
            const std::vector<char> text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
            std::optional<GhostLook> look{ DecodeLook(std::span{ reinterpret_cast<const std::uint8_t*>(text.data()), text.size() }) };
            if (!look)
            {
                m_Log.Message("[EntryInjectionService] WARNING: The look {} does not read (another version or cut), it is not used.", PathText(file));
                continue;
            }
            // note: Of two files with one name the one Artemis wrote is used, so a copy never undoes a later save.
            if (m_LookStore.FindId(look->Name) != k_NoLook && file.filename() != LookFileName(look->Name))
            {
                m_Log.Message("[EntryInjectionService] WARNING: The look {} has the name of another file, it is not used.", PathText(file));
                continue;
            }
            m_LookStore.Set(std::move(*look));
        }

        if (!files.empty()) m_Log.Message("[EntryInjectionService] INFO: {} looks read from {}.", m_LookStore.ListNames().size(), PathText(folder));
    }

    auto EntryInjectionService::SettleLooks() -> void
    {
        // note: This runs inside the pass list of the engine, which must never see an exception of the files.
        try
        {
            if (!m_IsLooksLoaded) this->LoadLooks();

            const std::optional<GhostLookRequest> request{ m_LookStore.TakeSaveRequest() };
            if (!request) return;

            const std::string note{ this->SaveLook(*request) };
            m_LookStore.SetNote(note);
            m_Log.Message("[EntryInjectionService] INFO: Look '{}' of biped {:08X}: {}.", request->Name, request->Biped, note);
        }
        catch (const std::exception& exception)
        {
            m_Log.Message("[EntryInjectionService] ERROR: The looks failed: {}.", exception.what());
            m_LookStore.SetNote("failed, see the log");
        }
    }

    auto EntryInjectionService::SaveLook(const GhostLookRequest& request) -> std::string
    {
        GhostLook look{ .Name = CleanLookName(request.Name) };
        if (look.Name.empty()) return "not saved, it needs a name";
        if (!m_Sources.Read) return "not saved, the memory of the game cannot be read";

        // The game thread can move or write the datum while it is copied: only two equal copies are taken.
        ObjectHeader second{};
        bool isCleaned{ false };
        bool isAgainCleaned{ false };
        look.Datum.Datum = this->CopyDatum(request.Biped, look.Datum.Header, isCleaned);
        const std::vector<std::uint8_t> again{ this->CopyDatum(request.Biped, second, isAgainCleaned) };
        if (look.Datum.Datum.empty() || again.empty()) return "not saved, your Spartan was not found (are you alive?)";
        if (!isCleaned) return "not saved, the objects of the match could not be read, try again";
        if (look.Datum.Header.Bytes != second.Bytes || !IsSameLook(look.Datum.Datum, again)) return "not saved, the Spartan changed while it was copied, try again";

        std::uint32_t definition{ 0 };
        std::memcpy(&definition, look.Datum.Datum.data() + ObjeOffset::k_TagHandle, sizeof(definition));
        look.Datum.ModeTag = ReadModeTag(m_Sources, definition);
        const ModeLayout mode{ ReadModeLayout(m_Sources, look.Datum.ModeTag) };
        if (look.Datum.ModeTag == 0 || mode.Status != ModeStatus::Ok) return "not saved, its render model did not read";

        look.Datum.NodeCount = mode.NodeCount;
        look.Datum.MeshCount = mode.MeshCount;
        if (!IsActorModel(mode)) return "not saved, you are not a Spartan now";
        if (!IsLookDatum(look.Datum)) return "not saved, the object is not a whole Spartan";
        ClearLookOwners(look.Datum.Datum);

        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        const std::vector<std::uint8_t> bytes{ EncodeLook(look) };
        const std::string name{ LookFileName(look.Name) };
        m_LookStore.Set(std::move(look));
        if (storage.empty()) return "kept for this session only, there is no Artemis folder in LOCALAPPDATA";

        const std::filesystem::path folder{ std::filesystem::path(storage) / k_LookFolder };
        std::error_code error{};
        std::filesystem::create_directories(folder, error);
        std::ofstream stream{ folder / name, std::ios::binary | std::ios::trunc };
        stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        stream.close();
        if (error || !stream) return "kept for this session only, its file could not be written";

        return std::format("saved ({} bytes)", bytes.size());
    }

    auto EntryInjectionService::CopyDatum(std::uint32_t handle, ObjectHeader& header, bool& isCleaned) const -> std::vector<std::uint8_t>
    {
        isCleaned = false;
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

        // The game thread can take the object away, or move it, during the copy: then the header is another one and the copy is not whole.
        ObjectHeader after{};
        const auto isSameField = [&header, &after](std::size_t offset, std::size_t bytes) -> bool
        {
            return std::memcmp(header.Bytes.data() + offset, after.Bytes.data() + offset, bytes) == 0;
        };
        if (!m_Sources.Read(data + static_cast<std::uintptr_t>(handle & 0xFFFF) * ObjectConstant::k_EntrySize, after.Bytes.data(), after.Bytes.size()) ||
            !isSameField(k_EntrySaltOffset, sizeof(salt)) || !isSameField(k_EntryDatumSizeOffset, sizeof(size)) || !isSameField(k_EntryAddressOffset, sizeof(address)))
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
        isCleaned = true;
        std::string offsets{};
        for (const std::size_t offset : cleared) offsets += std::format(" {:X}", offset);
        m_Log.Message("[EntryInjectionService] INFO: Datum of object {:08X} ({} bytes) copied, {} handles of live objects cleared at:{}.", handle, size,
            cleared.size(), offsets.empty() ? " none" : offsets);
        return datum;
    }

    auto EntryInjectionService::FindPlain(const GhostObject& object) -> DatumSource
    {
        if (!object.IsLoose || object.IsBiped || !object.Appearance || this->IsBlocked(object)) return DatumSource{};

        const auto sourceOf{ [](const std::optional<SavedDatum>& kept) { return kept ? DatumSource{ .Datum = &kept->Datum, .Header = &kept->Header } : DatumSource{}; } };
        if (const auto kept{ m_PlainDatums.find(object.DefinitionTag) }; kept != m_PlainDatums.end()) return sourceOf(kept->second);

        const auto model{ m_TheaterModels.find(object.DefinitionTag) };
        if (model == m_TheaterModels.end() || model->second.Mode.Status != ModeStatus::Ok) return DatumSource{};

        DatumSource donor{};
        const auto consider{ [&donor](const std::vector<std::uint8_t>& datum, const ObjectHeader& header) {
            const std::uint8_t kind{ header.Bytes[k_EntryKindOffset] };
            const bool isUnit{ kind < 32 && (k_UnitKindMask >> kind & 1u) != 0 };
            if (isUnit || datum.size() < ObjectConstant::k_MinDatumSize) return;

            if (donor.Datum == nullptr || kind == k_CrateKind) donor = DatumSource{ .Datum = &datum, .Header = &header }; } };
        for (const std::unique_ptr<EntryTemplate>& kept : m_Templates) consider(kept->Datum, kept->DatumHeader);
        for (const SavedDatum& kept : m_LooseDatums | std::views::values) consider(kept.Datum, kept.Header);
        for (const SavedDatum& kept : m_SavedDatums | std::views::values) consider(kept.Datum, kept.Header);
        if (donor.Datum == nullptr) return DatumSource{};

        const ModeLayout& mode{ model->second.Mode };
        const PoseAppearance& appearance{ object.Appearance->Value };
        const auto made{ m_PlainDatums.emplace(object.DefinitionTag, MakePlainDatum(*donor.Datum, *donor.Header, object.DefinitionTag, mode,
            ReadSphere(m_Sources, object.DefinitionTag), appearance)).first };
        if (made->second) m_Log.Message("[EntryInjectionService] INFO: No object of definition {:08X} (mode {:08X}, {} nodes) was found, a plain datum of {} bytes is made for it.",
            object.DefinitionTag, model->second.ModeTag, mode.NodeCount, made->second->Datum.size());
        else m_Log.Message("[EntryInjectionService] WARNING: No object of definition {:08X} was found and no plain datum can be made: its model has {} regions and the film gives {} bytes.",
            object.DefinitionTag, mode.RegionCount, appearance.Regions.size());
        return sourceOf(made->second);
    }

    auto EntryInjectionService::DropPlain(const GhostObject& object) -> void
    {
        m_PlainDatums.insert_or_assign(object.DefinitionTag, std::nullopt);
        m_Log.Message("[EntryInjectionService] WARNING: The plain datum of definition {:08X} is not used again in this match, it waits for a real object.", object.DefinitionTag);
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
            m_BlockOwners.assign(k_MaxFakeObjects, BlockOwner{});
            m_IsLightStale.assign(k_MaxFakeObjects, 0);
            m_SlotKinds.assign(k_MaxFakeObjects, BlockOwner{});
            m_IsWrongColor.assign(k_MaxFakeObjects, 0);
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
        std::shared_ptr<const GhostLook> look{};
        DatumSource found{ this->FindDatum(ghost, look) };
        const bool isPlain{ found.Datum == nullptr };
        if (isPlain) found = this->FindPlain(ghost);
        m_IsPlain[slot] = isPlain && found.Datum != nullptr ? 1 : 0;
        if (found.IsLookMissing && m_MissingLooks.insert(ghost.Look).second)
        {
            m_Log.Message("[EntryInjectionService] WARNING: Look {} is gone or is of another model than definition {:08X}, the datum of the model is used.", ghost.Look,
                ghost.DefinitionTag);
        }
        if (found.Datum == nullptr || ghost.Nodes.empty()) return false;

        const std::vector<std::uint8_t>& source{ *found.Datum };
        const std::optional<std::size_t> nodeOffset{ NodeOffsetOf(source, ghost.Nodes.size()) };
        if (!nodeOffset) return false;

        std::vector<std::uint8_t>& copy{ m_FakeDatums[slot] };
        copy = source;
        std::uint8_t* datum{ copy.data() };
        const auto write{ [datum](std::size_t offset, const auto value) { std::memcpy(datum + offset, &value, sizeof(value)); } };
        const std::uint32_t none{ 0xFFFFFFFF };
        write(ObjeOffset::k_NextSiblingHandle, none);
        write(ObjeOffset::k_ChildHandle, none);
        write(ObjeOffset::k_ParentHandle, none);
        // A look can come from another map, where the same model has another definition.
        if (look && found.Datum == &look->Datum.Datum) write(ObjeOffset::k_TagHandle, ghost.DefinitionTag);

        const std::uint8_t kind{ found.Header->Bytes[k_EntryKindOffset] };
        if (kind < 32 && (k_UnitKindMask >> kind & 1u) != 0)
        {
            write(UnitOffset::k_ControllingPlayerHandle, none);
            write(UnitOffset::k_Handle1d0, none);
            write(UnitOffset::k_Unknown984, none);
        }

        const bool isColored{ ghost.Appearance && WriteAppearance(ghost.Appearance->Value, copy) };

        // The team color: each change color of the copy that has the color of a measured team gets the color of the team of the ghost. The ones of a film are its own.
        const auto teamColor{ std::ranges::find(k_TeamColors, ghost.Team, &TeamColor::Team) };
        std::int16_t colorSize{ 0 };
        std::int16_t colorOffset{ 0 };
        std::memcpy(&colorSize, datum + ObjeOffset::k_Block188Size, sizeof(colorSize));
        std::memcpy(&colorOffset, datum + ObjeOffset::k_Block188Offset, sizeof(colorOffset));
        if (!isColored && teamColor != k_TeamColors.end() && colorSize > 0 && colorOffset > 0 && static_cast<std::size_t>(colorOffset) + colorSize <= copy.size())
        {
            for (std::size_t offset{ 0 }; offset + k_ChangeColorBytes <= static_cast<std::size_t>(colorSize); offset += k_ChangeColorBytes)
            {
                std::array<float, 3> color{};
                std::memcpy(color.data(), datum + colorOffset + offset, sizeof(color));
                if (EntryInjectionService::TeamOfColor(color)) std::memcpy(datum + colorOffset + offset, teamColor->Rgb.data(), sizeof(color));
            }
        }

        write(ObjeOffset::k_BoundingCenter, ghost.Nodes.front().Translation);
        if (EntryInjectionService::IsDrawnAlone(ghost))
        {
            // note: The middle of an object can be far from its first node, and the engine hides what its sphere leaves out of the view.
            BoneMatrix node{};
            std::array<float, 3> center{};
            std::memcpy(&node, source.data() + *nodeOffset, sizeof(node));
            std::memcpy(center.data(), source.data() + ObjeOffset::k_BoundingCenter, sizeof(center));
            const Vec3 moved{ MoveWithNode(node, ghost.Nodes.front(), Vec3{ .X = center[0], .Y = center[1], .Z = center[2] }) };
            if (Common::Math::System::IsFinite(moved)) write(ObjeOffset::k_BoundingCenter, moved);
        }
        std::memcpy(datum + *nodeOffset, ghost.Nodes.data(), ghost.Nodes.size() * sizeof(BoneMatrix));
        if (m_GhostFrame->IsFilm) EntryInjectionService::WriteLightMovement(copy);

        const std::uint32_t index{ k_FakeObjectIndex + slot };
        std::uint8_t* header{ m_FakeHeaders.data() + static_cast<std::size_t>(index) * ObjectConstant::k_EntrySize };
        const auto salt{ static_cast<std::uint16_t>(k_FakeObjectSalt) };
        const auto datumSize{ static_cast<std::uint16_t>(copy.size()) };
        const auto datumAddress{ reinterpret_cast<std::uintptr_t>(datum) };
        std::memcpy(header, found.Header->Bytes.data(), ObjectConstant::k_EntrySize);
        std::memcpy(header + k_EntrySaltOffset, &salt, sizeof(salt));
        std::memcpy(header + k_EntryDatumSizeOffset, &datumSize, sizeof(datumSize));
        std::memcpy(header + k_EntryAddressOffset, &datumAddress, sizeof(datumAddress));
        if (m_GhostFrame->IsFilm) ShowDatum(copy, std::span{ header, ObjectConstant::k_EntrySize });
        m_FakeHeaderBits[index / 32] |= 1u << (index % 32);

        const std::array<float, 3>& root{ ghost.Nodes.front().Translation };
        m_FakeRoots[slot] = Vec3{ .X = root[0], .Y = root[1], .Z = root[2] };
        if (found.IsSaved) ++m_SavedDatumUses;
        m_PlainDatumUses += m_IsPlain[slot];
        return true;
    }

    auto EntryInjectionService::PrepareFakeObjects(std::uintptr_t module) -> void
    {
        const steady_clock::time_point start{ steady_clock::now() };
        m_FakeEntryFrame = m_Frame;
        std::swap(m_FakeEntries, m_PreviousEntries);
        m_FakeEntries.clear();
        m_FakeRoots.clear();
        m_SharedPalette = k_NoPalette;
        m_FramePlan.IsBuilt = false;
        m_NodeBuilt.clear();
        m_SkinSources.clear();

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
        m_PlainDatumUses = 0;

        const std::optional<GameCamera> camera{ m_GameCamera.Read() };

        // Every object of every ghost gets a slot of its own in this frame. A far ghost (its biped, or its first object) is prepared in one frame of every two,
        // and its objects are told apart by the bits of m_SlotHalfRate (GL2). The loose objects of a film are all over the map, so none is halved by the place of another.
        const bool isHalving{ m_Store.IsHalvingFarGhosts() };
        const float halfRateDistance{ m_Store.GetHalfRateDistance() };
        std::vector<const GhostObject*> objects{};
        std::vector<float> distances{};
        m_SlotHalfRate.clear();
        for (std::size_t ghostIndex{ 0 }; ghostIndex < m_GhostFrame->Ghosts.size(); ++ghostIndex)
        {
            const GhostPose& ghost{ m_GhostFrame->Ghosts[ghostIndex] };
            std::uint8_t halfRate{ 0 };
            if (camera && !ghost.Objects.empty() && !ghost.Objects.front().IsLoose)
            {
                const auto biped{ std::ranges::find_if(ghost.Objects, &GhostObject::IsBiped) };
                const GhostObject& lead{ biped != ghost.Objects.end() ? *biped : ghost.Objects.front() };
                if (!lead.Nodes.empty())
                {
                    distances.push_back(EntryInjectionService::DistanceToCamera(lead.Nodes.front().Translation, *camera));
                    if (isHalving && EntryInjectionService::IsGhostFar(lead.Nodes.front().Translation, *camera, halfRateDistance))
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
        m_FakeObjects = objects;
        m_FakeObjectFrame = m_GhostFrame;
        m_FakeRoots.resize(objects.size());
        this->CountSlotChanges(objects);
        m_FakeTags.resize(objects.size());
        m_FakeTeams.resize(objects.size());
        m_FakeLooks.resize(objects.size());
        for (std::size_t slot{ 0 }; slot < objects.size(); ++slot)
        {
            m_FakeTags[slot] = objects[slot]->DefinitionTag;
            m_FakeTeams[slot] = objects[slot]->Team;
            m_FakeLooks[slot] = LookKeyOf(*objects[slot]);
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
        // The objects the list of the frame holds (their entry or their palette is made below, or they leave it) and the ones that reuse the entry of the frame before.
        std::vector<std::uint8_t> isEligible(objects.size(), 0);
        std::vector<std::uint8_t> isReused(objects.size(), 0);
        m_NodeBuilt.assign(objects.size(), 0);
        m_SkinSources.assign(objects.size(), GhostSkinSource{});
        m_IsKept.assign(objects.size(), 0);
        m_IsHidden.assign(objects.size(), 0);
        m_IsPlain.assign(objects.size(), 0);
        for (std::uint32_t slot{ 0 }; slot < objects.size(); ++slot)
        {
            if (!objects[slot]->Nodes.empty())
            {
                const std::array<float, 3>& root{ objects[slot]->Nodes.front().Translation };
                m_FakeRoots[slot] = Vec3{ .X = root[0], .Y = root[1], .Z = root[2] };
            }

            if (isDropping && EntryInjectionService::IsFarPartDropped(*objects[slot], *camera, limits))
            {
                ++dropped[static_cast<std::size_t>(objects[slot]->Part)];
                ++droppedCount;
                continue;
            }

            // A far ghost on its off frame keeps the entry and the palette of the frame before: nothing is built nor prepared for it. The entry of the frame before
            // still has its render state in the pool and no handle, and the palette is the copy kept in m_FakePalettes.
            const std::uint8_t halfRate{ m_SlotHalfRate[slot] };
            const bool hasPreviousEntry{ m_PreviousEntries.size() >= (static_cast<std::size_t>(slot) + 1) * k_RenderEntryStride };
            if (hasPreviousEntry && !objects[slot]->Nodes.empty() && EntryInjectionService::CanReuseSlot(MakeSlotKey(*objects[slot]), m_PreparedSlots[slot], m_Frame,
                isHalving, (halfRate & k_SlotFar) != 0, (halfRate & k_SlotTurn) != 0))
            {
                const std::size_t offset{ static_cast<std::size_t>(slot) * k_RenderEntryStride };
                std::memcpy(m_FakeEntries.data() + offset, m_PreviousEntries.data() + offset, k_RenderEntryStride);
                m_FakeRoots[slot] = m_PreparedSlots[slot].Key.Root;
                sharedBytes = (std::max)(sharedBytes, static_cast<std::uint32_t>(m_FakePalettes[slot].Bytes.size()));
                std::uintptr_t renderState{ 0 };
                std::memcpy(&renderState, m_FakeEntries.data() + offset + k_EntryRenderStateOffset, sizeof(renderState));
                isEligible[slot] = renderState != 0 ? 1 : 0;
                isReused[slot] = 1;
                ++reusedCount;
                continue;
            }

            isEligible[slot] = objects[slot]->Nodes.empty() ? 0 : 1;
        }
        m_Status.ReusedObjects = reusedCount;
        m_Status.DroppedObjects = droppedCount;
        m_Status.DroppedParts = dropped;
        m_Status.CameraM11 = camera ? camera->M11 : 0.0f;

        // GR6 B: the list of the frame is decided now, before anything is prepared, with the camera read above. In a group that is prepared from nodes only its first
        // object has a datum and an entry.
        this->PlanFrame(camera, isEligible);
        // The object of a group that the engine prepares is one that holds a block of render state already (a new block waits for the object messaging queue and the
        // group with it, and the first object of a group changes whenever a ghost crosses a cell or a level).
        std::vector<std::uint32_t> firstObjects{};
        for (const GhostPlanGroup& group : m_FramePlan.Groups) firstObjects.push_back(group.Slots.empty() ? 0u : group.Slots.front());
        GhostInstancing::ChooseLeads(m_FramePlan, [&](std::uint32_t slot) { return m_FakePoolMap[k_FakeObjectIndex + slot] != k_NoHandle; });
        for (std::size_t index{ 0 }; index < m_FramePlan.Groups.size(); ++index)
        {
            const GhostPlanGroup& group{ m_FramePlan.Groups[index] };
            if (!group.IsFromNodes || group.Slots.empty()) continue;

            GhostPrepareReport& report{ m_PrepareReports[m_FakeTags[group.Slots.front()]] };
            ++report.NodeGroups;
            if (group.Slots.front() != firstObjects[index]) ++report.LeadsChanged;
        }
        std::vector<std::uint8_t> isMember(objects.size(), 0);
        for (const GhostPlanGroup& group : m_FramePlan.Groups)
        {
            if (!group.IsFromNodes) continue;

            for (std::size_t index{ 1 }; index < group.Slots.size(); ++index) isMember[group.Slots[index]] = 1;
        }
        // The other objects of a group of Instance that the engine prepares whole wait for its first object: when the engine sees that one as not visible, the group is
        // not visible (same definition, cell and level) and its other objects are not prepared in this frame.
        std::vector<std::uint8_t> isDeferred(objects.size(), 0);
        GhostInstancing::MarkDeferred(m_FramePlan, isDeferred);
        // An object the list of the frame sees out of the view is not drawn: it is not built nor prepared either. It keeps its slot like a far part, and the reuse of
        // the next frame needs this one prepared, so it is built again when it comes back into the view.
        std::vector<std::uint8_t> isUnseen(objects.size(), 0);
        std::uint32_t unseenCount{ 0 };
        if (m_Store.IsSkippingUnseenGhosts())
        {
            for (const GhostPlanSlot& entry : m_FramePlan.Slots)
            {
                if (entry.IsVisible || isReused[entry.Slot] != 0) continue;

                isUnseen[entry.Slot] = 1;
                ++unseenCount;
            }
        }
        m_Status.UnseenObjects = unseenCount;
        for (std::uint32_t slot{ 0 }; slot < objects.size(); ++slot)
        {
            if (isEligible[slot] != 0 && isReused[slot] == 0 && isMember[slot] == 0 && isDeferred[slot] == 0 && isUnseen[slot] == 0 && this->BuildFakeObject(slot, *objects[slot]))
            {
                slots.push_back(slot);
            }
        }

        const steady_clock::time_point engineStart{ steady_clock::now() };
        m_Status.DatumMicroseconds = duration<float, micro>(engineStart - start).count();

        const std::array<std::uintptr_t, 3> tables{ reinterpret_cast<std::uintptr_t>(m_FakeHeaderArray.data()), reinterpret_cast<std::uintptr_t>(m_FakePoolArray.data()),
            reinterpret_cast<std::uintptr_t>(m_FakePoolMap.data()) };
        const auto messages{ ReadValue<std::uintptr_t>(context + k_ThreadContextObjectMessagesOffset) };
        std::uint32_t built{ 0 };
        std::uint32_t refused{ 0 };
        std::uint32_t hidden{ 0 };
        std::uint32_t waiting{ 0 };
        std::uint32_t engineCalls{ 0 };
        m_LightResets = 0;
        std::vector<PreparedBlock> prepared{};
        prepared.reserve(slots.size());
        // return: False when the engine faulted, which stops the preparation.
        const auto prepareSlot = [&](std::uint32_t slot) -> bool
        {
            std::uint8_t* entry{ m_FakeEntries.data() + static_cast<std::size_t>(slot) * k_RenderEntryStride };
            if (this->IsBlocked(*objects[slot]) || (m_IsPlain[slot] != 0 && !m_PlainDatums.at(m_FakeTags[slot]))) return true;

            // An object whose block of render state is not taken yet adds an entry to the object messaging queue, which has no check of its count: past the
            // budget it waits for a next frame (the queue is emptied by the game thread).
            const bool isNewBlock{ m_FakePoolMap[k_FakeObjectIndex + slot] == k_NoHandle };
            if (isNewBlock && messages != 0 && ReadValue<std::int32_t>(messages + k_ObjectMessageCountOffset) >= k_ObjectMessageBudget)
            {
                ++waiting;
                ++m_PrepareReports[m_FakeTags[slot]].Waiting;
                return true;
            }

            if (isNewBlock) m_IsLightStale[slot] = 0;
            else if (EntryInjectionService::IsLightStale(m_PreparedSlots[slot], MakeSlotKey(*objects[slot]))) m_IsLightStale[slot] = 1;
            if (m_GhostFrame->IsFilm && m_IsLightStale[slot] != 0 && m_LightResets < k_MaxLightResets)
            {
                ++m_LightResets;
                m_IsLightStale[slot] = 0;
                std::uint32_t elementSize{ 0 };
                std::memcpy(&elementSize, m_FakePoolArray.data() + k_DataArrayElementSize, sizeof(elementSize));
                EntryInjectionService::ForgetLight(m_FakePool, elementSize, m_FakePoolMap[k_FakeObjectIndex + slot]);
            }

            std::array<std::uintptr_t, 3> fault{};
            const std::uint32_t handle{ k_FakeObjectSalt << 16 | (k_FakeObjectIndex + slot) };
            const auto paletteOffset{ ReadValue<std::int32_t>(module + k_PaletteOffsetRva) };
            const std::int32_t result{ CallPrepareEntry(prepare, context, tables, handle, entry, fault) };
            ++engineCalls;
            if (isNewBlock) m_BlockOwners[slot] = BlockOwner{ .DefinitionTag = m_FakeTags[slot], .Team = m_FakeTeams[slot], .Look = m_FakeLooks[slot] };
            GhostPrepareReport& outcome{ m_PrepareReports[m_FakeTags[slot]] };
            ++outcome.Prepared;

            // An object the engine sees as not visible (+0x89 off) gets no first palette: the pass list of the engine never draws such an entry, and the model
            // render reads that palette with no check (0x29A0E4), so it is not drawn either.
            std::uint32_t firstPalette{ k_NoPalette };
            std::memcpy(&firstPalette, entry + k_EntryPaletteOffset, sizeof(firstPalette));
            const bool isHidden{ result > 0 && firstPalette == k_NoPalette };
            const bool isPaletteKept{ result > 0 && !isHidden && this->TakePalette(module, slot, paletteOffset, entry) };
            // A refused entry may have reserved a palette before it failed: it is given back too.
            if (result >= 0) WriteValue<std::int32_t>(module + k_PaletteOffsetRva, paletteOffset);

            // What was prepared in this frame can be reused by the next one, built or not (refused and not visible entries stay empty). The reuse needs the palette
            // copy of the slot.
            if (result >= 0) m_PreparedSlots[slot] = PreparedSlot{ .Key = MakeSlotKey(*objects[slot]), .Frame = m_Frame };

            if (isPaletteKept)
            {
                ++outcome.Built;
                m_IsKept[slot] = 1;
                prepared.push_back(PreparedBlock{ .Slot = slot, .IsNew = isNewBlock });
                const std::uint32_t none{ 0xFFFFFFFF };
                std::memcpy(entry + k_EntryObjectHandleOffset, &none, sizeof(none));
                sharedBytes = (std::max)(sharedBytes, static_cast<std::uint32_t>(m_FakePalettes[slot].Bytes.size()));
                ++built;
                return true;
            }

            // An entry the engine did not build is left empty (no render state), so it is not drawn.
            std::memset(entry, 0, k_RenderEntryStride);
            if (isHidden)
            {
                ++hidden;
                ++outcome.Hidden;
                m_IsHidden[slot] = 1;
                return true;
            }

            if (result >= 0)
            {
                ++refused;
                ++outcome.Refused;
                return true;
            }

            m_IsFakeObjectFaulted = !objects[slot]->IsLoose;
            m_Log.Message("[EntryInjectionService] ERROR: fake object {} (definition {:X}): the engine faulted, code {:X} at rva {:X} reading {:X}, datum {:X}.",
                slot, objects[slot]->DefinitionTag, fault[0], fault[1] - module, fault[2], reinterpret_cast<std::uintptr_t>(m_FakeDatums[slot].data()));
            if (m_IsFakeObjectFaulted) return false;

            // note: A film has models no training had, so one of them does not stop the players.
            WriteValue<std::int32_t>(module + k_PaletteOffsetRva, paletteOffset);
            if (m_IsPlain[slot] != 0) this->DropPlain(*objects[slot]);
            else this->BlockLoose(*objects[slot]);
            return true;
        };

        for (const std::uint32_t slot : slots)
        {
            if (!prepareSlot(slot)) break;
        }

        for (const GhostPlanGroup& group : m_FramePlan.Groups)
        {
            if (m_IsFakeObjectFaulted) break;
            if (group.IsFromNodes || group.Action != GhostGroupAction::Instance || group.Slots.size() < 2) continue;

            GhostPrepareReport& report{ m_PrepareReports[m_FakeTags[group.Slots.front()]] };
            if (m_IsHidden[group.Slots.front()] != 0)
            {
                ++report.HiddenGroups;
                for (std::size_t index{ 1 }; index < group.Slots.size(); ++index) report.HiddenObjects += isDeferred[group.Slots[index]] != 0 && isReused[group.Slots[index]] == 0 ? 1u : 0u;
                continue;
            }

            for (std::size_t index{ 1 }; index < group.Slots.size(); ++index)
            {
                const std::uint32_t slot{ group.Slots[index] };
                if (isReused[slot] != 0 || !this->BuildFakeObject(slot, *objects[slot])) continue;

                slots.push_back(slot);
                if (!prepareSlot(slot)) break;
            }
        }

        // The objects of the groups prepared from nodes take their palette from their nodes. A group whose first object did not come out right is prepared by the
        // engine whole, with its next frame trying again.
        std::vector<std::uint32_t> demoted{};
        if (!m_IsFakeObjectFaulted) this->BuildNodePalettes(demoted);
        for (const std::uint32_t slot : demoted)
        {
            if (m_IsFakeObjectFaulted || !this->BuildFakeObject(slot, *objects[slot])) continue;

            slots.push_back(slot);
            if (!prepareSlot(slot)) break;
        }

        // The slot holds the largest palettes of the frame, each object copies its own into it before it is drawn.
        if (sharedBytes > 0)
        {
            m_SharedPalette = this->ReservePalette(module, sharedBytes);
            if (m_SharedPalette != k_NoPalette) m_Status.SharedPaletteBytes = sharedBytes;
        }

        this->ArmSkins();
        this->SettleFrame(isEligible);
        this->SettleBlockColors(prepared);

        const steady_clock::time_point end{ steady_clock::now() };
        m_Status.EngineMicroseconds = (std::max)(0.0f, duration<float, micro>(end - engineStart).count() - m_Status.NodeMicroseconds);
        m_Status.PrepareMicroseconds = duration<float, micro>(end - start).count();
        m_Status.EngineCalls = engineCalls;
        m_Status.BuiltObjects = built;
        m_Status.RefusedObjects = refused;
        m_Status.HiddenObjects = hidden;
        m_Status.WaitingObjects = waiting;
        const std::size_t accounted{ slots.size() + droppedCount + reusedCount + unseenCount + m_Status.NodePalettes };
        m_Status.FakeObjectNote = std::format("{} of {} ghost objects built by the engine ({} with a datum saved on disk, {} with a plain one), {} palettes built from nodes, {} without a datum copy or with nodes "
            "that do not fit, {} far parts left out, {} far objects reused, {} out of view left unbuilt, {} refused, {} not visible to the engine, {} waiting for the object messaging queue{}{}.",
            built, objects.size(), m_SavedDatumUses, m_PlainDatumUses, m_Status.NodePalettes, objects.size() > accounted ? objects.size() - accounted : std::size_t{ 0 }, droppedCount, reusedCount, unseenCount, refused, hidden,
            waiting, sharedBytes > 0 && m_SharedPalette == k_NoPalette ? ", no room in the palette cache for the shared slot" : "", m_IsFakeObjectFaulted ? ", stopped by a fault (see the log)" : "");

        if (m_IsFakeObjectLogged) return;
        m_IsFakeObjectLogged = true;

        for (const std::uint32_t slot : slots)
        {
            const std::vector<std::uint8_t>& copy{ m_FakeDatums[slot] };
            const std::string colors{ EntryInjectionService::FormatChangeColors(copy) };
            if (colors.empty()) continue;

            m_Log.Message("[EntryInjectionService] INFO: change colors of fake object {} (definition {:X}, team {}): {}.", slot, objects[slot]->DefinitionTag,
                objects[slot]->Team, colors);
            break;
        }
        m_Log.Message("[EntryInjectionService] INFO: ghosts as objects: thread {}, region 3 of the engine {}, {}", GetCurrentThreadId(),
            ReadValue<std::uintptr_t>(context + k_ThreadContextRegionOffset) != 0 ? "held" : "not held", m_Status.FakeObjectNote);
    }

    auto EntryInjectionService::PackChangeColors(std::span<const std::uint8_t> datum) -> BlockColors
    {
        std::int16_t colorSize{ 0 };
        std::int16_t colorOffset{ 0 };
        if (datum.size() < ObjeOffset::k_Block188Size + sizeof(colorSize) || datum.size() < ObjeOffset::k_Block188Offset + sizeof(colorOffset)) return BlockColors{};

        std::memcpy(&colorSize, datum.data() + ObjeOffset::k_Block188Size, sizeof(colorSize));
        std::memcpy(&colorOffset, datum.data() + ObjeOffset::k_Block188Offset, sizeof(colorOffset));
        if (colorSize <= 0 || colorOffset <= 0 || static_cast<std::size_t>(colorOffset) + colorSize > datum.size()) return BlockColors{};

        // The channels are cut to a byte, not rounded, as the engine does.
        const std::size_t half{ static_cast<std::size_t>(colorSize) / k_ChangeColorBytes / 2 };
        BlockColors colors{ .Count = static_cast<std::uint8_t>((std::min)(half, k_MaxBlockColors)) };
        for (std::size_t index{ 0 }; index < colors.Count; ++index)
        {
            std::array<float, 3> color{};
            std::memcpy(color.data(), datum.data() + colorOffset + (half + index) * k_ChangeColorBytes, sizeof(color));
            const auto channel{ [](float value) { return static_cast<std::uint32_t>(static_cast<std::int32_t>(value * 255.0f)); } };
            colors.Colors[index] = (channel(color[0]) << 8 | channel(color[1])) << 8 | channel(color[2]) | 0xFF000000;
        }
        return colors;
    }

    auto EntryInjectionService::TeamOfColor(const std::array<float, 3>& color) -> std::optional<std::uint8_t>
    {
        const auto found{ std::ranges::find_if(k_TeamColors, [&color](const TeamColor& known) {
            return std::abs(known.Rgb[0] - color[0]) <= k_ChangeColorTolerance && std::abs(known.Rgb[1] - color[1]) <= k_ChangeColorTolerance &&
                std::abs(known.Rgb[2] - color[2]) <= k_ChangeColorTolerance;
        }) };
        return found != k_TeamColors.end() ? std::optional{ found->Team } : std::nullopt;
    }

    auto EntryInjectionService::IsOtherOwner(const BlockOwner& owner, const BlockOwner& current) -> bool
    {
        return owner.DefinitionTag != current.DefinitionTag || owner.Team != current.Team || owner.Look != current.Look;
    }

    auto EntryInjectionService::BoundRenderState(std::span<std::uint8_t> pool, std::uintptr_t renderState) -> std::span<std::uint8_t>
    {
        constexpr std::size_t k_Bytes{ k_RenderStateChangeColorCountOffset + sizeof(BlockColors::Count) };
        const auto first{ reinterpret_cast<std::uintptr_t>(pool.data()) };
        if (pool.size() < k_Bytes || renderState < first || renderState - first > pool.size() - k_Bytes) return {};

        return pool.subspan(renderState - first, k_Bytes);
    }

    auto EntryInjectionService::IsDrawnAlone(const GhostObject& object) -> bool
    {
        return object.Prop != 0 || object.IsLoose;
    }

    auto EntryInjectionService::WriteMaterialObject(std::span<std::uint8_t> renderState, std::uint32_t slot, bool isAlone) -> void
    {
        const std::uint32_t handle{ isAlone ? k_NoHandle : k_FakeObjectSalt << 16 | (k_FakeObjectIndex + slot) };
        std::memcpy(renderState.data() + k_RenderStateMaterialObjectOffset, &handle, sizeof(handle));
    }

    auto EntryInjectionService::ReadBlockColors(std::span<const std::uint8_t> renderState) -> BlockColors
    {
        BlockColors colors{ .Count = renderState[k_RenderStateChangeColorCountOffset] };
        std::memcpy(colors.Colors.data(), renderState.data() + k_RenderStateChangeColorsOffset, sizeof(colors.Colors));
        return colors;
    }

    auto EntryInjectionService::WriteBlockColors(std::span<std::uint8_t> renderState, const BlockColors& colors) -> void
    {
        std::memcpy(renderState.data() + k_RenderStateChangeColorsOffset, colors.Colors.data(), sizeof(colors.Colors));
        renderState[k_RenderStateChangeColorCountOffset] = colors.Count;
    }

    auto EntryInjectionService::IsBlockCorrected(bool isCorrecting, BlockColorFormat format, bool isNew, const BlockColors& held, const BlockColors& own) -> bool
    {
        return isCorrecting && !isNew && format == BlockColorFormat::Confirmed && held != own;
    }

    auto EntryInjectionService::WriteLightMovement(std::span<std::uint8_t> datum) -> void
    {
        std::uint32_t flags{ 0 };
        if (datum.size() < ObjeOffset::k_Unknown1a0 + sizeof(k_NoHandle)) return;

        std::memcpy(&flags, datum.data() + ObjeOffset::k_ObjectFlags2, sizeof(flags));
        flags &= ~k_RestingFlag;
        std::memcpy(datum.data() + ObjeOffset::k_ObjectFlags2, &flags, sizeof(flags));
        std::memcpy(datum.data() + ObjeOffset::k_HavokComponentHandle, &k_NoHandle, sizeof(k_NoHandle));
        std::memcpy(datum.data() + ObjeOffset::k_LinearVelocity, &k_LightVelocity, sizeof(k_LightVelocity));
        std::memcpy(datum.data() + ObjeOffset::k_Unknown19c, &k_NoHandle, sizeof(k_NoHandle));
        std::memcpy(datum.data() + ObjeOffset::k_Unknown1a0, &k_NoHandle, sizeof(k_NoHandle));
    }

    auto EntryInjectionService::IsLightStale(const PreparedSlot& before, const PreparedSlotKey& now) -> bool
    {
        if (!before.Frame) return false;
        if (before.Key.DefinitionTag != now.DefinitionTag) return true;

        const float x{ now.Root.X - before.Key.Root.X };
        const float y{ now.Root.Y - before.Key.Root.Y };
        const float z{ now.Root.Z - before.Key.Root.Z };
        return x * x + y * y + z * z > k_LightJump * k_LightJump;
    }

    auto EntryInjectionService::ForgetLight(std::span<std::uint8_t> pool, std::uint32_t elementSize, std::uint32_t block) -> void
    {
        constexpr std::uint16_t k_NotSampled{ 0 };
        const std::size_t offset{ static_cast<std::size_t>(static_cast<std::uint16_t>(block)) * elementSize + k_RenderStateSampledOffset };
        if (block == k_NoHandle || offset + sizeof(k_NotSampled) > pool.size()) return;

        std::memcpy(pool.data() + offset, &k_NotSampled, sizeof(k_NotSampled));
    }

    auto EntryInjectionService::CellOfSlot(bool isFilm, std::size_t objects, std::size_t slot, const Vec3& root, float cellSize) -> InstanceCell
    {
        if (isFilm && objects <= k_MaxOwnLightObjects) return InstanceCell{ .X = static_cast<std::int32_t>(slot) };

        return GhostInstancing::MakeCell(root, cellSize);
    }

    auto EntryInjectionService::CountSlotChanges(std::span<const GhostObject* const> objects) -> void
    {
        const bool isLogging{ m_Store.IsLoggingTimings() };
        if (!isLogging) m_ColorReport = BlockColorReport{};

        for (std::size_t slot{ 0 }; slot < (std::min)(objects.size(), m_SlotKinds.size()); ++slot)
        {
            const BlockOwner now{ .DefinitionTag = objects[slot]->DefinitionTag, .Team = objects[slot]->Team, .Look = LookKeyOf(*objects[slot]) };
            const BlockOwner before{ std::exchange(m_SlotKinds[slot], now) };
            if (!isLogging || !EntryInjectionService::IsOtherOwner(before, now) || m_FakePoolMap[k_FakeObjectIndex + slot] == k_NoHandle) continue;

            ++m_ColorReport.SlotsChanged;
            if (before.DefinitionTag != now.DefinitionTag) ++m_ColorReport.DefinitionsChanged;
            if (before.Team != now.Team) ++m_ColorReport.TeamsChanged;
        }
    }

    auto EntryInjectionService::SettleBlockColors(std::span<const PreparedBlock> prepared) -> void
    {
        const bool isLogging{ m_Store.IsLoggingTimings() };
        const bool isCorrecting{ m_Store.IsCorrectingBlockColors() };
        const steady_clock::time_point start{ steady_clock::now() };
        std::uint32_t wrong{ 0 };
        for (const PreparedBlock& block : prepared)
        {
            if (!block.IsNew && !isLogging && !isCorrecting) continue;

            std::uintptr_t address{ 0 };
            std::memcpy(&address, m_FakeEntries.data() + static_cast<std::size_t>(block.Slot) * k_RenderEntryStride + k_EntryRenderStateOffset, sizeof(address));
            const std::span<std::uint8_t> renderState{ EntryInjectionService::BoundRenderState(m_FakePool, address) };
            if (renderState.empty()) continue;

            const BlockColors own{ EntryInjectionService::PackChangeColors(m_FakeDatums[block.Slot]) };
            const BlockColors held{ EntryInjectionService::ReadBlockColors(renderState) };
            const bool isWrong{ held != own };
            m_IsWrongColor[block.Slot] = isWrong ? 1 : 0;
            if (block.IsNew)
            {
                // The engine has just filled this block from this datum: they are equal, or the format is not the one of BlockColors.
                const BlockColorFormat format{ isWrong ? BlockColorFormat::Wrong : own.Count > 0 ? BlockColorFormat::Confirmed : m_BlockColorFormat };
                if (format == m_BlockColorFormat || m_BlockColorFormat == BlockColorFormat::Wrong) continue;

                m_BlockColorFormat = format;
                const std::string found{ std::format("slot {}, definition {:08X}, the block has {}, the datum gives {}", block.Slot, m_FakeTags[block.Slot], FormatBlockColors(held),
                    FormatBlockColors(own)) };
                if (isWrong) m_Log.Message("[EntryInjectionService] WARNING: The change colors of a new block of render state are not the ones of its datum, they are not read: {}.", found);
                else m_Log.Message("[EntryInjectionService] INFO: The change colors of a new block of render state are the ones of its datum: {}.", found);
                continue;
            }

            const BlockOwner current{ .DefinitionTag = m_FakeTags[block.Slot], .Team = m_FakeTeams[block.Slot], .Look = m_FakeLooks[block.Slot] };
            const BlockOwner before{ m_BlockOwners[block.Slot] };
            const bool isCorrected{ EntryInjectionService::IsBlockCorrected(isCorrecting, m_BlockColorFormat, block.IsNew, held, own) };
            if (isCorrected)
            {
                EntryInjectionService::WriteBlockColors(renderState, own);
                m_BlockOwners[block.Slot] = current;
                m_IsWrongColor[block.Slot] = 0;
            }
            if (!isLogging) continue;

            ++m_ColorReport.OldBlocks;
            if (EntryInjectionService::IsOtherOwner(before, current)) ++m_ColorReport.OtherOwners;
            if (!isWrong || m_BlockColorFormat != BlockColorFormat::Confirmed) continue;

            ++wrong;
            if (isCorrected) ++m_ColorReport.Corrected;
            const std::optional<std::uint8_t> team{ held.Count > 0 ? EntryInjectionService::TeamOfColor(UnpackColor(held.Colors.front())) : std::nullopt };
            if (team && *team != current.Team) ++m_ColorReport.WrongTeam;
            if (m_ColorReport.Examples.size() < k_MaxBlockColorExamples)
            {
                m_ColorReport.Examples.push_back(BlockColorExample{ .Slot = block.Slot, .Before = before, .Now = current, .ColorTeam = team });
            }
        }
        if (!isLogging) return;

        m_ColorReport.Wrong += wrong;
        m_ColorReport.WrongPerFrame.push_back(wrong);
        m_ColorReport.MicrosecondsPerFrame.push_back(duration<float, micro>(steady_clock::now() - start).count());
        if (m_BlockColorFormat != BlockColorFormat::Confirmed) return;

        for (const GhostPlanGroup& group : m_FramePlan.Groups)
        {
            if (group.Action != GhostGroupAction::Instance || group.Slots.empty()) continue;

            ++m_ColorReport.Groups;
            if (m_IsWrongColor[group.Slots.front()] == 0) continue;

            ++m_ColorReport.WrongGroups;
            m_ColorReport.WrongGroupObjects += static_cast<std::uint32_t>(group.Slots.size());
        }
    }

    auto EntryInjectionService::FormatChangeColors(const std::vector<std::uint8_t>& copy) -> std::string
    {
        std::int16_t colorSize{ 0 };
        std::int16_t colorOffset{ 0 };
        if (copy.size() < ObjeOffset::k_Block188Size + sizeof(colorSize) || copy.size() < ObjeOffset::k_Block188Offset + sizeof(colorOffset)) return {};

        std::memcpy(&colorSize, copy.data() + ObjeOffset::k_Block188Size, sizeof(colorSize));
        std::memcpy(&colorOffset, copy.data() + ObjeOffset::k_Block188Offset, sizeof(colorOffset));
        if (colorSize <= 0 || colorOffset <= 0 || static_cast<std::size_t>(colorOffset) + colorSize > copy.size()) return {};

        return EntryInjectionService::FormatCodeBytes(reinterpret_cast<std::uintptr_t>(copy.data() + colorOffset), static_cast<std::size_t>(colorSize));
    }

    auto EntryInjectionService::DrawFakeObjects(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags) -> void
    {
        if (m_FakeEntryFrame != m_Frame) this->PrepareFakeObjects(module);

        const RenderModelFunction renderModel{ m_RenderModel.load() };
        if (renderModel == nullptr || m_FakeEntries.empty() || !m_FramePlan.IsBuilt || m_FramePlan.Frame != m_Frame) return;

        // The model render reads the scale of the object from a global that the engine sets from the render state before each object.
        const std::uintptr_t scale{ module + k_ObjectScaleRva };
        const std::array<float, 2> engineScale{ ReadValue<float>(scale), ReadValue<float>(scale + sizeof(float)) };
        const steady_clock::time_point start{ steady_clock::now() };
        std::uint32_t drawn{ 0 };

        // The GPU meter times the draws of the ghosts of this pass (it does nothing without an open frame).
        const std::optional<InjectionPass> injectionPass{ EntryInjectionService::ToInjectionPass(pass) };
        const bool isTimingGpu{ injectionPass && this->IsRenderThread() };
        if (isTimingGpu) m_GpuMeter.BeginPass(m_RenderStore.GetContext(), *injectionPass);
        m_GhostInstancing.SetPass(injectionPass);

        // The list of the frame was decided with the preparation (PlanFrame, SettleFrame). The first pass of the frame that draws ghosts sends the palettes of its
        // groups to the GPU, and every pass of the frame (albedo, color) draws exactly that list, so an object at a border (seen, level, group) is the same in every pass.
        if (!m_FramePlan.IsUploaded)
        {
            m_GhostInstancing.SetPaletteBuilder([this](std::uint32_t slot) { this->EnsureSkinnedPalette(slot); });
            m_GhostInstancing.PrepareFrame(m_RenderStore.GetContext(), m_FramePlan, m_FakePalettes, m_SkinSources);
            m_FramePlan.IsUploaded = true;
        }

        const GhostFramePlan& plan{ m_FramePlan };
        const std::uint32_t culled{ plan.Culled };
        const bool isInstancing{ plan.IsInstancing };
        const auto planLevel = [&](std::size_t slot) -> std::uint8_t { return slot < plan.Levels.size() ? plan.Levels[slot] : std::uint8_t{ 0 }; };

        // Draws one object with the engine. In a group (Probe or Instance) its draws go to GhostInstancing, which takes the level from here, and the scope of
        // GhostLod stays closed.
        // return: For a Probe, whether the definition can be instanced.
        const auto drawSlot = [&](std::size_t slot, InstanceMode mode, std::span<const InstanceMember> members) -> bool
        {
            std::uint8_t* entry{ m_FakeEntries.data() + slot * k_RenderEntryStride };
            std::uintptr_t renderState{ 0 };
            std::memcpy(&renderState, entry + k_EntryRenderStateOffset, sizeof(renderState));

            // AN.3e: an object drawn alone whose block is not one of ours is not drawn: its materials would look it up in the table of the game.
            const GhostObject& object{ *m_FakeObjects[slot] };
            const bool isAlone{ EntryInjectionService::IsDrawnAlone(object) };
            const std::span<std::uint8_t> block{ EntryInjectionService::BoundRenderState(m_FakePool, renderState) };
            if (isAlone && block.empty()) return false;
            if (isAlone) EntryInjectionService::WriteMaterialObject(block, static_cast<std::uint32_t>(slot), true);

            // The shared ghosts: the palettes of the object go back into the slot of the frame, and the entry points at them there (one built on the GPU is built here first).
            this->EnsureSkinnedPalette(static_cast<std::uint32_t>(slot));
            const FakePalette& palette{ m_FakePalettes[slot] };
            if (!palette.Bytes.empty())
            {
                std::memcpy(reinterpret_cast<void*>(module + k_PaletteCacheRva + (m_SharedPalette & k_PaletteIndexMask)), palette.Bytes.data(), palette.Bytes.size());
            }

            const std::array<std::uint32_t, 2> indices{ EntryInjectionService::RebasePalette(palette.First, palette.Base, m_SharedPalette),
                EntryInjectionService::RebasePalette(palette.Second, palette.Base, m_SharedPalette) };
            std::memcpy(entry + k_EntryPaletteOffset, &indices[0], sizeof(indices[0]));
            std::memcpy(entry + k_EntrySecondPaletteOffset, &indices[1], sizeof(indices[1]));

            WriteValue<float>(scale, ReadValue<float>(renderState + k_RenderStateScaleOffset));
            WriteValue<float>(scale + sizeof(float), ReadValue<float>(renderState + k_RenderStateScaleOffset + sizeof(float)));

            const ModelDrawOptions options{ EntryInjectionService::BuildOptions(entry[k_EntryDrawFlagsOffset], flags, pass) };
            // The check of a definition (Probe) draws the full mesh.
            const std::uint8_t level{ mode == InstanceMode::Probe ? std::uint8_t{ 0 } : planLevel(slot) };

            const bool isGrouped{ mode != InstanceMode::None };
            const bool isScoped{ !isGrouped && m_PlanLodCamera };
            if (isScoped) m_GhostLod.Begin(level);
            if (isGrouped) m_GhostInstancing.Begin(mode, m_FakeTags[slot], members, level, &m_GhostLod);
            renderModel(entry, &options, 0, flags, static_cast<std::int32_t>(pass), k_ModelRenderExtra);
            // note: The block is as the engine left it for all that is not this draw, also when its slot goes to an actor.
            if (isAlone) EntryInjectionService::WriteMaterialObject(block, static_cast<std::uint32_t>(slot), false);
            const bool isWorking{ isGrouped && m_GhostInstancing.End() };
            if (isScoped) m_GhostLod.End();

            ++m_Status.ModelCalls;
            ++drawn;
            if (object.Prop != 0)
            {
                PropTally& tally{ m_PropTallies[object.DefinitionTag] };
                if (tally.Frames == 0 || tally.LastFrame != m_Frame) ++tally.Frames;
                tally.LastFrame = m_Frame;
            }
            return isWorking;
        };

        if (!isInstancing)
        {
            for (const std::uint32_t slot : plan.Visible) drawSlot(slot, InstanceMode::None, {});
        }
        else
        {
            // The objects with no palette are drawn alone, then the groups in the order of their first object.
            std::size_t singles{ plan.Singles.size() };
            for (const std::uint32_t slot : plan.Singles) drawSlot(slot, InstanceMode::None, {});

            for (const GhostPlanGroup& planned : plan.Groups)
            {
                const std::vector<std::uint32_t>& group{ planned.Slots };
                if (planned.Action == GhostGroupAction::Alone)
                {
                    for (const std::uint32_t slot : group) drawSlot(slot, InstanceMode::None, {});
                    singles += group.size();
                    continue;
                }

                m_InstanceMembers.clear();
                std::uint32_t tableIndex{ planned.TableStart };
                for (const std::uint32_t slot : group)
                {
                    m_InstanceMembers.push_back(InstanceMember{ .Palette = &m_FakePalettes[slot].Bytes, .Root = m_FakeRoots[slot], .Team = m_FakeTeams[slot], .Slot = slot,
                        .TableIndex = planned.Action == GhostGroupAction::Instance ? tableIndex : k_NoTableIndex });
                    ++tableIndex;
                }

                // The first group of a definition checks it: its first object is drawn while its draws are tried, then the others are drawn one by one.
                if (planned.Action == GhostGroupAction::Probe)
                {
                    drawSlot(group.front(), InstanceMode::Probe, m_InstanceMembers);
                    for (std::size_t index{ 1 }; index < group.size(); ++index) drawSlot(group[index], InstanceMode::None, {});
                    singles += group.size();
                    continue;
                }

                drawSlot(group.front(), InstanceMode::Instance, m_InstanceMembers);
                drawn += static_cast<std::uint32_t>(group.size() - 1);
                m_GhostInstancing.CountGroup(group.size(), planned.Key.Level);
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

    auto EntryInjectionService::DecideSlots(const std::optional<GameCamera>& viewCamera, const std::optional<GameCamera>& lodCamera, const GhostLodLimits& limits, float cellSize,
        std::span<const std::uint8_t> isEligible, std::vector<GhostPlanSlot>& out) const -> std::uint32_t
    {
        out.clear();
        std::uint32_t notSeen{ 0 };
        for (std::size_t slot{ 0 }; slot < isEligible.size(); ++slot)
        {
            if (isEligible[slot] == 0) continue;

            // note: Every listed object has a palette here, SettleFrame moves the ones the engine built without. An object drawn alone is said to have none:
            // the groups draw many objects with the materials of the first one.
            const bool isAlone{ slot < m_FakeObjects.size() && EntryInjectionService::IsDrawnAlone(*m_FakeObjects[slot]) };
            GhostPlanSlot entry{ .Slot = static_cast<std::uint32_t>(slot), .HasPalette = !isAlone };
            // It can be larger than the sphere of a biped, so only the engine leaves it out.
            if (!isAlone && viewCamera && !EntryInjectionService::IsInView(*viewCamera, m_FakeRoots[slot], k_GhostCullRadius)) ++notSeen;
            else entry.IsVisible = true;

            // The own LOD: the level of an object from its effective distance (like the far parts).
            std::uint8_t level{ 0 };
            if (lodCamera && !isAlone)
            {
                const Vec3& root{ m_FakeRoots[slot] };
                const float distance{ EntryInjectionService::DistanceToCamera({ root.X, root.Y, root.Z }, *lodCamera) };
                level = GhostLod::ChooseLevel(EntryInjectionService::EffectiveDistance(distance, lodCamera->M11, k_FarPartReferenceFocal), limits);
            }

            entry.Key = InstanceGroupKey{ .DefinitionTag = m_FakeTags[slot], .Team = m_FakeTeams[slot], .Level = level,
                .Look = m_FakeLooks[slot] };
            entry.Key.Cell = EntryInjectionService::CellOfSlot(m_GhostFrame->IsFilm, m_FakeObjects.size(), slot, m_FakeRoots[slot], cellSize);
            out.push_back(entry);
        }
        return notSeen;
    }

    auto EntryInjectionService::WriteVertexDump() -> void
    {
        const std::vector<GhostVertexPart> parts{ m_GhostInstancing.TakeVertexParts() };

        // The models of the definitions of the parts, once each.
        std::vector<std::string> modes{};
        std::vector<std::uint32_t> seen{};
        for (const GhostVertexPart& part : parts)
        {
            if (std::ranges::find(seen, part.DefinitionTag) != seen.end()) continue;

            seen.push_back(part.DefinitionTag);
            const auto model{ m_TheaterModels.find(part.DefinitionTag) };
            if (model == m_TheaterModels.end() || model->second.Mode.Status != ModeStatus::Ok)
            {
                modes.push_back(std::format("Model of definition {:08X}: not read by the theater (no compression info)", part.DefinitionTag));
                continue;
            }

            const std::vector<std::string> lines{ GhostVertexDump::DescribeMode(part.DefinitionTag, model->second.Mode) };
            modes.insert(modes.end(), lines.begin(), lines.end());
        }

        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            m_Log.Message("[EntryInjectionService] ERROR: There is no Artemis folder in LOCALAPPDATA, the dump of the vertex format is not written.");
            return;
        }

        const std::filesystem::path folder{ std::filesystem::path(storage) / k_CapturesFolder };
        std::error_code error{};
        std::filesystem::create_directories(folder, error);
        const std::filesystem::path file{ folder / std::format("{}{:%Y%m%d_%H%M%S}.txt", k_VertexDumpPrefix, Common::Time::System::LocalNow()) };
        const std::string text{ GhostVertexDump::BuildText(parts, modes, [](std::span<const std::byte> bytecode) { return GhostVertexDump::Disassemble(bytecode); }) };
        std::ofstream stream{ file, std::ios::binary | std::ios::trunc };
        if (!error && stream && stream.write(text.data(), static_cast<std::streamsize>(text.size())))
        {
            m_Log.Message("[EntryInjectionService] INFO: Vertex format of {} parts of the instanced ghosts written to {}.", parts.size(), file.string());
        }
        else
        {
            m_Log.Message("[EntryInjectionService] ERROR: The vertex format dump {} could not be written.", file.string());
        }
    }

    auto EntryInjectionService::PlanFrame(const std::optional<GameCamera>& camera, std::span<const std::uint8_t> isEligible) -> void
    {
        const bool isRenderThread{ this->IsRenderThread() };
        m_PlanCamera = camera;
        m_FramePlan.IsUsingLod = m_Store.IsUsingGhostLod() && isRenderThread;
        m_FramePlan.IsInstancing = m_Store.IsInstancing() && isRenderThread;
        if (isRenderThread)
        {
            m_GhostInstancing.SetOneBone(m_Store.IsOneBoneSkinning());
            m_GhostInstancing.SetCountingParts(m_Store.IsLoggingTimings());
            m_GhostInstancing.SetGpuMeter(&m_GpuMeter);
            m_GhostInstancing.SetCopyingPalettes(m_Store.IsCopyingGhostPalettes());
            if (m_Store.TakeVertexDumpRequest())
            {
                m_GhostInstancing.ArmVertexDump();
                m_Log.Message("[EntryInjectionService] INFO: The dump of the vertex format will be written after the next frame with instanced ghosts.");
            }
        }
        m_FramePlan.CellSize = m_Store.GetInstanceCellSize();
        m_FramePlan.LodLimits = m_Store.GetGhostLodLimits();
        m_PlanLodCamera = m_FramePlan.IsUsingLod ? m_PlanCamera : std::nullopt;
        m_FramePlan.Culled = this->DecideSlots(m_PlanCamera, m_PlanLodCamera, m_FramePlan.LodLimits, m_FramePlan.CellSize, isEligible, m_FramePlan.Slots);

        GhostInstancing::BuildPlan(m_FramePlan, [&](std::uint32_t tag) { return m_GhostInstancing.GetState(tag); });
        GhostInstancing::MarkNodeGroups(m_FramePlan, [&](std::uint32_t tag)
        {
            const std::vector<GhostSkinEntry>& skins{ this->ResolveTheaterModel(tag).Skins };
            const bool isValid{ std::ranges::any_of(skins, [](const GhostSkinEntry& entry) { return entry.Layout.IsValid; }) };
            if (!isValid) ++m_PrepareReports[tag].NoLayout;
            return isValid;
        });
        m_FramePlan.Frame = m_Frame;
        m_FramePlan.IsBuilt = true;
        m_FramePlan.IsUploaded = false;
    }

    auto EntryInjectionService::BuildNodePalettes(std::vector<std::uint32_t>& demoted) -> void
    {
        const steady_clock::time_point start{ steady_clock::now() };

        struct Task
        {
            std::uint32_t Slot{ 0 };
            const GhostSkinLayout* Layout{ nullptr };
            std::span<const std::uint8_t> Lead{};
            std::size_t Offset{ 0 };
            bool IsBuilt{ false };
            bool IsSkinned{ false };
        };

        // GR9b G: the palettes are built on the GPU when it is on and can be done in this frame (the rows are built on the GPU and the palettes copied to video memory).
        const bool isSkinning{ m_Store.IsSkinningGhostPalettes() && m_Store.IsCopyingGhostPalettes() && m_GhostInstancing.IsSkinningReady() };
        std::vector<Task> tasks{};
        for (GhostPlanGroup& group : m_FramePlan.Groups)
        {
            if (!group.IsFromNodes) continue;

            // The first object is the group: its entry must have been built, with the palette the layout is for.
            const std::uint32_t lead{ group.Slots.front() };
            TheaterModel& model{ this->ResolveTheaterModel(m_FakeTags[lead]) };
            const FakePalette& palette{ m_FakePalettes[lead] };
            std::uintptr_t renderState{ 0 };
            std::memcpy(&renderState, m_FakeEntries.data() + static_cast<std::size_t>(lead) * k_RenderEntryStride + k_EntryRenderStateOffset, sizeof(renderState));

            const std::uint32_t index{ palette.First & k_PaletteIndexMask };
            const bool isPalette{ renderState != 0 && palette.First != k_NoPalette && palette.Second == k_NoPalette && index >= palette.Base && index - palette.Base < palette.Bytes.size() };
            const std::size_t skin{ isPalette ? FindSkinLayout(model.Skins, std::span<const std::uint8_t>{ palette.Bytes }.subspan(index - palette.Base)) : k_NoSkinLayout };
            const bool isFit{ skin != k_NoSkinLayout };
            GhostPrepareReport& report{ m_PrepareReports[m_FakeTags[lead]] };
            if (!isFit && m_IsHidden[lead] != 0)
            {
                // The engine sees the first object as not visible: the group is not visible and its objects are not prepared.
                ++report.HiddenGroups;
                report.HiddenObjects += static_cast<std::uint32_t>(group.Slots.size() - 1);
                group.IsFromNodes = false;
                continue;
            }
            if (!isFit)
            {
                if (renderState == 0) ++report.NoEntry;
                else if (palette.Second != k_NoPalette) ++report.SecondPalette;
                else ++report.NoFit;
                report.DemotedObjects += static_cast<std::uint32_t>(group.Slots.size() - 1);
                group.IsFromNodes = false;
                demoted.insert(demoted.end(), group.Slots.begin() + 1, group.Slots.end());
                continue;
            }

            ++model.Skins[skin].Groups;
            const GhostSkinLayout& layout{ model.Skins[skin].Layout };
            const bool isGroupSkinned{ isSkinning && GhostPaletteSkin::IsLayoutSkinnable(layout) };
            for (std::size_t member{ 1 }; member < group.Slots.size(); ++member)
            {
                const std::uint32_t slot{ group.Slots[member] };
                const std::size_t offset{ index - palette.Base };
                const bool isSkinned{ isGroupSkinned && GhostPaletteSkin::CanSkin(layout, m_FakeObjects[slot]->Nodes.size(), palette.Bytes.size(), offset) };
                tasks.push_back(Task{ .Slot = slot, .Layout = &layout, .Lead = palette.Bytes, .Offset = offset, .IsBuilt = isSkinned, .IsSkinned = isSkinned });
                if (isSkinned)
                {
                    m_SkinSources[slot] = GhostSkinSource{ .Layout = &layout, .Lead = lead, .HeaderOffset = static_cast<std::uint32_t>(offset), .Nodes = m_FakeObjects[slot]->Nodes };
                }
            }
        }

        // note: Each task writes the bytes of the palette of its own slot and reads the lead and the layout, so the tasks do not touch each other. A palette built on the GPU
        // is left without bytes (EnsureSkinnedPalette builds it here if something needs them).
        const auto build = [this](Task& task)
        {
            if (task.IsSkinned)
            {
                m_FakePalettes[task.Slot].Bytes.clear();
                return;
            }
            task.IsBuilt = BuildMemberPalette(*task.Layout, m_FakeObjects[task.Slot]->Nodes, task.Lead, task.Offset, m_FakePalettes[task.Slot].Bytes);
        };
        if (tasks.size() >= k_ParallelPalettes) std::for_each(std::execution::par, tasks.begin(), tasks.end(), build);
        else std::ranges::for_each(tasks, build);

        std::uint32_t built{ 0 };
        for (const Task& task : tasks)
        {
            FakePalette& palette{ m_FakePalettes[task.Slot] };
            if (!task.IsBuilt)
            {
                palette = FakePalette{};
                continue;
            }

            palette.Base = 0;
            palette.First = k_NoPalette;
            palette.Second = k_NoPalette;
            m_NodeBuilt[task.Slot] = 1;
            ++m_PrepareReports[m_FakeTags[task.Slot]].NodePalettes;
            ++built;
        }

        m_Status.NodePalettes = built;
        m_Status.NodeMicroseconds = duration<float, micro>(steady_clock::now() - start).count();
    }

    auto EntryInjectionService::EnsureSkinnedPalette(std::uint32_t slot) -> void
    {
        if (slot >= m_SkinSources.size() || slot >= m_FakePalettes.size() || m_SkinSources[slot].Layout == nullptr || !m_FakePalettes[slot].Bytes.empty()) return;

        const GhostSkinSource& skin{ m_SkinSources[slot] };
        if (skin.Lead >= m_FakePalettes.size()) return;

        BuildMemberPalette(*skin.Layout, skin.Nodes, m_FakePalettes[skin.Lead].Bytes, skin.HeaderOffset, m_FakePalettes[slot].Bytes);
    }

    auto EntryInjectionService::SettleFrame(std::span<const std::uint8_t> isEligible) -> void
    {
        const bool isShared{ m_SharedPalette != k_NoPalette };
        GhostInstancing::SettlePlan(m_FramePlan, [&](std::uint32_t slot) -> GhostSlotState
        {
            GhostSlotState state{ .HasPalette = !m_FakePalettes[slot].Bytes.empty() };
            if (m_NodeBuilt[slot] != 0)
            {
                state.IsFromNodes = isShared;
                return state;
            }

            std::uintptr_t renderState{ 0 };
            std::memcpy(&renderState, m_FakeEntries.data() + static_cast<std::size_t>(slot) * k_RenderEntryStride + k_EntryRenderStateOffset, sizeof(renderState));
            state.HasEntry = renderState != 0 && (!state.HasPalette || isShared);
            return state;
        });

        if (!m_Store.IsLoggingTimings() || m_IsPlanCompared) return;

        // Once per window: the same decision with the camera read now, to see whether reading it before the preparation changes anything.
        m_IsPlanCompared = true;
        const std::optional<GameCamera> later{ m_GameCamera.Read() };
        std::vector<GhostPlanSlot> again{};
        this->DecideSlots(later, m_FramePlan.IsUsingLod ? later : std::nullopt, m_FramePlan.LodLimits, m_FramePlan.CellSize, isEligible, again);
        m_PlanDifference.Frames += 1;
        for (std::size_t index{ 0 }; index < again.size() && index < m_FramePlan.Slots.size(); ++index)
        {
            const GhostPlanSlot& before{ m_FramePlan.Slots[index] };
            const GhostPlanSlot& now{ again[index] };
            ++m_PlanDifference.Objects;
            if (before.IsVisible != now.IsVisible) ++m_PlanDifference.Visible;
            if (before.Key.Level != now.Key.Level) ++m_PlanDifference.Level;
            if (!(before.Key == now.Key)) ++m_PlanDifference.Group;
        }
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

        // The palettes built from nodes point at the layouts, so the list never moves (it has at most this many).
        model.Skins.reserve(k_MaxSkinLayouts);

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
            bool isCleaned{ false };
            entryTemplate->Datum = this->CopyDatum(ReadValue<std::uint32_t>(entry + k_EntryObjectHandleOffset), entryTemplate->DatumHeader, isCleaned);
            if (entryTemplate->Datum.empty()) continue;

            m_Log.Message("[EntryInjectionService] INFO: Template of model {} taken from entry {}: a datum of {} bytes.", candidate.Model, candidate.Index,
                entryTemplate->Datum.size());

            needed.erase(wanted);
            this->AddTemplate(std::move(entryTemplate));

            if (needed.empty()) return;
        }
    }

    auto EntryInjectionService::AddTemplate(std::unique_ptr<EntryTemplate> entryTemplate) -> void
    {
        const EntryTemplate& kept{ *m_Templates.emplace_back(std::move(entryTemplate)) };
        for (auto& resolved : m_TheaterModels)
        {
            TheaterModel& model{ resolved.second };
            if (model.State != TheaterModelState::NoTemplate || EntryModelOf(model.ModeTag) != kept.Model) continue;

            model.Template = &kept;
            model.State = TheaterModelState::Ready;
        }

        this->SaveDatum(kept);
    }

    auto EntryInjectionService::FindLooseObjects(std::span<const std::uint8_t> headers, std::span<const std::uint32_t> definitions, const ReadMemoryFunction& read)
        -> std::vector<LooseObject>
    {
        std::vector<LooseObject> found{};
        // By object found, whether it hangs from another.
        std::vector<bool> isAttached{};
        for (std::size_t index{ 0 }; index < headers.size() / k_ObjectHeaderBytes; ++index)
        {
            const std::uint8_t* header{ headers.data() + index * k_ObjectHeaderBytes };
            std::uint16_t salt{ 0 };
            std::uintptr_t address{ 0 };
            std::memcpy(&salt, header + k_EntrySaltOffset, sizeof(salt));
            std::memcpy(&address, header + k_EntryAddressOffset, sizeof(address));
            if (salt == 0 || address == 0) continue;

            std::uint32_t definition{ 0 };
            if (!read(address + ObjeOffset::k_TagHandle, &definition, sizeof(definition)) || std::ranges::find(definitions, definition) == definitions.end()) continue;
            const auto place{ static_cast<std::size_t>(std::ranges::find(found, definition, &LooseObject::Definition) - found.begin()) };
            if (place < found.size() && !isAttached[place]) continue;

            std::uint32_t parent{ 0 };
            if (!read(address + ObjeOffset::k_ParentHandle, &parent, sizeof(parent))) continue;

            const LooseObject object{ .Definition = definition, .Handle = static_cast<std::uint32_t>(salt) << 16 | static_cast<std::uint32_t>(index) };
            if (place == found.size())
            {
                found.push_back(object);
                isAttached.push_back(parent != k_NoHandle);
            }
            else if (parent == k_NoHandle)
            {
                found[place] = object;
                isAttached[place] = false;
            }
        }

        return found;
    }

    auto EntryInjectionService::CaptureLooseTemplates() -> void
    {
        if (m_TlsIndex == nullptr || !m_Sources.Read || (m_LooseLookFrame && m_Frame - *m_LooseLookFrame < k_LooseLookFrames)) return;

        // note: With the saved datums unread every model would look as if it had none.
        if (!m_IsSavedDatumsLoaded) this->LoadSavedDatums();

        std::vector<std::uint32_t> needed{};
        for (const auto& [definition, model] : m_TheaterModels)
        {
            std::shared_ptr<const GhostLook> held{};
            if (model.IsLoose && model.State == TheaterModelState::NoTemplate && !m_BlockedLoose.contains(definition) &&
                this->FindDatum(GhostObject{ .DefinitionTag = definition, .IsLoose = true }, held).Datum == nullptr) needed.push_back(definition);
        }
        if (needed.empty()) return;

        m_LooseLookFrame = m_Frame;
        const std::vector<LooseObject> before{ std::exchange(m_LooseObjects, {}) };

        const std::uintptr_t context{ Engine::Base::Hook::System::ReadThreadContext(*m_TlsIndex) };
        std::uintptr_t headers{ 0 };
        std::uintptr_t data{ 0 };
        std::int32_t used{ 0 };
        if (context == 0 || !m_Sources.Read(context + k_ThreadContextObjectDataOffset, &headers, sizeof(headers)) || headers == 0 ||
            !m_Sources.Read(headers + k_DataArrayData, &data, sizeof(data)) || data == 0 ||
            !m_Sources.Read(headers + k_DataArrayFirstUnusedIndex, &used, sizeof(used)) || used <= 0) return;

        std::vector<std::uint8_t> table(static_cast<std::size_t>((std::min)(used, static_cast<std::int32_t>(k_FakeObjectIndex))) * k_ObjectHeaderBytes);
        if (!m_Sources.Read(data, table.data(), table.size())) return;

        m_LooseObjects = EntryInjectionService::FindLooseObjects(table, needed, m_Sources.Read);
        for (const LooseObject& object : m_LooseObjects)
        {
            if (m_Templates.size() >= k_MaxEntryTemplates) return;
            if (std::ranges::find(before, object) == before.end()) continue;

            // note: Two definitions can share a model, and the first one gave it.
            const TheaterModel& model{ m_TheaterModels.at(object.Definition) };
            if (model.State != TheaterModelState::NoTemplate) continue;

            auto entryTemplate{ std::make_unique<EntryTemplate>() };
            entryTemplate->Model = EntryModelOf(model.ModeTag);
            bool isCleaned{ false };
            entryTemplate->Datum = this->CopyDatum(object.Handle, entryTemplate->DatumHeader, isCleaned);
            if (!isCleaned || DefinitionOfDatum(entryTemplate->Datum) != object.Definition) continue;

            m_Log.Message("[EntryInjectionService] INFO: Template of model {} taken from object {:08X} of the table: a datum of {} bytes.", entryTemplate->Model,
                object.Handle, entryTemplate->Datum.size());
            this->AddTemplate(std::move(entryTemplate));
        }
    }

    auto EntryInjectionService::CaptureWantedBiped() -> void
    {
        const WantedBiped wanted{ m_Store.GetWantedBiped() };
        if (wanted != m_Wanted)
        {
            m_Wanted = wanted;
            m_WantedFrame = m_Frame;
        }

        const bool wasReady{ std::exchange(m_IsWantedReady, false) };
        if (wanted.Definition == 0 || !m_Sources.Read) return;

        // note: With no room for another template there is nothing to wait for.
        const TheaterModel& model{ this->ResolveTheaterModel(wanted.Definition) };
        const bool isFull{ m_Templates.size() >= k_MaxEntryTemplates };
        m_IsWantedReady = model.State == TheaterModelState::Ready || (model.State == TheaterModelState::NoTemplate && isFull);

        // note: A template that was dropped is taken again once the biped had the time to be shown.
        if (wasReady && !m_IsWantedReady) m_WantedFrame = m_Frame;
        if (model.State != TheaterModelState::NoTemplate || isFull || wanted.Handle == k_NoHandle || m_Frame - m_WantedFrame < k_LooseLookFrames) return;

        m_WantedFrame = m_Frame;
        auto entryTemplate{ std::make_unique<EntryTemplate>() };
        entryTemplate->Model = EntryModelOf(model.ModeTag);
        bool isCleaned{ false };
        entryTemplate->Datum = this->CopyDatum(wanted.Handle, entryTemplate->DatumHeader, isCleaned);
        if (!isCleaned || DefinitionOfDatum(entryTemplate->Datum) != wanted.Definition) return;

        m_Log.Message("[EntryInjectionService] INFO: Template of model {} ({} nodes) taken from the biped {:08X} of the bot: a datum of {} bytes.", entryTemplate->Model,
            model.Mode.NodeCount, wanted.Handle, entryTemplate->Datum.size());
        this->AddTemplate(std::move(entryTemplate));
        m_IsWantedReady = true;
    }

    auto EntryInjectionService::CountGhosts() -> void
    {
        // The two sources of ghosts meet here and nowhere else: the theater and the actors of the Animator (AN.1).
        if (std::shared_ptr<const GhostFrame> newer{ m_GhostFrameStore.ShareIfNewer(m_TheaterFrame->Version) }) m_TheaterFrame = std::move(newer);
        if (std::shared_ptr<const ActorFrame> newer{ m_ActorStore.ShareIfNewer(m_ActorFrame->Version) }) m_ActorFrame = std::move(newer);

        const bool isTheaterOn{ m_GhostFrameStore.IsTheaterLoaded() || !m_TheaterFrame->Ghosts.empty() };
        const GhostSource origin{ ChooseGhostSource(isTheaterOn, m_Store.IsDrawingGhosts(), m_ActorFrame->Actors.size() + m_ActorFrame->Props.size()) };
        const bool isActors{ origin == GhostSource::Actors };
        if (isActors && m_BuiltActorVersion != m_ActorFrame->Version) this->BuildActorGhosts();

        // note: With the drawing of the theater off its ghosts are hidden, not replaced by the actors.
        const bool isHidden{ origin == GhostSource::None && !m_TheaterFrame->Ghosts.empty() };
        if (isHidden && !m_HiddenGhosts) m_HiddenGhosts = std::make_shared<const GhostFrame>();
        const std::shared_ptr<const GhostFrame>& source{ isActors ? m_ActorGhosts : isHidden ? m_HiddenGhosts : m_TheaterFrame };
        bool isNewFrame{ source != m_SourceGhostFrame };
        if (isNewFrame) m_SourceGhostFrame = source;

        // POSE.1: only the actors have a pose, the ghosts of the theater are drawn as they were recorded. The poses are written into a copy of the ghosts, again
        // when the actors change, and an animated pose or a clip once per frame of the game, not once per pass.
        const bool isSkeletonAsked{ m_ActorStore.TakeSkeletonLogRequest() };
        const bool isLoggingSkeleton{ isActors && isSkeletonAsked };
        const bool hasProps{ isActors && !m_ActorFrame->Props.empty() };
        const bool isAnimated{ hasProps || (isActors && std::ranges::any_of(m_PlacedActors,
            [](const ActorPlacement& actor) { return actor.Motion == ActorMotion::Clip || IsAnimatedPose(actor.Pose.Kind); })) };
        const bool isNewPoseFrame{ isAnimated && m_Frame != m_PosedFrame };
        // note: A gap in the frames tells the player of the clips that the actors were away.
        if (!isActors) ++m_ClipFrame;
        if (isNewFrame || isLoggingSkeleton || isNewPoseFrame)
        {
            const auto now{ std::chrono::steady_clock::now() };
            if (!m_PoseClockStart) m_PoseClockStart = now;

            if (!isActors) m_PoseNote.clear();
            const double step{ m_LastClipTime ? std::chrono::duration<double>(now - *m_LastClipTime).count() : 0.0 };
            m_LastClipTime = now;
            ++m_ClipFrame;
            m_GhostFrame = isActors ? this->PoseActors(std::chrono::duration<double>(now - *m_PoseClockStart).count(), step, isLoggingSkeleton) : m_SourceGhostFrame;
            m_PosedFrame = m_Frame;
            isNewFrame = isNewFrame || isNewPoseFrame;
        }

        m_ActorStatus.IsTheaterOn = isTheaterOn;
        m_ActorStatus.IsFaulted = isActors && m_IsFakeObjectFaulted;
        if (isActors && (isNewFrame || m_ActorCheckFrame != m_Frame))
        {
            // note: Once per frame of the game, for a template or the saved datums can come after the actors.
            m_ActorCheckFrame = m_Frame;
            m_ActorStatus.WithoutDatum = 0;
            for (const GhostPose& ghost : m_SourceGhostFrame->Ghosts)
            {
                const GhostObject& object{ ghost.Objects.front() };
                if (object.Prop != 0) continue;

                std::shared_ptr<const GhostLook> held{};
                if (this->FindDatum(object, held).Datum == nullptr) ++m_ActorStatus.WithoutDatum;
            }
        }
        m_ActorStatus.PoseNote = isActors ? m_PoseNote : std::string{};
        if (!m_ActorFrame->Actors.empty() || !m_ActorFrame->Props.empty()) m_ActorStore.SetStatus(m_ActorStatus);

        if (!isNewFrame && m_BuiltGhostVersion == m_GhostFrame->Version && m_BuiltTemplates == m_Templates.size()) return;

        m_BuiltGhostVersion = m_GhostFrame->Version;
        m_BuiltTemplates = m_Templates.size();
        // note: The panel of the theater decides with these counts when to hide its bot, so the actors are never in them.
        m_TheaterCounts = TheaterCounts{};
        for (auto& resolved : m_TheaterModels) resolved.second.IsLoose = false;
        if (isActors) return;

        m_TheaterCounts = TheaterCounts{ .Ghosts = static_cast<std::uint32_t>(m_GhostFrame->Ghosts.size()) };

        for (const GhostPose& ghost : m_GhostFrame->Ghosts)
        {
            for (const GhostObject& object : ghost.Objects)
            {
                ++m_TheaterCounts.Objects;
                TheaterModel& model{ this->ResolveTheaterModel(object.DefinitionTag) };
                model.IsLoose = model.IsLoose || object.IsLoose;

                if (model.State == TheaterModelState::Unresolved)
                {
                    ++m_TheaterCounts.Unresolved;
                    continue;
                }

                if (model.State != TheaterModelState::NoTemplate) continue;

                ++m_TheaterCounts.WithoutTemplate;
                if (object.IsBiped)
                {
                    // note: With the saved datums unread every model would look as if it had none.
                    if (!m_IsSavedDatumsLoaded) this->LoadSavedDatums();

                    ++m_TheaterCounts.BipedsWithoutTemplate;
                    std::shared_ptr<const GhostLook> held{};
                    if (!this->IsBlocked(object) && this->FindDatum(object, held).Datum == nullptr) ++m_TheaterCounts.BipedsWithoutDatum;
                }
                const std::uint16_t entryModel{ EntryModelOf(model.ModeTag) };
                if (m_TheaterCounts.Missing.size() < k_MaxListedModels && std::ranges::find(m_TheaterCounts.Missing, entryModel) == m_TheaterCounts.Missing.end())
                {
                    m_TheaterCounts.Missing.push_back(entryModel);
                }
            }
        }
    }

    auto EntryInjectionService::BuildActorGhosts() -> void
    {
        auto ghosts{ std::make_shared<GhostFrame>() };
        ghosts->Version = m_ActorFrame->Version;
        m_PlacedActors.clear();
        m_ActorStatus = ActorStatus{};

        // note: In the monitor of Forge the actors stay with the Spartan the player was before.
        const std::uint32_t spartan{ ChooseActorDefinition(m_ActorFrame->Definitions,
            [this](std::uint32_t definition) -> const ModeLayout& { return this->ResolveTheaterModel(definition).Mode; }) };

        for (const ActorPlacement& actor : m_ActorFrame->Actors)
        {
            const std::shared_ptr<const GhostLook> look{ actor.Look != k_NoLook ? m_LookStore.Find(actor.Look) : nullptr };
            std::uint32_t definition{ look ? DefinitionOfDatum(look->Datum.Datum) : 0 };
            if (definition != 0)
            {
                const TheaterModel& own{ this->ResolveTheaterModel(definition) };
                if (!IsActorModel(own.Mode) || !IsDatumOfModel(look->Datum, own)) definition = 0;
            }
            if (definition == 0) definition = spartan;

            TheaterModel* const model{ definition != 0 ? &this->ResolveTheaterModel(definition) : nullptr };
            if (model == nullptr)
            {
                ++m_ActorStatus.WithoutModel;
                continue;
            }

            if (actor.Look != k_NoLook && (!look || !IsDatumOfModel(look->Datum, *model))) ++m_ActorStatus.WithoutLook;
            if (model->Rest.size() != model->Mode.Inverses.size()) model->Rest = RestPose(model->Mode.Inverses);

            GhostObject object{ .DefinitionTag = definition, .Nodes = PlaceRest(model->Rest, actor.Position, actor.YawDegrees), .Team = actor.Team,
                .IsBiped = true, .Look = actor.Look };
            GhostPose& ghost{ ghosts->Ghosts.emplace_back(GhostPose{ .Team = actor.Team }) };
            ghost.Objects.push_back(std::move(object));
            m_PlacedActors.push_back(actor);
            ++m_ActorStatus.Placed;
        }

        for (const PropPlacement& prop : m_ActorFrame->Props)
        {
            GhostPose& ghost{ ghosts->Ghosts.emplace_back() };
            ghost.Objects.push_back(GhostObject{ .DefinitionTag = prop.Definition, .Prop = prop.Id });
            m_ActorStatus.Props.push_back(PropStatus{ .Id = prop.Id, .Definition = prop.Definition });
        }

        m_ActorGhosts = std::move(ghosts);
        m_BuiltActorVersion = m_ActorFrame->Version;
    }

    auto EntryInjectionService::PlaceProps(GhostFrame& posed, std::span<const ActorClipRequest> actors) -> void
    {
        const std::vector<PropPlacement>& props{ m_ActorFrame->Props };
        const std::optional<GameCamera> camera{ m_GameCamera.Read() };
        for (std::size_t index{ 0 }; index < props.size() && index < m_ActorStatus.Props.size() && m_PlacedActors.size() + index < posed.Ghosts.size(); ++index)
        {
            const PropPlacement& prop{ props[index] };
            GhostObject& object{ posed.Ghosts[m_PlacedActors.size() + index].Objects.front() };
            PropStatus& status{ m_ActorStatus.Props[index] };
            const auto tally{ m_PropTallies.find(prop.Definition) };
            status.DrawnFrames = tally != m_PropTallies.end() ? tally->second.Frames : 0;

            // note: It is placed also when its model is not ready, so the panel can read where it is.
            const auto actor{ std::ranges::find_if(actors, [&prop](const ActorClipRequest& request) { return request.Actor.Id == prop.Actor; }) };
            PropRequest request{ .Prop = prop.Id };
            if (camera) request.Camera = camera->Position;
            if (prop.Actor != 0 && actor != actors.end())
            {
                request.Actor = &*actor;
                request.Nodes = posed.Ghosts[static_cast<std::size_t>(&actor->Actor - m_PlacedActors.data())].Objects.front().Nodes;
            }
            PropPlace found{ m_PlaceProp ? m_PlaceProp(request) : PropPlace{ .Problem = "nothing places the objects" } };

            TheaterModel& model{ this->ResolveTheaterModel(prop.Definition) };
            status.Problem = WhyNoProp(model.Mode);
            if (!status.Problem.empty()) continue;

            std::shared_ptr<const GhostLook> held{};
            const DatumSource datum{ this->FindDatum(GhostObject{ .DefinitionTag = prop.Definition, .Prop = prop.Id }, held) };
            if (datum.Datum == nullptr) status.Problem = "waiting for its model: look at one of these objects in the map";
            else if (!NodeOffsetOf(*datum.Datum, model.Mode.NodeCount)) status.Problem = "its model and the object it is copied from have different nodes";
            else status.Problem = std::move(found.Problem);
            if (!status.Problem.empty() || !found.Place) continue;

            if (model.Rest.size() != model.Mode.Inverses.size()) model.Rest = RestPose(model.Mode.Inverses);
            object.Nodes = PlaceNodes(model.Rest, *found.Place);
        }
    }

    auto EntryInjectionService::PoseActors(double seconds, double step, bool isLoggingSkeleton) -> std::shared_ptr<const GhostFrame>
    {
        auto posed{ std::make_shared<GhostFrame>(*m_ActorGhosts) };
        std::uint32_t posedBipeds{ 0 };
        std::string problem{};
        bool isSkeletonLogged{ false };
        std::vector<ActorClipRequest> requests{};
        requests.reserve(m_PlacedActors.size());
        for (std::size_t index{ 0 }; index < posed->Ghosts.size() && index < m_PlacedActors.size(); ++index)
        {
            GhostPose& ghost{ posed->Ghosts[index] };
            const ActorPlacement& actor{ m_PlacedActors[index] };
            const GhostPoseOptions& options{ actor.Pose };
            const auto biped{ std::ranges::find_if(ghost.Objects, &GhostObject::IsBiped) };
            if (biped == ghost.Objects.end()) continue;

            TheaterModel& model{ this->ResolveTheaterModel(biped->DefinitionTag) };
            if (model.Mode.Status != ModeStatus::Ok)
            {
                problem = std::format("the render model of biped {:08X} did not read", biped->DefinitionTag);
                continue;
            }

            if (model.Rest.size() != model.Mode.Inverses.size()) model.Rest = RestPose(model.Mode.Inverses);
            if (!model.Rig)
            {
                model.Rig = FindPoseRig(model.Mode.Parents, model.Rest);
                m_Log.Message("[EntryInjectionService] INFO: Pose rig of biped {:08X} (mode {:08X}, {} nodes): {}.", biped->DefinitionTag, model.ModeTag,
                    model.Mode.NodeCount, model.Rig->IsValid ? "valid" : model.Rig->Reason);
            }

            if (isLoggingSkeleton && !isSkeletonLogged)
            {
                m_Log.Message("[EntryInjectionService] INFO: Skeleton of biped {:08X} (mode {:08X}), rest pose in model space (x forward, y left, z up):",
                    biped->DefinitionTag, model.ModeTag);
                for (const std::string& line : DescribeSkeleton(model.Mode.Parents, model.Mode.Names, model.Rest, *model.Rig, m_ResolveNodeName))
                {
                    m_Log.Message("[EntryInjectionService] INFO:   {}.", line);
                }
                isSkeletonLogged = true;
                m_ActorStatus.IsSkeletonLogged = true;
            }

            const ActorClipRequest& request{ requests.emplace_back(ActorClipRequest{ .Actor = actor, .Blend = m_ActorFrame->Blend, .Match = m_ClipMatch, .Frame = m_ClipFrame,
                .Seconds = step, .Definition = biped->DefinitionTag, .Names = model.Mode.Names, .Parents = model.Mode.Parents, .Rest = model.Rest,
                .ResolveName = m_ResolveNodeName, .Root = PlaceOf(actor.Position, actor.YawDegrees) }) };
            if (actor.Motion == ActorMotion::Clip)
            {
                std::string reason{ "no player of clips" };
                if (m_PlayClip) reason = m_PlayClip(request, biped->Nodes);
                if (reason.empty()) ++posedBipeds;
                else problem = std::move(reason);
                continue;
            }

            // note: It moves nothing here, and only takes note of the actor. A problem of the clips does not matter to a pose.
            if (m_PlayClip) m_PlayClip(request, biped->Nodes);
            if (options.Kind == PoseKind::None) continue;
            if (!model.Rig->IsValid)
            {
                problem = std::format("no rig for biped {:08X}: {}", biped->DefinitionTag, model.Rig->Reason);
                continue;
            }
            if (biped->Nodes.size() != model.Rest.size())
            {
                problem = std::format("biped {:08X} has {} nodes and its model {}", biped->DefinitionTag, biped->Nodes.size(), model.Rest.size());
                continue;
            }

            ApplyGhostPose(*model.Rig, model.Mode.Parents, model.Rest, options, seconds, biped->Nodes);
            ++posedBipeds;
        }

        this->PlaceProps(*posed, requests);
        m_PoseNote = NeedsPosing(m_PlacedActors, false) ? std::format("{} actors posed{}", posedBipeds, problem.empty() ? std::string{} : std::format(", {}", problem)) :
            isSkeletonLogged ? std::string{} : problem;
        return posed;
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
        const bool isTheaterDrawing{ m_Store.IsDrawingGhosts() };
        const bool isActorDrawing{ m_ActorStore.HasActors() };
        const bool isDrawingGhosts{ isTheaterDrawing || isActorDrawing };
        const bool isTurnedOff{ (m_IsTheaterDrawing && !isTheaterDrawing) || (m_IsActorDrawing && !isActorDrawing) };
        // note: Without anything to draw the poses are not made, so the gap of the clips is left here.
        if (m_IsActorDrawing && !isActorDrawing) ++m_ClipFrame;
        m_IsTheaterDrawing = isTheaterDrawing;
        m_IsActorDrawing = isActorDrawing;
        // Turning the ghosts or the actors off forgets the fake tables, so a fault of the engine is tried again the next time.
        const bool isRetry{ isTurnedOff && m_IsFakeObjectFaulted };
        if (isRetry || (!isDrawingGhosts && (!m_FakeHeaderArray.empty() || m_IsFakeObjectFaulted))) this->ResetFakeObject();

        const bool isWanted{ isDrawingGhosts && injectionPass && EntryInjectionService::IsWorldPass(outer) };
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
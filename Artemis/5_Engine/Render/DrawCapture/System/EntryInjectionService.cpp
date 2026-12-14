module;

#include <windows.h>

module Engine.Render.DrawCapture.System;
import :InjectionService;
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
    using Engine::Render::DrawCapture::Type::GhostDraw;
    using Engine::Render::DrawCapture::Type::GhostObject;
    using Engine::Render::DrawCapture::Type::GhostPose;
    using Engine::Render::DrawCapture::Type::InjectionSource;
    using Engine::Render::DrawCapture::Type::ModeLayout;
    using Engine::Render::DrawCapture::Type::ModeStatus;
    using Engine::Render::DrawCapture::Type::PaletteList;
    using Engine::Render::DrawCapture::Type::SkinMatrix;
    using Engine::Render::DrawCapture::Type::TargetSources;
    using Engine::Render::DrawCapture::Type::TheaterModel;
    using Engine::Render::DrawCapture::Type::TheaterModelState;
    using Engine::Render::DrawCapture::Type::EntryTableReading;
    using Engine::Render::DrawCapture::Type::GroupMember;
    using Engine::Render::DrawCapture::Type::InjectedEntry;
    using Engine::Render::DrawCapture::Type::InjectionPass;
    using Engine::Render::DrawCapture::Type::InjectionSlot;
    using Engine::Render::DrawCapture::Type::ModelDrawOptions;
    using Engine::Render::DrawCapture::Type::PassKind;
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
    using Engine::Render::DrawCapture::Type::k_RegionMaskBytes;
    using Engine::Render::DrawCapture::Type::k_ThreadContextPoolMapOffset;
    using Engine::Render::DrawCapture::Type::k_ThreadContextQueueFlagOffset;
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
    using Engine::Render::DrawCapture::Type::k_EntryCenterOffset;
    using Engine::Render::DrawCapture::Type::k_EntryRegionMaskOffset;
    using Engine::Render::DrawCapture::Type::k_EntryRegionMeshesOffset;
    using Engine::Render::DrawCapture::Type::k_GhostCullRadius;
    using Engine::Render::DrawCapture::Type::k_MaxEntryTemplates;
    using Engine::Render::DrawCapture::Type::k_MaxListedModels;
    using Engine::Render::DrawCapture::Type::k_NoMesh;
    using Engine::Render::DrawCapture::Type::k_RenderStateCopyBytes;
    using Engine::Render::DrawCapture::Type::k_LoggedPrologueBytes;
    using Engine::Render::DrawCapture::Type::k_MaxGroupMembers;
    using Engine::Render::DrawCapture::Type::k_MaxEntryCandidates;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteMatrices;
    using Engine::Render::DrawCapture::Type::k_CopyCullRadius;
    using Engine::Render::DrawCapture::Type::k_ObjectScaleRva;
    using Engine::Render::DrawCapture::Type::k_PaletteCacheRva;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteRegions;
    using Engine::Render::DrawCapture::Type::k_PaletteCountOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRegionsOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteAlignment;
    using Engine::Render::DrawCapture::Type::k_PaletteFrameRva;
    using Engine::Render::DrawCapture::Type::k_PaletteFrameShift;
    using Engine::Render::DrawCapture::Type::k_PaletteHeadroom;
    using Engine::Render::DrawCapture::Type::k_PaletteIndexMask;
    using Engine::Render::DrawCapture::Type::k_PaletteLimit;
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

    // The value the pass list puts back in the two scale floats after each entry.
    constexpr float k_NeutralScale{ 1.0f };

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

    // return: The distance between two points.
    auto Distance(const Vec3& a, const Vec3& b) -> float
    {
        return std::hypot(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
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

    // return: The translation of matrix m of the bytes of a palette.
    auto PaletteTranslation(std::span<const std::uint8_t> palette, std::size_t matrix) -> Vec3
    {
        std::array<float, 3> values{};
        const std::size_t first{ k_PaletteMatricesOffset + matrix * k_PaletteMatrixBytes };
        for (std::size_t axis{ 0 }; axis < values.size(); ++axis)
        {
            std::memcpy(&values[axis], palette.data() + first + sizeof(float) * k_PaletteTranslationFloats[axis], sizeof(float));
        }

        return Vec3{ .X = values[0], .Y = values[1], .Z = values[2] };
    }

    // return: The translation of a skin.
    auto SkinTranslation(const SkinMatrix& skin) -> Vec3
    {
        return Vec3{ .X = skin.Values[k_PaletteTranslationFloats[0]], .Y = skin.Values[k_PaletteTranslationFloats[1]], .Z = skin.Values[k_PaletteTranslationFloats[2]] };
    }

    auto Add(const Vec3& a, const Vec3& b) -> Vec3
    {
        return Vec3{ .X = a.X + b.X, .Y = a.Y + b.Y, .Z = a.Z + b.Z };
    }

    auto Subtract(const Vec3& a, const Vec3& b) -> Vec3
    {
        return Vec3{ .X = a.X - b.X, .Y = a.Y - b.Y, .Z = a.Z - b.Z };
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
            result = prepare(handle, std::bit_cast<std::uint32_t>(-1.0f), 0, entry, &extra) != 0 ? 1 : 0;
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

    auto EntryInjectionService::GridOffset(std::uint32_t copy, std::uint32_t count, float spacing) -> Vec3
    {
        const auto columns{ static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(count) + 1.0))) };

        return Vec3{ .X = static_cast<float>(copy % columns) * spacing, .Y = static_cast<float>(copy / columns) * spacing, .Z = 0.0f };
    }

    auto EntryInjectionService::SelectGroup(const std::vector<EntryCandidate>& candidates, std::uint16_t source, float radius) -> std::vector<std::uint16_t>
    {
        const auto found{ std::ranges::find(candidates, source, &EntryCandidate::Index) };
        if (found == candidates.end()) return {};

        std::vector<std::pair<float, std::uint16_t>> nearby{};
        for (const EntryCandidate& candidate : candidates)
        {
            if (candidate.Index == source) continue;

            const float distance{ Distance(candidate.Position, found->Position) };
            if (distance <= radius) nearby.emplace_back(distance, candidate.Index);
        }

        std::ranges::sort(nearby);

        std::vector<std::uint16_t> group{ source };
        for (const auto& [distance, index] : nearby)
        {
            if (group.size() == k_MaxGroupMembers) break;
            group.push_back(index);
        }

        return group;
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

        // The probe of the fake object: the entry preparation is taken only when the unwind table of the module says a function starts at its rva.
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
        else m_Log.Message("[EntryInjectionService] WARNING: No function starts at rva {:X} (the entry preparation), the fake object test is off.", k_PrepareEntryRva);

        return renderModel != 0;
    }

    auto EntryInjectionService::Stop() -> void
    {
        m_Store.SetInjecting(false);
        m_GhostFrameStore.SetDrawnByEntries(false);
        m_RenderModel.store(nullptr);
        m_Module.store(0);

        m_Entries.clear();
        m_Members.clear();
        m_BuiltCount = 0;
        m_OuterMarkDepth.reset();
        m_LastModel.reset();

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

    auto EntryInjectionService::ChooseSource(const std::vector<EntryCandidate>& candidates) -> std::int32_t
    {
        const std::int32_t requested{ m_Store.GetSourceIndex() };

        if (requested >= 0)
        {
            if (std::ranges::find(candidates, static_cast<std::uint16_t>(requested), &EntryCandidate::Index) != candidates.end()) return requested;

            m_Status.Note = std::format("Entry {} is not a visible entry with a palette in this pass.", requested);
            return -1;
        }

        if (candidates.empty())
        {
            m_Status.Note = "No visible entry with a palette in this pass.";
            return -1;
        }

        // The same model as last time nearest to where it was, so two objects of the same size do not take turns from one call to the next. While it is out of
        // view nothing is drawn (taking whatever else is visible drew copies of the pieces of the map).
        const EntryCandidate* chosen{ &candidates.front() };
        if (m_LastModel)
        {
            if (std::ranges::find(candidates, *m_LastModel, &EntryCandidate::Model) == candidates.end())
            {
                m_Status.Note = std::format("The source (model {}) is not visible in this pass.", *m_LastModel);
                return -1;
            }

            float nearest{ (std::numeric_limits<float>::max)() };
            for (const EntryCandidate& candidate : candidates)
            {
                if (candidate.Model != *m_LastModel) continue;

                const float distance{ Distance(candidate.Position, m_LastPosition) };
                if (distance < nearest)
                {
                    nearest = distance;
                    chosen = &candidate;
                }
            }
        }

        m_LastModel = chosen->Model;
        m_LastPosition = chosen->Position;
        return chosen->Index;
    }

    auto EntryInjectionService::IsBuilt(std::uintptr_t module, const std::vector<std::uint16_t>& group) const -> bool
    {
        if (group.size() != m_Members.size() || !this->IsLaidOut()) return false;

        for (std::size_t member{ 0 }; member < group.size(); ++member)
        {
            const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(group[member]) * k_RenderEntryStride };
            if (group[member] != m_Members[member].Index || ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) != m_Members[member].Palette) return false;
        }

        return true;
    }

    auto EntryInjectionService::WritePalette(std::uintptr_t module, const GroupMember& member, std::uint32_t index, const Vec3& offset) const -> void
    {
        auto* palette{ reinterpret_cast<std::uint8_t*>(module + k_PaletteCacheRva + (index & k_PaletteIndexMask)) };
        std::memcpy(palette, member.PaletteBytes.data(), member.PaletteBytes.size());

        const std::array<float, 3> shift{ offset.X, offset.Y, offset.Z };
        const std::size_t matrices{ (member.PaletteBytes.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes };

        for (std::size_t matrix{ 0 }; matrix < matrices; ++matrix)
        {
            std::uint8_t* first{ palette + k_PaletteMatricesOffset + matrix * k_PaletteMatrixBytes };

            for (std::size_t axis{ 0 }; axis < shift.size(); ++axis)
            {
                const std::uintptr_t address{ reinterpret_cast<std::uintptr_t>(first + sizeof(float) * k_PaletteTranslationFloats[axis]) };
                WriteValue<float>(address, ReadValue<float>(address) + shift[axis]);
            }
        }
    }

    auto EntryInjectionService::ReservePalette(std::uintptr_t module, std::uint32_t bytes) const -> std::uint32_t
    {
        // The engine reserves after the passes of objects too (first person, effects): the copies leave it k_PaletteHeadroom.
        const std::uint32_t aligned{ (bytes + k_PaletteAlignment - 1) & ~(k_PaletteAlignment - 1) };
        const auto offset{ ReadValue<std::int32_t>(module + k_PaletteOffsetRva) };
        if (offset < 0 || static_cast<std::uint32_t>(offset) + aligned + k_PaletteHeadroom > k_PaletteLimit) return k_NoPalette;

        const std::uint32_t slot{ (ReadValue<std::uint32_t>(module + k_PaletteFrameRva) << k_PaletteFrameShift) | static_cast<std::uint32_t>(offset) };
        const std::int32_t next{ offset + static_cast<std::int32_t>(aligned) };
        WriteValue<std::int32_t>(module + k_PaletteOffsetRva, next);
        if (ReadValue<std::int32_t>(module + k_PalettePeakRva) < next) WriteValue<std::int32_t>(module + k_PalettePeakRva, next);
        return slot;
    }

    auto EntryInjectionService::Capture(std::uintptr_t module, const std::vector<std::uint16_t>& group) -> void
    {
        m_Members.clear();

        for (const std::uint16_t index : group)
        {
            const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(index) * k_RenderEntryStride };
            const auto paletteIndex{ ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) };
            const std::uintptr_t palette{ module + k_PaletteCacheRva + (paletteIndex & k_PaletteIndexMask) };
            const std::uint32_t bytes{ PaletteBytes(PaletteMatrices(palette, ReadValue<std::int32_t>(entry + k_EntryRegionCountOffset))) };
            const std::uintptr_t first{ palette + k_PaletteMatricesOffset };

            GroupMember member{
                .Index = index,
                .Palette = paletteIndex,
                .RenderState = ReadValue<std::uintptr_t>(entry + k_EntryRenderStateOffset),
                .Position = Vec3{
                    .X = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[0]),
                    .Y = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[1]),
                    .Z = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[2]) } };
            std::memcpy(member.EntryBytes.data(), reinterpret_cast<const void*>(entry), k_RenderEntryStride);
            member.PaletteBytes.resize(bytes);
            std::memcpy(member.PaletteBytes.data(), reinterpret_cast<const void*>(palette), bytes);

            m_Members.push_back(std::move(member));
        }
    }

    auto EntryInjectionService::Layout(std::uintptr_t module) -> bool
    {
        m_BuiltCount = m_Store.GetCount();
        m_BuiltSpacing = m_Store.GetSpacing();
        m_BuiltSlot = m_Store.GetSlot();
        m_LayoutFrame = m_Frame;
        m_Entries.clear();

        if (m_BuiltSlot == InjectionSlot::Shared)
        {
            for (GroupMember& member : m_Members)
            {
                const std::uint32_t bytes{ static_cast<std::uint32_t>(member.PaletteBytes.size()) };
                member.SharedSlot = this->ReservePalette(module, bytes);
                if (member.SharedSlot == k_NoPalette) m_Status.SlotFailures += m_BuiltCount;
                else m_Status.PaletteBytes += bytes;
            }
        }

        m_Entries.reserve(static_cast<std::size_t>(m_BuiltCount) * m_Members.size());

        for (std::uint32_t copy{ 0 }; copy < m_BuiltCount; ++copy)
        {
            const Vec3 offset{ EntryInjectionService::GridOffset(copy + 1, m_BuiltCount, m_BuiltSpacing) };

            for (std::size_t memberIndex{ 0 }; memberIndex < m_Members.size(); ++memberIndex)
            {
                const GroupMember& member{ m_Members[memberIndex] };
                const std::uint32_t bytes{ static_cast<std::uint32_t>(member.PaletteBytes.size()) };
                std::uint32_t slot{ member.SharedSlot };

                if (m_BuiltSlot == InjectionSlot::Own)
                {
                    slot = this->ReservePalette(module, bytes);
                    if (slot != k_NoPalette)
                    {
                        m_Status.PaletteBytes += bytes;
                        this->WritePalette(module, member, slot, offset);
                    }
                }

                if (slot == k_NoPalette)
                {
                    ++m_Status.SlotFailures;
                    continue;
                }

                InjectedEntry injected{ .Bytes = member.EntryBytes, .Offset = offset, .Member = static_cast<std::uint16_t>(memberIndex) };
                std::memcpy(injected.Bytes.data() + k_EntryPaletteOffset, &slot, sizeof(slot));
                m_Entries.push_back(injected);
            }
        }

        return !m_Entries.empty();
    }

    auto EntryInjectionService::IsLaidOut() const -> bool
    {
        return m_LayoutFrame == m_Frame && m_Store.GetCount() == m_BuiltCount && m_Store.GetSpacing() == m_BuiltSpacing && m_Store.GetSlot() == m_BuiltSlot;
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
        const RenderModelFunction renderModel{ m_RenderModel.load() };
        if (renderModel == nullptr)
        {
            m_Status.Note = "The model render of the engine was not found (see the log).";
            return;
        }

        if (m_Store.GetSource() == InjectionSource::Theater)
        {
            if (m_Store.TakeTemplateResetRequest()) this->ResetTheater();

            this->BuildGhostDraws();
            this->CaptureTemplates(module, candidates);
            this->InjectTheater(module, pass, flags);
            if (m_Store.IsFakeObjectTest()) this->DrawFakeObjects(module, pass, flags);
            else if (!m_FakeHeaderArray.empty() || m_IsFakeObjectFaulted) this->ResetFakeObject();
            return;
        }

        const std::int32_t source{ this->ChooseSource(candidates) };
        if (source >= 0)
        {
            const std::vector<std::uint16_t> group{ EntryInjectionService::SelectGroup(candidates, static_cast<std::uint16_t>(source), m_Store.GetGroupRadius()) };
            if (!this->IsBuilt(module, group))
            {
                this->Capture(module, group);
                if (!this->Layout(module))
                {
                    m_Status.Note = "The palette cache has no room for one copy.";
                    return;
                }
            }

            m_Status.IsHolding = false;
        }
        else
        {
            // The source is out of view: the copies keep its last bytes, laid out again for the palettes of this frame. Its render state lives in a pool
            // of the engine, so the pointer stays readable even if the object goes.
            if (!m_Store.IsHolding() || !m_LastModel || m_Members.empty()) return;
            if (!this->IsLaidOut() && !this->Layout(module))
            {
                m_Status.Note = "The palette cache has no room for one copy.";
                return;
            }

            m_Status.IsHolding = true;
            m_Status.Note = std::format("Holding the last copies of model {}, out of view in this pass.", *m_LastModel);
        }

        // The camera the game renders this view with. Without it nothing is culled.
        const std::optional<GameCamera> camera{ m_Store.IsCulling() ? m_GameCamera.Read() : std::nullopt };
        const float cullRadius{ m_Store.GetGroupRadius() + k_CopyCullRadius };
        const Vec3 origin{ m_Members.front().Position };
        std::uint32_t culled{ 0 };
        std::optional<Vec3> lastOffset{};
        bool isCopyInView{ true };

        // The pass list sets the two scale floats from the render state of the entry before it draws it, and puts them back after. The values of the engine
        // are kept to put them back here too.
        const std::uintptr_t scale{ module + k_ObjectScaleRva };
        const std::array<float, 2> engineScale{ ReadValue<float>(scale), ReadValue<float>(scale + sizeof(float)) };
        const steady_clock::time_point start{ steady_clock::now() };
        std::optional<std::uint16_t> scaledMember{};

        for (InjectedEntry& injected : m_Entries)
        {
            // The entries of one copy are in a row with the same offset: the copy is culled once, around the first matrix of the source.
            if (camera && (!lastOffset || lastOffset->X != injected.Offset.X || lastOffset->Y != injected.Offset.Y || lastOffset->Z != injected.Offset.Z))
            {
                lastOffset = injected.Offset;
                const Vec3 place{ .X = origin.X + injected.Offset.X, .Y = origin.Y + injected.Offset.Y, .Z = origin.Z + injected.Offset.Z };
                isCopyInView = EntryInjectionService::IsInView(*camera, place, cullRadius);
                if (!isCopyInView) ++culled;
            }

            if (!isCopyInView) continue;

            const GroupMember& member{ m_Members[injected.Member] };

            if (scaledMember != injected.Member)
            {
                scaledMember = injected.Member;
                const bool hasState{ member.RenderState != 0 };
                WriteValue<float>(scale, hasState ? ReadValue<float>(member.RenderState + k_RenderStateScaleOffset) : k_NeutralScale);
                WriteValue<float>(scale + sizeof(float), hasState ? ReadValue<float>(member.RenderState + k_RenderStateScaleOffset + sizeof(float)) : k_NeutralScale);
            }

            if (m_BuiltSlot == InjectionSlot::Shared) this->WritePalette(module, member, member.SharedSlot, injected.Offset);

            const ModelDrawOptions options{ EntryInjectionService::BuildOptions(injected.Bytes[k_EntryDrawFlagsOffset], flags, pass) };
            renderModel(injected.Bytes.data(), &options, 0, flags, static_cast<std::int32_t>(pass), k_ModelRenderExtra);
            ++m_Status.ModelCalls;
        }

        WriteValue<float>(scale, engineScale[0]);
        WriteValue<float>(scale + sizeof(float), engineScale[1]);

        m_Status.Microseconds += duration<float, micro>(steady_clock::now() - start).count();
        m_Status.SourceIndex = source;
        m_Status.SourceMatrices = static_cast<std::uint16_t>((m_Members.front().PaletteBytes.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes);
        m_Status.GroupMembers = static_cast<std::uint32_t>(m_Members.size());
        m_Status.CulledCopies = culled;
        m_Status.Copies = m_Members.empty() ? 0u : static_cast<std::uint32_t>(m_Entries.size() / m_Members.size());
    }

    auto EntryInjectionService::MapPaletteNodes(std::span<const std::uint8_t> palette, std::span<const std::uint8_t> meshes, std::int32_t regions,
        const ModeLayout& mode) -> std::optional<std::vector<std::int16_t>>
    {
        if (palette.size() < k_PaletteMatricesOffset || (palette.size() - k_PaletteMatricesOffset) % k_PaletteMatrixBytes != 0) return std::nullopt;

        const std::size_t matrices{ (palette.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes };
        std::vector<std::int16_t> nodes(matrices, std::int16_t{ -1 });
        std::vector<bool> isGiven(matrices, false);

        // With node maps the engine writes the skin of node 0 first (A23 sec. 6). A region may still give that matrix, so it is not a conflict.
        if (mode.HasNodeMaps && matrices > 0) nodes[0] = 0;

        const std::size_t count{ (std::min)({ static_cast<std::size_t>((std::max)(regions, 0)), static_cast<std::size_t>(k_MaxPaletteRegions), meshes.size() }) };
        for (std::size_t region{ 0 }; region < count; ++region)
        {
            const std::uint8_t mesh{ meshes[region] };
            if (mesh == k_NoMesh) continue;
            if (mesh >= mode.MeshCount) return std::nullopt;

            std::int16_t first{ 0 };
            std::uint16_t length{ 0 };
            const std::size_t range{ k_PaletteRegionsOffset + region * k_PaletteRegionBytes };
            std::memcpy(&first, palette.data() + range, sizeof(first));
            std::memcpy(&length, palette.data() + range + sizeof(first), sizeof(length));
            if (first < 0 || length == 0) continue;
            if (static_cast<std::size_t>(first) + length > matrices) return std::nullopt;

            const auto list{ std::ranges::find(mode.Lists, static_cast<std::int32_t>(mesh), &PaletteList::Mesh) };
            if (list == mode.Lists.end()) continue;

            const std::size_t taken{ (std::min)(static_cast<std::size_t>(length), list->Nodes.size()) };
            for (std::size_t index{ 0 }; index < taken; ++index)
            {
                const std::uint8_t node{ list->Nodes[index] };
                if (node >= mode.NodeCount) return std::nullopt;

                const std::size_t slot{ static_cast<std::size_t>(first) + index };
                if (isGiven[slot] && nodes[slot] != node) return std::nullopt;

                nodes[slot] = static_cast<std::int16_t>(node);
                isGiven[slot] = true;
            }
        }

        return nodes;
    }

    auto EntryInjectionService::WriteGhostPalette(std::span<const std::uint8_t> palette, std::span<const std::int16_t> nodes, std::span<const SkinMatrix> skins,
        const Vec3& shift, std::span<std::uint8_t> output) -> bool
    {
        if (palette.size() < k_PaletteMatricesOffset || output.size() != palette.size()) return false;

        const std::size_t matrices{ (palette.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes };
        if (nodes.size() != matrices) return false;
        for (const std::int16_t node : nodes)
        {
            if (node >= 0 && static_cast<std::size_t>(node) >= skins.size()) return false;
        }

        std::memcpy(output.data(), palette.data(), palette.size());

        const std::array<float, 3> offset{ shift.X, shift.Y, shift.Z };
        for (std::size_t matrix{ 0 }; matrix < matrices; ++matrix)
        {
            std::uint8_t* first{ output.data() + k_PaletteMatricesOffset + matrix * k_PaletteMatrixBytes };

            if (nodes[matrix] >= 0)
            {
                std::memcpy(first, skins[static_cast<std::size_t>(nodes[matrix])].Values.data(), k_PaletteMatrixBytes);
                continue;
            }

            for (std::size_t axis{ 0 }; axis < offset.size(); ++axis)
            {
                float value{ 0.0f };
                std::memcpy(&value, first + sizeof(float) * k_PaletteTranslationFloats[axis], sizeof(float));
                value += offset[axis];
                std::memcpy(first + sizeof(float) * k_PaletteTranslationFloats[axis], &value, sizeof(float));
            }
        }

        return true;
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
        m_GhostDraws.clear();
        m_GhostPalettes.clear();
        m_GhostSlots.clear();
        m_TemplateSlots.clear();
        m_TheaterModels.clear();
        m_Templates.clear();
        m_GhostFrame = GhostFrame{};
        m_BuiltGhostVersion = 0;
        m_BuiltTemplates = 0;
        m_GhostLayoutFrame = 0;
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
        m_FakeEntries.clear();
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

        // The pool and the arrays are made once from the real ones (their element sizes and the fields the probe does not know).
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
        m_FakeEntryFrame = m_Frame;
        m_FakeEntries.clear();
        m_FakeRoots.clear();

        const auto prepare{ reinterpret_cast<PrepareEntryFunction>(m_PrepareEntry.load()) };
        if (prepare == nullptr || m_TlsIndex == nullptr)
        {
            m_Status.FakeObjectNote = "The entry preparation or the thread context of the engine was not found (see the log).";
            return;
        }

        if (m_IsFakeObjectFaulted)
        {
            m_Status.FakeObjectNote = "The engine faulted inside the preparation, the ghosts as objects are stopped (untick and tick to try again).";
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

        // Every object of every ghost gets a slot of its own in this frame.
        std::vector<const GhostObject*> objects{};
        for (const GhostPose& ghost : m_GhostFrame.Ghosts)
        {
            for (const GhostObject& object : ghost.Objects)
            {
                if (objects.size() < k_MaxFakeObjects) objects.push_back(&object);
            }
        }

        m_FakeRoots.resize(objects.size());
        m_FakeEntries.assign(objects.size() * k_RenderEntryStride, 0);
        std::vector<std::uint32_t> slots{};
        for (std::uint32_t slot{ 0 }; slot < objects.size(); ++slot)
        {
            if (this->BuildFakeObject(slot, *objects[slot])) slots.push_back(slot);
        }

        const std::array<std::uintptr_t, 3> tables{ reinterpret_cast<std::uintptr_t>(m_FakeHeaderArray.data()), reinterpret_cast<std::uintptr_t>(m_FakePoolArray.data()),
            reinterpret_cast<std::uintptr_t>(m_FakePoolMap.data()) };
        std::uint32_t built{ 0 };
        std::uint32_t refused{ 0 };
        for (const std::uint32_t slot : slots)
        {
            std::uint8_t* entry{ m_FakeEntries.data() + static_cast<std::size_t>(slot) * k_RenderEntryStride };
            std::array<std::uintptr_t, 3> fault{};
            const std::uint32_t handle{ k_FakeObjectSalt << 16 | (k_FakeObjectIndex + slot) };
            const std::int32_t result{ CallPrepareEntry(prepare, context, tables, handle, entry, fault) };
            if (result > 0)
            {
                const std::uint32_t none{ 0xFFFFFFFF };
                std::memcpy(entry + k_EntryObjectHandleOffset, &none, sizeof(none));
                ++built;
                continue;
            }

            // An entry the engine did not build is left empty (no render state), so it is not drawn.
            std::memset(entry, 0, k_RenderEntryStride);
            if (result == 0)
            {
                ++refused;
                continue;
            }

            m_IsFakeObjectFaulted = true;
            m_Log.Message("[EntryInjectionService] ERROR: fake object {} (definition {:X}): the engine faulted, code {:X} at rva {:X} reading {:X}, datum {:X}.",
                slot, objects[slot]->DefinitionTag, fault[0], fault[1] - module, fault[2], reinterpret_cast<std::uintptr_t>(m_FakeDatums[slot].data()));
            break;
        }

        m_Status.FakeObjectNote = std::format("{} of {} ghost objects built by the engine ({} with a datum saved on disk), {} without a datum copy or with nodes "
            "that do not fit, {} refused{}.", built, objects.size(), m_SavedDatumUses, objects.size() - slots.size(), refused,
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
        std::uint32_t drawn{ 0 };
        for (std::size_t slot{ 0 }; slot < m_FakeRoots.size(); ++slot)
        {
            std::uint8_t* entry{ m_FakeEntries.data() + slot * k_RenderEntryStride };
            std::uintptr_t renderState{ 0 };
            std::memcpy(&renderState, entry + k_EntryRenderStateOffset, sizeof(renderState));
            if (renderState == 0) continue;
            if (camera && !EntryInjectionService::IsInView(*camera, m_FakeRoots[slot], k_GhostCullRadius)) continue;

            WriteValue<float>(scale, ReadValue<float>(renderState + k_RenderStateScaleOffset));
            WriteValue<float>(scale + sizeof(float), ReadValue<float>(renderState + k_RenderStateScaleOffset + sizeof(float)));

            const ModelDrawOptions options{ EntryInjectionService::BuildOptions(entry[k_EntryDrawFlagsOffset], flags, pass) };
            renderModel(entry, &options, 0, flags, static_cast<std::int32_t>(pass), k_ModelRenderExtra);
            ++m_Status.ModelCalls;
            ++drawn;
        }

        WriteValue<float>(scale, engineScale[0]);
        WriteValue<float>(scale + sizeof(float), engineScale[1]);
        m_Status.TheaterObjectsDrawn = (std::max)(m_Status.TheaterObjectsDrawn, drawn);
    }

    auto EntryInjectionService::AttachTemplate(TheaterModel& model, const EntryTemplate& entryTemplate) -> void
    {
        model.Template = &entryTemplate;

        const std::span<const std::uint8_t> meshes{ entryTemplate.EntryBytes.data() + k_EntryRegionMeshesOffset, static_cast<std::size_t>(k_MaxPaletteRegions) };
        std::int32_t regions{ 0 };
        std::memcpy(&regions, entryTemplate.EntryBytes.data() + k_EntryRegionCountOffset, sizeof(regions));

        std::optional<std::vector<std::int16_t>> nodes{ EntryInjectionService::MapPaletteNodes(entryTemplate.PaletteBytes, meshes, regions, model.Mode) };
        const bool hasNode{ nodes && std::ranges::any_of(*nodes, [](std::int16_t node) { return node >= 0; }) };
        if (!hasNode)
        {
            model.State = TheaterModelState::BadLayout;
            model.SlotNodes.clear();

            std::string ranges{};
            for (std::int32_t region{ 0 }; region < (std::min)(regions, k_MaxPaletteRegions); ++region)
            {
                std::int16_t first{ 0 };
                std::uint16_t length{ 0 };
                const std::size_t range{ k_PaletteRegionsOffset + static_cast<std::size_t>(region) * k_PaletteRegionBytes };
                std::memcpy(&first, entryTemplate.PaletteBytes.data() + range, sizeof(first));
                std::memcpy(&length, entryTemplate.PaletteBytes.data() + range + sizeof(first), sizeof(length));
                ranges += std::format(" [mesh {} first {} count {}]", meshes[static_cast<std::size_t>(region)], first, length);
            }

            m_Log.Message("[EntryInjectionService] WARNING: The template of model {} does not fit its render model {:08X} ({} nodes, {} meshes, node maps {}, {} "
                "matrices):{}.", entryTemplate.Model, model.ModeTag, model.Mode.NodeCount, model.Mode.MeshCount, model.Mode.HasNodeMaps,
                (entryTemplate.PaletteBytes.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes, ranges);
            return;
        }

        model.SlotNodes = std::move(*nodes);
        model.State = TheaterModelState::Ready;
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
        if (entryTemplate != m_Templates.end()) this->AttachTemplate(model, **entryTemplate);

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

        const std::uintptr_t cache{ module + k_PaletteCacheRva };
        for (const EntryCandidate& candidate : candidates)
        {
            if (m_Templates.size() >= k_MaxEntryTemplates) return;

            const auto wanted{ std::ranges::find(needed, candidate.Model) };
            if (wanted == needed.end()) continue;

            const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(candidate.Index) * k_RenderEntryStride };
            const std::uintptr_t renderState{ ReadValue<std::uintptr_t>(entry + k_EntryRenderStateOffset) };
            const std::uintptr_t regionMask{ ReadValue<std::uintptr_t>(entry + k_EntryRegionMaskOffset) };
            const std::uintptr_t palette{ cache + (ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) & k_PaletteIndexMask) };

            auto entryTemplate{ std::make_unique<EntryTemplate>() };
            entryTemplate->Model = candidate.Model;
            std::memcpy(entryTemplate->EntryBytes.data(), reinterpret_cast<const void*>(entry), k_RenderEntryStride);
            entryTemplate->PaletteBytes.resize(PaletteBytes(candidate.Matrices));
            std::memcpy(entryTemplate->PaletteBytes.data(), reinterpret_cast<const void*>(palette), entryTemplate->PaletteBytes.size());

            // The render state and the region mask belong to the object: a ghost needs its own copy of both, which a template without cannot give.
            entryTemplate->HasRenderState = renderState != 0 && m_Sources.Read(renderState, entryTemplate->RenderState.data(), k_RenderStateCopyBytes);
            if (!entryTemplate->HasRenderState) continue;

            entryTemplate->HasRegionMask = regionMask != 0 && m_Sources.Read(regionMask, entryTemplate->RegionMask.data(), k_RegionMaskBytes);
            if (regionMask != 0 && !entryTemplate->HasRegionMask) continue;

            // The datum of the object, for the probe of the fake object: a copy of every field the engine expects, with the header that finds it.
            entryTemplate->Datum = this->CopyDatum(ReadValue<std::uint32_t>(entry + k_EntryObjectHandleOffset), entryTemplate->DatumHeader);

            std::array<float, 3> center{};
            std::memcpy(center.data(), entryTemplate->EntryBytes.data() + k_EntryCenterOffset, sizeof(center));
            entryTemplate->Center = Vec3{ .X = center[0], .Y = center[1], .Z = center[2] };
            entryTemplate->Root = candidate.Position;

            m_Log.Message("[EntryInjectionService] INFO: Template of model {} taken from entry {}: {} regions, {} matrices, region mask {}.",
                candidate.Model, candidate.Index, candidate.Regions, candidate.Matrices, entryTemplate->HasRegionMask);

            const EntryTemplate& kept{ *m_Templates.emplace_back(std::move(entryTemplate)) };
            needed.erase(wanted);

            for (auto& resolved : m_TheaterModels)
            {
                TheaterModel& model{ resolved.second };
                if (model.State == TheaterModelState::NoTemplate && EntryModelOf(model.ModeTag) == kept.Model) this->AttachTemplate(model, kept);
            }

            this->SaveDatum(kept);

            if (needed.empty()) return;
        }
    }

    auto EntryInjectionService::BuildGhostDraws() -> void
    {
        const bool isNewFrame{ m_GhostFrameStore.CopyIfNewer(m_GhostFrame.Version, m_GhostFrame) };
        if (!isNewFrame && m_BuiltGhostVersion == m_GhostFrame.Version && m_BuiltTemplates == m_Templates.size()) return;

        m_BuiltGhostVersion = m_GhostFrame.Version;
        m_BuiltTemplates = m_Templates.size();
        m_GhostDraws.clear();
        m_GhostPalettes.clear();
        m_GhostLayoutFrame = 0;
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

                if (model.State == TheaterModelState::NoTemplate)
                {
                    ++m_TheaterCounts.WithoutTemplate;
                    const std::uint16_t entryModel{ EntryModelOf(model.ModeTag) };
                    if (m_TheaterCounts.Missing.size() < k_MaxListedModels && std::ranges::find(m_TheaterCounts.Missing, entryModel) == m_TheaterCounts.Missing.end())
                    {
                        m_TheaterCounts.Missing.push_back(entryModel);
                    }
                    continue;
                }

                // A first matrix that takes a node places the matrices that keep the template: they move with it.
                const auto anchor{ std::ranges::find_if(model.SlotNodes, [](std::int16_t node) { return node >= 0; }) };
                if (model.State != TheaterModelState::Ready || anchor == model.SlotNodes.end() || !ComputeSkins(object.Nodes, model.Mode, m_Skins))
                {
                    ++m_TheaterCounts.BadLayout;
                    continue;
                }

                const EntryTemplate& entryTemplate{ *model.Template };
                const auto anchorSlot{ static_cast<std::size_t>(std::distance(model.SlotNodes.begin(), anchor)) };
                const Vec3 shift{ Subtract(SkinTranslation(m_Skins[static_cast<std::size_t>(*anchor)]), PaletteTranslation(entryTemplate.PaletteBytes, anchorSlot)) };

                const std::size_t offset{ m_GhostPalettes.size() };
                m_GhostPalettes.resize(offset + entryTemplate.PaletteBytes.size());
                if (!EntryInjectionService::WriteGhostPalette(entryTemplate.PaletteBytes, model.SlotNodes, m_Skins, shift,
                    std::span<std::uint8_t>{ m_GhostPalettes.data() + offset, entryTemplate.PaletteBytes.size() }))
                {
                    m_GhostPalettes.resize(offset);
                    ++m_TheaterCounts.BadLayout;
                    continue;
                }

                m_GhostDraws.push_back(GhostDraw{
                    .Template = &entryTemplate,
                    .PaletteOffset = offset,
                    .Center = Add(entryTemplate.Center, shift),
                    .Root = Add(entryTemplate.Root, shift) });
            }
        }
    }

    auto EntryInjectionService::LayoutGhosts(std::uintptr_t module) -> void
    {
        m_GhostLayoutFrame = m_Frame;
        m_GhostLayoutSlot = m_Store.GetSlot();
        m_GhostSlots.assign(m_GhostDraws.size(), k_NoPalette);
        m_TemplateSlots.clear();
        m_TheaterCounts.PaletteBytes = 0;

        for (std::size_t index{ 0 }; index < m_GhostDraws.size(); ++index)
        {
            const GhostDraw& draw{ m_GhostDraws[index] };
            const auto bytes{ static_cast<std::uint32_t>(draw.Template->PaletteBytes.size()) };

            if (m_GhostLayoutSlot == InjectionSlot::Shared)
            {
                const auto [found, isNew]{ m_TemplateSlots.try_emplace(draw.Template, k_NoPalette) };
                if (isNew)
                {
                    found->second = this->ReservePalette(module, bytes);
                    if (found->second != k_NoPalette) m_TheaterCounts.PaletteBytes += bytes;
                }
                m_GhostSlots[index] = found->second;
                continue;
            }

            const std::uint32_t slot{ this->ReservePalette(module, bytes) };
            if (slot == k_NoPalette) continue;

            m_TheaterCounts.PaletteBytes += bytes;
            std::memcpy(reinterpret_cast<void*>(module + k_PaletteCacheRva + (slot & k_PaletteIndexMask)), m_GhostPalettes.data() + draw.PaletteOffset, bytes);
            m_GhostSlots[index] = slot;
        }
    }

    auto EntryInjectionService::InjectTheater(std::uintptr_t module, std::uint32_t pass, std::uint32_t flags) -> void
    {
        const RenderModelFunction renderModel{ m_RenderModel.load() };
        this->BuildGhostDraws();

        m_Status.IsTheater = true;
        m_Status.Templates = static_cast<std::uint32_t>(m_Templates.size());
        m_Status.TheaterGhosts = m_TheaterCounts.Ghosts;
        m_Status.TheaterObjects = m_TheaterCounts.Objects;
        m_Status.UnresolvedObjects = m_TheaterCounts.Unresolved;
        m_Status.ObjectsWithoutTemplate = m_TheaterCounts.WithoutTemplate;
        m_Status.BadLayoutObjects = m_TheaterCounts.BadLayout;
        m_Status.MissingModels = m_TheaterCounts.Missing;

        if (renderModel == nullptr)
        {
            m_Status.Note = "The model render of the engine was not found (see the log).";
            return;
        }

        if (m_GhostDraws.empty())
        {
            if (m_GhostFrame.Ghosts.empty()) m_Status.Note = "No ghosts: load a theater and show its ghosts.";
            else if (m_TheaterCounts.WithoutTemplate > 0) m_Status.Note = "Waiting for an object of each missing model to be in view once, to take its template.";
            else m_Status.Note = "No ghost object can be drawn (see the log).";
            return;
        }

        // With the ghosts drawn as objects of the engine, the template path only keeps its counts and its templates.
        if (m_Store.IsFakeObjectTest()) return;

        // The palettes are reserved once per frame of the cache, by the first pass that draws: the other passes of the frame draw with the same slots.
        if (m_GhostLayoutFrame != m_Frame || m_GhostLayoutSlot != m_Store.GetSlot() || m_GhostSlots.size() != m_GhostDraws.size()) this->LayoutGhosts(module);
        m_Status.PaletteBytes = m_TheaterCounts.PaletteBytes;

        const std::optional<GameCamera> camera{ m_Store.IsCulling() ? m_GameCamera.Read() : std::nullopt };
        const std::uintptr_t scale{ module + k_ObjectScaleRva };
        const std::array<float, 2> engineScale{ ReadValue<float>(scale), ReadValue<float>(scale + sizeof(float)) };
        const steady_clock::time_point start{ steady_clock::now() };
        const EntryTemplate* scaledTemplate{ nullptr };
        alignas(16) std::array<std::uint8_t, k_RenderEntryStride> entry{};
        std::uint32_t culled{ 0 };
        std::uint32_t drawn{ 0 };

        for (std::size_t index{ 0 }; index < m_GhostDraws.size(); ++index)
        {
            const GhostDraw& draw{ m_GhostDraws[index] };
            const std::uint32_t slot{ m_GhostSlots[index] };
            if (slot == k_NoPalette)
            {
                ++m_Status.SlotFailures;
                continue;
            }

            if (camera && !EntryInjectionService::IsInView(*camera, draw.Root, k_GhostCullRadius))
            {
                ++culled;
                continue;
            }

            const EntryTemplate& entryTemplate{ *draw.Template };
            if (scaledTemplate != &entryTemplate)
            {
                scaledTemplate = &entryTemplate;
                std::array<float, 2> templateScale{};
                std::memcpy(templateScale.data(), entryTemplate.RenderState.data() + k_RenderStateScaleOffset, sizeof(templateScale));
                WriteValue<float>(scale, templateScale[0]);
                WriteValue<float>(scale + sizeof(float), templateScale[1]);
            }

            if (m_GhostLayoutSlot == InjectionSlot::Shared)
            {
                std::memcpy(reinterpret_cast<void*>(module + k_PaletteCacheRva + (slot & k_PaletteIndexMask)), m_GhostPalettes.data() + draw.PaletteOffset,
                    entryTemplate.PaletteBytes.size());
            }

            // The entry of the template, pointed at the copies of its render state and region mask, with the palette of the ghost as both palettes (the one of
            // the last frame of the template is gone) and its center moved with it.
            entry = entryTemplate.EntryBytes;
            const auto renderState{ reinterpret_cast<std::uintptr_t>(entryTemplate.RenderState.data()) };
            const std::array<float, 3> center{ draw.Center.X, draw.Center.Y, draw.Center.Z };
            std::memcpy(entry.data() + k_EntryPaletteOffset, &slot, sizeof(slot));
            std::memcpy(entry.data() + k_EntrySecondPaletteOffset, &slot, sizeof(slot));
            std::memcpy(entry.data() + k_EntryRenderStateOffset, &renderState, sizeof(renderState));
            std::memcpy(entry.data() + k_EntryCenterOffset, center.data(), sizeof(center));
            if (entryTemplate.HasRegionMask)
            {
                const auto regionMask{ reinterpret_cast<std::uintptr_t>(entryTemplate.RegionMask.data()) };
                std::memcpy(entry.data() + k_EntryRegionMaskOffset, &regionMask, sizeof(regionMask));
            }

            const ModelDrawOptions options{ EntryInjectionService::BuildOptions(entry[k_EntryDrawFlagsOffset], flags, pass) };
            renderModel(entry.data(), &options, 0, flags, static_cast<std::int32_t>(pass), k_ModelRenderExtra);
            ++m_Status.ModelCalls;
            ++drawn;
        }

        WriteValue<float>(scale, engineScale[0]);
        WriteValue<float>(scale + sizeof(float), engineScale[1]);

        m_Status.Microseconds += duration<float, micro>(steady_clock::now() - start).count();
        m_Status.TheaterObjectsDrawn = (std::max)(m_Status.TheaterObjectsDrawn, drawn);
        m_Status.CulledCopies = culled;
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
        // Turning the injection off lets the next one choose its source again.
        if (!m_Store.IsInjecting()) m_LastModel.reset();

        // While the entries draw the ghosts of the theater, the recipe draws none of them (a ghost drawn twice fights with itself in depth).
        m_GhostFrameStore.SetDrawnByEntries(m_Store.IsInjecting() && m_Store.GetSource() == InjectionSource::Theater);

        const bool isWanted{ m_Store.IsInjecting() && injectionPass && m_Store.IsPassEnabled(*injectionPass) && EntryInjectionService::IsWorldPass(outer) };
        if (isWanted && !isOuter) ++m_Status.BatchCalls;

        const bool isInjecting{ isWanted && isOuter };
        const bool isListed{ pass == k_ColorPass && isOuter };
        if (!isListed && !isInjecting) return;

        const std::uint16_t used{ (std::min)(reading.EntriesUsed, reading.EntriesCapacity) };
        std::vector<EntryCandidate> candidates{ this->ScanCandidates(module, used) };

        if (isListed)
        {
            m_Status.VisibleEntries = static_cast<std::uint16_t>(candidates.size());
            m_Status.Candidates.assign(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>((std::min)(candidates.size(), k_MaxEntryCandidates)));
            if (m_Store.TakeEntryLogRequest()) this->LogEntries(module, reading, markDepth);
        }

        if (isInjecting) this->Inject(module, pass, flags, candidates);
    }
}
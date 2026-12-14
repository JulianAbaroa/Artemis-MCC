module;

#include <windows.h>

module Engine.Render.DrawCapture.System;
import :InjectionService;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::EntryCandidate;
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

    using Common::Engine::Type::k_ModelRenderExtra;
    using Common::Engine::Type::k_NoPalette;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Memory::Type::Signature::k_EntryInjectionWindow;
    using Engine::Base::Memory::Type::Signature::k_RenderModelPrologue;
    using Engine::Base::Memory::Type::Signature::k_RenderModelRva;
    using Engine::Render::DrawCapture::Type::k_AlbedoPass;
    using Engine::Render::DrawCapture::Type::k_ColorPass;
    using Engine::Render::DrawCapture::Type::k_DepthPass;
    using Engine::Render::DrawCapture::Type::k_EntryDrawFlagsOffset;
    using Engine::Render::DrawCapture::Type::k_EntryModelOffset;
    using Engine::Render::DrawCapture::Type::k_EntryPaletteOffset;
    using Engine::Render::DrawCapture::Type::k_EntryRegionCountOffset;
    using Engine::Render::DrawCapture::Type::k_EntryRenderStateOffset;
    using Engine::Render::DrawCapture::Type::k_EntrySecondPaletteOffset;
    using Engine::Render::DrawCapture::Type::k_EntryVisibleOffset;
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
        return renderModel != 0;
    }

    auto EntryInjectionService::Stop() -> void
    {
        m_Store.SetInjecting(false);
        m_RenderModel.store(nullptr);
        m_Module.store(0);

        m_Entries.clear();
        m_Members.clear();
        m_BuiltCount = 0;
        m_OuterMarkDepth.reset();
        m_LastModel.reset();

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
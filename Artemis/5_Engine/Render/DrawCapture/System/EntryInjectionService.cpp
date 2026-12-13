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
    using Engine::Render::DrawCapture::Type::k_MaxEntryCandidates;
    using Engine::Render::DrawCapture::Type::k_MaxPaletteMatrices;
    using Engine::Render::DrawCapture::Type::k_ObjectScaleRva;
    using Engine::Render::DrawCapture::Type::k_PaletteCacheRva;
    using Engine::Render::DrawCapture::Type::k_PaletteCountOffset;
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
        m_Palette.clear();
        m_BuiltSource = -1;
        m_BuiltCount = 0;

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

            const auto matrices{ ReadValue<std::uint16_t>(cache + offset + k_PaletteCountOffset) };
            if (matrices == 0 || matrices > k_MaxPaletteMatrices || offset + PaletteBytes(matrices) > k_PalettePriorityLimit) continue;

            const std::uintptr_t first{ cache + offset + k_PaletteMatricesOffset };
            candidates.push_back(EntryCandidate{
                .Index = index,
                .Model = ReadValue<std::uint16_t>(entry + k_EntryModelOffset),
                .Regions = ReadValue<std::int32_t>(entry + k_EntryRegionCountOffset),
                .Matrices = matrices,
                .HasSecondPalette = ReadValue<std::uint32_t>(entry + k_EntrySecondPaletteOffset) != k_NoPalette,
                .Position = Vec3{
                    .X = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[0]),
                    .Y = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[1]),
                    .Z = ReadValue<float>(first + sizeof(float) * k_PaletteTranslationFloats[2]) } });
        }

        std::ranges::stable_sort(candidates, std::greater{}, &EntryCandidate::Matrices);
        return candidates;
    }

    auto EntryInjectionService::ChooseSource(const std::vector<EntryCandidate>& candidates) -> std::int32_t
    {
        const std::int32_t requested{ m_Store.GetSourceIndex() };

        if (requested < 0)
        {
            if (candidates.empty())
            {
                m_Status.Note = "No visible entry with a palette in this pass.";
                return -1;
            }

            return candidates.front().Index;
        }

        const auto found{ std::ranges::find(candidates, static_cast<std::uint16_t>(requested), &EntryCandidate::Index) };
        if (found == candidates.end())
        {
            m_Status.Note = std::format("Entry {} is not a visible entry with a palette in this pass.", requested);
            return -1;
        }

        return requested;
    }

    auto EntryInjectionService::IsBuilt(std::uintptr_t module, std::int32_t source) const -> bool
    {
        const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(source) * k_RenderEntryStride };

        return source == m_BuiltSource && ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) == m_BuiltPalette
            && m_Store.GetCount() == m_BuiltCount && m_Store.GetSpacing() == m_BuiltSpacing && m_Store.GetSlot() == m_BuiltSlot;
    }

    auto EntryInjectionService::WritePalette(std::uintptr_t module, std::uint32_t index, const Vec3& offset) const -> void
    {
        auto* palette{ reinterpret_cast<std::uint8_t*>(module + k_PaletteCacheRva + (index & k_PaletteIndexMask)) };
        std::memcpy(palette, m_Palette.data(), m_Palette.size());

        const std::array<float, 3> shift{ offset.X, offset.Y, offset.Z };
        const std::size_t matrices{ (m_Palette.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes };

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

    auto EntryInjectionService::Build(std::uintptr_t module, std::int32_t source) -> bool
    {
        const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(source) * k_RenderEntryStride };
        const auto paletteIndex{ ReadValue<std::uint32_t>(entry + k_EntryPaletteOffset) };
        const std::uintptr_t palette{ module + k_PaletteCacheRva + (paletteIndex & k_PaletteIndexMask) };
        const auto matrices{ ReadValue<std::uint16_t>(palette + k_PaletteCountOffset) };
        const std::uint32_t bytes{ PaletteBytes(matrices) };

        m_BuiltSource = source;
        m_BuiltPalette = paletteIndex;
        m_BuiltCount = m_Store.GetCount();
        m_BuiltSpacing = m_Store.GetSpacing();
        m_BuiltSlot = m_Store.GetSlot();

        m_Palette.resize(bytes);
        std::memcpy(m_Palette.data(), reinterpret_cast<const void*>(palette), bytes);

        InjectedEntry copy{};
        std::memcpy(copy.Bytes.data(), reinterpret_cast<const void*>(entry), k_RenderEntryStride);
        m_Entries.assign(m_BuiltCount, copy);

        std::uint32_t withPalette{ 0 };

        for (std::uint32_t index{ 0 }; index < m_BuiltCount; ++index)
        {
            InjectedEntry& injected{ m_Entries[index] };
            injected.Offset = EntryInjectionService::GridOffset(index + 1, m_BuiltCount, m_BuiltSpacing);

            if (m_BuiltSlot == InjectionSlot::Shared && index > 0)
            {
                std::memcpy(injected.Bytes.data() + k_EntryPaletteOffset, &m_SharedSlot, sizeof(m_SharedSlot));
                ++withPalette;
                continue;
            }

            const std::uint32_t slot{ this->ReservePalette(module, bytes) };

            if (slot == k_NoPalette)
            {
                m_Status.SlotFailures += m_BuiltCount - index;
                break;
            }

            m_Status.PaletteBytes += bytes;
            if (m_BuiltSlot == InjectionSlot::Shared) m_SharedSlot = slot;
            else this->WritePalette(module, slot, injected.Offset);

            std::memcpy(injected.Bytes.data() + k_EntryPaletteOffset, &slot, sizeof(slot));
            ++withPalette;
        }

        m_Entries.resize(withPalette);
        return withPalette != 0;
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
        if (source < 0) return;

        if (!this->IsBuilt(module, source) && !this->Build(module, source))
        {
            m_Status.Note = "The palette cache has no room for one copy.";
            m_BuiltSource = -1;
            return;
        }

        const std::uintptr_t entry{ module + k_RenderEntryTableRva + static_cast<std::uintptr_t>(source) * k_RenderEntryStride };
        const auto state{ ReadValue<std::uintptr_t>(entry + k_EntryRenderStateOffset) };
        const std::uintptr_t scale{ module + k_ObjectScaleRva };
        const steady_clock::time_point start{ steady_clock::now() };

        // The pass list sets the two scale floats from the render state of the entry before it draws it, and puts them back after.
        if (state != 0)
        {
            WriteValue<float>(scale, ReadValue<float>(state + k_RenderStateScaleOffset));
            WriteValue<float>(scale + sizeof(float), ReadValue<float>(state + k_RenderStateScaleOffset + sizeof(float)));
        }

        for (InjectedEntry& injected : m_Entries)
        {
            if (m_BuiltSlot == InjectionSlot::Shared) this->WritePalette(module, m_SharedSlot, injected.Offset);

            const ModelDrawOptions options{ EntryInjectionService::BuildOptions(injected.Bytes[k_EntryDrawFlagsOffset], flags, pass) };
            renderModel(injected.Bytes.data(), &options, 0, flags, static_cast<std::int32_t>(pass), k_ModelRenderExtra);
            ++m_Status.ModelCalls;
        }

        WriteValue<float>(scale, k_NeutralScale);
        WriteValue<float>(scale + sizeof(float), k_NeutralScale);

        m_Status.Microseconds += duration<float, micro>(steady_clock::now() - start).count();
        m_Status.SourceIndex = source;
        m_Status.SourceMatrices = static_cast<std::uint16_t>((m_Palette.size() - k_PaletteMatricesOffset) / k_PaletteMatrixBytes);
        m_Status.Copies = static_cast<std::uint32_t>(m_Entries.size());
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

        const std::optional<InjectionPass> injectionPass{ EntryInjectionService::ToInjectionPass(pass) };
        const bool isInjecting{ m_Store.IsInjecting() && injectionPass && m_Store.IsPassEnabled(*injectionPass) && EntryInjectionService::IsWorldPass(outer) };
        if (pass != k_ColorPass && !isInjecting) return;

        const std::uint16_t used{ (std::min)(reading.EntriesUsed, reading.EntriesCapacity) };
        std::vector<EntryCandidate> candidates{ this->ScanCandidates(module, used) };

        if (pass == k_ColorPass)
        {
            m_Status.VisibleEntries = static_cast<std::uint16_t>(candidates.size());
            m_Status.Candidates.assign(candidates.begin(), candidates.begin() + static_cast<std::ptrdiff_t>((std::min)(candidates.size(), k_MaxEntryCandidates)));
        }

        if (isInjecting) this->Inject(module, pass, flags, candidates);
    }
}
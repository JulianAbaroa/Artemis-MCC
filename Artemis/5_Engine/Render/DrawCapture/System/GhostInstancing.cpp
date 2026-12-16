module;

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System:GhostInstancing;

import Common.Dxbc.Type;
import Common.Dxbc.System;
import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostInstanceCounts;
    using Engine::Render::DrawCapture::Type::GhostLodDraw;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostGpuState;
    using Engine::Render::DrawCapture::Type::GhostMapEntry;
    using Engine::Render::DrawCapture::Type::GhostMapKey;
    using Engine::Render::DrawCapture::Type::GhostPaletteEntry;
    using Engine::Render::DrawCapture::Type::GhostPaletteUpload;
    using Engine::Render::DrawCapture::Type::GhostRowJob;
    using Engine::Render::DrawCapture::Type::GhostPlanGroup;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceGroupKeyHash;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::InstanceMember;
    using Engine::Render::DrawCapture::Type::InstanceMode;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::FakePalette;
    using Engine::Render::DrawCapture::Type::InstanceVariant;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_ConstantAlignmentFloat4s;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_InstancePaletteFloat4s;
    using Engine::Render::DrawCapture::Type::k_InstanceRingBytes;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_NoTableIndex;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRowFloat4s;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_ShaderBytecodeMaxBytes;

    // The open group of this thread.
    thread_local Engine::Render::DrawCapture::System::GhostInstancing* t_Active{ nullptr };

    // While the mod creates a variant on this thread, the creation is not kept as a shader of the game.
    thread_local bool t_IsOwnCreation{ false };

    std::atomic<bool> s_IsShaderHooked{ false };

    // The most notes kept while nobody takes them.
    constexpr std::size_t k_MaxInstanceNotes{ 256 };

    // The largest constant buffer whose writes are kept.
    constexpr std::uint32_t k_MaxCapturedBytes{ 65536 };

    constexpr std::uint32_t k_Float4Bytes{ 16 };

    // The buffers of the palettes and of the table of a frame are never smaller than this (they grow by powers of two), and the maps of the draws kept at most.
    constexpr std::uint32_t k_MinPaletteBufferBytes{ 65536 };
    constexpr std::uint32_t k_MinTableBufferBytes{ 4096 };
    constexpr std::size_t k_MaxMaps{ 512 };

    // The compute shader that builds the rows: one thread per float4 of an object of the batch (k_RowShaderThreads per group), reading the palettes of the frame
    // (t0), the table of their places (t1) and the map of the draw (t2: the offset of each row in the palette, then the constants of the first object) and writing
    // the work buffer (u0). Its job constants (b0) are GhostRowJob. A row that is in no palette, or that the palette of the object is too short to have, is the
    // fixed one, as BuildMemberRows does.
    constexpr std::uint32_t k_RowShaderThreads{ 64 };
    constexpr std::uint32_t k_RowShaderViews{ 3 };
    constexpr const char* k_RowShaderSource{ R"(
cbuffer Job : register(b0)
{
    uint g_Members;
    uint g_Rows;
    uint g_Step;
    uint g_FirstTable;
    uint g_FixedOffset;
    uint3 g_Padding;
};

ByteAddressBuffer g_Palettes : register(t0);
ByteAddressBuffer g_Table : register(t1);
ByteAddressBuffer g_Draw : register(t2);
RWByteAddressBuffer g_Work : register(u0);

[numthreads(64, 1, 1)]
void CSMain(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= g_Members * g_Step) return;

    uint member = id.x / g_Step;
    uint float4Index = id.x - member * g_Step;
    uint row = float4Index / 3;
    uint part = float4Index - row * 3;

    uint4 value = g_Draw.Load4(g_FixedOffset + float4Index * 16);
    if (row < g_Rows)
    {
        uint2 entry = g_Table.Load2((g_FirstTable + member) * 8);
        uint source = g_Draw.Load(row * 4);
        if (source != 0xFFFFFFFF && source + 48 <= entry.y)
        {
            value = g_Palettes.Load4(entry.x + source + part * 16);
        }
    }
    g_Work.Store4(id.x * 16, value);
}
)" };

    auto AlignUp(std::size_t value, std::size_t alignment) -> std::size_t
    {
        return (value + alignment - 1) / alignment * alignment;
    }

    // Makes a buffer that a shader reads as raw bytes: an immutable one with these bytes, or (no bytes) a dynamic one of that many bytes.
    auto CreateRawBuffer(ID3D11Device* device, std::span<const std::uint8_t> bytes, std::uint32_t size, ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view) -> bool
    {
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = size;
        desc.Usage = bytes.empty() ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = bytes.empty() ? D3D11_CPU_ACCESS_WRITE : 0;
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        const D3D11_SUBRESOURCE_DATA data{ .pSysMem = bytes.data() };
        if (device == nullptr || size == 0 || size % sizeof(std::uint32_t) != 0 || FAILED(device->CreateBuffer(&desc, bytes.empty() ? nullptr : &data, buffer.GetAddressOf()))) return false;

        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
        viewDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        viewDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        viewDesc.BufferEx.NumElements = size / sizeof(std::uint32_t);
        viewDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        if (FAILED(device->CreateShaderResourceView(buffer.Get(), &viewDesc, view.GetAddressOf())))
        {
            buffer.Reset();
            return false;
        }
        return true;
    }

    auto GetStore() -> Engine::Render::DrawCapture::System::ShaderBytecodeStore&
    {
        static Engine::Render::DrawCapture::System::ShaderBytecodeStore store{};
        return store;
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto ShaderBytecodeStore::Add(const void* shader, std::span<const std::byte> bytecode) -> void
    {
        if (shader == nullptr || bytecode.empty()) return;

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto key{ reinterpret_cast<std::uintptr_t>(shader) };
        if (const auto found{ m_Shaders.find(key) }; found != m_Shaders.end())
        {
            m_Bytes -= found->second.first.size();
            m_Shaders.erase(found);
        }

        if (m_Bytes + bytecode.size() > k_ShaderBytecodeMaxBytes)
        {
            ++m_Dropped;
            return;
        }

        m_Bytes += bytecode.size();
        m_Shaders.emplace(key, std::make_pair(std::vector<std::byte>(bytecode.begin(), bytecode.end()), ++m_Version));
    }

    auto ShaderBytecodeStore::Find(const void* shader) const -> std::optional<std::pair<std::vector<std::byte>, std::uint32_t>>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto found{ m_Shaders.find(reinterpret_cast<std::uintptr_t>(shader)) };
        if (found == m_Shaders.end()) return std::nullopt;
        return found->second;
    }

    auto ShaderBytecodeStore::GetKept() const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return static_cast<std::uint32_t>(m_Shaders.size());
    }

    auto ShaderBytecodeStore::GetDropped() const -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Dropped;
    }

    auto GhostInstancing::OnCreateVertexShader(const void* shader, std::span<const std::byte> bytecode) -> void
    {
        if (t_IsOwnCreation) return;
        try
        {
            GetStore().Add(shader, bytecode);
        }
        catch (...)
        {
        }
    }

    auto GhostInstancing::SetShaderHooked(bool isHooked) -> void
    {
        s_IsShaderHooked.store(isHooked);
    }

    auto GhostInstancing::OnMap(ID3D11Resource* resource, D3D11_MAP mapType, HRESULT result, void* data) -> void
    {
        GhostInstancing* self{ t_Active };
        if (self == nullptr || self->m_IsEmitting || resource == nullptr || data == nullptr || FAILED(result)) return;
        if (mapType != D3D11_MAP_WRITE_DISCARD) return;

        D3D11_RESOURCE_DIMENSION dimension{ D3D11_RESOURCE_DIMENSION_UNKNOWN };
        resource->GetType(&dimension);
        if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) return;

        D3D11_BUFFER_DESC desc{};
        static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
        if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0 || desc.ByteWidth == 0 || desc.ByteWidth > k_MaxCapturedBytes) return;

        Engine::Render::DrawCapture::Type::InstanceCapture& slot{ self->AcquireCapture(resource) };
        slot.Data = data;
        slot.Size = desc.ByteWidth;
    }

    auto GhostInstancing::AcquireCapture(ID3D11Resource* resource) -> InstanceCapture&
    {
        // The same buffer keeps its slot (its last write is the one a draw reads), a new one takes the next.
        const auto found{ std::ranges::find(m_Captured, resource, &InstanceCapture::Resource) };
        InstanceCapture& slot{ found != m_Captured.end() ? *found : m_Captured[m_CapturedCount++ % m_Captured.size()] };
        if (found == m_Captured.end()) slot.Bytes.clear();

        slot.Resource = resource;
        return slot;
    }

    auto GhostInstancing::OnUnmap(ID3D11Resource* resource) -> void
    {
        GhostInstancing* self{ t_Active };
        if (self == nullptr || self->m_IsEmitting || resource == nullptr) return;

        for (Engine::Render::DrawCapture::Type::InstanceCapture& capture : self->m_Captured)
        {
            if (capture.Resource != resource || capture.Data == nullptr) continue;
            try
            {
                capture.Bytes.resize(capture.Size);
                std::memcpy(capture.Bytes.data(), capture.Data, capture.Size);
            }
            catch (...)
            {
                capture.Bytes.clear();
            }
            capture.Data = nullptr;
            return;
        }
    }

    auto GhostInstancing::TryDraw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool
    {
        GhostInstancing* self{ t_Active };
        if (self == nullptr || self->m_IsEmitting || self->m_Mode == InstanceMode::None || context == nullptr) return false;
        try
        {
            return self->Draw(context, indexCount, startIndex, baseVertex);
        }
        catch (...)
        {
            self->m_IsEmitting = false;
            return self->Fail(InstanceFallback::NoRingBuffer, "an exception");
        }
    }

    auto GhostInstancing::Begin(InstanceMode mode, std::uint32_t definitionTag, std::span<const InstanceMember> members, std::uint8_t level, GhostLod* lod) -> void
    {
        m_Mode = mode;
        m_Level = level;
        m_Lod = lod;
        m_Tag = definitionTag;
        m_Members.assign(members.begin(), members.end());
        for (Engine::Render::DrawCapture::Type::InstanceCapture& capture : m_Captured)
        {
            capture.Resource = nullptr;
            capture.Data = nullptr;
            capture.Bytes.clear();
        }
        m_CapturedCount = 0;
        m_IsEmitting = false;
        m_DrawIndex = 0;
        m_ProbeDraws = 0;
        m_ProbeReason = InstanceFallback::None;
        m_ProbeDetail.clear();
        m_ProbeRows = 0;
        m_ProbeMatchedRows = 0;
        t_Active = this;
    }

    auto GhostInstancing::End() -> bool
    {
        t_Active = nullptr;
        const InstanceMode mode{ m_Mode };
        m_Mode = InstanceMode::None;
        m_Members.clear();
        m_Level = 0;
        m_Lod = nullptr;
        if (mode != InstanceMode::Probe) return false;

        // A group whose first object made no draw here (the engine left it out, or drew it another way) says nothing: the definition is checked again later.
        if (m_ProbeDraws == 0 && m_ProbeReason == InstanceFallback::None) return false;

        const bool isWorking{ m_ProbeReason == InstanceFallback::None && m_ProbeDraws > 0 };
        m_Tags[m_Tag] = isWorking ? InstanceTagState::Works : InstanceTagState::Fails;
        if (m_Notes.size() < k_MaxInstanceNotes)
        {
            m_Notes.push_back(std::format("definition {:X} {}: {} draws checked, {} of {} palette rows found in its palette{}", m_Tag, isWorking ? "instanced" : "drawn one by one",
                m_ProbeDraws, m_ProbeMatchedRows, m_ProbeRows,
                isWorking ? std::string{} : std::format(", {}{}{}", m_ProbeDraws == 0 && m_ProbeReason == InstanceFallback::None ? "no draw" : GhostInstancing::DescribeFallback(m_ProbeReason),
                    m_ProbeDetail.empty() ? "" : ": ", m_ProbeDetail)));
        }
        return isWorking;
    }

    auto GhostInstancing::GetState(std::uint32_t definitionTag) const -> InstanceTagState
    {
        const auto found{ m_Tags.find(definitionTag) };
        return found != m_Tags.end() ? found->second : InstanceTagState::Unknown;
    }

    auto GhostInstancing::CountGroup(std::size_t objects, std::uint8_t level) -> void
    {
        ++m_Counts.Groups;
        ++m_Counts.GroupsByLevel[(std::min)(level, static_cast<std::uint8_t>(k_GhostLodLevels))];
        m_Counts.GroupObjects += objects;
    }

    auto GhostInstancing::CountSingles(std::size_t objects) -> void
    {
        m_Counts.SingleObjects += objects;
    }

    auto GhostInstancing::OnDevice(ID3D11Device* device) -> void
    {
        if (device == m_Device) return;
        m_Ring.Reset();
        m_RingNext = 0;
        this->ReleaseGpu();
        m_GpuState = GhostGpuState::Unknown;
        m_Variants.clear();
        m_Device = device;
    }

    auto GhostInstancing::TakeCounts() -> GhostInstanceCounts
    {
        GhostInstanceCounts counts{ m_Counts };
        m_Counts = GhostInstanceCounts{};
        for (const auto& [tag, state] : m_Tags)
        {
            if (state == InstanceTagState::Works) ++counts.TagsWorking;
            if (state == InstanceTagState::Fails) ++counts.TagsFailing;
        }
        for (const auto& [key, entry] : m_Variants)
        {
            if (entry.Shader != nullptr) ++counts.Variants;
            else ++counts.VariantsRefused;
        }
        counts.ShadersKept = GetStore().GetKept();
        counts.ShadersDropped = GetStore().GetDropped();
        counts.IsShaderHooked = s_IsShaderHooked.load();
        return counts;
    }

    auto GhostInstancing::TakeNotes() -> std::vector<std::string>
    {
        return std::exchange(m_Notes, {});
    }

    auto GhostInstancing::Release() -> void
    {
        m_Ring.Reset();
        m_RingNext = 0;
        this->ReleaseGpu();
        m_GpuState = GhostGpuState::Unknown;
        m_Variants.clear();
        m_Tags.clear();
        m_Device = nullptr;
    }

    auto GhostInstancing::MakeCell(const Vec3& root, float size) -> InstanceCell
    {
        if (!(size > 0.0f)) return InstanceCell{};

        const auto toCell = [size](float value) -> std::int32_t
        {
            const float cell{ std::floor(value / size) };
            if (!std::isfinite(cell)) return 0;
            return static_cast<std::int32_t>(std::clamp(cell, -1.0e9f, 1.0e9f));
        };
        return InstanceCell{ .X = toCell(root.X), .Y = toCell(root.Y), .Z = toCell(root.Z) };
    }

    auto GhostInstancing::BuildPlan(GhostFramePlan& plan, const std::function<InstanceTagState(std::uint32_t)>& stateOf) -> void
    {
        plan.Visible.clear();
        plan.Levels.clear();
        plan.Singles.clear();
        plan.Groups.clear();

        std::unordered_map<InstanceGroupKey, std::size_t, InstanceGroupKeyHash> groupOf{};
        for (const GhostPlanSlot& entry : plan.Slots)
        {
            if (!entry.IsVisible) continue;

            plan.Visible.push_back(entry.Slot);
            if (plan.Levels.size() <= entry.Slot) plan.Levels.resize(static_cast<std::size_t>(entry.Slot) + 1, 0);
            plan.Levels[entry.Slot] = entry.Key.Level;
            if (!plan.IsInstancing) continue;

            if (!entry.HasPalette)
            {
                plan.Singles.push_back(entry.Slot);
                continue;
            }

            const auto [found, isNew] = groupOf.try_emplace(entry.Key, plan.Groups.size());
            if (isNew) plan.Groups.push_back(GhostPlanGroup{ .Key = entry.Key });
            plan.Groups[found->second].Slots.push_back(entry.Slot);
        }

        for (GhostPlanGroup& group : plan.Groups)
        {
            const InstanceTagState state{ stateOf(group.Key.DefinitionTag) };
            if (group.Slots.size() < 2 || state == InstanceTagState::Fails) group.Action = GhostGroupAction::Alone;
            else group.Action = state == InstanceTagState::Unknown ? GhostGroupAction::Probe : GhostGroupAction::Instance;
        }
    }

    auto GhostInstancing::FindPaletteRows(std::span<const std::uint8_t> constants, std::span<const std::uint8_t> palette) -> PaletteRowMatch
    {
        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        if (rows == 0 || palette.size() < k_PaletteRowBytes) return PaletteRowMatch{};

        const auto isAt = [&](std::size_t offset, std::size_t row) -> bool
        {
            return offset + k_PaletteRowBytes <= palette.size() && std::memcmp(palette.data() + offset, constants.data() + row * k_PaletteRowBytes, k_PaletteRowBytes) == 0;
        };

        // Each row on its own: first right after the row before (the usual case, the rows of a draw are nodes in order), then at every node of the palette (its
        // matrices start after its header of 0x48 bytes, one row each, the log of the dump showed them so).
        PaletteRowMatch match{};
        match.Offsets.assign(rows, k_NoPaletteRow);
        std::size_t next{ palette.size() };
        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            std::size_t found{ palette.size() };
            if (isAt(next, row)) found = next;
            for (std::size_t offset{ k_PaletteMatricesOffset }; found == palette.size() && offset + k_PaletteRowBytes <= palette.size(); offset += k_PaletteRowBytes)
            {
                if (isAt(offset, row)) found = offset;
            }
            if (found == palette.size()) continue;

            match.Offsets[row] = static_cast<std::uint32_t>(found);
            ++match.Rows;
            next = found + k_PaletteRowBytes;
        }
        if (match.Offsets.front() != k_NoPaletteRow) match.Offset = match.Offsets.front();
        return match;
    }

    auto GhostInstancing::BuildMemberRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> palette,
        std::span<std::uint8_t> out) -> std::uint32_t
    {
        if (out.size() < constants.size()) return 0;

        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        std::uint32_t copied{ 0 };
        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            std::uint8_t* target{ out.data() + row * k_PaletteRowBytes };
            const std::size_t source{ row < match.Offsets.size() ? static_cast<std::size_t>(match.Offsets[row]) : static_cast<std::size_t>(k_NoPaletteRow) };
            if (source != k_NoPaletteRow && source + k_PaletteRowBytes <= palette.size())
            {
                std::memcpy(target, palette.data() + source, k_PaletteRowBytes);
                continue;
            }

            // A row that is not in the palette is the same for every object (the logs of the real objects show zeros there): the one of the first object.
            std::memcpy(target, constants.data() + row * k_PaletteRowBytes, k_PaletteRowBytes);
            ++copied;
        }

        const std::size_t tail{ rows * k_PaletteRowBytes };
        if (tail < constants.size()) std::memcpy(out.data() + tail, constants.data() + tail, constants.size() - tail);
        return copied;
    }

    auto GhostInstancing::ChooseBatch(std::uint32_t stepFloat4s) -> std::uint32_t
    {
        if (stepFloat4s == 0 || stepFloat4s > k_InstancePaletteFloat4s) return 0;
        return k_InstancePaletteFloat4s / stepFloat4s;
    }

    auto GhostInstancing::DescribeFallback(InstanceFallback reason) -> std::string_view
    {
        switch (reason)
        {
        case InstanceFallback::None: return "none";
        case InstanceFallback::NoPaletteBinding: return "no palette buffer bound at its slot (or bound with an offset)";
        case InstanceFallback::NoPaletteBytes: return "the palette write of the draw was not seen";
        case InstanceFallback::NoRowMatch: return "no palette row found in the palette of the object";
        case InstanceFallback::NoBytecode: return "the bytecode of the vertex shader was not kept";
        case InstanceFallback::PatchRefused: return "the patch of the vertex shader was refused";
        case InstanceFallback::DeviceRefused: return "the device refused the patched vertex shader";
        case InstanceFallback::NoRingBuffer: return "the ring buffer of the palettes could not be used";
        case InstanceFallback::TooLarge: return "the palette is larger than one instance can read";
        case InstanceFallback::NoGpuBuild: return "the rows were built on the CPU (no GPU build of them)";
        default: return "unknown";
        }
    }

    auto GhostInstancing::FindCaptured(ID3D11Resource* resource) const -> const std::vector<std::uint8_t>*
    {
        for (const Engine::Render::DrawCapture::Type::InstanceCapture& capture : m_Captured)
        {
            if (capture.Resource == resource && capture.Data == nullptr && !capture.Bytes.empty()) return &capture.Bytes;
        }
        return nullptr;
    }

    auto GhostInstancing::GetVariant(ID3D11Device* device, ID3D11VertexShader* original, std::uint32_t step, std::string& detail) -> InstanceVariant
    {
        const auto bytecode{ GetStore().Find(original) };
        if (device == nullptr || original == nullptr || !bytecode)
        {
            detail = s_IsShaderHooked.load() ? "the shader was created before the hook, or it was over the cap" : "CreateVertexShader is not hooked";
            return InstanceVariant{ .Reason = InstanceFallback::NoBytecode };
        }

        const auto key{ std::make_tuple(reinterpret_cast<std::uintptr_t>(original), bytecode->second, step) };
        if (const auto found{ m_Variants.find(key) }; found != m_Variants.end())
        {
            return InstanceVariant{ .Shader = found->second.Shader.Get(), .Reason = found->second.Reason };
        }

        Engine::Render::DrawCapture::Type::InstanceVariantEntry entry{};
        const auto patch{ Common::Dxbc::System::PatchInstancing(bytecode->first, k_PaletteSlot, step) };
        if (patch.Error != Common::Dxbc::Type::DxbcPatchError::None)
        {
            entry.Reason = InstanceFallback::PatchRefused;
            detail = std::string{ Common::Dxbc::System::DescribeDxbcPatchError(patch.Error) };
        }
        else if (const auto validation{ Common::Dxbc::System::ValidateDxbc(patch.Bytes) }; validation != Common::Dxbc::Type::DxbcValidation::Valid)
        {
            entry.Reason = InstanceFallback::PatchRefused;
            detail = std::format("the patched container is not valid: {}", Common::Dxbc::System::DescribeDxbcValidation(validation));
        }
        else
        {
            t_IsOwnCreation = true;
            const HRESULT created{ device->CreateVertexShader(patch.Bytes.data(), patch.Bytes.size(), nullptr, entry.Shader.GetAddressOf()) };
            t_IsOwnCreation = false;
            if (FAILED(created) || entry.Shader == nullptr)
            {
                entry.Shader.Reset();
                entry.Reason = InstanceFallback::DeviceRefused;
                detail = std::format("{} bytes, HRESULT {:#010x}", patch.Bytes.size(), static_cast<std::uint32_t>(created));
            }
        }

        InstanceVariant result{ .Shader = entry.Shader.Get(), .Reason = entry.Reason, .IsNew = true, .Detail = detail };
        m_Variants.emplace(key, std::move(entry));
        return result;
    }

    auto GhostInstancing::Fail(InstanceFallback reason, std::string detail) -> bool
    {
        ++m_Counts.Fallbacks[static_cast<std::size_t>(reason)];
        if (m_Mode == InstanceMode::Probe)
        {
            if (m_ProbeReason == InstanceFallback::None)
            {
                m_ProbeReason = reason;
                m_ProbeDetail = std::move(detail);
            }
            return false;
        }

        // A definition that worked and fails now is drawn one by one from the next frame: the others of the group miss this draw in this frame only.
        if (m_Tags[m_Tag] != InstanceTagState::Fails)
        {
            m_Tags[m_Tag] = InstanceTagState::Fails;
            if (m_Notes.size() < k_MaxInstanceNotes)
            {
                m_Notes.push_back(std::format("definition {:X} drawn one by one from now: a draw failed, {}{}{}", m_Tag, GhostInstancing::DescribeFallback(reason),
                    detail.empty() ? "" : ": ", detail));
            }
        }
        return false;
    }

    auto GhostInstancing::TakeWarnings() -> std::vector<std::string>
    {
        return std::exchange(m_Warnings, {});
    }

    auto GhostInstancing::BuildPaletteUpload(GhostFramePlan& plan, std::span<const FakePalette> palettes) -> GhostPaletteUpload
    {
        GhostPaletteUpload upload{};
        for (GhostPlanGroup& group : plan.Groups)
        {
            if (group.Action != GhostGroupAction::Instance) continue;

            group.TableStart = static_cast<std::uint32_t>(upload.Entries.size());
            for (std::size_t index{ 0 }; index < group.Slots.size(); ++index)
            {
                const std::uint32_t slot{ group.Slots[index] };
                const std::size_t size{ slot < palettes.size() ? palettes[slot].Bytes.size() : std::size_t{ 0 } };
                // The first object too: the fixed rows of a cached map are the constants of whichever first object made it, so the first object of this
                // group takes its rows from its own palette like the others (2026-12-16: with an empty entry it was drawn with the pose of an older one).
                if (size == 0)
                {
                    upload.Entries.push_back(GhostPaletteEntry{});
                    continue;
                }

                const auto offset{ static_cast<std::uint32_t>(upload.Bytes.size()) };
                upload.Bytes.insert(upload.Bytes.end(), palettes[slot].Bytes.begin(), palettes[slot].Bytes.end());
                upload.Bytes.resize(AlignUp(upload.Bytes.size(), k_Float4Bytes), 0);
                upload.Entries.push_back(GhostPaletteEntry{ .Offset = offset, .Bytes = static_cast<std::uint32_t>(size) });
                ++upload.Objects;
            }
        }
        return upload;
    }

    auto GhostInstancing::GetFixedOffset(std::size_t rows) -> std::uint32_t
    {
        return static_cast<std::uint32_t>(AlignUp(rows * sizeof(std::uint32_t), k_Float4Bytes));
    }

    auto GhostInstancing::BuildDrawData(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step) -> std::vector<std::uint8_t>
    {
        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        const std::uint32_t fixedOffset{ GhostInstancing::GetFixedOffset(rows) };
        std::vector<std::uint8_t> data(static_cast<std::size_t>(fixedOffset) + static_cast<std::size_t>(step) * k_Float4Bytes, 0);
        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            const std::uint32_t source{ row < match.Offsets.size() ? match.Offsets[row] : k_NoPaletteRow };
            std::memcpy(data.data() + row * sizeof(source), &source, sizeof(source));
        }
        std::memcpy(data.data() + fixedOffset, constants.data(), (std::min)(constants.size(), data.size() - fixedOffset));
        return data;
    }

    auto GhostInstancing::IsMapValid(const PaletteRowMatch& match, std::span<const std::uint8_t> madeFrom, std::span<const std::uint8_t> constants,
        std::span<const std::uint8_t> lead) -> bool
    {
        if (madeFrom.size() != constants.size()) return false;

        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        if (match.Offsets.size() != rows) return false;

        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            const std::uint8_t* current{ constants.data() + row * k_PaletteRowBytes };
            const std::uint32_t source{ match.Offsets[row] };
            if (source == k_NoPaletteRow)
            {
                if (std::memcmp(madeFrom.data() + row * k_PaletteRowBytes, current, k_PaletteRowBytes) != 0) return false;
                continue;
            }

            if (static_cast<std::size_t>(source) + k_PaletteRowBytes > lead.size() || std::memcmp(lead.data() + source, current, k_PaletteRowBytes) != 0) return false;
        }

        const std::size_t tail{ rows * k_PaletteRowBytes };
        return tail >= constants.size() || std::memcmp(madeFrom.data() + tail, constants.data() + tail, constants.size() - tail) == 0;
    }

    auto GhostInstancing::BuildRowsReference(std::span<const std::uint8_t> palettes, std::span<const GhostPaletteEntry> table, std::span<const std::uint8_t> drawData,
        const GhostRowJob& job) -> std::vector<std::uint8_t>
    {
        // The same arithmetic as the compute shader, one float4 per thread.
        const std::size_t total{ static_cast<std::size_t>(job.Members) * job.Step };
        std::vector<std::uint8_t> out(total * k_Float4Bytes, 0);
        for (std::size_t id{ 0 }; id < total; ++id)
        {
            const std::size_t member{ id / job.Step };
            const std::size_t float4{ id % job.Step };
            const std::size_t row{ float4 / k_PaletteRowFloat4s };
            const std::size_t part{ float4 % k_PaletteRowFloat4s };

            std::array<std::uint8_t, k_Float4Bytes> value{};
            if (job.FixedOffset + (float4 + 1) * k_Float4Bytes <= drawData.size()) std::memcpy(value.data(), drawData.data() + job.FixedOffset + float4 * k_Float4Bytes, k_Float4Bytes);
            if (row < job.Rows && job.FirstTable + member < table.size())
            {
                const GhostPaletteEntry& entry{ table[job.FirstTable + member] };
                std::uint32_t source{ k_NoPaletteRow };
                std::memcpy(&source, drawData.data() + row * sizeof(source), sizeof(source));
                if (source != k_NoPaletteRow && static_cast<std::uint64_t>(source) + k_PaletteRowBytes <= entry.Bytes)
                {
                    std::memcpy(value.data(), palettes.data() + entry.Offset + source + part * k_Float4Bytes, k_Float4Bytes);
                }
            }
            std::memcpy(out.data() + id * k_Float4Bytes, value.data(), k_Float4Bytes);
        }
        return out;
    }

    auto GhostInstancing::PrepareFrame(ID3D11DeviceContext* context, GhostFramePlan& plan, std::span<const FakePalette> palettes) -> void
    {
        m_IsFrameReady = false;
        if (!plan.IsInstancing || context == nullptr) return;

        const auto start{ std::chrono::steady_clock::now() };
        const GhostPaletteUpload upload{ GhostInstancing::BuildPaletteUpload(plan, palettes) };
        if (upload.Entries.empty()) return;

        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr) return;

        this->OnDevice(device.Get());
        if (!this->EnsureGpu(context, device.Get()) || !this->UploadFrame(context, device.Get(), upload)) return;

        m_IsFrameReady = true;
        ++m_Counts.UploadFrames;
        m_Counts.UploadedBytes += upload.Bytes.size() + upload.Entries.size() * sizeof(GhostPaletteEntry);
        m_Counts.UploadedObjects += upload.Objects;
        m_Counts.UploadMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    }

    auto GhostInstancing::EnsureGpu(ID3D11DeviceContext* context, ID3D11Device* device) -> bool
    {
        if (m_GpuState != GhostGpuState::Unknown) return m_GpuState == GhostGpuState::Ready;

        std::string reason{};
        if (this->CreateGpu(device, reason) && this->TestGpu(context, device, reason))
        {
            m_GpuState = GhostGpuState::Ready;
            return true;
        }

        this->ReleaseGpu();
        m_GpuState = GhostGpuState::Failed;
        if (m_Warnings.size() < k_MaxInstanceNotes) m_Warnings.push_back(std::format("the build of the palette rows on the GPU does not work, the rows are built on the CPU: {}", reason));
        return false;
    }

    auto GhostInstancing::CreateGpu(ID3D11Device* device, std::string& reason) -> bool
    {
        UINT flags{ D3DCOMPILE_OPTIMIZATION_LEVEL3 };
        ComPtr<ID3DBlob> code{};
        ComPtr<ID3DBlob> errors{};
        const HRESULT compiled{ D3DCompile(k_RowShaderSource, std::strlen(k_RowShaderSource), nullptr, nullptr, nullptr, "CSMain", "cs_5_0", flags, 0, code.GetAddressOf(),
            errors.GetAddressOf()) };
        if (FAILED(compiled) || code == nullptr)
        {
            reason = std::format("the compute shader did not compile: {}", errors != nullptr ? std::string{ static_cast<const char*>(errors->GetBufferPointer()), errors->GetBufferSize() } : std::string{ "no message" });
            return false;
        }

        if (FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_RowShader.GetAddressOf())) || m_RowShader == nullptr)
        {
            reason = "the device refused the compute shader";
            return false;
        }

        D3D11_BUFFER_DESC job{};
        job.ByteWidth = sizeof(GhostRowJob);
        job.Usage = D3D11_USAGE_DEFAULT;
        job.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&job, nullptr, m_JobBuffer.GetAddressOf())))
        {
            reason = "the constants of the compute shader could not be made";
            return false;
        }

        D3D11_BUFFER_DESC work{};
        work.ByteWidth = k_InstancePaletteFloat4s * k_Float4Bytes;
        work.Usage = D3D11_USAGE_DEFAULT;
        work.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        work.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        view.Buffer.NumElements = work.ByteWidth / sizeof(std::uint32_t);
        view.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        if (FAILED(device->CreateBuffer(&work, nullptr, m_WorkBuffer.GetAddressOf())) || FAILED(device->CreateUnorderedAccessView(m_WorkBuffer.Get(), &view, m_WorkView.GetAddressOf())))
        {
            reason = "the work buffer could not be made";
            return false;
        }

        D3D11_BUFFER_DESC ring{};
        ring.ByteWidth = k_InstanceRingBytes;
        ring.Usage = D3D11_USAGE_DEFAULT;
        ring.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&ring, nullptr, m_GpuRing.GetAddressOf())))
        {
            reason = "the ring of constants could not be made";
            return false;
        }

        m_GpuRingNext = 0;
        return true;
    }

    auto GhostInstancing::TestGpu(ID3D11DeviceContext* context, ID3D11Device* device, std::string& reason) -> bool
    {
        // Known data through the real path: the compute shader, then the copy of the work buffer into the ring (a default constant buffer), read back once.
        constexpr std::uint32_t k_Rows{ 3 };
        constexpr std::uint32_t k_Step{ 9 };
        std::vector<std::uint8_t> palette(k_PaletteMatricesOffset + 4 * k_PaletteRowBytes, 0);
        for (std::size_t index{ 0 }; index < palette.size(); ++index) palette[index] = static_cast<std::uint8_t>(index * 7 + 3);
        std::vector<std::uint8_t> constants(k_Rows * k_PaletteRowBytes, 0);
        for (std::size_t index{ 0 }; index < constants.size(); ++index) constants[index] = static_cast<std::uint8_t>(index * 13 + 5);

        PaletteRowMatch match{};
        match.Offsets = { k_PaletteMatricesOffset, k_NoPaletteRow, k_PaletteMatricesOffset + 2 * k_PaletteRowBytes };
        match.Rows = 2;
        const std::vector<std::uint8_t> drawData{ GhostInstancing::BuildDrawData(constants, match, k_Step) };
        const std::array<GhostPaletteEntry, 2> table{ GhostPaletteEntry{}, GhostPaletteEntry{ .Offset = 0, .Bytes = static_cast<std::uint32_t>(palette.size()) } };
        const GhostRowJob job{ .Members = 2, .Rows = k_Rows, .Step = k_Step, .FirstTable = 0, .FixedOffset = GhostInstancing::GetFixedOffset(k_Rows) };
        const std::vector<std::uint8_t> expected{ GhostInstancing::BuildRowsReference(palette, std::span<const GhostPaletteEntry>{ table }, drawData, job) };

        palette.resize(AlignUp(palette.size(), k_Float4Bytes), 0);
        ComPtr<ID3D11Buffer> paletteBuffer{};
        ComPtr<ID3D11ShaderResourceView> paletteView{};
        ComPtr<ID3D11Buffer> tableBuffer{};
        ComPtr<ID3D11ShaderResourceView> tableView{};
        ComPtr<ID3D11Buffer> drawBuffer{};
        ComPtr<ID3D11ShaderResourceView> drawView{};
        if (!CreateRawBuffer(device, palette, static_cast<std::uint32_t>(palette.size()), paletteBuffer, paletteView)
            || !CreateRawBuffer(device, std::span<const std::uint8_t>{ reinterpret_cast<const std::uint8_t*>(table.data()), sizeof(table) }, sizeof(table), tableBuffer, tableView)
            || !CreateRawBuffer(device, drawData, static_cast<std::uint32_t>(drawData.size()), drawBuffer, drawView))
        {
            reason = "the buffers of the test could not be made";
            return false;
        }

        this->RunRows(context, job, paletteView.Get(), tableView.Get(), drawView.Get());
        const auto bytes{ static_cast<std::uint32_t>(expected.size()) };
        const D3D11_BOX box{ .left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1 };
        context->CopySubresourceRegion(m_GpuRing.Get(), 0, 0, 0, 0, m_WorkBuffer.Get(), 0, &box);

        D3D11_BUFFER_DESC staging{};
        staging.ByteWidth = bytes;
        staging.Usage = D3D11_USAGE_STAGING;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Buffer> readback{};
        if (FAILED(device->CreateBuffer(&staging, nullptr, readback.GetAddressOf())))
        {
            reason = "the buffer to read the test back could not be made";
            return false;
        }

        context->CopySubresourceRegion(readback.Get(), 0, 0, 0, 0, m_GpuRing.Get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)) || mapped.pData == nullptr)
        {
            reason = "the test could not be read back";
            return false;
        }

        const bool isEqual{ std::memcmp(mapped.pData, expected.data(), expected.size()) == 0 };
        context->Unmap(readback.Get(), 0);
        if (!isEqual) reason = "the compute shader and the copy into the ring of constants gave other bytes than the reference (CopySubresourceRegion of a buffer with an unordered access view into a constant buffer)";
        return isEqual;
    }

    auto GhostInstancing::ReleaseGpu() -> void
    {
        m_RowShader.Reset();
        m_JobBuffer.Reset();
        m_WorkBuffer.Reset();
        m_WorkView.Reset();
        m_GpuRing.Reset();
        m_GpuRingNext = 0;
        m_PaletteBuffer.Reset();
        m_PaletteView.Reset();
        m_PaletteCapacity = 0;
        m_TableBuffer.Reset();
        m_TableView.Reset();
        m_TableCapacity = 0;
        m_Maps.clear();
        m_IsFrameReady = false;
    }

    auto GhostInstancing::UploadFrame(ID3D11DeviceContext* context, ID3D11Device* device, const GhostPaletteUpload& upload) -> bool
    {
        const auto tableBytes{ static_cast<std::uint32_t>(upload.Entries.size() * sizeof(GhostPaletteEntry)) };
        const auto fit{ [&](std::uint32_t bytes, std::uint32_t minimum, std::uint32_t& capacity, ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view) -> bool
        {
            if (buffer != nullptr && bytes <= capacity) return true;

            const std::uint32_t wanted{ std::bit_ceil((std::max)(bytes, minimum)) };
            buffer.Reset();
            view.Reset();
            capacity = 0;
            if (!CreateRawBuffer(device, {}, wanted, buffer, view)) return false;
            capacity = wanted;
            return true;
        } };
        const auto write{ [&](ID3D11Buffer* buffer, const void* data, std::size_t bytes) -> bool
        {
            if (bytes == 0) return true;

            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (FAILED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == nullptr) return false;
            std::memcpy(mapped.pData, data, bytes);
            context->Unmap(buffer, 0);
            return true;
        } };

        const bool isDone{ fit(static_cast<std::uint32_t>(upload.Bytes.size()), k_MinPaletteBufferBytes, m_PaletteCapacity, m_PaletteBuffer, m_PaletteView)
            && fit(tableBytes, k_MinTableBufferBytes, m_TableCapacity, m_TableBuffer, m_TableView)
            && write(m_PaletteBuffer.Get(), upload.Bytes.data(), upload.Bytes.size()) && write(m_TableBuffer.Get(), upload.Entries.data(), tableBytes) };
        if (!isDone && m_Warnings.size() < k_MaxInstanceNotes) m_Warnings.push_back("the palettes of the frame could not be uploaded, the rows of the frame are built on the CPU");
        return isDone;
    }

    auto GhostInstancing::FindMap(const GhostMapKey& key, std::span<const std::uint8_t> constants, std::span<const std::uint8_t> lead) -> GhostMapEntry*
    {
        const auto found{ m_Maps.find(key) };
        if (found == m_Maps.end() || found->second.View == nullptr || !GhostInstancing::IsMapValid(found->second.Match, found->second.Constants, constants, lead)) return nullptr;

        ++m_Counts.MapHits;
        return &found->second;
    }

    auto GhostInstancing::MakeMap(ID3D11Device* device, const GhostMapKey& key, std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step)
        -> GhostMapEntry*
    {
        ++m_Counts.MapMisses;
        if (m_Maps.size() >= k_MaxMaps) m_Maps.clear();

        GhostMapEntry entry{};
        entry.Match = match;
        entry.Constants.assign(constants.begin(), constants.end());
        entry.FixedOffset = GhostInstancing::GetFixedOffset(constants.size() / k_PaletteRowBytes);
        const std::vector<std::uint8_t> data{ GhostInstancing::BuildDrawData(constants, match, step) };
        if (!CreateRawBuffer(device, data, static_cast<std::uint32_t>(AlignUp(data.size(), sizeof(std::uint32_t))), entry.Buffer, entry.View))
        {
            if (!m_IsMapWarned)
            {
                m_IsMapWarned = true;
                m_Warnings.push_back("the map of a draw could not be made on the GPU, its rows are built on the CPU");
            }
            return nullptr;
        }

        return &(m_Maps.insert_or_assign(key, std::move(entry)).first->second);
    }

    auto GhostInstancing::RunRows(ID3D11DeviceContext* context, const GhostRowJob& job, ID3D11ShaderResourceView* palettes, ID3D11ShaderResourceView* table,
        ID3D11ShaderResourceView* drawData) -> void
    {
        context->UpdateSubresource(m_JobBuffer.Get(), 0, nullptr, &job, 0, 0);

        // The compute state of the engine goes back after the dispatch.
        ComPtr<ID3D11ComputeShader> savedShader{};
        context->CSGetShader(savedShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> savedConstants{};
        context->CSGetConstantBuffers(0, 1, savedConstants.GetAddressOf());
        std::array<ID3D11ShaderResourceView*, k_RowShaderViews> savedViews{};
        context->CSGetShaderResources(0, k_RowShaderViews, savedViews.data());
        ComPtr<ID3D11UnorderedAccessView> savedUnordered{};
        context->CSGetUnorderedAccessViews(0, 1, savedUnordered.GetAddressOf());

        ID3D11Buffer* constants{ m_JobBuffer.Get() };
        const std::array<ID3D11ShaderResourceView*, k_RowShaderViews> views{ palettes, table, drawData };
        ID3D11UnorderedAccessView* unordered{ m_WorkView.Get() };
        context->CSSetShader(m_RowShader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &constants);
        context->CSSetShaderResources(0, k_RowShaderViews, views.data());
        context->CSSetUnorderedAccessViews(0, 1, &unordered, nullptr);
        context->Dispatch((job.Members * job.Step + k_RowShaderThreads - 1) / k_RowShaderThreads, 1, 1);

        // The work buffer is not bound for writing when it is copied.
        ID3D11UnorderedAccessView* noUnordered{ nullptr };
        const UINT keepCount{ 0xFFFFFFFFu };
        context->CSSetUnorderedAccessViews(0, 1, &noUnordered, nullptr);
        ID3D11UnorderedAccessView* restoredUnordered{ savedUnordered.Get() };
        context->CSSetUnorderedAccessViews(0, 1, &restoredUnordered, &keepCount);
        context->CSSetShaderResources(0, k_RowShaderViews, savedViews.data());
        for (ID3D11ShaderResourceView* view : savedViews)
        {
            if (view != nullptr) view->Release();
        }
        ID3D11Buffer* restoredConstants{ savedConstants.Get() };
        context->CSSetConstantBuffers(0, 1, &restoredConstants);
        context->CSSetShader(savedShader.Get(), nullptr, 0);
        ++m_Counts.Dispatches;
    }

    auto GhostInstancing::Draw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool
    {
        ++m_Counts.TemplateDraws;
        const std::uint32_t drawIndex{ m_DrawIndex++ };

        ComPtr<ID3D11DeviceContext1> context1{};
        if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()))) || context1 == nullptr)
        {
            return this->Fail(InstanceFallback::NoRingBuffer, "the context does not give ID3D11DeviceContext1");
        }

        ComPtr<ID3D11Buffer> bound{};
        UINT firstConstant{ 0 };
        UINT constantCount{ 0 };
        context1->VSGetConstantBuffers1(k_PaletteSlot, 1, bound.GetAddressOf(), &firstConstant, &constantCount);
        if (bound == nullptr) return this->Fail(InstanceFallback::NoPaletteBinding, {});
        if (firstConstant != 0) return this->Fail(InstanceFallback::NoPaletteBinding, std::format("first constant {}", firstConstant));

        const std::vector<std::uint8_t>* constants{ this->FindCaptured(bound.Get()) };
        if (constants == nullptr || constants->size() < k_PaletteRowBytes) return this->Fail(InstanceFallback::NoPaletteBytes, {});
        if (m_Members.empty() || m_Members.front().Palette == nullptr) return this->Fail(InstanceFallback::NoPaletteBytes, "the first object has no palette");

        ComPtr<ID3D11VertexShader> shader{};
        context->VSGetShader(shader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());

        // The map of the draw: kept from an earlier frame when it still holds for the constants of this first object (no search of the rows then).
        const std::vector<std::uint8_t>& lead{ *m_Members.front().Palette };
        const bool isWanted{ m_Mode == InstanceMode::Instance && m_Members.front().TableIndex != k_NoTableIndex };
        const bool isGpuReady{ isWanted && m_IsFrameReady && m_GpuState == GhostGpuState::Ready };
        const GhostMapKey mapKey{ .DefinitionTag = m_Tag, .DrawIndex = drawIndex, .Bytes = static_cast<std::uint32_t>(constants->size()),
            .Shader = reinterpret_cast<std::uintptr_t>(shader.Get()) };
        GhostMapEntry* mapEntry{ isGpuReady ? this->FindMap(mapKey, *constants, lead) : nullptr };
        const PaletteRowMatch found{ mapEntry == nullptr ? GhostInstancing::FindPaletteRows(*constants, lead) : PaletteRowMatch{} };
        const PaletteRowMatch& match{ mapEntry != nullptr ? mapEntry->Match : found };
        const auto rows{ static_cast<std::uint32_t>(constants->size() / k_PaletteRowBytes) };
        if (match.Rows == 0) return this->Fail(InstanceFallback::NoRowMatch, std::format("{} rows, palette of {} bytes", rows, lead.size()));

        const auto step{ static_cast<std::uint32_t>((constants->size() + k_Float4Bytes - 1) / k_Float4Bytes) };
        const std::uint32_t batch{ GhostInstancing::ChooseBatch(step) };
        if (batch == 0) return this->Fail(InstanceFallback::TooLarge, std::format("{} float4", step));

        std::string detail{};
        const InstanceVariant variant{ this->GetVariant(device.Get(), shader.Get(), step, detail) };
        if (variant.Shader == nullptr) return this->Fail(variant.Reason, std::move(detail));

        if (m_Mode == InstanceMode::Probe)
        {
            ++m_ProbeDraws;
            m_ProbeRows += rows;
            m_ProbeMatchedRows += match.Rows;
            return false;
        }

        // The own LOD: the mesh of the level for every draw of the group. A mesh that cannot be had leaves the draw with the mesh of the engine (not a failure).
        std::optional<GhostLodDraw> lodDraw{};
        if (m_Level > 0 && m_Lod != nullptr)
        {
            lodDraw = m_Lod->ResolveLevel(context, m_Level, indexCount, startIndex, baseVertex);
            if (lodDraw)
            {
                m_Lod->CountInstanced(m_Level);
                // A level simplified to nothing draws nothing.
                if (lodDraw->Count == 0) return true;
            }
        }

        // The rows are built on the GPU when the palettes of the frame are there and the map of the draw is. Otherwise on the CPU, as before GR5.
        if (isGpuReady && mapEntry == nullptr) mapEntry = this->MakeMap(device.Get(), mapKey, *constants, match, step);
        const bool isGpu{ isGpuReady && mapEntry != nullptr };
        if (isWanted && !isGpu) ++m_Counts.Fallbacks[static_cast<std::size_t>(InstanceFallback::NoGpuBuild)];

        if (!isGpu && m_Ring == nullptr)
        {
            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = k_InstanceRingBytes;
            desc.Usage = D3D11_USAGE_DYNAMIC;
            desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (device == nullptr || FAILED(device->CreateBuffer(&desc, nullptr, m_Ring.GetAddressOf())) || m_Ring == nullptr)
            {
                m_Ring.Reset();
                return this->Fail(InstanceFallback::NoRingBuffer, "the ring buffer could not be made");
            }
            // A new ring starts with a discard.
            m_RingNext = k_InstanceRingBytes / k_Float4Bytes;
        }

        const std::uint32_t ringFloat4s{ k_InstanceRingBytes / k_Float4Bytes };
        std::size_t drawn{ 0 };

        m_IsEmitting = true;
        while (drawn < m_Members.size())
        {
            const auto count{ static_cast<std::uint32_t>((std::min)(static_cast<std::size_t>(batch), m_Members.size() - drawn)) };
            ID3D11Buffer* ring{ isGpu ? m_GpuRing.Get() : m_Ring.Get() };
            std::uint32_t& ringNext{ isGpu ? m_GpuRingNext : m_RingNext };

            if (isGpu)
            {
                // The window of a batch is 4096 float4 from a multiple of 16: when it would pass the end of the ring, the ring starts again (the copies are in order
                // with the draws, so nothing the GPU still reads is overwritten).
                if (ringNext + k_InstancePaletteFloat4s > ringFloat4s) ringNext = 0;

                const GhostRowJob job{ .Members = count, .Rows = rows, .Step = step, .FirstTable = m_Members[drawn].TableIndex, .FixedOffset = mapEntry->FixedOffset };
                this->RunRows(context, job, m_PaletteView.Get(), m_TableView.Get(), mapEntry->View.Get());
                const D3D11_BOX box{ .left = 0, .top = 0, .front = 0, .right = count * step * k_Float4Bytes, .bottom = 1, .back = 1 };
                context->CopySubresourceRegion(ring, 0, ringNext * k_Float4Bytes, 0, 0, m_WorkBuffer.Get(), 0, &box);
                m_Counts.RowsBuilt += static_cast<std::uint64_t>(count) * rows;
                m_Counts.LeadRows += static_cast<std::uint64_t>(count) * (rows - match.Rows);
            }
            else
            {
                // The window of a batch is 4096 float4 from a multiple of 16: when it would pass the end of the ring, the ring starts again with a discard.
                D3D11_MAP mapType{ D3D11_MAP_WRITE_NO_OVERWRITE };
                if (ringNext + k_InstancePaletteFloat4s > ringFloat4s)
                {
                    mapType = D3D11_MAP_WRITE_DISCARD;
                    ringNext = 0;
                }

                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (FAILED(context->Map(ring, 0, mapType, 0, &mapped)) || mapped.pData == nullptr)
                {
                    m_IsEmitting = false;
                    if (drawn == 0) return this->Fail(InstanceFallback::NoRingBuffer, "Map of the ring buffer failed");
                    break;
                }

                std::uint8_t* base{ static_cast<std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(ringNext) * k_Float4Bytes };
                for (std::uint32_t index{ 0 }; index < count; ++index)
                {
                    const InstanceMember& member{ m_Members[drawn + index] };
                    const std::span<std::uint8_t> out{ base + static_cast<std::size_t>(index) * step * k_Float4Bytes, constants->size() };
                    if (drawn + index == 0 || member.Palette == nullptr)
                    {
                        std::memcpy(out.data(), constants->data(), constants->size());
                        continue;
                    }

                    m_Counts.LeadRows += GhostInstancing::BuildMemberRows(*constants, match, *member.Palette, out);
                }
                context->Unmap(ring, 0);
            }

            UINT first{ ringNext };
            UINT window{ k_InstancePaletteFloat4s };
            context1->VSSetConstantBuffers1(k_PaletteSlot, 1, &ring, &first, &window);
            context->VSSetShader(variant.Shader, nullptr, 0);
            if (lodDraw)
            {
                GhostLod::DrawWith(context, *lodDraw, [&](UINT lodCount) { context->DrawIndexedInstanced(lodCount, count, 0, baseVertex, 0); });
            }
            else
            {
                context->DrawIndexedInstanced(indexCount, count, startIndex, baseVertex, 0);
            }

            const std::uint32_t used{ count * step };
            ringNext += (used + k_ConstantAlignmentFloat4s - 1) / k_ConstantAlignmentFloat4s * k_ConstantAlignmentFloat4s;
            ++m_Counts.Batches;
            m_Counts.InstancesDrawn += count;
            drawn += count;
        }
        m_IsEmitting = false;

        // The engine's shader and palette binding go back for its next draw.
        context->VSSetShader(shader.Get(), nullptr, 0);
        ID3D11Buffer* engineBuffer{ bound.Get() };
        context->VSSetConstantBuffers(k_PaletteSlot, 1, &engineBuffer);
        ++m_Counts.InstancedDraws;
        return true;
    }
}
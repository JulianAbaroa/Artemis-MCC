module;

#include <d3d11_1.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System:GhostInstancing;

import :GhostVertexDump;
import :GhostPartBox;
import :GhostHiZ;
import :GhostPartCull;
import :GhostPaletteSkin;
import :PaletteMap;

import Common.Dxbc.Type;
import Common.Dxbc.System;
import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostInstanceCounts;
    using Engine::Render::DrawCapture::Type::GhostLodDraw;
    using Engine::Render::DrawCapture::Type::GhostLodPartInfo;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostGpuState;
    using Engine::Render::DrawCapture::Type::GhostMapCheck;
    using Engine::Render::DrawCapture::Type::GhostMapEntry;
    using Engine::Render::DrawCapture::Type::GhostMapKey;
    using Engine::Render::DrawCapture::Type::GhostMapMiss;
    using Engine::Render::DrawCapture::Type::GhostFrameConstants;
    using Engine::Render::DrawCapture::Type::GhostJobList;
    using Engine::Render::DrawCapture::Type::GhostJobPlace;
    using Engine::Render::DrawCapture::Type::GhostJobKey;
    using Engine::Render::DrawCapture::Type::GhostJobSource;
    using Engine::Render::DrawCapture::Type::GhostPaletteEntry;
    using Engine::Render::DrawCapture::Type::GhostPart;
    using Engine::Render::DrawCapture::Type::GhostPartDraw;
    using Engine::Render::DrawCapture::Type::GhostPartKey;
    using Engine::Render::DrawCapture::Type::GhostPartTable;
    using Engine::Render::DrawCapture::Type::InjectionPass;
    using Engine::Render::DrawCapture::Type::GhostPaletteUpload;
    using Engine::Render::DrawCapture::Type::GhostRowJob;
    using Engine::Render::DrawCapture::Type::GhostRawPalette;
    using Engine::Render::DrawCapture::Type::GhostSkinJob;
    using Engine::Render::DrawCapture::Type::GhostSkinLayout;
    using Engine::Render::DrawCapture::Type::GhostSkinLayoutPlace;
    using Engine::Render::DrawCapture::Type::GhostSkinSource;
    using Engine::Render::DrawCapture::Type::GhostPlanGroup;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::GhostSlotState;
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
    using Engine::Render::DrawCapture::Type::k_CullShaderViews;
    using Engine::Render::DrawCapture::Type::k_FrameChunkFloat4s;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_GhostPartOtherPass;
    using Engine::Render::DrawCapture::Type::k_MaxGhostMaterials;
    using Engine::Render::DrawCapture::Type::k_MaxGhostParts;
    using Engine::Render::DrawCapture::Type::k_TopGhostParts;
    using Engine::Render::DrawCapture::Type::k_InstancePaletteFloat4s;
    using Engine::Render::DrawCapture::Type::k_InstanceRingBytes;
    using Engine::Render::DrawCapture::Type::k_MaxFrameChunks;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_NoPartBox;
    using Engine::Render::DrawCapture::Type::k_NoTableIndex;
    using Engine::Render::DrawCapture::Type::k_Float4Bytes;
    using Engine::Render::DrawCapture::Type::k_MaxVertexDumpParts;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteRowFloat4s;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_ShaderBytecodeMaxBytes;
    using Engine::Render::DrawCapture::Type::k_SkinGroupThreads;
    using Engine::Render::DrawCapture::Type::k_SkinJobBytes;
    using Engine::Render::DrawCapture::Type::k_SkinNodeBytes;
    using Engine::Render::DrawCapture::Type::k_SkinPackedNodeBytes;

    static_assert(sizeof(Blam::Layout::Object::Type::BoneMatrix::BoneMatrix) == k_SkinNodeBytes, "the shader of the palettes reads a node every 52 bytes");

    // The pixel shader resource slots a material reads.
    constexpr UINT k_MaterialSlots{ 16 };

    // What the parts of one definition and pass add up to in a window.
    struct PartTotals
    {
        std::uint32_t Parts{ 0 };
        std::uint64_t Objects{ 0 };
        std::uint64_t Triangles{ 0 };
    };

    auto DescribePass(std::uint8_t pass) -> std::string_view
    {
        if (pass == static_cast<std::uint8_t>(InjectionPass::Albedo)) return "albedo";
        if (pass == static_cast<std::uint8_t>(InjectionPass::Color)) return "color";
        return "other";
    }

    // return: The order of appearance of the material among the ones of its definition and pass (it is added when new, the last place holds the rest past the limit).
    auto FindMaterial(GhostPartTable& table, const GhostPartKey& key, std::uint64_t material) -> std::uint32_t
    {
        std::vector<std::uint64_t>& seen{ table.Materials[std::make_pair(key.DefinitionTag, key.Pass)] };
        const auto found{ std::ranges::find(seen, material) };
        if (found != seen.end()) return static_cast<std::uint32_t>(found - seen.begin());
        if (seen.size() >= k_MaxGhostMaterials) return static_cast<std::uint32_t>(seen.size() - 1);

        seen.push_back(material);
        return static_cast<std::uint32_t>(seen.size() - 1);
    }

    // The open group of this thread.
    thread_local Engine::Render::DrawCapture::System::GhostInstancing* t_Active{ nullptr };

    // While the mod creates a variant on this thread, the creation is not kept as a shader of the game.
    thread_local bool t_IsOwnCreation{ false };

    std::atomic<bool> s_IsShaderHooked{ false };

    // The most notes kept while nobody takes them.
    constexpr std::size_t k_MaxInstanceNotes{ 256 };

    // The largest constant buffer whose writes are kept.
    constexpr std::uint32_t k_MaxCapturedBytes{ 65536 };

    // The buffers of the palettes, the table, the jobs and the maps of a frame are never smaller than this (they grow by powers of two), the output buffer neither, the
    // maps of the draws kept at most (the maps start again at three quarters of the limits, between frames) and how many frames a draw keeps its job after it was last drawn.
    constexpr std::uint32_t k_MinPaletteBufferBytes{ 65536 };
    constexpr std::uint32_t k_MinTableBufferBytes{ 4096 };
    constexpr std::uint32_t k_MinJobBufferBytes{ 4096 };
    constexpr std::uint32_t k_MinBoxBufferBytes{ 4096 };
    constexpr std::uint32_t k_MinMapBufferBytes{ 65536 };
    constexpr std::uint64_t k_MinOutputBytes{ 1024u * 1024u };
    constexpr std::size_t k_MaxMaps{ 512 };
    constexpr std::size_t k_MaxMapBytes{ 16u * 1024u * 1024u };
    constexpr std::uint32_t k_MapRecentFrames{ 3 };
    // A map is checked in full (every row) once every this many frames, the draws in between check a few rows of it (GhostInstancing::PickSampleRows).
    constexpr std::uint32_t k_MapFullCheckFrames{ 64 };

    // The compute shader that builds the rows of every job of a frame in one dispatch: one thread per float4 of the output (k_RowShaderThreads per group, the groups in
    // a grid of g_GroupsX per row because a dimension of a dispatch is at most k_MaxDispatchGroups). A thread finds its job by binary search over the thread where
    // each job starts (the table of jobs, t3, is GhostRowJob of 32 bytes), so every thread does the same work however the jobs are sized (a group of threads per job would
    // leave most of them idle on the many small jobs). It reads the palettes of the frame (t0), the table of their places (t1) and the maps (t2: at the MapOffset of the job
    // the offset of each row in the palette, then from its FixedOffset the constants of the first object) and writes the output (u0). A row that is in no palette, or
    // that the palette of the object is too short to have, is the fixed one, as BuildMemberRows does. Its frame constants (b0) are GhostFrameConstants.
    constexpr std::uint32_t k_RowShaderThreads{ 128 };
    constexpr std::uint32_t k_RowShaderViews{ 4 };
    constexpr std::uint32_t k_RowShaderViewsCulled{ 6 };
    constexpr std::uint32_t k_MaxDispatchGroups{ 65535 };
    constexpr const char* k_RowShaderSource{ R"(
cbuffer Frame : register(b0)
{
    uint g_Jobs;
    uint g_Threads;
    uint g_GroupsX;
    uint g_Padding;
};

ByteAddressBuffer g_Palettes : register(t0);
ByteAddressBuffer g_Table : register(t1);
ByteAddressBuffer g_Maps : register(t2);
ByteAddressBuffer g_JobTable : register(t3);
#ifdef CULLED
ByteAddressBuffer g_Slots : register(t4);
ByteAddressBuffer g_CullJobs : register(t5);
#endif
RWByteAddressBuffer g_Out : register(u0);

[numthreads(128, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    uint id = (group.y * g_GroupsX + group.x) * 128 + index;
    if (id >= g_Threads) return;

    uint low = 0;
    uint high = g_Jobs - 1;
    while (low < high)
    {
        uint middle = (low + high + 1) >> 1;
        if (g_JobTable.Load(middle * 32) <= id) low = middle;
        else high = middle - 1;
    }

    uint4 head = g_JobTable.Load4(low * 32);
    uint4 tail = g_JobTable.Load4(low * 32 + 16);
    uint local = id - head.x;
    uint member = local / tail.x;
    uint float4Index = local - member * tail.x;
    uint row = float4Index / 3;
    uint part = float4Index - row * 3;

    uint4 value = g_Maps.Load4(tail.z + tail.w + float4Index * 16);
    if (row < head.w)
    {
        uint2 entry = g_Table.Load2((tail.y + member) * 8);
        uint source = g_Maps.Load(tail.z + row * 4);
        if (source != 0xFFFFFFFF && source + 48 <= entry.y)
        {
            value = g_Palettes.Load4(entry.x + source + part * 16);
        }
    }
    uint outLocal = local;
#ifdef CULLED
    // The visible members are numbered in order by the culling: a hidden one builds nothing and the others go to their slot.
    uint slot = g_Slots.Load((g_CullJobs.Load(low * 16) + member) * 4);
    if (slot == 0xFFFFFFFF) return;
    outLocal = slot * tail.x + float4Index;
#endif
    g_Out.Store4((head.y + outLocal) * 16, value);
}
)" };

    auto AlignUp(std::size_t value, std::size_t alignment) -> std::size_t
    {
        return (value + alignment - 1) / alignment * alignment;
    }

    // Makes a buffer that a shader reads as raw bytes: an immutable one with these bytes, or (no bytes) a dynamic one of that many bytes.
    auto CreateRawBuffer(ID3D11Device* device, std::span<const std::uint8_t> bytes, std::uint32_t size, ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view) -> bool
    {
        const bool isDynamic{ bytes.empty() };
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = size;
        desc.Usage = isDynamic ? D3D11_USAGE_DYNAMIC : D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        desc.CPUAccessFlags = isDynamic ? D3D11_CPU_ACCESS_WRITE : 0;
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

    // Makes a dynamic raw buffer larger when the bytes do not fit (a power of two, at least the minimum), the old contents are not kept.
    // param isNew: Set when the buffer was made again.
    auto FitRawBuffer(ID3D11Device* device, std::uint32_t bytes, std::uint32_t minimum, std::uint32_t& capacity, ComPtr<ID3D11Buffer>& buffer, ComPtr<ID3D11ShaderResourceView>& view,
        bool& isNew) -> bool
    {
        if (buffer != nullptr && bytes <= capacity) return true;

        const std::uint32_t wanted{ std::bit_ceil((std::max)(bytes, minimum)) };
        buffer.Reset();
        view.Reset();
        capacity = 0;
        if (!CreateRawBuffer(device, {}, wanted, buffer, view)) return false;

        capacity = wanted;
        isNew = true;
        return true;
    }

    // Writes the bytes at the start of a dynamic buffer (discard).
    auto WriteDynamic(ID3D11DeviceContext* context, ID3D11Buffer* buffer, const void* data, std::size_t bytes) -> bool
    {
        if (bytes == 0) return true;

        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(buffer, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) || mapped.pData == nullptr) return false;

        std::memcpy(mapped.pData, data, bytes);
        context->Unmap(buffer, 0);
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
        m_Occurrences.clear();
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

    auto GhostInstancing::SetOneBone(bool isOneBone) -> void
    {
        m_IsOneBone = isOneBone;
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
        // The resources of the culling are of the old device: they are made again and a failure of the old one does not hold for the new one.
        m_Cull.Release();
        m_IsCullBroken = false;
        m_GpuState = GhostGpuState::Unknown;
        m_Variants.clear();
        m_Device = device;
    }

    auto GhostInstancing::SetPass(std::optional<InjectionPass> pass) -> void
    {
        m_Pass = pass ? static_cast<std::uint8_t>(*pass) : k_GhostPartOtherPass;
    }

    auto GhostInstancing::SetCountingParts(bool isCounting) -> void
    {
        if (!isCounting) m_Parts = GhostPartTable{};
        m_IsCountingParts = isCounting;
    }

    auto GhostInstancing::ConfigureBoxes(bool isChecking, bool isShowing, const Vec3& eye) -> void
    {
        m_Boxes.Configure(isChecking, isShowing, eye);
    }

    auto GhostInstancing::SetCopyingPalettes(bool isCopying) -> void
    {
        m_IsCopyingPalettes = isCopying;
    }

    auto GhostInstancing::IsSkinningReady() const -> bool
    {
        return m_GpuState == GhostGpuState::Ready && m_IsCopyingPalettes && !m_IsSkinBroken;
    }

    auto GhostInstancing::SetPaletteBuilder(std::function<void(std::uint32_t)> builder) -> void
    {
        m_PaletteBuilder = std::move(builder);
    }

    auto GhostInstancing::GetMemberPalette(const InstanceMember& member) -> const std::vector<std::uint8_t>*
    {
        if (member.Palette != nullptr && member.Palette->empty() && m_PaletteBuilder) m_PaletteBuilder(member.Slot);
        return member.Palette;
    }

    auto GhostInstancing::ConfigureCulling(bool isCulling, const std::optional<GameCamera>& camera, const GhostHiZ& pyramid, std::uint32_t frame, GhostGpuMeter* meter) -> void
    {
        m_IsCulling = isCulling && camera.has_value() && !m_IsCullBroken;
        m_GpuMeter = meter;
        if (!m_IsCulling) return;

        m_CullView = GhostPartCull::MakeView(*camera, pyramid, frame);
        m_PyramidView = m_CullView.IsHiZ ? pyramid.GetView() : nullptr;
    }

    auto GhostInstancing::IsCullBroken() const -> bool
    {
        return m_IsCullBroken;
    }

    auto GhostInstancing::GetJobBox(const GhostMapEntry& entry, std::uint32_t level) const -> std::uint32_t
    {
        return m_IsCulling && entry.IsBoxResolved && level < entry.Geometry.size() && entry.Geometry[level].IsKnown != 0 ? entry.PartBox : k_NoPartBox;
    }

    auto GhostInstancing::CollectCulling(ID3D11DeviceContext* context) -> void
    {
        m_Cull.OnFrame(context);
    }

    auto GhostInstancing::TakeCullCounts() -> GhostCullCounts
    {
        return m_Cull.TakeCounts();
    }

    auto GhostInstancing::TakeCullStats() -> GhostCullStats
    {
        return std::exchange(m_CullStats, GhostCullStats{});
    }

    auto GhostInstancing::RunCull(ID3D11DeviceContext* context, ID3D11Device* device, std::span<ID3D11ShaderResourceView* const> views) -> bool
    {
        const std::uint32_t members{ GhostPartCull::BuildCullJobs(m_FrameList.Boxes, m_FrameList.Jobs, m_CullJobs) };
        if (members == 0) return true;

        // The boxes go again only when the table grew (or the buffer is a new one), the jobs of the culling every frame.
        const std::span<const std::uint8_t> table{ m_Boxes.GetTable() };
        const bool isTableDirty{ m_Boxes.TakeIsTableDirty() };
        const auto jobBytes{ static_cast<std::uint32_t>(m_CullJobs.size() * sizeof(GhostCullJob)) };
        const auto geometryBytes{ static_cast<std::uint32_t>(m_FrameList.Geometry.size() * sizeof(GhostCullGeometry)) };
        bool isNewBoxes{ false };
        bool isNewJobs{ false };
        bool isNewGeometry{ false };
        if (!FitRawBuffer(device, static_cast<std::uint32_t>(table.size()), k_MinBoxBufferBytes, m_BoxCapacity, m_BoxBuffer, m_BoxView, isNewBoxes)
            || !FitRawBuffer(device, jobBytes, k_MinJobBufferBytes, m_CullJobCapacity, m_CullJobBuffer, m_CullJobView, isNewJobs)
            || !FitRawBuffer(device, geometryBytes, k_MinJobBufferBytes, m_GeometryCapacity, m_GeometryBuffer, m_GeometryView, isNewGeometry)
            || !WriteDynamic(context, m_GeometryBuffer.Get(), m_FrameList.Geometry.data(), geometryBytes)
            || !WriteDynamic(context, m_CullJobBuffer.Get(), m_CullJobs.data(), jobBytes) || ((isTableDirty || isNewBoxes) && !WriteDynamic(context, m_BoxBuffer.Get(), table.data(), table.size())))
        {
            return false;
        }

        const std::array<ID3D11ShaderResourceView*, k_CullShaderViews> all{ views[0], views[1], views[2], views[3], m_BoxView.Get(), m_CullJobView.Get(), m_PyramidView };
        if (m_GpuMeter != nullptr) m_GpuMeter->BeginCull(context);
        ID3D11Query* testedStamp{ m_GpuMeter != nullptr ? m_GpuMeter->GetCullTestedStamp() : nullptr };
        const bool isRun{ m_Cull.Run(device, context, all, m_GeometryView.Get(), static_cast<std::uint32_t>(m_CullJobs.size()), members, m_CullView, testedStamp) };
        if (m_GpuMeter != nullptr) m_GpuMeter->EndCull(context, isRun && testedStamp != nullptr);
        m_IsCullRan = isRun;
        return isRun;
    }

    auto GhostInstancing::TakeBoxChecks() -> GhostBoxChecks
    {
        return m_Boxes.TakeChecks();
    }

    auto GhostInstancing::TakeShownBoxes() -> std::vector<GhostBoxDrawn>
    {
        return m_Boxes.TakeShown();
    }

    auto GhostInstancing::ArmVertexDump() -> void
    {
        m_IsDumpingVertices = true;
    }

    auto GhostInstancing::HasVertexParts() const -> bool
    {
        return m_IsDumpingVertices && !m_VertexParts.empty();
    }

    auto GhostInstancing::TakeVertexParts() -> std::vector<GhostVertexPart>
    {
        m_IsDumpingVertices = false;
        return std::exchange(m_VertexParts, {});
    }

    auto GhostInstancing::DumpPart(ID3D11DeviceContext* context, ID3D11VertexShader* vertexShader, UINT indexCount, UINT startIndex, INT baseVertex, std::uint64_t objects) -> void
    {
        // One entry per part (definition, geometry, vertex shader and pass), the first time it is drawn instanced after the dump was asked for.
        const auto shader{ reinterpret_cast<std::uintptr_t>(vertexShader) };
        const bool isKnown{ std::ranges::any_of(m_VertexParts, [&](const GhostVertexPart& part)
            { return part.DefinitionTag == m_Tag && part.StartIndex == startIndex && part.IndexCount == indexCount && part.BaseVertex == baseVertex &&
                part.VertexShader == shader && part.Pass == m_Pass; }) };
        if (isKnown || m_VertexParts.size() >= k_MaxVertexDumpParts) return;

        GhostVertexPart part{ .DefinitionTag = m_Tag, .StartIndex = startIndex, .IndexCount = indexCount, .BaseVertex = baseVertex, .VertexShader = shader, .Pass = m_Pass,
            .Objects = objects };
        if (const auto kept{ GetStore().Find(vertexShader) }) part.Bytecode = kept->first;
        m_VertexParts.push_back(GhostVertexDump::Collect(context, std::move(part)));
    }

    auto GhostInstancing::TakeParts() -> GhostPartTable
    {
        GhostPartTable parts{ std::move(m_Parts) };
        m_Parts = GhostPartTable{};
        return parts;
    }

    auto GhostInstancing::AddPart(GhostPartTable& table, const GhostPartKey& key, std::uint64_t material, const GhostPartDraw& draw) -> void
    {
        auto found{ table.Parts.find(key) };
        if (found == table.Parts.end())
        {
            if (table.Parts.size() >= k_MaxGhostParts)
            {
                ++table.DroppedDraws;
                table.DroppedObjects += draw.Objects;
                return;
            }

            GhostPart part{};
            part.Key = key;
            part.Material = FindMaterial(table, key, material);
            found = table.Parts.emplace(key, std::move(part)).first;
        }
        else
        {
            FindMaterial(table, key, material);
        }

        GhostPart& part{ found->second };
        ++part.Draws;
        part.Objects += draw.Objects;
        part.Triangles += draw.Objects * draw.Triangles;
        part.LevelObjects[(std::min<std::size_t>)(draw.Level, k_GhostLodLevels)] += draw.Objects;
        part.Rows = (std::max)(part.Rows, draw.Rows);
        part.Scale = (std::max)(part.Scale, draw.Scale);
    }

    auto GhostInstancing::DescribeParts(const GhostPartTable& table, std::uint64_t frames) -> std::vector<std::string>
    {
        std::vector<std::string> lines{};
        if (table.Parts.empty() && table.DroppedDraws == 0) return lines;

        const double perFrame{ 1.0 / static_cast<double>((std::max<std::uint64_t>)(frames, 1)) };
        std::map<std::pair<std::uint32_t, std::uint8_t>, PartTotals> totals{};
        std::vector<const GhostPart*> sorted{};
        std::uint64_t objects{ 0 };
        for (const auto& [key, part] : table.Parts)
        {
            PartTotals& total{ totals[std::make_pair(key.DefinitionTag, key.Pass)] };
            ++total.Parts;
            total.Objects += part.Objects;
            total.Triangles += part.Triangles;
            objects += part.Objects;
            sorted.push_back(&part);
        }

        std::string summary{};
        for (const auto& [group, total] : totals)
        {
            const auto materials{ table.Materials.find(group) };
            summary += std::format("{}{:08X} {} {} parts, {} materials, {:.1f} objects per frame, {:.0f} triangles per frame", summary.empty() ? "" : "; ", group.first,
                DescribePass(group.second), total.Parts, materials == table.Materials.end() ? 0 : materials->second.size(), static_cast<double>(total.Objects) * perFrame,
                static_cast<double>(total.Triangles) * perFrame);
        }

        std::string dropped{};
        if (table.DroppedDraws > 0)
        {
            dropped = std::format(", {} draws with {} objects beyond the {} parts kept are not counted", table.DroppedDraws, table.DroppedObjects, k_MaxGhostParts);
        }

        lines.push_back(std::format("Ghost parts in this window over {} frames: {} parts, {:.1f} objects drawn per frame{}; per definition and pass: {}", (std::max<std::uint64_t>)(frames, 1),
            table.Parts.size(), static_cast<double>(objects) * perFrame, dropped, summary.empty() ? "none" : summary));

        const auto keyOf{ [](const GhostPart* part) {
            const GhostPartKey& key{ part->Key };
            return std::tie(key.DefinitionTag, key.Pass, key.StartIndex, key.IndexCount, key.BaseVertex, key.VertexShader, key.PixelShader);
        } };
        std::ranges::sort(sorted, [&keyOf](const GhostPart* left, const GhostPart* right) {
            if (left->Objects != right->Objects) return left->Objects > right->Objects;
            return keyOf(left) < keyOf(right);
        });
        sorted.resize((std::min)(sorted.size(), k_TopGhostParts));

        for (const GhostPart* part : sorted)
        {
            std::string levels{};
            for (std::size_t level{ 0 }; level < part->LevelObjects.size(); ++level)
            {
                if (part->LevelObjects[level] == 0) continue;
                levels += std::format("{}L{} {:.1f}", levels.empty() ? "" : ", ", level, static_cast<double>(part->LevelObjects[level]) * perFrame);
            }

            const GhostPartKey& key{ part->Key };
            lines.push_back(std::format("Ghost part: definition {:08X} {} draw {}/{}/{} material {} scale {:.3f} rows {}: {:.1f} objects per frame, {:.0f} triangles per object, levels {}",
                key.DefinitionTag, DescribePass(key.Pass), key.StartIndex, key.IndexCount, key.BaseVertex, part->Material, part->Scale, part->Rows,
                static_cast<double>(part->Objects) * perFrame, static_cast<double>(part->Triangles) / static_cast<double>((std::max<std::uint64_t>)(part->Objects, 1)), levels));
        }

        return lines;
    }

    auto GhostInstancing::CountPart(ID3D11DeviceContext* context, ID3D11VertexShader* vertexShader, UINT indexCount, UINT startIndex, INT baseVertex,
        const std::optional<GhostLodDraw>& lodDraw, std::uint64_t objects, std::uint32_t rows) -> void
    {
        // The material is the pixel shader and the resources it has bound (identities only, the references the calls took are let go).
        ComPtr<ID3D11PixelShader> pixel{};
        context->PSGetShader(pixel.GetAddressOf(), nullptr, nullptr);
        std::array<ID3D11ShaderResourceView*, k_MaterialSlots> views{};
        context->PSGetShaderResources(0, k_MaterialSlots, views.data());
        std::uint64_t material{ reinterpret_cast<std::uintptr_t>(pixel.Get()) };
        for (ID3D11ShaderResourceView* view : views)
        {
            material = (material ^ reinterpret_cast<std::uintptr_t>(view)) * 0x100000001B3ull;
            if (view != nullptr) view->Release();
        }

        const std::optional<GhostLodPartInfo> info{ m_Lod != nullptr ? m_Lod->FindPart(context, indexCount, startIndex, baseVertex) : std::nullopt };
        std::uint32_t triangles{ indexCount > 2 ? indexCount - 2 : 0 };
        if (lodDraw) triangles = lodDraw->Count / 3;
        else if (info) triangles = info->Triangles;

        const GhostPartKey key{ .DefinitionTag = m_Tag, .StartIndex = startIndex, .IndexCount = indexCount, .BaseVertex = baseVertex,
            .VertexShader = reinterpret_cast<std::uintptr_t>(vertexShader), .PixelShader = reinterpret_cast<std::uintptr_t>(pixel.Get()), .Pass = m_Pass };
        GhostInstancing::AddPart(m_Parts, key, material, GhostPartDraw{ .Objects = objects, .Triangles = triangles, .Level = lodDraw ? m_Level : std::uint8_t{ 0 }, .Rows = rows,
            .Scale = info ? info->Scale : 0.0f });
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
        // The diagnosis of the maps: the draws of the first objects seen in the window, and the maps kept now.
        counts.DrawIndexSlots = m_SeenIndexes.size();
        counts.DrawGeometries = m_SeenGeometries.size();
        for (const auto& [slot, geometries] : m_SeenIndexes)
        {
            if (geometries > 1) ++counts.DrawIndexesWithSeveralGeometries;
        }
        m_SeenIndexes.clear();
        m_SeenGeometries.clear();

        std::unordered_map<std::uint64_t, std::set<std::uint32_t>> dataByIndex{};
        for (const auto& [key, entry] : m_Maps) dataByIndex[(static_cast<std::uint64_t>(key.DefinitionTag) << 32) | entry.DrawIndex].insert(entry.Offset);
        counts.MapEntries = static_cast<std::uint32_t>(m_Maps.size());
        counts.MapDataKinds = static_cast<std::uint32_t>(m_MapContents.size());
        counts.MapIndexSlots = static_cast<std::uint32_t>(dataByIndex.size());
        for (const auto& [slot, offsets] : dataByIndex)
        {
            counts.MapMostPerIndex = (std::max)(counts.MapMostPerIndex, static_cast<std::uint32_t>(offsets.size()));
            if (offsets.size() > 1) ++counts.MapIndexesWithSeveral;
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
        m_Parts = GhostPartTable{};
        m_IsDumpingVertices = false;
        m_VertexParts.clear();
        m_Boxes.Release();
        m_Cull.Release();
        m_IsCullBroken = false;
        m_PyramidView = nullptr;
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

    auto GhostInstancing::MarkNodeGroups(GhostFramePlan& plan, const std::function<bool(std::uint32_t)>& hasLayout) -> void
    {
        for (GhostPlanGroup& group : plan.Groups)
        {
            group.IsFromNodes = plan.IsInstancing && group.Action == GhostGroupAction::Instance && group.Slots.size() > 1 && hasLayout(group.Key.DefinitionTag);
        }
    }

    auto GhostInstancing::MarkDeferred(const GhostFramePlan& plan, std::span<std::uint8_t> isDeferred) -> std::uint32_t
    {
        std::uint32_t marked{ 0 };
        for (const GhostPlanGroup& group : plan.Groups)
        {
            if (group.IsFromNodes || group.Action != GhostGroupAction::Instance) continue;

            for (std::size_t index{ 1 }; index < group.Slots.size(); ++index)
            {
                if (group.Slots[index] >= isDeferred.size()) continue;

                isDeferred[group.Slots[index]] = 1;
                ++marked;
            }
        }
        return marked;
    }

    auto GhostInstancing::ChooseLeads(GhostFramePlan& plan, const std::function<bool(std::uint32_t)>& isPreferred) -> std::uint32_t
    {
        std::uint32_t changed{ 0 };
        for (GhostPlanGroup& group : plan.Groups)
        {
            if (group.Action != GhostGroupAction::Instance || group.Slots.empty() || isPreferred(group.Slots.front())) continue;

            const auto found{ std::find_if(group.Slots.begin() + 1, group.Slots.end(), isPreferred) };
            if (found == group.Slots.end()) continue;

            std::iter_swap(group.Slots.begin(), found);
            ++changed;
        }
        return changed;
    }

    auto GhostInstancing::SettlePlan(GhostFramePlan& plan, const std::function<GhostSlotState(std::uint32_t)>& stateOf) -> void
    {
        const auto isDrawn = [&stateOf](std::uint32_t slot)
        {
            const GhostSlotState state{ stateOf(slot) };
            return state.IsFromNodes || state.HasEntry;
        };
        std::erase_if(plan.Visible, [&isDrawn](std::uint32_t slot) { return !isDrawn(slot); });
        std::erase_if(plan.Singles, [&isDrawn](std::uint32_t slot) { return !isDrawn(slot); });

        std::vector<std::uint32_t> alone{};
        for (GhostPlanGroup& group : plan.Groups)
        {
            std::erase_if(group.Slots, [&](std::uint32_t slot)
            {
                const GhostSlotState state{ stateOf(slot) };
                if (state.IsFromNodes) return false;
                if (!state.HasEntry) return true;

                // The engine built it with no palette: it is drawn on its own.
                if (!state.HasPalette) alone.push_back(slot);
                return !state.HasPalette;
            });

            if (group.Slots.size() < 2 && group.Action != GhostGroupAction::Alone)
            {
                group.Action = GhostGroupAction::Alone;
                group.IsFromNodes = false;
            }
        }

        std::erase_if(plan.Groups, [](const GhostPlanGroup& group) { return group.Slots.empty(); });
        plan.Singles.insert(plan.Singles.end(), alone.begin(), alone.end());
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
        case InstanceFallback::NoFrameJob: return "the rows were built on the CPU (the draw had no job in the list of the frame: new, or its map changed)";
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

        const auto key{ std::make_tuple(reinterpret_cast<std::uintptr_t>(original), bytecode->second, step, m_IsOneBone) };
        if (const auto found{ m_Variants.find(key) }; found != m_Variants.end())
        {
            return InstanceVariant{ .Shader = found->second.Shader.Get(), .Reason = found->second.Reason };
        }

        Engine::Render::DrawCapture::Type::InstanceVariantEntry entry{};
        const auto patch{ Common::Dxbc::System::PatchInstancing(bytecode->first, k_PaletteSlot, step, m_IsOneBone) };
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

    auto GhostInstancing::BuildPaletteUpload(GhostFramePlan& plan, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins) -> GhostPaletteUpload
    {
        constexpr std::uint32_t k_NoOffset{ (std::numeric_limits<std::uint32_t>::max)() };
        GhostPaletteUpload upload{};
        std::size_t cursor{ 0 };
        std::size_t members{ 0 };
        for (const GhostPlanGroup& group : plan.Groups)
        {
            if (group.Action == GhostGroupAction::Instance) members += group.Slots.size();
        }
        upload.Entries.reserve(members);
        upload.Slots.reserve(members);

        // GR9b G: where the palette of each slot copied as it is starts (the first objects of the members built on the GPU read it), and the entries of those members.
        std::vector<std::uint32_t> rawOffsets(skins.empty() ? std::size_t{ 0 } : palettes.size(), k_NoOffset);
        std::vector<std::size_t> skinned{};
        if (!skins.empty()) skinned.reserve(members);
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
                upload.Slots.push_back(slot);
                if (size == 0 && slot < skins.size() && skins[slot].Layout != nullptr) skinned.push_back(upload.Entries.size());
                if (size == 0)
                {
                    upload.Entries.push_back(GhostPaletteEntry{});
                    continue;
                }

                if (!rawOffsets.empty()) rawOffsets[slot] = static_cast<std::uint32_t>(cursor);
                upload.Entries.push_back(GhostPaletteEntry{ .Offset = static_cast<std::uint32_t>(cursor), .Bytes = static_cast<std::uint32_t>(size) });
                cursor = AlignUp(cursor + size, k_Float4Bytes);
                ++upload.Objects;
            }
        }

        // The palettes of the first objects that no entry uploads go after the others. A member whose first object has no palette keeps its empty entry (its rows are
        // the fixed ones, as for any object with no palette).
        std::vector<std::size_t> built{};
        built.reserve(skinned.size());
        for (const std::size_t index : skinned)
        {
            const std::uint32_t lead{ skins[upload.Slots[index]].Lead };
            if (lead >= palettes.size() || palettes[lead].Bytes.empty()) continue;

            if (rawOffsets[lead] == k_NoOffset)
            {
                rawOffsets[lead] = static_cast<std::uint32_t>(cursor);
                upload.ExtraLeads.push_back(GhostRawPalette{ .Slot = lead, .Offset = static_cast<std::uint32_t>(cursor) });
                cursor = AlignUp(cursor + palettes[lead].Bytes.size(), k_Float4Bytes);
            }
            built.push_back(index);
        }
        upload.RawBytes = static_cast<std::uint32_t>(cursor);

        // The rest of the source: the jobs, each layout once (with the nodes its matrices use, GR9b G2), the nodes of each member packed, in the order they are
        // written, and the job of the first thread of each group of the dispatch.
        upload.SkinJobsOffset = static_cast<std::uint32_t>(cursor);
        cursor += built.size() * k_SkinJobBytes;
        // The place of the layout of each member built on the GPU, in the order of built.
        std::vector<std::uint32_t> places{};
        places.reserve(built.size());
        for (const std::size_t index : built)
        {
            const GhostSkinLayout* layout{ skins[upload.Slots[index]].Layout };
            const auto found{ std::ranges::find_if(upload.SkinLayouts, [layout](const GhostSkinLayoutPlace& place) { return place.Layout == layout; }) };
            if (found != upload.SkinLayouts.end())
            {
                places.push_back(static_cast<std::uint32_t>(found - upload.SkinLayouts.begin()));
                continue;
            }

            GhostSkinLayoutPlace place{ .Layout = layout, .Header = static_cast<std::uint32_t>(cursor) };
            std::array<std::int32_t, 256> usedAt{};
            usedAt.fill(-1);
            place.MatrixNodes.reserve(layout->Nodes.size());
            for (const std::uint8_t node : layout->Nodes)
            {
                if (usedAt[node] < 0)
                {
                    usedAt[node] = static_cast<std::int32_t>(place.Used.size());
                    place.Used.push_back(node);
                }
                place.MatrixNodes.push_back(static_cast<std::uint32_t>(usedAt[node]));
            }
            cursor += AlignUp(k_PaletteMatricesOffset, k_Float4Bytes);
            place.Nodes = static_cast<std::uint32_t>(cursor);
            cursor += AlignUp(static_cast<std::size_t>(layout->Matrices) * sizeof(std::uint32_t), k_Float4Bytes);
            place.Inverses = static_cast<std::uint32_t>(cursor);
            cursor += AlignUp(place.Used.size() * k_SkinNodeBytes, k_Float4Bytes);
            places.push_back(static_cast<std::uint32_t>(upload.SkinLayouts.size()));
            upload.SkinLayouts.push_back(std::move(place));
        }

        // The palettes built on the GPU go after the ones copied as they are, each one the size of the palette of its first object.
        std::size_t destination{ upload.RawBytes };
        upload.SkinJobs.reserve(built.size());
        upload.SkinSlots.reserve(built.size());
        for (std::size_t at{ 0 }; at < built.size(); ++at)
        {
            const std::size_t index{ built[at] };
            const std::uint32_t slot{ upload.Slots[index] };
            const GhostSkinSource& skin{ skins[slot] };
            const GhostSkinLayoutPlace& place{ upload.SkinLayouts[places[at]] };
            const auto bytes{ static_cast<std::uint32_t>(palettes[skin.Lead].Bytes.size()) };
            const auto used{ static_cast<std::uint32_t>(place.Used.size()) };
            upload.SkinJobs.push_back(GhostSkinJob{ .ThreadStart = upload.SkinThreads, .Destination = static_cast<std::uint32_t>(destination), .Bytes = bytes,
                .Lead = rawOffsets[skin.Lead], .Nodes = static_cast<std::uint32_t>(cursor), .HeaderStart = skin.HeaderOffset, .Matrices = skin.Layout->Matrices,
                .LayoutHeader = place.Header, .LayoutNodes = place.Nodes, .LayoutInverses = place.Inverses, .NodeCount = used });
            upload.SkinSlots.push_back(slot);
            upload.Entries[index] = GhostPaletteEntry{ .Offset = static_cast<std::uint32_t>(destination), .Bytes = bytes };
            ++upload.Objects;

            cursor += static_cast<std::size_t>(used) * k_SkinPackedNodeBytes;
            const std::size_t padded{ AlignUp(bytes, k_Float4Bytes) };
            upload.SkinThreads += static_cast<std::uint32_t>(padded / k_Float4Bytes);
            destination += padded;
        }

        // GR9b G2: the job of the first thread of each group, so a thread searches only the jobs of its group.
        if (!upload.SkinJobs.empty())
        {
            upload.SkinGroupJobs.resize((upload.SkinThreads + k_SkinGroupThreads - 1) / k_SkinGroupThreads);
            for (std::size_t job{ 0 }; job < upload.SkinJobs.size(); ++job)
            {
                const std::uint32_t start{ upload.SkinJobs[job].ThreadStart };
                const std::uint32_t end{ job + 1 < upload.SkinJobs.size() ? upload.SkinJobs[job + 1].ThreadStart : upload.SkinThreads };
                for (std::uint32_t group{ (start + k_SkinGroupThreads - 1) / k_SkinGroupThreads }; group * k_SkinGroupThreads < end; ++group)
                {
                    upload.SkinGroupJobs[group] = static_cast<std::uint32_t>(job);
                }
            }
            upload.SkinGroupsOffset = static_cast<std::uint32_t>(cursor);
            cursor += AlignUp(upload.SkinGroupJobs.size() * sizeof(std::uint32_t), k_Float4Bytes);
        }
        upload.SourceBytes = static_cast<std::uint32_t>(cursor);
        upload.TotalBytes = static_cast<std::uint32_t>(destination);
        return upload;
    }

    auto GhostInstancing::WritePalettes(const GhostPaletteUpload& upload, std::span<const FakePalette> palettes, std::span<std::uint8_t> out, std::span<const GhostSkinSource> skins) -> void
    {
        const auto copyRaw = [&](std::uint32_t slot, std::uint32_t offset, std::size_t bytes)
        {
            std::memcpy(out.data() + offset, palettes[slot].Bytes.data(), bytes);
            const std::size_t padding{ AlignUp(bytes, k_Float4Bytes) - bytes };
            if (padding != 0) std::memset(out.data() + offset + bytes, 0, padding);
        };

        // The entries of the palettes built on the GPU are past RawBytes: only their nodes are in the source.
        for (std::size_t index{ 0 }; index < upload.Entries.size(); ++index)
        {
            const GhostPaletteEntry& entry{ upload.Entries[index] };
            if (entry.Bytes == 0 || entry.Offset >= upload.RawBytes) continue;

            copyRaw(upload.Slots[index], entry.Offset, entry.Bytes);
        }
        for (const GhostRawPalette& lead : upload.ExtraLeads) copyRaw(lead.Slot, lead.Offset, palettes[lead.Slot].Bytes.size());
        if (upload.SkinJobs.empty()) return;

        std::memcpy(out.data() + upload.SkinJobsOffset, upload.SkinJobs.data(), upload.SkinJobs.size() * sizeof(GhostSkinJob));
        for (const GhostSkinLayoutPlace& place : upload.SkinLayouts)
        {
            const GhostSkinLayout& layout{ *place.Layout };
            std::memcpy(out.data() + place.Header, layout.Header.data(), layout.Header.size());
            std::memcpy(out.data() + place.Nodes, place.MatrixNodes.data(), place.MatrixNodes.size() * sizeof(std::uint32_t));
            for (std::size_t used{ 0 }; used < place.Used.size(); ++used)
            {
                std::memcpy(out.data() + place.Inverses + (used * k_SkinNodeBytes), &layout.Inverses[place.Used[used]], k_SkinNodeBytes);
            }
        }
        // GR9b G2: the nodes the layout uses, packed, in the order of Used.
        for (std::size_t index{ 0 }; index < upload.SkinJobs.size(); ++index)
        {
            const GhostSkinJob& job{ upload.SkinJobs[index] };
            const std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes{ skins[upload.SkinSlots[index]].Nodes };
            const auto place{ std::ranges::find_if(upload.SkinLayouts, [&job](const GhostSkinLayoutPlace& entry) { return entry.Header == job.LayoutHeader; }) };
            std::uint8_t* written{ out.data() + job.Nodes };
            for (const std::uint8_t node : place->Used)
            {
                GhostPaletteSkin::PackNode(nodes[node], written);
                written += k_SkinPackedNodeBytes;
            }
        }
        if (!upload.SkinGroupJobs.empty())
        {
            std::memcpy(out.data() + upload.SkinGroupsOffset, upload.SkinGroupJobs.data(), upload.SkinGroupJobs.size() * sizeof(std::uint32_t));
        }
    }

    auto GhostInstancing::CheckSkin(const GhostPaletteUpload& upload, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins) -> std::string
    {
        using BoneMatrix = Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
        constexpr std::size_t k_CheckedMembers{ 64 };
        constexpr float k_BadError{ 0.01f };

        std::vector<std::uint8_t> source(upload.SourceBytes);
        GhostInstancing::WritePalettes(upload, palettes, source, skins);
        const std::size_t checked{ (std::min)(upload.SkinJobs.size(), k_CheckedMembers) };
        std::vector<std::uint8_t> built(upload.TotalBytes);
        GhostPaletteSkin::BuildReference(source, std::span<const GhostSkinJob>{ upload.SkinJobs }.first(checked), built);

        float worst{ 0.0f };
        std::size_t worstMember{ 0 };
        std::size_t worstMatrix{ 0 };
        std::size_t bad{ 0 };
        std::size_t unbuilt{ 0 };
        float axisLength{ 0.0f };
        float axisSquare{ 0.0f };
        float upError{ 0.0f };
        std::size_t mirrored{ 0 };
        std::size_t nodeCount{ 0 };
        std::vector<std::uint8_t> cpu{};
        for (std::size_t index{ 0 }; index < checked; ++index)
        {
            const GhostSkinJob& job{ upload.SkinJobs[index] };
            const GhostSkinSource& skin{ skins[upload.SkinSlots[index]] };
            for (const BoneMatrix& node : skin.Nodes)
            {
                const std::array<float, 3> forward{ node.Rotation[0], node.Rotation[1], node.Rotation[2] };
                const std::array<float, 3> left{ node.Rotation[3], node.Rotation[4], node.Rotation[5] };
                const std::array<float, 3> up{ node.Rotation[6], node.Rotation[7], node.Rotation[8] };
                const auto dot = [](const std::array<float, 3>& a, const std::array<float, 3>& b) { return (a[0] * b[0]) + (a[1] * b[1]) + (a[2] * b[2]); };
                axisLength = (std::max)({ axisLength, std::abs(std::sqrt(dot(forward, forward)) - 1.0f), std::abs(std::sqrt(dot(left, left)) - 1.0f),
                    std::abs(std::sqrt(dot(up, up)) - 1.0f) });
                axisSquare = (std::max)({ axisSquare, std::abs(dot(forward, left)), std::abs(dot(forward, up)), std::abs(dot(left, up)) });
                const std::array<float, 3> crossed{ (forward[1] * left[2]) - (forward[2] * left[1]), (forward[2] * left[0]) - (forward[0] * left[2]),
                    (forward[0] * left[1]) - (forward[1] * left[0]) };
                const float side{ dot(crossed, up) < 0.0f ? -1.0f : 1.0f };
                if (side < 0.0f) ++mirrored;
                for (std::size_t row{ 0 }; row < 3; ++row) upError = (std::max)(upError, std::abs(up[row] - (side * crossed[row])));
                ++nodeCount;
            }

            if (!BuildMemberPalette(*skin.Layout, skin.Nodes, palettes[skin.Lead].Bytes, skin.HeaderOffset, cpu) || cpu.size() < job.Bytes)
            {
                ++unbuilt;
                continue;
            }
            for (std::size_t matrix{ 0 }; matrix < skin.Layout->Matrices; ++matrix)
            {
                float matrixError{ 0.0f };
                for (std::size_t word{ 0 }; word < k_PaletteMatrixBytes / sizeof(float); ++word)
                {
                    const std::size_t at{ skin.HeaderOffset + k_PaletteMatricesOffset + (matrix * k_PaletteMatrixBytes) + (word * sizeof(float)) };
                    if (at + sizeof(float) > cpu.size() || job.Destination + at + sizeof(float) > built.size()) break;
                    float gpu{};
                    float reference{};
                    std::memcpy(&gpu, built.data() + job.Destination + at, sizeof(float));
                    std::memcpy(&reference, cpu.data() + at, sizeof(float));
                    const float error{ std::isfinite(gpu) ? std::abs(gpu - reference) : 1.0e30f };
                    matrixError = (std::max)(matrixError, error);
                }
                if (matrixError > k_BadError) ++bad;
                if (matrixError > worst)
                {
                    worst = matrixError;
                    worstMember = index;
                    worstMatrix = matrix;
                }
            }
        }
        return std::format("check of the build on the GPU over {} of {} members (twin of the shader on the CPU): worst matrix error {:.2e} (member {}, matrix {}), {} matrices "
            "off by more than {}, {} members not built on the CPU; {} nodes: axes up to {:.2e} from length 1 and {:.2e} from square, up up to {:.2e} from forward x left, "
            "{} mirrored", checked, upload.SkinJobs.size(), worst, worstMember, worstMatrix, bad, k_BadError, unbuilt, nodeCount, axisLength, axisSquare, upError, mirrored);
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

    auto GhostInstancing::CheckMap(const GhostMapEntry& entry, std::span<const std::uint8_t> constants, std::span<const std::uint8_t> lead, bool isFull) -> GhostMapCheck
    {
        const std::vector<std::uint8_t>& madeFrom{ entry.Constants };
        const PaletteRowMatch& match{ entry.Match };
        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        if (madeFrom.size() != constants.size() || match.Offsets.size() != rows) return GhostMapCheck{ .Miss = GhostMapMiss::Size };

        const auto isZero{ [](const std::uint8_t* row) -> bool
        {
            return std::ranges::all_of(std::span<const std::uint8_t>{ row, k_PaletteRowBytes }, [](std::uint8_t value) { return value == 0; });
        } };
        const auto checkRow{ [&](std::size_t row) -> GhostMapCheck
        {
            const std::uint8_t* current{ constants.data() + row * k_PaletteRowBytes };
            const std::uint32_t source{ match.Offsets[row] };
            if (source == k_NoPaletteRow)
            {
                const std::uint8_t* made{ madeFrom.data() + row * k_PaletteRowBytes };
                if (std::memcmp(made, current, k_PaletteRowBytes) == 0) return GhostMapCheck{};
                return GhostMapCheck{ .Miss = GhostMapMiss::FixedRowChanged, .WasZero = isZero(made), .IsZero = isZero(current) };
            }

            if (static_cast<std::size_t>(source) + k_PaletteRowBytes > lead.size() || std::memcmp(lead.data() + source, current, k_PaletteRowBytes) != 0)
            {
                return GhostMapCheck{ .Miss = GhostMapMiss::FoundRowMoved };
            }
            return GhostMapCheck{};
        } };

        if (isFull)
        {
            for (std::size_t row{ 0 }; row < rows; ++row)
            {
                const GhostMapCheck check{ checkRow(row) };
                if (check.Miss != GhostMapMiss::None) return check;
            }
        }
        else
        {
            for (const std::uint32_t row : entry.Samples)
            {
                if (row >= rows) continue;

                const GhostMapCheck check{ checkRow(row) };
                if (check.Miss != GhostMapMiss::None) return check;
            }
        }

        const std::size_t tail{ rows * k_PaletteRowBytes };
        if (tail < constants.size() && std::memcmp(madeFrom.data() + tail, constants.data() + tail, constants.size() - tail) != 0) return GhostMapCheck{ .Miss = GhostMapMiss::TailChanged };
        return GhostMapCheck{};
    }

    auto GhostInstancing::PickSampleRows(const PaletteRowMatch& match) -> std::vector<std::uint32_t>
    {
        std::vector<std::uint32_t> found{};
        std::vector<std::uint32_t> fixed{};
        for (std::size_t row{ 0 }; row < match.Offsets.size(); ++row) (match.Offsets[row] == k_NoPaletteRow ? fixed : found).push_back(static_cast<std::uint32_t>(row));

        std::vector<std::uint32_t> samples{};
        for (const std::vector<std::uint32_t>* list : { &found, &fixed })
        {
            if (list->empty()) continue;

            for (const std::uint32_t row : { list->front(), (*list)[list->size() / 2], list->back() })
            {
                if (std::ranges::find(samples, row) == samples.end()) samples.push_back(row);
            }
        }
        return samples;
    }

    auto GhostInstancing::BuildJobList(const GhostFramePlan& plan, const std::unordered_map<std::uint32_t, std::vector<GhostJobSource>>& sources, std::uint32_t chunkFloat4s,
        std::uint32_t maxChunks, GhostJobList& list) -> void
    {
        list.Jobs.clear();
        list.Boxes.clear();
        list.Geometry.clear();
        list.Places.clear();
        list.Threads = 0;
        list.Dropped = 0;
        list.ChunkFloat4s.assign(1, 0);

        for (const GhostPlanGroup& group : plan.Groups)
        {
            if (group.Action != GhostGroupAction::Instance) continue;

            const auto known{ sources.find(group.Key.DefinitionTag) };
            if (known == sources.end()) continue;

            for (const GhostJobSource& source : known->second)
            {
                const std::uint32_t batch{ GhostInstancing::ChooseBatch(source.Step) };
                if (batch == 0) continue;

                for (std::size_t drawn{ 0 }; drawn < group.Slots.size(); drawn += batch)
                {
                    const auto count{ static_cast<std::uint32_t>((std::min)(static_cast<std::size_t>(batch), group.Slots.size() - drawn)) };
                    const std::uint32_t firstTable{ group.TableStart + static_cast<std::uint32_t>(drawn) };
                    // The arguments of the indirect draw come from the geometry the draw had at this level: without it the job has no box and is drawn as always.
                    const GhostCullGeometry geometry{ group.Key.Level < source.Geometry.size() ? source.Geometry[group.Key.Level] : GhostCullGeometry{} };
                    const std::uint32_t partBox{ geometry.IsKnown != 0 ? source.PartBox : k_NoPartBox };
                    const GhostJobKey id{ .FirstTable = firstTable, .MapOffset = source.MapOffset, .PartBox = partBox };
                    if (list.Places.contains(id)) continue;

                    // The window of the batch (4096 float4) has to fit in the chunk.
                    if (list.ChunkFloat4s.back() + k_InstancePaletteFloat4s > chunkFloat4s)
                    {
                        if (list.ChunkFloat4s.size() >= maxChunks)
                        {
                            ++list.Dropped;
                            continue;
                        }
                        list.ChunkFloat4s.push_back(0);
                    }

                    const auto chunk{ static_cast<std::uint32_t>(list.ChunkFloat4s.size() - 1) };
                    std::uint32_t& used{ list.ChunkFloat4s.back() };
                    list.Jobs.push_back(GhostRowJob{ .ThreadStart = list.Threads, .OutFloat4 = chunk * chunkFloat4s + used, .Members = count, .Rows = source.Rows,
                        .Step = source.Step, .FirstTable = firstTable, .MapOffset = source.MapOffset, .FixedOffset = source.FixedOffset });
                    list.Boxes.push_back(partBox);
                    list.Geometry.push_back(geometry);
                    list.Places.emplace(id, GhostJobPlace{ .Chunk = chunk, .First = used, .Job = static_cast<std::uint32_t>(list.Jobs.size() - 1) });
                    list.Threads += count * source.Step;
                    used += static_cast<std::uint32_t>(AlignUp(static_cast<std::size_t>(count) * source.Step, k_ConstantAlignmentFloat4s));
                }
            }
        }

        if (list.Jobs.empty()) list.ChunkFloat4s.clear();
    }

    auto GhostInstancing::FindJob(const GhostJobList& list, std::uint32_t firstTable, std::uint32_t mapOffset, std::uint32_t partBox) -> const GhostJobPlace*
    {
        const auto found{ list.Places.find(GhostJobKey{ .FirstTable = firstTable, .MapOffset = mapOffset, .PartBox = partBox }) };
        return found == list.Places.end() ? nullptr : &found->second;
    }

    auto GhostInstancing::FindJobIndex(std::span<const GhostRowJob> jobs, std::uint32_t thread) -> std::size_t
    {
        std::size_t low{ 0 };
        std::size_t high{ jobs.size() - 1 };
        while (low < high)
        {
            const std::size_t middle{ (low + high + 1) / 2 };
            if (jobs[middle].ThreadStart <= thread) low = middle;
            else high = middle - 1;
        }
        return low;
    }

    auto GhostInstancing::BuildRowsReference(std::span<const std::uint8_t> palettes, std::span<const GhostPaletteEntry> table, std::span<const std::uint8_t> maps,
        std::span<const GhostRowJob> jobs) -> std::vector<std::uint8_t>
    {
        if (jobs.empty()) return {};

        // The same arithmetic as the compute shader, one float4 per thread.
        std::size_t end{ 0 };
        for (const GhostRowJob& job : jobs) end = (std::max)(end, (static_cast<std::size_t>(job.OutFloat4) + static_cast<std::size_t>(job.Members) * job.Step) * k_Float4Bytes);

        std::vector<std::uint8_t> out(end, 0);
        const std::uint32_t threads{ jobs.back().ThreadStart + jobs.back().Members * jobs.back().Step };
        for (std::uint32_t id{ 0 }; id < threads; ++id)
        {
            const GhostRowJob& job{ jobs[GhostInstancing::FindJobIndex(jobs, id)] };
            const std::size_t local{ id - job.ThreadStart };
            const std::size_t member{ local / job.Step };
            const std::size_t float4{ local % job.Step };
            const std::size_t row{ float4 / k_PaletteRowFloat4s };
            const std::size_t part{ float4 % k_PaletteRowFloat4s };

            std::array<std::uint8_t, k_Float4Bytes> value{};
            const std::size_t fixedAt{ static_cast<std::size_t>(job.MapOffset) + job.FixedOffset + float4 * k_Float4Bytes };
            if (fixedAt + k_Float4Bytes <= maps.size()) std::memcpy(value.data(), maps.data() + fixedAt, k_Float4Bytes);
            if (row < job.Rows && job.FirstTable + member < table.size())
            {
                const GhostPaletteEntry& entry{ table[job.FirstTable + member] };
                std::uint32_t source{ k_NoPaletteRow };
                const std::size_t sourceAt{ static_cast<std::size_t>(job.MapOffset) + row * sizeof(source) };
                if (sourceAt + sizeof(source) <= maps.size()) std::memcpy(&source, maps.data() + sourceAt, sizeof(source));

                const std::size_t paletteAt{ static_cast<std::size_t>(entry.Offset) + source + part * k_Float4Bytes };
                if (source != k_NoPaletteRow && static_cast<std::uint64_t>(source) + k_PaletteRowBytes <= entry.Bytes && paletteAt + k_Float4Bytes <= palettes.size())
                {
                    std::memcpy(value.data(), palettes.data() + paletteAt, k_Float4Bytes);
                }
            }
            std::memcpy(out.data() + (static_cast<std::size_t>(job.OutFloat4) + local) * k_Float4Bytes, value.data(), k_Float4Bytes);
        }
        return out;
    }

    auto GhostInstancing::PrepareFrame(ID3D11DeviceContext* context, GhostFramePlan& plan, std::span<const FakePalette> palettes, std::span<const GhostSkinSource> skins) -> void
    {
        m_IsFrameReady = false;
        m_FrameList.Jobs.clear();
        m_FrameList.Boxes.clear();
        m_FrameList.Geometry.clear();
        m_FrameList.Places.clear();
        m_FrameList.ChunkFloat4s.clear();
        m_FrameList.Threads = 0;
        m_FrameList.Dropped = 0;
        m_IsCullRan = false;
        if (!plan.IsInstancing || context == nullptr) return;

        const auto start{ std::chrono::steady_clock::now() };
        const GhostPaletteUpload upload{ GhostInstancing::BuildPaletteUpload(plan, palettes, skins) };
        const auto offsetsDone{ std::chrono::steady_clock::now() };
        if (upload.Entries.empty()) return;

        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
        if (device == nullptr) return;

        this->OnDevice(device.Get());
        if (!this->EnsureGpu(context, device.Get()) || !this->UploadFrame(context, device.Get(), upload, palettes, skins)) return;

        const auto uploaded{ std::chrono::steady_clock::now() };
        ++m_FrameSerial;

        // The maps start again when they are close to the limit (never in the middle of a frame: the jobs refer to their offsets).
        if (m_Maps.size() >= k_MaxMaps * 3 / 4 || m_MapData.size() >= k_MaxMapBytes * 3 / 4)
        {
            m_Maps.clear();
            m_MapData.clear();
            m_MapContents.clear();
            m_IsMapDataDirty = true;
            ++m_Counts.MapResets;
        }

        // The known draws of each definition: the maps that a draw used in the last frames.
        std::unordered_map<std::uint32_t, std::vector<GhostJobSource>> sources{};
        for (const auto& [key, entry] : m_Maps)
        {
            if (entry.LastFrame + k_MapRecentFrames < m_FrameSerial) continue;

            sources[key.DefinitionTag].push_back(GhostJobSource{ .MapOffset = entry.Offset, .Rows = entry.Rows, .Step = entry.Step, .FixedOffset = entry.FixedOffset,
                .PartBox = m_IsCulling && entry.IsBoxResolved ? entry.PartBox : k_NoPartBox, .Geometry = entry.Geometry });
        }
        GhostInstancing::BuildJobList(plan, sources, k_FrameChunkFloat4s, k_MaxFrameChunks, m_FrameList);

        if (!m_FrameList.Jobs.empty())
        {
            bool isBuilt{ this->UploadJobs(context, device.Get()) };
            if (isBuilt)
            {
                ID3D11ShaderResourceView* const paletteView{ m_IsPaletteCopied ? m_PaletteVideoView.Get() : m_PaletteView.Get() };
                const std::array<ID3D11ShaderResourceView*, k_RowShaderViews> views{ paletteView, m_TableView.Get(), m_MapView.Get(), m_JobView.Get() };
                const auto cullStart{ std::chrono::steady_clock::now() };
                if (m_IsCulling && !this->RunCull(context, device.Get(), views))
                {
                    // The culling cannot be done: it stays off and the frame is built on the CPU as it was.
                    m_IsCullBroken = true;
                    m_FrameList.Jobs.clear();
                    m_FrameList.Boxes.clear();
                    m_FrameList.Geometry.clear();
                    m_FrameList.Places.clear();
                    m_FrameList.ChunkFloat4s.clear();
                    m_FrameList.Threads = 0;
                    if (m_Warnings.size() < k_MaxInstanceNotes) m_Warnings.push_back("the culling of the parts on the GPU could not be done, it is off until the device changes");
                    return;
                }
                if (m_IsCullRan)
                {
                    // The CPU cost of listing and launching the culling (it is inside the time of the jobs).
                    ++m_CullStats.Frames;
                    m_CullStats.Milliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cullStart).count();
                    m_CullStats.Jobs += m_FrameList.Jobs.size();
                    m_CullStats.CulledJobs += static_cast<std::uint64_t>(std::ranges::count_if(m_FrameList.Boxes, [](std::uint32_t box) { return box != k_NoPartBox; }));
                }
                const std::array<ID3D11ShaderResourceView*, k_RowShaderViewsCulled> culledViews{ views[0], views[1], views[2], views[3], m_Cull.GetSlotsView(), m_CullJobView.Get() };
                isBuilt = this->RunRows(context, device.Get(), m_IsCullRan ? std::span<ID3D11ShaderResourceView* const>{ culledViews } : std::span<ID3D11ShaderResourceView* const>{ views },
                    static_cast<std::uint32_t>(m_FrameList.Jobs.size()), m_FrameList.Threads, m_FrameList.ChunkFloat4s);
                if (!isBuilt && m_IsCullRan) m_IsCullBroken = true;
                if (isBuilt && m_GpuMeter != nullptr) m_GpuMeter->MarkRowsBuilt(context);
            }

            if (!isBuilt)
            {
                m_FrameList.Jobs.clear();
                m_FrameList.Boxes.clear();
                m_FrameList.Geometry.clear();
                m_FrameList.Places.clear();
                m_FrameList.ChunkFloat4s.clear();
                m_FrameList.Threads = 0;
                if (!m_IsJobWarned && m_Warnings.size() < k_MaxInstanceNotes)
                {
                    m_IsJobWarned = true;
                    m_Warnings.push_back("the rows of the frame could not be built on the GPU, they are built on the CPU");
                }
                return;
            }

            for (const GhostRowJob& job : m_FrameList.Jobs) m_Counts.RowsBuilt += static_cast<std::uint64_t>(job.Members) * job.Rows;
            m_Counts.FrameJobs += m_FrameList.Jobs.size();
            m_Counts.FrameFloat4s += m_FrameList.Threads;
        }

        const auto end{ std::chrono::steady_clock::now() };
        m_IsFrameReady = true;
        ++m_Counts.UploadFrames;
        m_Counts.UploadedBytes += upload.SourceBytes + upload.Entries.size() * sizeof(GhostPaletteEntry);
        m_Counts.UploadedObjects += upload.Objects;
        m_Counts.JobsDropped += m_FrameList.Dropped;
        m_Counts.UploadMilliseconds += std::chrono::duration<double, std::milli>(uploaded - start).count();
        m_Counts.UploadOffsetMilliseconds += std::chrono::duration<double, std::milli>(offsetsDone - start).count();
        m_Counts.JobMilliseconds += std::chrono::duration<double, std::milli>(end - uploaded).count();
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

        D3D11_BUFFER_DESC constants{};
        constants.ByteWidth = sizeof(GhostFrameConstants);
        constants.Usage = D3D11_USAGE_DEFAULT;
        constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        if (FAILED(device->CreateBuffer(&constants, nullptr, m_FrameConstants.GetAddressOf())))
        {
            reason = "the constants of the compute shader could not be made";
            return false;
        }

        return true;
    }

    auto GhostInstancing::TestGpu(ID3D11DeviceContext* context, ID3D11Device* device, std::string& reason) -> bool
    {
        // Known data through the real path: the compute shader with two jobs of two draws, then the copy of the output into a chunk (a default constant buffer), read back once.
        constexpr std::uint32_t k_Rows{ 3 };
        constexpr std::uint32_t k_OtherRows{ 2 };
        constexpr std::uint32_t k_Step{ 9 };
        constexpr std::uint32_t k_OtherStep{ 7 };
        std::vector<std::uint8_t> palette(k_PaletteMatricesOffset + 4 * k_PaletteRowBytes, 0);
        for (std::size_t index{ 0 }; index < palette.size(); ++index) palette[index] = static_cast<std::uint8_t>(index * 7 + 3);
        std::vector<std::uint8_t> constants(k_Rows * k_PaletteRowBytes, 0);
        for (std::size_t index{ 0 }; index < constants.size(); ++index) constants[index] = static_cast<std::uint8_t>(index * 13 + 5);
        std::vector<std::uint8_t> otherConstants(k_OtherRows * k_PaletteRowBytes, 0);
        for (std::size_t index{ 0 }; index < otherConstants.size(); ++index) otherConstants[index] = static_cast<std::uint8_t>(index * 11 + 9);

        PaletteRowMatch match{};
        match.Offsets = { k_PaletteMatricesOffset, k_NoPaletteRow, k_PaletteMatricesOffset + 2 * k_PaletteRowBytes };
        match.Rows = 2;
        PaletteRowMatch otherMatch{};
        otherMatch.Offsets = { k_PaletteMatricesOffset + k_PaletteRowBytes, k_NoPaletteRow };
        otherMatch.Rows = 1;
        std::vector<std::uint8_t> maps{ GhostInstancing::BuildDrawData(constants, match, k_Step) };
        maps.resize(AlignUp(maps.size(), k_Float4Bytes), 0);
        const auto otherOffset{ static_cast<std::uint32_t>(maps.size()) };
        const std::vector<std::uint8_t> otherData{ GhostInstancing::BuildDrawData(otherConstants, otherMatch, k_OtherStep) };
        maps.insert(maps.end(), otherData.begin(), otherData.end());
        maps.resize(AlignUp(maps.size(), k_Float4Bytes), 0);

        const std::array<GhostPaletteEntry, 2> table{ GhostPaletteEntry{}, GhostPaletteEntry{ .Offset = 0, .Bytes = static_cast<std::uint32_t>(palette.size()) } };
        constexpr std::uint32_t k_OtherStart{ 2 * k_Step };
        constexpr std::uint32_t k_OtherOut{ 32 };
        const std::array<GhostRowJob, 2> jobs{
            GhostRowJob{ .ThreadStart = 0, .OutFloat4 = 0, .Members = 2, .Rows = k_Rows, .Step = k_Step, .FirstTable = 0, .MapOffset = 0,
                .FixedOffset = GhostInstancing::GetFixedOffset(k_Rows) },
            GhostRowJob{ .ThreadStart = k_OtherStart, .OutFloat4 = k_OtherOut, .Members = 2, .Rows = k_OtherRows, .Step = k_OtherStep, .FirstTable = 0, .MapOffset = otherOffset,
                .FixedOffset = GhostInstancing::GetFixedOffset(k_OtherRows) } };
        const std::vector<std::uint8_t> expected{ GhostInstancing::BuildRowsReference(palette, table, maps, jobs) };

        palette.resize(AlignUp(palette.size(), k_Float4Bytes), 0);
        ComPtr<ID3D11Buffer> paletteBuffer{};
        ComPtr<ID3D11ShaderResourceView> paletteView{};
        ComPtr<ID3D11Buffer> tableBuffer{};
        ComPtr<ID3D11ShaderResourceView> tableView{};
        ComPtr<ID3D11Buffer> mapBuffer{};
        ComPtr<ID3D11ShaderResourceView> mapView{};
        ComPtr<ID3D11Buffer> jobBuffer{};
        ComPtr<ID3D11ShaderResourceView> jobView{};
        if (!CreateRawBuffer(device, palette, static_cast<std::uint32_t>(palette.size()), paletteBuffer, paletteView)
            || !CreateRawBuffer(device, std::span<const std::uint8_t>{ reinterpret_cast<const std::uint8_t*>(table.data()), sizeof(table) }, sizeof(table), tableBuffer, tableView)
            || !CreateRawBuffer(device, maps, static_cast<std::uint32_t>(maps.size()), mapBuffer, mapView)
            || !CreateRawBuffer(device, std::span<const std::uint8_t>{ reinterpret_cast<const std::uint8_t*>(jobs.data()), sizeof(jobs) }, sizeof(jobs), jobBuffer, jobView))
        {
            reason = "the buffers of the test could not be made";
            return false;
        }

        const std::array<ID3D11ShaderResourceView*, k_RowShaderViews> views{ paletteView.Get(), tableView.Get(), mapView.Get(), jobView.Get() };
        const auto outFloat4s{ static_cast<std::uint32_t>(expected.size() / k_Float4Bytes) };
        const std::array<std::uint32_t, 1> chunkFloat4s{ outFloat4s };
        if (!this->RunRows(context, device, views, static_cast<std::uint32_t>(jobs.size()), k_OtherStart + 2 * k_OtherStep, chunkFloat4s))
        {
            reason = "the output buffer of the test could not be made";
            return false;
        }

        const auto bytes{ static_cast<std::uint32_t>(expected.size()) };
        const D3D11_BOX box{ .left = 0, .top = 0, .front = 0, .right = bytes, .bottom = 1, .back = 1 };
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

        context->CopySubresourceRegion(readback.Get(), 0, 0, 0, 0, m_Chunks[0].Get(), 0, &box);
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(readback.Get(), 0, D3D11_MAP_READ, 0, &mapped)) || mapped.pData == nullptr)
        {
            reason = "the test could not be read back";
            return false;
        }

        // Only what the jobs write counts (the gap between them is not written).
        bool isEqual{ true };
        for (const GhostRowJob& job : jobs)
        {
            const std::size_t at{ static_cast<std::size_t>(job.OutFloat4) * k_Float4Bytes };
            const std::size_t size{ static_cast<std::size_t>(job.Members) * job.Step * k_Float4Bytes };
            isEqual = isEqual && std::memcmp(static_cast<const std::uint8_t*>(mapped.pData) + at, expected.data() + at, size) == 0;
        }
        context->Unmap(readback.Get(), 0);
        if (!isEqual) reason = "the compute shader and the copy into a chunk of constants gave other bytes than the reference (CopySubresourceRegion of a buffer with an unordered access view into a constant buffer)";
        return isEqual;
    }

    auto GhostInstancing::ReleaseGpu() -> void
    {
        m_RowShader.Reset();
        m_CullRowShader.Reset();
        m_GeometryBuffer.Reset();
        m_GeometryView.Reset();
        m_GeometryCapacity = 0;
        m_FrameConstants.Reset();
        m_OutBuffer.Reset();
        m_OutView.Reset();
        m_OutCapacity = 0;
        m_Chunks.clear();
        m_PaletteBuffer.Reset();
        m_PaletteView.Reset();
        m_PaletteCapacity = 0;
        m_PaletteVideoBuffer.Reset();
        m_PaletteVideoView.Reset();
        m_PaletteVideoUnordered.Reset();
        m_PaletteVideoCapacity = 0;
        m_IsPaletteCopied = false;
        m_Skin.Release();
        m_IsSkinBroken = false;
        m_TableBuffer.Reset();
        m_TableView.Reset();
        m_TableCapacity = 0;
        m_MapBuffer.Reset();
        m_MapView.Reset();
        m_MapCapacity = 0;
        m_JobBuffer.Reset();
        m_JobView.Reset();
        m_JobCapacity = 0;
        m_BoxBuffer.Reset();
        m_BoxView.Reset();
        m_BoxCapacity = 0;
        m_CullJobBuffer.Reset();
        m_CullJobView.Reset();
        m_CullJobCapacity = 0;
        m_Maps.clear();
        m_MapData.clear();
        m_MapContents.clear();
        m_IsMapDataDirty = false;
        m_FrameList = GhostJobList{};
        m_IsFrameReady = false;
    }

    auto GhostInstancing::UploadFrame(ID3D11DeviceContext* context, ID3D11Device* device, const GhostPaletteUpload& upload, std::span<const FakePalette> palettes,
        std::span<const GhostSkinSource> skins) -> bool
    {
        const bool isSkinned{ !upload.SkinJobs.empty() };
        // GR9b G2: about once every two seconds, the build on the GPU checked with the nodes of the frame.
        constexpr std::uint32_t k_SkinCheckFrames{ 120 };
        if (isSkinned && m_SkinCheckFrames++ % k_SkinCheckFrames == 0 && m_Warnings.size() < k_MaxInstanceNotes)
        {
            m_Warnings.push_back(GhostInstancing::CheckSkin(upload, palettes, skins));
        }
        const auto tableBytes{ static_cast<std::uint32_t>(upload.Entries.size() * sizeof(GhostPaletteEntry)) };
        bool isNew{ false };
        bool isDone{ FitRawBuffer(device, upload.SourceBytes, k_MinPaletteBufferBytes, m_PaletteCapacity, m_PaletteBuffer, m_PaletteView, isNew)
            && FitRawBuffer(device, tableBytes, k_MinTableBufferBytes, m_TableCapacity, m_TableBuffer, m_TableView, isNew) };

        // The palettes go straight into the mapped buffer (write-combined memory: written once in order, never read), no vector in between.
        double mapMilliseconds{ 0.0 };
        if (isDone && upload.SourceBytes > 0)
        {
            const auto mapStart{ std::chrono::steady_clock::now() };
            D3D11_MAPPED_SUBRESOURCE mapped{};
            isDone = SUCCEEDED(context->Map(m_PaletteBuffer.Get(), 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped)) && mapped.pData != nullptr;
            if (isDone)
            {
                const auto copyStart{ std::chrono::steady_clock::now() };
                GhostInstancing::WritePalettes(upload, palettes, std::span<std::uint8_t>{ static_cast<std::uint8_t*>(mapped.pData), upload.SourceBytes }, skins);
                const auto copyEnd{ std::chrono::steady_clock::now() };
                context->Unmap(m_PaletteBuffer.Get(), 0);
                const auto unmapEnd{ std::chrono::steady_clock::now() };
                m_Counts.UploadCopyMilliseconds += std::chrono::duration<double, std::milli>(copyEnd - copyStart).count();
                mapMilliseconds = std::chrono::duration<double, std::milli>((copyStart - mapStart) + (unmapEnd - copyEnd)).count();
            }
        }

        // GR9b F: the copy of the palettes to video memory, between the two stamps of the preparation (with it off, the stamps measure nothing between them). GR9b G: the
        // palettes built on the GPU are written there, so with them the copy is made whatever the setting says.
        m_IsPaletteCopied = false;
        if (isDone && m_GpuMeter != nullptr) m_GpuMeter->MarkPrepareBegin(context);
        if (isDone && (m_IsCopyingPalettes || isSkinned) && upload.TotalBytes > 0)
        {
            if (this->FitVideoPalettes(device, upload.TotalBytes))
            {
                if (upload.RawBytes > 0)
                {
                    const D3D11_BOX box{ .left = 0, .top = 0, .front = 0, .right = upload.RawBytes, .bottom = 1, .back = 1 };
                    context->CopySubresourceRegion(m_PaletteVideoBuffer.Get(), 0, 0, 0, 0, m_PaletteBuffer.Get(), 0, &box);
                }
                m_IsPaletteCopied = true;
            }
            else if (m_Warnings.size() < k_MaxInstanceNotes)
            {
                m_Warnings.push_back("the buffer of the palettes in video memory could not be made, the rows read the palettes from the memory of the CPU");
            }
        }
        if (isDone && m_GpuMeter != nullptr) m_GpuMeter->MarkPaletteCopied(context);

        // GR9b G: the palettes of the members built from nodes, from the source into the buffer the rows read. A failure leaves the frame on the CPU and the build off.
        if (isDone && isSkinned)
        {
            isDone = m_IsPaletteCopied && m_Skin.Run(device, context, m_PaletteView.Get(), m_PaletteVideoUnordered.Get(), static_cast<std::uint32_t>(upload.SkinJobs.size()),
                upload.SkinThreads, upload.SkinJobsOffset, upload.SkinGroupsOffset);
            if (isDone && m_GpuMeter != nullptr) m_GpuMeter->MarkSkinned(context);
            if (!isDone)
            {
                m_IsSkinBroken = true;
                if (m_Warnings.size() < k_MaxInstanceNotes)
                {
                    const std::string reason{ m_IsPaletteCopied ? m_Skin.GetReason() : std::string{ "the palettes were not copied to video memory" } };
                    m_Warnings.push_back(std::format("the palettes of the ghosts could not be built from their nodes on the GPU, they are built on the CPU until the device changes: {}",
                        reason));
                }
            }
        }

        if (isDone)
        {
            const auto tableStart{ std::chrono::steady_clock::now() };
            isDone = WriteDynamic(context, m_TableBuffer.Get(), upload.Entries.data(), tableBytes);
            mapMilliseconds += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - tableStart).count();
        }
        m_Counts.UploadMapMilliseconds += mapMilliseconds;
        if (!isDone && m_Warnings.size() < k_MaxInstanceNotes) m_Warnings.push_back("the palettes of the frame could not be uploaded, the rows of the frame are built on the CPU");
        return isDone;
    }

    auto GhostInstancing::FitVideoPalettes(ID3D11Device* device, std::uint32_t bytes) -> bool
    {
        if (m_PaletteVideoBuffer != nullptr && m_PaletteVideoUnordered != nullptr && bytes <= m_PaletteVideoCapacity) return true;

        m_PaletteVideoBuffer.Reset();
        m_PaletteVideoView.Reset();
        m_PaletteVideoUnordered.Reset();
        m_PaletteVideoCapacity = 0;
        const std::uint32_t wanted{ std::bit_ceil((std::max)(bytes, k_MinPaletteBufferBytes)) };
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = wanted;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_UNORDERED_ACCESS;
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
        viewDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        viewDesc.ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX;
        viewDesc.BufferEx.NumElements = wanted / sizeof(std::uint32_t);
        viewDesc.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        D3D11_UNORDERED_ACCESS_VIEW_DESC unorderedDesc{};
        unorderedDesc.Format = DXGI_FORMAT_R32_TYPELESS;
        unorderedDesc.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        unorderedDesc.Buffer.NumElements = wanted / sizeof(std::uint32_t);
        unorderedDesc.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        const bool isMade{ device != nullptr && SUCCEEDED(device->CreateBuffer(&desc, nullptr, m_PaletteVideoBuffer.GetAddressOf()))
            && SUCCEEDED(device->CreateShaderResourceView(m_PaletteVideoBuffer.Get(), &viewDesc, m_PaletteVideoView.GetAddressOf()))
            && SUCCEEDED(device->CreateUnorderedAccessView(m_PaletteVideoBuffer.Get(), &unorderedDesc, m_PaletteVideoUnordered.GetAddressOf())) };
        if (!isMade)
        {
            m_PaletteVideoBuffer.Reset();
            m_PaletteVideoView.Reset();
            m_PaletteVideoUnordered.Reset();
            return false;
        }

        m_PaletteVideoCapacity = wanted;
        return true;
    }

    auto GhostInstancing::UploadJobs(ID3D11DeviceContext* context, ID3D11Device* device) -> bool
    {
        const auto jobBytes{ static_cast<std::uint32_t>(m_FrameList.Jobs.size() * sizeof(GhostRowJob)) };
        bool isNewJobs{ false };
        bool isNewMaps{ false };
        if (!FitRawBuffer(device, jobBytes, k_MinJobBufferBytes, m_JobCapacity, m_JobBuffer, m_JobView, isNewJobs)
            || !FitRawBuffer(device, static_cast<std::uint32_t>(m_MapData.size()), k_MinMapBufferBytes, m_MapCapacity, m_MapBuffer, m_MapView, isNewMaps)
            || !WriteDynamic(context, m_JobBuffer.Get(), m_FrameList.Jobs.data(), jobBytes))
        {
            return false;
        }

        // The data of the maps goes again only when it changed (or the buffer is a new one).
        if (m_IsMapDataDirty || isNewMaps)
        {
            if (!WriteDynamic(context, m_MapBuffer.Get(), m_MapData.data(), m_MapData.size())) return false;

            m_IsMapDataDirty = false;
            ++m_Counts.MapUploads;
        }
        return true;
    }

    auto GhostInstancing::EnsureOutput(ID3D11Device* device, std::uint64_t bytes) -> bool
    {
        if (m_OutBuffer != nullptr && bytes <= m_OutCapacity) return true;

        constexpr std::uint64_t k_ChunkBytes{ static_cast<std::uint64_t>(k_FrameChunkFloat4s) * k_Float4Bytes };
        const std::uint64_t wanted{ bytes <= k_ChunkBytes ? std::bit_ceil((std::max)(bytes, k_MinOutputBytes)) : (bytes + k_ChunkBytes - 1) / k_ChunkBytes * k_ChunkBytes };
        m_OutBuffer.Reset();
        m_OutView.Reset();
        m_OutCapacity = 0;

        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = static_cast<UINT>(wanted);
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        view.Buffer.NumElements = desc.ByteWidth / sizeof(std::uint32_t);
        view.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        if (FAILED(device->CreateBuffer(&desc, nullptr, m_OutBuffer.GetAddressOf())) || FAILED(device->CreateUnorderedAccessView(m_OutBuffer.Get(), &view, m_OutView.GetAddressOf())))
        {
            m_OutBuffer.Reset();
            m_OutView.Reset();
            return false;
        }

        m_OutCapacity = desc.ByteWidth;
        return true;
    }

    auto GhostInstancing::EnsureChunk(ID3D11Device* device, std::size_t index) -> bool
    {
        if (m_Chunks.size() <= index) m_Chunks.resize(index + 1);
        if (m_Chunks[index] != nullptr) return true;

        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = k_FrameChunkFloat4s * k_Float4Bytes;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        return SUCCEEDED(device->CreateBuffer(&desc, nullptr, m_Chunks[index].GetAddressOf())) && m_Chunks[index] != nullptr;
    }

    auto GhostInstancing::RunRows(ID3D11DeviceContext* context, ID3D11Device* device, std::span<ID3D11ShaderResourceView* const> views, std::uint32_t jobs, std::uint32_t threads,
        std::span<const std::uint32_t> chunkFloat4s) -> bool
    {
        const bool isCulled{ views.size() == k_RowShaderViewsCulled };
        if (jobs == 0 || threads == 0 || chunkFloat4s.empty() || (views.size() != k_RowShaderViews && !isCulled)) return false;

        // The variant that reads the slots of the culling is made the first time it is wanted (the other is the one of always).
        if (isCulled && m_CullRowShader == nullptr)
        {
            const std::array<D3D_SHADER_MACRO, 2> macros{ D3D_SHADER_MACRO{ "CULLED", "1" }, D3D_SHADER_MACRO{ nullptr, nullptr } };
            ComPtr<ID3DBlob> code{};
            if (FAILED(D3DCompile(k_RowShaderSource, std::strlen(k_RowShaderSource), nullptr, macros.data(), nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code.GetAddressOf(), nullptr)) || code == nullptr
                || FAILED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_CullRowShader.GetAddressOf())))
            {
                m_CullRowShader.Reset();
                return false;
            }
        }

        const std::uint64_t outFloat4s{ static_cast<std::uint64_t>(chunkFloat4s.size() - 1) * k_FrameChunkFloat4s + chunkFloat4s.back() };
        if (!this->EnsureOutput(device, outFloat4s * k_Float4Bytes)) return false;
        for (std::size_t chunk{ 0 }; chunk < chunkFloat4s.size(); ++chunk)
        {
            if (!this->EnsureChunk(device, chunk)) return false;
        }

        const std::uint32_t groups{ (threads + k_RowShaderThreads - 1) / k_RowShaderThreads };
        const std::uint32_t groupsX{ (std::min)(groups, k_MaxDispatchGroups) };
        const GhostFrameConstants constants{ .Jobs = jobs, .Threads = threads, .GroupsX = groupsX };
        context->UpdateSubresource(m_FrameConstants.Get(), 0, nullptr, &constants, 0, 0);

        // The compute state of the engine goes back after the dispatch (once for the frame).
        ComPtr<ID3D11ComputeShader> savedShader{};
        context->CSGetShader(savedShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> savedConstants{};
        context->CSGetConstantBuffers(0, 1, savedConstants.GetAddressOf());
        std::array<ID3D11ShaderResourceView*, k_RowShaderViewsCulled> savedViews{};
        const auto viewCount{ static_cast<UINT>(views.size()) };
        context->CSGetShaderResources(0, viewCount, savedViews.data());
        ComPtr<ID3D11UnorderedAccessView> savedUnordered{};
        context->CSGetUnorderedAccessViews(0, 1, savedUnordered.GetAddressOf());

        ID3D11Buffer* frameConstants{ m_FrameConstants.Get() };
        ID3D11UnorderedAccessView* unordered{ m_OutView.Get() };
        context->CSSetShader(isCulled ? m_CullRowShader.Get() : m_RowShader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &frameConstants);
        context->CSSetShaderResources(0, viewCount, views.data());
        context->CSSetUnorderedAccessViews(0, 1, &unordered, nullptr);
        context->Dispatch(groupsX, (groups + groupsX - 1) / groupsX, 1);

        // The output buffer is not bound for writing when it is copied.
        ID3D11UnorderedAccessView* noUnordered{ nullptr };
        const UINT keepCount{ 0xFFFFFFFFu };
        context->CSSetUnorderedAccessViews(0, 1, &noUnordered, nullptr);
        ID3D11UnorderedAccessView* restoredUnordered{ savedUnordered.Get() };
        context->CSSetUnorderedAccessViews(0, 1, &restoredUnordered, &keepCount);
        context->CSSetShaderResources(0, viewCount, savedViews.data());
        for (ID3D11ShaderResourceView* view : savedViews)
        {
            if (view != nullptr) view->Release();
        }
        ID3D11Buffer* restoredConstants{ savedConstants.Get() };
        context->CSSetConstantBuffers(0, 1, &restoredConstants);
        context->CSSetShader(savedShader.Get(), nullptr, 0);

        for (std::size_t chunk{ 0 }; chunk < chunkFloat4s.size(); ++chunk)
        {
            const auto left{ static_cast<UINT>(chunk * k_FrameChunkFloat4s * k_Float4Bytes) };
            const D3D11_BOX box{ .left = left, .top = 0, .front = 0, .right = left + chunkFloat4s[chunk] * k_Float4Bytes, .bottom = 1, .back = 1 };
            context->CopySubresourceRegion(m_Chunks[chunk].Get(), 0, 0, 0, 0, m_OutBuffer.Get(), 0, &box);
        }
        ++m_Counts.Dispatches;
        return true;
    }

    auto GhostInstancing::FindMap(const GhostMapKey& key, std::span<const std::uint8_t> constants, std::span<const std::uint8_t> lead) -> GhostMapEntry*
    {
        const auto found{ m_Maps.find(key) };
        if (found == m_Maps.end())
        {
            ++m_Counts.MapMissReasons[static_cast<std::size_t>(GhostMapMiss::NewKey)];
            return nullptr;
        }

        // A few rows of the map each draw, every row once every k_MapFullCheckFrames frames (a full check that fails after the samples passed is counted).
        GhostMapEntry& entry{ found->second };
        GhostMapCheck check{ GhostInstancing::CheckMap(entry, constants, lead, false) };
        if (check.Miss == GhostMapMiss::None && entry.LastFullFrame + k_MapFullCheckFrames <= m_FrameSerial)
        {
            ++m_Counts.MapFullChecks;
            check = GhostInstancing::CheckMap(entry, constants, lead, true);
            if (check.Miss != GhostMapMiss::None) ++m_Counts.MapSamplesMissed;
            else entry.LastFullFrame = m_FrameSerial;
        }

        if (check.Miss != GhostMapMiss::None)
        {
            ++m_Counts.MapMissReasons[static_cast<std::size_t>(check.Miss)];
            if (check.Miss == GhostMapMiss::FixedRowChanged) ++m_Counts.FixedChanges[check.WasZero ? 0 : (check.IsZero ? 1 : 2)];
            return nullptr;
        }

        ++m_Counts.MapHits;
        return &entry;
    }

    auto GhostInstancing::NoteGeometry(const GhostMapKey& key, std::uint32_t drawIndex) -> void
    {
        const std::uint64_t slot{ (static_cast<std::uint64_t>(key.DefinitionTag) << 32) | drawIndex };
        std::uint64_t hash{ 1469598103934665603ull };
        for (const std::uint64_t value : { slot, static_cast<std::uint64_t>(key.StartIndex), static_cast<std::uint64_t>(key.IndexCount),
            static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.BaseVertex)), static_cast<std::uint64_t>(key.Shader) })
        {
            hash ^= value;
            hash *= 1099511628211ull;
        }

        if (m_SeenGeometries.insert(hash).second) ++m_SeenIndexes[slot];
    }

    auto GhostInstancing::MakeMap(const GhostMapKey& key, std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::uint32_t step) -> GhostMapEntry*
    {
        ++m_Counts.MapMisses;
        if (m_Maps.size() >= k_MaxMaps && !m_Maps.contains(key)) return nullptr;

        const auto rows{ static_cast<std::uint32_t>(constants.size() / k_PaletteRowBytes) };
        const std::vector<std::uint8_t> data{ GhostInstancing::BuildDrawData(constants, match, step) };
        // The same data and rows share one place in the maps (and so one job in a frame).
        std::string content{ reinterpret_cast<const char*>(data.data()), data.size() };
        content.append(reinterpret_cast<const char*>(&rows), sizeof(rows));

        std::uint32_t offset{ 0 };
        const auto known{ m_MapContents.find(content) };
        if (known != m_MapContents.end()) offset = known->second;
        else
        {
            const std::size_t at{ AlignUp(m_MapData.size(), k_Float4Bytes) };
            if (at + data.size() > k_MaxMapBytes)
            {
                if (!m_IsMapWarned)
                {
                    m_IsMapWarned = true;
                    m_Warnings.push_back("the maps of the draws do not fit, the rows of the draws that have none are built on the CPU until they start again");
                }
                return nullptr;
            }

            m_MapData.resize(at, 0);
            m_MapData.insert(m_MapData.end(), data.begin(), data.end());
            m_MapData.resize(AlignUp(m_MapData.size(), k_Float4Bytes), 0);
            m_MapContents.emplace(std::move(content), static_cast<std::uint32_t>(at));
            m_IsMapDataDirty = true;
            offset = static_cast<std::uint32_t>(at);
        }

        GhostMapEntry entry{};
        entry.Match = match;
        entry.Constants.assign(constants.begin(), constants.end());
        entry.Samples = GhostInstancing::PickSampleRows(match);
        entry.LastFullFrame = m_FrameSerial;
        entry.Offset = offset;
        entry.Rows = rows;
        entry.Step = step;
        entry.FixedOffset = GhostInstancing::GetFixedOffset(rows);
        return &(m_Maps.insert_or_assign(key, std::move(entry)).first->second);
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
        // The key is the geometry of the draw, not its index in the render of this first object (another first object can emit other draws or in another order).
        GhostMapKey mapKey{ .DefinitionTag = m_Tag, .StartIndex = startIndex, .IndexCount = indexCount, .BaseVertex = baseVertex,
            .Bytes = static_cast<std::uint32_t>(constants->size()), .Shader = reinterpret_cast<std::uintptr_t>(shader.Get()) };
        if (isWanted)
        {
            // The draws of this group with the same geometry, size and shader are numbered in the order they come.
            const auto sameDraw{ std::ranges::find_if(m_Occurrences, [&mapKey](const auto& seen) { return seen.first == mapKey; }) };
            if (sameDraw == m_Occurrences.end()) m_Occurrences.emplace_back(mapKey, 1u);
            else mapKey.Occurrence = sameDraw->second++;
            this->NoteGeometry(mapKey, drawIndex);
        }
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

        // The rows come from the jobs of the frame (built by one dispatch before the passes) when every batch of the draw has one. Otherwise on the CPU, as before GR5.
        if (isGpuReady && mapEntry == nullptr)
        {
            mapEntry = this->MakeMap(mapKey, *constants, match, step);
            if (mapEntry != nullptr) mapEntry->DrawIndex = drawIndex;
        }
        if (mapEntry != nullptr) mapEntry->LastFrame = m_FrameSerial;
        // The box the jobs of the frame were made for (the one the entry had when the frame was prepared, it can be found only after this draw).
        const std::uint32_t jobBox{ mapEntry != nullptr ? this->GetJobBox(*mapEntry, m_Level) : k_NoPartBox };
        bool isServed{ isGpuReady && mapEntry != nullptr };
        for (std::size_t batchFirst{ 0 }; isServed && batchFirst < m_Members.size(); batchFirst += batch)
        {
            isServed = GhostInstancing::FindJob(m_FrameList, m_Members[batchFirst].TableIndex, mapEntry->Offset, jobBox) != nullptr;
        }

        if (isServed) ++m_Counts.ServedDraws;
        else if (isWanted) ++m_Counts.Fallbacks[static_cast<std::size_t>(isGpuReady ? InstanceFallback::NoFrameJob : InstanceFallback::NoGpuBuild)];

        if (!isServed && m_Ring == nullptr)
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
            ID3D11Buffer* ring{ nullptr };
            UINT first{ 0 };

            if (isServed)
            {
                // The window of the batch is already built in its chunk.
                const GhostJobPlace* place{ GhostInstancing::FindJob(m_FrameList, m_Members[drawn].TableIndex, mapEntry->Offset, jobBox) };
                ring = m_Chunks[place->Chunk].Get();
                first = place->First;
            }
            else
            {
                // The window of a batch is 4096 float4 from a multiple of 16: when it would pass the end of the ring, the ring starts again with a discard.
                ring = m_Ring.Get();
                D3D11_MAP mapType{ D3D11_MAP_WRITE_NO_OVERWRITE };
                if (m_RingNext + k_InstancePaletteFloat4s > ringFloat4s)
                {
                    mapType = D3D11_MAP_WRITE_DISCARD;
                    m_RingNext = 0;
                }

                D3D11_MAPPED_SUBRESOURCE mapped{};
                if (FAILED(context->Map(ring, 0, mapType, 0, &mapped)) || mapped.pData == nullptr)
                {
                    m_IsEmitting = false;
                    if (drawn == 0) return this->Fail(InstanceFallback::NoRingBuffer, "Map of the ring buffer failed");
                    break;
                }

                std::uint8_t* base{ static_cast<std::uint8_t*>(mapped.pData) + static_cast<std::size_t>(m_RingNext) * k_Float4Bytes };
                for (std::uint32_t index{ 0 }; index < count; ++index)
                {
                    const InstanceMember& member{ m_Members[drawn + index] };
                    const std::span<std::uint8_t> out{ base + static_cast<std::size_t>(index) * step * k_Float4Bytes, constants->size() };
                    const std::vector<std::uint8_t>* palette{ drawn + index == 0 ? nullptr : this->GetMemberPalette(member) };
                    if (palette == nullptr)
                    {
                        std::memcpy(out.data(), constants->data(), constants->size());
                        continue;
                    }

                    m_Counts.LeadRows += GhostInstancing::BuildMemberRows(*constants, match, *palette, out);
                }
                context->Unmap(ring, 0);
                first = m_RingNext;
            }

            UINT window{ k_InstancePaletteFloat4s };
            context1->VSSetConstantBuffers1(k_PaletteSlot, 1, &ring, &first, &window);
            context->VSSetShader(variant.Shader, nullptr, 0);
            // A job with a box is drawn with the arguments the culling wrote (the instances are the visible members). If the geometry of the draw is not the one they were written
            // with (rare) the CPU writes them again first.
            const GhostJobPlace* place{ isServed && jobBox != k_NoPartBox ? GhostInstancing::FindJob(m_FrameList, m_Members[drawn].TableIndex, mapEntry->Offset, jobBox) : nullptr };
            if (m_IsCullRan && place != nullptr && place->Job < m_FrameList.Geometry.size() && m_Cull.GetArgs() != nullptr)
            {
                const GhostCullGeometry now{ lodDraw ? GhostCullGeometry{ .IndexCount = lodDraw->Count, .StartIndex = 0, .BaseVertex = baseVertex, .IsKnown = 1 }
                    : GhostCullGeometry{ .IndexCount = indexCount, .StartIndex = startIndex, .BaseVertex = baseVertex, .IsKnown = 1 } };
                if (!(now == m_FrameList.Geometry[place->Job]))
                {
                    m_Cull.PatchArgs(context, place->Job, now);
                    m_FrameList.Geometry[place->Job] = now;
                    ++m_CullStats.PatchedBatches;
                }
                ++m_CullStats.IndirectBatches;
                ID3D11Buffer* args{ m_Cull.GetArgs() };
                const UINT argsAt{ place->Job * 20u };
                if (lodDraw) GhostLod::DrawWith(context, *lodDraw, [&](UINT) { context->DrawIndexedInstancedIndirect(args, argsAt); });
                else context->DrawIndexedInstancedIndirect(args, argsAt);
            }
            else if (lodDraw)
            {
                GhostLod::DrawWith(context, *lodDraw, [&](UINT lodCount) { context->DrawIndexedInstanced(lodCount, count, 0, baseVertex, 0); });
            }
            else
            {
                context->DrawIndexedInstanced(indexCount, count, startIndex, baseVertex, 0);
            }

            if (!isServed)
            {
                const std::uint32_t used{ count * step };
                m_RingNext += (used + k_ConstantAlignmentFloat4s - 1) / k_ConstantAlignmentFloat4s * k_ConstantAlignmentFloat4s;
            }
            ++m_Counts.Batches;
            m_Counts.InstancesDrawn += count;
            drawn += count;
        }
        m_IsEmitting = false;

        // The engine's shader and palette binding go back for its next draw.
        context->VSSetShader(shader.Get(), nullptr, 0);
        ID3D11Buffer* engineBuffer{ bound.Get() };
        context->VSSetConstantBuffers(k_PaletteSlot, 1, &engineBuffer);
        if (m_IsCountingParts && drawn > 0) this->CountPart(context, shader.Get(), indexCount, startIndex, baseVertex, lodDraw, drawn, match.Rows);
        if (m_IsDumpingVertices && drawn > 0) this->DumpPart(context, shader.Get(), indexCount, startIndex, baseVertex, drawn);
        const GhostBoxDraw boxDraw{ .DefinitionTag = m_Tag, .StartIndex = startIndex, .IndexCount = indexCount, .BaseVertex = baseVertex, .Pass = m_Pass,
            .Members = m_Members, .RowBytes = static_cast<std::uint32_t>(constants->size()) };
        // The box of the part of a draw of the frame is looked for once per map (its first draw). The jobs of the next frames are per box.
        if (m_IsCulling && mapEntry != nullptr && !mapEntry->IsBoxResolved && drawn > 0)
        {
            mapEntry->PartBox = m_Boxes.GetBoxOffset(context, boxDraw);
            mapEntry->IsBoxResolved = true;
        }
        // The geometry this draw had at this level: what the culling writes the arguments of the next frames with.
        if (m_IsCulling && mapEntry != nullptr && drawn > 0 && m_Level < mapEntry->Geometry.size())
        {
            mapEntry->Geometry[m_Level] = lodDraw ? GhostCullGeometry{ .IndexCount = lodDraw->Count, .StartIndex = 0, .BaseVertex = baseVertex, .IsKnown = 1 }
                : GhostCullGeometry{ .IndexCount = indexCount, .StartIndex = startIndex, .BaseVertex = baseVertex, .IsKnown = 1 };
        }
        if (m_Boxes.IsActive() && drawn > 0)
        {
            // The rows of the draw of an object of the group: the first object's constants, the others built from their palette as the instanced draw does.
            m_Boxes.OnDraw(context, boxDraw, [&](std::size_t member, std::span<std::uint8_t> rows)
                {
                    const std::vector<std::uint8_t>* palette{ member == 0 ? nullptr : this->GetMemberPalette(m_Members[member]) };
                    if (palette == nullptr) std::memcpy(rows.data(), constants->data(), (std::min)(rows.size(), constants->size()));
                    else GhostInstancing::BuildMemberRows(*constants, match, *palette, rows);
                });
        }
        ++m_Counts.InstancedDraws;
        return true;
    }
}
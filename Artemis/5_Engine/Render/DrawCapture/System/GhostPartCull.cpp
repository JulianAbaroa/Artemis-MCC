module;

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#pragma comment(lib, "d3dcompiler.lib")

module Engine.Render.DrawCapture.System;
import :GhostPartCull;

import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Microsoft::WRL::ComPtr;

    using Engine::Base::Memory::Type::GameCamera::GameCamera;
    using Engine::Render::DrawCapture::Type::GhostCullConstants;
    using Engine::Render::DrawCapture::Type::GhostCullCounts;
    using Engine::Render::DrawCapture::Type::GhostCullGeometry;
    using Engine::Render::DrawCapture::Type::GhostCullJob;
    using Engine::Render::DrawCapture::Type::GhostCullVerdict;
    using Engine::Render::DrawCapture::Type::GhostCullView;
    using Engine::Render::DrawCapture::Type::GhostOcclusionGrid;
    using Engine::Render::DrawCapture::Type::GhostPartBox;
    using Engine::Render::DrawCapture::Type::GhostRowJob;

    using Engine::Render::DrawCapture::Type::k_CullFrustumGuard;
    using Engine::Render::DrawCapture::Type::k_CullJobBytes;
    using Engine::Render::DrawCapture::Type::k_CullMargin;
    using Engine::Render::DrawCapture::Type::k_CullMatrixBytes;
    using Engine::Render::DrawCapture::Type::k_CullMaxPyramidAge;
    using Engine::Render::DrawCapture::Type::k_CullNearGuard;
    using Engine::Render::DrawCapture::Type::k_CullRecordBytes;
    using Engine::Render::DrawCapture::Type::k_CullShaderViews;
    using Engine::Render::DrawCapture::Type::k_GhostOcclusionTile;
    using Engine::Render::DrawCapture::Type::k_NoPartBox;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;

    // The most matrices of a box the shader reads.
    constexpr std::size_t k_MaxBoxMatrices{ 256 };

    // The threads of a group, the most groups along one side of a dispatch and the least the visibility holds (bytes).
    constexpr std::uint32_t k_Threads{ 128 };
    constexpr std::uint32_t k_MaxGroups{ 65535 };
    constexpr std::uint32_t k_MinVisibilityBytes{ 4096 };
    // The arguments of an indirect draw of one job (5 values) and the least the buffer of them holds.
    constexpr std::uint32_t k_ArgsBytes{ 20 };
    constexpr std::uint32_t k_MinArgsBytes{ 4096 };
    // The threads of a group of the dispatch of the jobs (one group per job): a job of n members has each thread go over n / k_CompactThreads of them.
    constexpr std::uint32_t k_CompactThreads{ 128 };
    static_assert(std::has_single_bit(k_CompactThreads));

    // The compute shader of the culling: one thread per member of each job. It finds its job by binary search over where the members of each job start (the jobs of the
    // culling, t5, are GhostCullJob of 16 bytes in the same order as the jobs of the rows, t3, GhostRowJob of 32 bytes) and reads the box of the part (t4), the rows of
    // the member the way the shader of the rows does (the palettes t0, the table t1 and the maps t2) and the pyramid (t6, Load(x, y, level)). The test is the one of
    // GhostPartCull::TestMember: the margin, guards and tile size come in as macros from the same constants. Verdicts: 0 visible, 1 no box, 2 out of view, 3 behind the
    // depth. It writes 1 or 0 for each member (u0) and adds up the verdicts (u1: tested, no box, out of view, behind the depth, visible) with one add per group.
    constexpr const char* k_ShaderSource{ R"(
cbuffer Cull : register(b0)
{
    uint g_Threads;
    uint g_Jobs;
    uint g_GroupsX;
    uint g_UseHiZ;
    float4 g_CurPos;
    float4 g_CurRight;
    float4 g_CurUp;
    float4 g_CurForward;
    float4 g_CurProj;
    float4 g_CapPos;
    float4 g_CapRight;
    float4 g_CapUp;
    float4 g_CapForward;
    float4 g_CapProj;
    float4 g_CapDepth;
    uint4 g_Tiles;
};

ByteAddressBuffer g_Palettes : register(t0);
ByteAddressBuffer g_Table : register(t1);
ByteAddressBuffer g_Maps : register(t2);
ByteAddressBuffer g_JobTable : register(t3);
ByteAddressBuffer g_Boxes : register(t4);
ByteAddressBuffer g_CullJobs : register(t5);
Texture2D<float> g_Pyramid : register(t6);
RWByteAddressBuffer g_Visible : register(u0);
RWByteAddressBuffer g_Counts : register(u1);
groupshared uint s_Counts[5];

bool LoadMatrix(uint index, uint rows, uint firstTable, uint member, uint mapOffset, uint fixedOffset, out float4 r0, out float4 r1, out float4 r2)
{
    r0 = 0;
    r1 = 0;
    r2 = 0;
    if (index >= rows) return false;

    uint source = g_Maps.Load(mapOffset + index * 4);
    if (source != 0xFFFFFFFF)
    {
        uint2 entry = g_Table.Load2((firstTable + member) * 8);
        if (source + 48 <= entry.y)
        {
            uint at = entry.x + source;
            r0 = asfloat(g_Palettes.Load4(at));
            r1 = asfloat(g_Palettes.Load4(at + 16));
            r2 = asfloat(g_Palettes.Load4(at + 32));
            return true;
        }
    }

    uint fixedAt = mapOffset + fixedOffset + index * 48;
    r0 = asfloat(g_Maps.Load4(fixedAt));
    r1 = asfloat(g_Maps.Load4(fixedAt + 16));
    r2 = asfloat(g_Maps.Load4(fixedAt + 32));
    return true;
}

float3 Corner(float3 low, float3 high, uint corner)
{
    return float3((corner & 1) != 0 ? high.x : low.x, (corner & 2) != 0 ? high.y : low.y, (corner & 4) != 0 ? high.z : low.z);
}

float3 ToView(float3 point3, float4 position, float4 right, float4 up, float4 forward)
{
    float3 offset = point3 - position.xyz;
    return float3(dot(offset, right.xyz), dot(offset, up.xyz), dot(offset, forward.xyz));
}

uint TestMember(uint boxOffset, uint rows, uint firstTable, uint member, uint mapOffset, uint fixedOffset)
{
    if (boxOffset == 0xFFFFFFFF) return 1;

    uint2 record = g_Boxes.Load2(boxOffset);
    float3 low = float3(3.0e38f, 3.0e38f, 3.0e38f);
    float3 high = float3(-3.0e38f, -3.0e38f, -3.0e38f);
    for (uint matrixIndex = 0; matrixIndex < record.y; ++matrixIndex)
    {
        uint4 head = g_Boxes.Load4(record.x + matrixIndex * CULL_MATRIX_BYTES);
        uint4 tail = g_Boxes.Load4(record.x + matrixIndex * CULL_MATRIX_BYTES + 16);
        float3 boxLow = asfloat(head.yzw);
        float3 boxHigh = asfloat(tail.xyz);
        float4 r0;
        float4 r1;
        float4 r2;
        if (!LoadMatrix(head.x, rows, firstTable, member, mapOffset, fixedOffset, r0, r1, r2)) return 1;

        [unroll]
        for (uint corner = 0; corner < 8; ++corner)
        {
            float3 c = Corner(boxLow, boxHigh, corner);
            float3 p = float3(dot(r0.xyz, c) + r0.w, dot(r1.xyz, c) + r1.w, dot(r2.xyz, c) + r2.w);
            low = min(low, p);
            high = max(high, p);
        }
    }

    low -= CULL_MARGIN;
    high += CULL_MARGIN;
    if (!isfinite(low.x + low.y + low.z + high.x + high.y + high.z)) return 1;

    // The view of the frame: a box behind the camera is out, one with a corner near the plane of the camera is visible, the rest by its rectangle on the screen.
    uint behind = 0;
    bool isNear = false;
    float minX = 3.0e38f;
    float maxX = -3.0e38f;
    float minY = 3.0e38f;
    float maxY = -3.0e38f;
    [unroll]
    for (uint current = 0; current < 8; ++current)
    {
        float3 v = ToView(Corner(low, high, current), g_CurPos, g_CurRight, g_CurUp, g_CurForward);
        if (v.z <= 0.0f) ++behind;
        if (v.z <= CULL_NEAR_GUARD) isNear = true;
        else
        {
            float x = g_CurProj.x * v.x / v.z - g_CurProj.z;
            float y = g_CurProj.y * v.y / v.z - g_CurProj.w;
            minX = min(minX, x);
            maxX = max(maxX, x);
            minY = min(minY, y);
            maxY = max(maxY, y);
        }
    }
    if (behind == 8) return 2;
    if (isNear) return 0;
    if (maxX < -1.0f - CULL_FRUSTUM_GUARD || minX > 1.0f + CULL_FRUSTUM_GUARD || maxY < -1.0f - CULL_FRUSTUM_GUARD || minY > 1.0f + CULL_FRUSTUM_GUARD) return 2;
    if (g_UseHiZ == 0) return 0;

    // The depth of the frame before, with the camera of that frame: the farthest depth of the tiles under the rectangle of the box against its nearest corner.
    float nearest = 3.0e38f;
    float lowX = 3.0e38f;
    float highX = -3.0e38f;
    float lowY = 3.0e38f;
    float highY = -3.0e38f;
    for (uint captured = 0; captured < 8; ++captured)
    {
        float3 v = ToView(Corner(low, high, captured), g_CapPos, g_CapRight, g_CapUp, g_CapForward);
        if (v.z <= CULL_NEAR_GUARD) return 0;

        nearest = min(nearest, v.z);
        float x = g_CapProj.x * v.x / v.z - g_CapProj.z;
        float y = g_CapProj.y * v.y / v.z - g_CapProj.w;
        float tileX = (x * 0.5f + 0.5f) * g_CapDepth.z / CULL_TILE;
        float tileY = (0.5f - y * 0.5f) * g_CapDepth.w / CULL_TILE;
        lowX = min(lowX, tileX);
        highX = max(highX, tileX);
        lowY = min(lowY, tileY);
        highY = max(highY, tileY);
    }

    int width = (int)g_Tiles.x;
    int height = (int)g_Tiles.y;
    int firstX = (int)floor(clamp(lowX, -1.0e6f, 1.0e6f)) - 1;
    int lastX = (int)floor(clamp(highX, -1.0e6f, 1.0e6f)) + 1;
    int firstY = (int)floor(clamp(lowY, -1.0e6f, 1.0e6f)) - 1;
    int lastY = (int)floor(clamp(highY, -1.0e6f, 1.0e6f)) + 1;
    if (lastX < 0 || lastY < 0 || firstX >= width || firstY >= height) return 0;

    uint x0 = (uint)max(firstX, 0);
    uint y0 = (uint)max(firstY, 0);
    uint x1 = (uint)min(lastX, width - 1);
    uint y1 = (uint)min(lastY, height - 1);
    uint level = 0;
    while (level + 1 < g_Tiles.z && (((x1 >> level) - (x0 >> level)) > 1 || ((y1 >> level) - (y0 >> level)) > 1)) ++level;

    float farthest = 3.0e38f;
    for (uint y = y0 >> level; y <= (y1 >> level); ++y)
    {
        for (uint x = x0 >> level; x <= (x1 >> level); ++x) farthest = min(farthest, g_Pyramid.Load(int3(x, y, level)));
    }

    float depth = (g_CapDepth.x * -nearest + g_CapDepth.y) / nearest;
    return depth < farthest ? 3 : 0;
}

[numthreads(128, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    if (index < 5) s_Counts[index] = 0;
    GroupMemoryBarrierWithGroupSync();

    uint id = (group.y * g_GroupsX + group.x) * 128 + index;
    if (id < g_Threads)
    {
        uint low = 0;
        uint high = g_Jobs - 1;
        while (low < high)
        {
            uint middle = (low + high + 1) >> 1;
            if (g_CullJobs.Load(middle * CULL_JOB_BYTES) <= id) low = middle;
            else high = middle - 1;
        }

        uint2 cull = g_CullJobs.Load2(low * CULL_JOB_BYTES);
        uint4 tail = g_JobTable.Load4(low * 32 + 16);
        uint rows = g_JobTable.Load(low * 32 + 12);
        uint verdict = TestMember(cull.y, rows, tail.y, id - cull.x, tail.z, tail.w);
        g_Visible.Store(id * 4, verdict < 2 ? 1 : 0);

        uint previous;
        InterlockedAdd(s_Counts[0], 1, previous);
        if (verdict < 2) InterlockedAdd(s_Counts[4], 1, previous);
        if (verdict == 1) InterlockedAdd(s_Counts[1], 1, previous);
        if (verdict == 2) InterlockedAdd(s_Counts[2], 1, previous);
        if (verdict == 3) InterlockedAdd(s_Counts[3], 1, previous);
    }
    GroupMemoryBarrierWithGroupSync();

    if (index < 5 && s_Counts[index] != 0)
    {
        uint previous;
        g_Counts.InterlockedAdd(index * 4, s_Counts[index], previous);
    }
}
)" };

    // The compute shader of the slots and the arguments: one group per job (k_CompactThreads threads, GR9b E, D454). Each thread takes a run of the members of the job
    // in order (the list of the verdicts, u0, one value per member from where the job starts, t0) and counts its visible ones, the group adds the counts up (a scan in
    // groupshared, the threads before it), and each thread numbers its visible members from what the threads before it have, so they are 0, 1, 2 in the order of the
    // members, and puts 0xFFFFFFFF on the others. The first thread writes the five values of the indirect draw of the job at 20 bytes for each (u1): the geometry of its
    // draw (t2, GhostCullGeometry), the visible members as the instances and 0. The members of a job are in t1 (GhostRowJob). The groups go along x up to g_Jobs.y,
    // then along y. The barriers are all outside of any branch or loop that depends on the data (cs_5_0 does not let one be inside).
    constexpr const char* k_CompactSource{ R"(
cbuffer Compact : register(b0)
{
    uint4 g_Jobs;
};

ByteAddressBuffer g_CullJobs : register(t0);
ByteAddressBuffer g_JobTable : register(t1);
ByteAddressBuffer g_Geometry : register(t2);
RWByteAddressBuffer g_Visible : register(u0);
RWByteAddressBuffer g_Args : register(u1);

groupshared uint s_Scan[COMPACT_THREADS * 2];

[numthreads(COMPACT_THREADS, 1, 1)]
void CSMain(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    uint job = group.y * g_Jobs.y + group.x;
    bool isJob = job < g_Jobs.x;
    uint start = isJob ? g_CullJobs.Load(job * 16) : 0;
    uint members = isJob ? g_JobTable.Load(job * 32 + 8) : 0;
    uint run = (members + COMPACT_THREADS - 1) / COMPACT_THREADS;
    uint first = min(index * run, members);
    uint last = min(first + run, members);

    uint count = 0;
    for (uint member = first; member < last; ++member)
    {
        if (g_Visible.Load((start + member) * 4) != 0) ++count;
    }

    // The counts added up (Hillis and Steele, two halves taken in turn): the sum of the threads up to and with this one.
    s_Scan[index] = count;
    GroupMemoryBarrierWithGroupSync();
    uint from = 0;
    [unroll]
    for (uint level = 0; level < COMPACT_LEVELS; ++level)
    {
        uint distance = 1u << level;
        uint sum = s_Scan[from + index];
        if (index >= distance) sum += s_Scan[from + index - distance];
        from = COMPACT_THREADS - from;
        s_Scan[from + index] = sum;
        GroupMemoryBarrierWithGroupSync();
    }

    uint slot = s_Scan[from + index] - count;
    uint visible = s_Scan[from + COMPACT_THREADS - 1];
    for (uint numbered = first; numbered < last; ++numbered)
    {
        uint at = (start + numbered) * 4;
        if (g_Visible.Load(at) != 0)
        {
            g_Visible.Store(at, slot);
            ++slot;
        }
        else g_Visible.Store(at, 0xFFFFFFFF);
    }

    if (isJob && index == 0)
    {
        uint4 geometry = g_Geometry.Load4(job * 16);
        uint args = job * 20;
        g_Args.Store(args, geometry.x);
        g_Args.Store(args + 4, visible);
        g_Args.Store(args + 8, geometry.y);
        g_Args.Store(args + 12, geometry.z);
        g_Args.Store(args + 16, 0);
    }
}
)" };

    // return: A float as the text of a literal of the shader.
    auto Literal(float value) -> std::string
    {
        return std::format("{:.9g}", value);
    }

    // return: A vector as a float4 (w 0).
    auto ToFloat4(const Common::Math::Type::Vec3& vector) -> std::array<float, 4>
    {
        return { vector.X, vector.Y, vector.Z, 0.0f };
    }

    auto Dot(const Common::Math::Type::Vec3& a, const Common::Math::Type::Vec3& b) -> float
    {
        return (a.X * b.X) + (a.Y * b.Y) + (a.Z * b.Z);
    }

    // A point seen from a camera: across, up and along the view.
    struct ViewPoint
    {
        float Across{ 0.0f };
        float Up{ 0.0f };
        float Depth{ 0.0f };
    };

    auto ToView(const std::array<float, 3>& point, const GameCamera& camera) -> ViewPoint
    {
        const Common::Math::Type::Vec3 offset{ .X = point[0] - camera.Position.X, .Y = point[1] - camera.Position.Y, .Z = point[2] - camera.Position.Z };
        return ViewPoint{ .Across = Dot(offset, camera.Right), .Up = Dot(offset, camera.Up), .Depth = Dot(offset, camera.Forward) };
    }

    auto Corner(const std::array<float, 3>& low, const std::array<float, 3>& high, std::size_t corner) -> std::array<float, 3>
    {
        return { (corner & 1) != 0 ? high[0] : low[0], (corner & 2) != 0 ? high[1] : low[1], (corner & 4) != 0 ? high[2] : low[2] };
    }

    auto ReadWord(std::span<const std::uint8_t> bytes, std::size_t at) -> std::uint32_t
    {
        std::uint32_t value{ 0 };
        if (at + sizeof(value) <= bytes.size()) std::memcpy(&value, bytes.data() + at, sizeof(value));
        return value;
    }

    auto ReadFloat(std::span<const std::uint8_t> bytes, std::size_t at) -> float
    {
        float value{ 0.0f };
        if (at + sizeof(value) <= bytes.size()) std::memcpy(&value, bytes.data() + at, sizeof(value));
        return value;
    }

    auto WriteWord(std::vector<std::uint8_t>& bytes, std::size_t at, std::uint32_t value) -> void
    {
        std::memcpy(bytes.data() + at, &value, sizeof(value));
    }

    auto WriteFloat(std::vector<std::uint8_t>& bytes, std::size_t at, float value) -> void
    {
        std::memcpy(bytes.data() + at, &value, sizeof(value));
    }
}

namespace Engine::Render::DrawCapture::System
{
    auto GhostPartCull::PackBox(std::vector<std::uint8_t>& table, const GhostPartBox& box) -> std::uint32_t
    {
        if (box.Matrices.empty() || box.Matrices.size() > k_MaxBoxMatrices) return k_NoPartBox;

        const std::size_t record{ (table.size() + k_CullRecordBytes - 1) / k_CullRecordBytes * k_CullRecordBytes };
        const std::size_t first{ record + k_CullRecordBytes };
        table.resize(first + box.Matrices.size() * k_CullMatrixBytes, 0);
        WriteWord(table, record, static_cast<std::uint32_t>(first));
        WriteWord(table, record + sizeof(std::uint32_t), static_cast<std::uint32_t>(box.Matrices.size()));
        for (std::size_t index{ 0 }; index < box.Matrices.size(); ++index)
        {
            const auto& matrix{ box.Matrices[index] };
            const std::size_t at{ first + index * k_CullMatrixBytes };
            WriteWord(table, at, matrix.Index);
            for (std::size_t axis{ 0 }; axis < 3; ++axis)
            {
                WriteFloat(table, at + (1 + axis) * sizeof(float), matrix.Min[axis]);
                WriteFloat(table, at + (4 + axis) * sizeof(float), matrix.Max[axis]);
            }
        }
        return static_cast<std::uint32_t>(record);
    }

    auto GhostPartCull::BuildCullJobs(std::span<const std::uint32_t> boxes, std::span<const GhostRowJob> jobs, std::vector<GhostCullJob>& out) -> std::uint32_t
    {
        out.clear();
        std::uint32_t members{ 0 };
        for (std::size_t index{ 0 }; index < jobs.size(); ++index)
        {
            out.push_back(GhostCullJob{ .VisibleStart = members, .PartBox = index < boxes.size() ? boxes[index] : k_NoPartBox });
            members += jobs[index].Members;
        }
        return members;
    }

    auto GhostPartCull::MakeView(const GameCamera& camera, const GhostHiZ& pyramid, std::uint32_t frame) -> GhostCullView
    {
        GhostCullView view{ .Current = camera };
        if (!pyramid.IsReady()) return view;

        const auto& info{ pyramid.GetInfo() };
        const bool isProjectable{ info.Camera.M00 > 0.0f && info.Camera.M11 > 0.0f && info.Camera.M32 > 0.0f && info.Viewport[2] > 0.0f && info.Viewport[3] > 0.0f };
        if (!isProjectable || frame < info.Frame || frame - info.Frame > k_CullMaxPyramidAge) return view;

        view.IsHiZ = true;
        view.Pyramid = info.Camera;
        view.Viewport = info.Viewport;
        view.TilesWidth = info.TilesWidth;
        view.TilesHeight = info.TilesHeight;
        view.Levels = info.Levels;
        return view;
    }

    auto GhostPartCull::MakeConstants(const GhostCullView& view, std::uint32_t threads, std::uint32_t jobs, std::uint32_t groupsX) -> GhostCullConstants
    {
        const auto projection = [](const GameCamera& camera) { return std::array<float, 4>{ camera.M00, camera.M11, camera.M20, camera.M21 }; };
        return GhostCullConstants{ .Threads = threads, .Jobs = jobs, .GroupsX = groupsX, .UseHiZ = view.IsHiZ ? 1u : 0u,
            .CurrentPosition = ToFloat4(view.Current.Position), .CurrentRight = ToFloat4(view.Current.Right), .CurrentUp = ToFloat4(view.Current.Up),
            .CurrentForward = ToFloat4(view.Current.Forward), .CurrentProjection = projection(view.Current),
            .PyramidPosition = ToFloat4(view.Pyramid.Position), .PyramidRight = ToFloat4(view.Pyramid.Right), .PyramidUp = ToFloat4(view.Pyramid.Up),
            .PyramidForward = ToFloat4(view.Pyramid.Forward), .PyramidProjection = projection(view.Pyramid),
            .PyramidDepth = { view.Pyramid.M22, view.Pyramid.M32, view.Viewport[2], view.Viewport[3] }, .Tiles = { view.TilesWidth, view.TilesHeight, view.Levels, 0 } };
    }

    auto GhostPartCull::TestMember(const GhostCullView& view, const GhostOcclusionGrid* grid, std::span<const std::uint8_t> table, std::uint32_t boxOffset,
        std::span<const std::uint8_t> rows) -> GhostCullVerdict
    {
        if (boxOffset == k_NoPartBox) return GhostCullVerdict::NoBox;

        const std::uint32_t first{ ReadWord(table, boxOffset) };
        const std::uint32_t count{ ReadWord(table, boxOffset + sizeof(std::uint32_t)) };
        std::array<float, 3> low{ 3.0e38f, 3.0e38f, 3.0e38f };
        std::array<float, 3> high{ -3.0e38f, -3.0e38f, -3.0e38f };
        for (std::uint32_t index{ 0 }; index < count; ++index)
        {
            const std::size_t at{ static_cast<std::size_t>(first) + static_cast<std::size_t>(index) * k_CullMatrixBytes };
            const std::size_t matrixAt{ static_cast<std::size_t>(ReadWord(table, at)) * k_PaletteRowBytes };
            if (matrixAt + k_PaletteRowBytes > rows.size()) return GhostCullVerdict::NoBox;

            std::array<float, 12> matrix{};
            std::memcpy(matrix.data(), rows.data() + matrixAt, k_PaletteRowBytes);
            const std::array<float, 3> boxLow{ ReadFloat(table, at + 4), ReadFloat(table, at + 8), ReadFloat(table, at + 12) };
            const std::array<float, 3> boxHigh{ ReadFloat(table, at + 16), ReadFloat(table, at + 20), ReadFloat(table, at + 24) };
            for (std::size_t corner{ 0 }; corner < 8; ++corner)
            {
                const std::array<float, 3> c{ Corner(boxLow, boxHigh, corner) };
                const std::array<float, 3> point{ (matrix[0] * c[0]) + (matrix[1] * c[1]) + (matrix[2] * c[2]) + matrix[3],
                    (matrix[4] * c[0]) + (matrix[5] * c[1]) + (matrix[6] * c[2]) + matrix[7], (matrix[8] * c[0]) + (matrix[9] * c[1]) + (matrix[10] * c[2]) + matrix[11] };
                for (std::size_t axis{ 0 }; axis < 3; ++axis)
                {
                    low[axis] = (std::min)(low[axis], point[axis]);
                    high[axis] = (std::max)(high[axis], point[axis]);
                }
            }
        }

        for (std::size_t axis{ 0 }; axis < 3; ++axis)
        {
            low[axis] -= k_CullMargin;
            high[axis] += k_CullMargin;
        }
        if (!std::isfinite(low[0] + low[1] + low[2] + high[0] + high[1] + high[2])) return GhostCullVerdict::NoBox;

        // The view of the frame.
        std::size_t behind{ 0 };
        bool isNear{ false };
        float minX{ 3.0e38f };
        float maxX{ -3.0e38f };
        float minY{ 3.0e38f };
        float maxY{ -3.0e38f };
        for (std::size_t corner{ 0 }; corner < 8; ++corner)
        {
            const ViewPoint v{ ToView(Corner(low, high, corner), view.Current) };
            if (v.Depth <= 0.0f) ++behind;
            if (v.Depth <= k_CullNearGuard)
            {
                isNear = true;
                continue;
            }

            const float x{ (view.Current.M00 * v.Across / v.Depth) - view.Current.M20 };
            const float y{ (view.Current.M11 * v.Up / v.Depth) - view.Current.M21 };
            minX = (std::min)(minX, x);
            maxX = (std::max)(maxX, x);
            minY = (std::min)(minY, y);
            maxY = (std::max)(maxY, y);
        }
        if (behind == 8) return GhostCullVerdict::OutOfView;
        if (isNear) return GhostCullVerdict::Visible;
        if (maxX < -1.0f - k_CullFrustumGuard || minX > 1.0f + k_CullFrustumGuard || maxY < -1.0f - k_CullFrustumGuard || minY > 1.0f + k_CullFrustumGuard)
        {
            return GhostCullVerdict::OutOfView;
        }
        if (!view.IsHiZ || grid == nullptr || grid->Levels.empty()) return GhostCullVerdict::Visible;

        // The depth of the frame before, with the camera of that frame.
        float nearest{ 3.0e38f };
        float lowX{ 3.0e38f };
        float highX{ -3.0e38f };
        float lowY{ 3.0e38f };
        float highY{ -3.0e38f };
        const auto tile = static_cast<float>(k_GhostOcclusionTile);
        for (std::size_t corner{ 0 }; corner < 8; ++corner)
        {
            const ViewPoint v{ ToView(Corner(low, high, corner), view.Pyramid) };
            if (v.Depth <= k_CullNearGuard) return GhostCullVerdict::Visible;

            nearest = (std::min)(nearest, v.Depth);
            const float x{ (view.Pyramid.M00 * v.Across / v.Depth) - view.Pyramid.M20 };
            const float y{ (view.Pyramid.M11 * v.Up / v.Depth) - view.Pyramid.M21 };
            const float tileX{ (x * 0.5f + 0.5f) * view.Viewport[2] / tile };
            const float tileY{ (0.5f - y * 0.5f) * view.Viewport[3] / tile };
            lowX = (std::min)(lowX, tileX);
            highX = (std::max)(highX, tileX);
            lowY = (std::min)(lowY, tileY);
            highY = (std::max)(highY, tileY);
        }

        const auto width{ static_cast<int>(view.TilesWidth) };
        const auto height{ static_cast<int>(view.TilesHeight) };
        const auto toTile = [](float value) { return static_cast<int>(std::floor(std::clamp(value, -1.0e6f, 1.0e6f))); };
        const int firstX{ toTile(lowX) - 1 };
        const int lastX{ toTile(highX) + 1 };
        const int firstY{ toTile(lowY) - 1 };
        const int lastY{ toTile(highY) + 1 };
        if (lastX < 0 || lastY < 0 || firstX >= width || firstY >= height) return GhostCullVerdict::Visible;

        const auto x0{ static_cast<std::uint32_t>((std::max)(firstX, 0)) };
        const auto y0{ static_cast<std::uint32_t>((std::max)(firstY, 0)) };
        const auto x1{ static_cast<std::uint32_t>((std::min)(lastX, width - 1)) };
        const auto y1{ static_cast<std::uint32_t>((std::min)(lastY, height - 1)) };
        const std::size_t level{ GhostOcclusion::ChooseLevel(x0, y0, x1, y1, view.Levels) };
        float farthest{ 3.0e38f };
        for (std::uint32_t y{ y0 >> level }; y <= (y1 >> level); ++y)
        {
            for (std::uint32_t x{ x0 >> level }; x <= (x1 >> level); ++x) farthest = (std::min)(farthest, grid->Levels[level][static_cast<std::size_t>(y) * grid->Widths[level] + x]);
        }

        return GhostOcclusion::ToGameDepth(view.Pyramid, nearest) < farthest ? GhostCullVerdict::BehindDepth : GhostCullVerdict::Visible;
    }

    auto GhostPartCull::GetVisibility() const -> ID3D11Buffer*
    {
        return m_Visibility.Get();
    }

    auto GhostPartCull::GetCounters() const -> ID3D11Buffer*
    {
        return m_Counters.Get();
    }

    auto GhostPartCull::Release() -> void
    {
        m_Shader.Reset();
        m_Constants.Reset();
        m_Visibility.Reset();
        m_VisibilityView.Reset();
        m_SlotsView.Reset();
        m_VisibilityCapacity = 0;
        m_Counters.Reset();
        m_CountersView.Reset();
        m_CompactShader.Reset();
        m_CompactConstants.Reset();
        m_Args.Reset();
        m_ArgsView.Reset();
        m_ArgsCapacity = 0;
        for (auto& slot : m_Staging) slot.Reset();
        m_StagingHead = 0;
        m_StagingCount = 0;
    }

    auto GhostPartCull::CreateResources(ID3D11Device* device) -> bool
    {
        if (m_Shader != nullptr && m_Constants != nullptr && m_CountersView != nullptr && m_CompactShader != nullptr) return true;

        const std::array<std::pair<std::string, std::string>, 6> values{ std::pair<std::string, std::string>{ "CULL_MARGIN", Literal(k_CullMargin) },
            { "CULL_NEAR_GUARD", Literal(k_CullNearGuard) }, { "CULL_FRUSTUM_GUARD", Literal(k_CullFrustumGuard) }, { "CULL_TILE", Literal(static_cast<float>(k_GhostOcclusionTile)) },
            { "CULL_MATRIX_BYTES", std::format("{}", k_CullMatrixBytes) }, { "CULL_JOB_BYTES", std::format("{}", k_CullJobBytes) } };
        std::array<D3D_SHADER_MACRO, 7> macros{};
        for (std::size_t index{ 0 }; index < values.size(); ++index) macros[index] = D3D_SHADER_MACRO{ .Name = values[index].first.c_str(), .Definition = values[index].second.c_str() };

        ComPtr<ID3DBlob> code{};
        ComPtr<ID3DBlob> errors{};
        if (FAILED(D3DCompile(k_ShaderSource, std::strlen(k_ShaderSource), nullptr, macros.data(), nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0,
            code.GetAddressOf(), errors.GetAddressOf())) || code == nullptr)
        {
            return false;
        }

        D3D11_BUFFER_DESC constants{};
        constants.ByteWidth = sizeof(GhostCullConstants);
        constants.Usage = D3D11_USAGE_DEFAULT;
        constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_BUFFER_DESC counters{};
        counters.ByteWidth = 32;
        counters.Usage = D3D11_USAGE_DEFAULT;
        counters.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        counters.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        D3D11_UNORDERED_ACCESS_VIEW_DESC counterView{};
        counterView.Format = DXGI_FORMAT_R32_TYPELESS;
        counterView.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        counterView.Buffer.NumElements = counters.ByteWidth / sizeof(std::uint32_t);
        counterView.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        const std::string compactThreads{ std::format("{}", k_CompactThreads) };
        const std::string compactLevels{ std::format("{}", std::countr_zero(k_CompactThreads)) };
        const std::array<D3D_SHADER_MACRO, 3> compactMacros{ D3D_SHADER_MACRO{ .Name = "COMPACT_THREADS", .Definition = compactThreads.c_str() },
            D3D_SHADER_MACRO{ .Name = "COMPACT_LEVELS", .Definition = compactLevels.c_str() }, D3D_SHADER_MACRO{} };
        ComPtr<ID3DBlob> compactCode{};
        D3D11_BUFFER_DESC compactConstants{};
        compactConstants.ByteWidth = 16;
        compactConstants.Usage = D3D11_USAGE_DEFAULT;
        compactConstants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
        D3D11_BUFFER_DESC staging{};
        staging.ByteWidth = counters.ByteWidth;
        staging.Usage = D3D11_USAGE_STAGING;
        staging.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        bool isMade{ SUCCEEDED(D3DCompile(k_CompactSource, std::strlen(k_CompactSource), nullptr, compactMacros.data(), nullptr, "CSMain", "cs_5_0", D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, compactCode.GetAddressOf(), errors.ReleaseAndGetAddressOf()))
            && compactCode != nullptr };
        isMade = isMade && SUCCEEDED(device->CreateComputeShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, m_Shader.GetAddressOf()))
            && SUCCEEDED(device->CreateComputeShader(compactCode->GetBufferPointer(), compactCode->GetBufferSize(), nullptr, m_CompactShader.GetAddressOf()))
            && SUCCEEDED(device->CreateBuffer(&constants, nullptr, m_Constants.GetAddressOf())) && SUCCEEDED(device->CreateBuffer(&compactConstants, nullptr, m_CompactConstants.GetAddressOf()))
            && SUCCEEDED(device->CreateBuffer(&counters, nullptr, m_Counters.GetAddressOf())) && SUCCEEDED(device->CreateUnorderedAccessView(m_Counters.Get(), &counterView, m_CountersView.GetAddressOf()));
        for (auto& slot : m_Staging) isMade = isMade && SUCCEEDED(device->CreateBuffer(&staging, nullptr, slot.ReleaseAndGetAddressOf()));
        if (!isMade)
        {
            this->Release();
            return false;
        }
        return true;
    }

    auto GhostPartCull::EnsureVisibility(ID3D11Device* device, std::uint32_t members) -> bool
    {
        const std::uint32_t bytes{ std::bit_ceil((std::max)(members * static_cast<std::uint32_t>(sizeof(std::uint32_t)), k_MinVisibilityBytes)) };
        if (m_Visibility != nullptr && bytes <= m_VisibilityCapacity) return true;

        m_Visibility.Reset();
        m_VisibilityView.Reset();
        m_SlotsView.Reset();
        m_VisibilityCapacity = 0;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = bytes;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS | D3D11_BIND_SHADER_RESOURCE;
        desc.MiscFlags = D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        view.Buffer.NumElements = bytes / sizeof(std::uint32_t);
        view.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        D3D11_SHADER_RESOURCE_VIEW_DESC slots{ .Format = DXGI_FORMAT_R32_TYPELESS, .ViewDimension = D3D11_SRV_DIMENSION_BUFFEREX };
        slots.BufferEx.NumElements = bytes / sizeof(std::uint32_t);
        slots.BufferEx.Flags = D3D11_BUFFEREX_SRV_FLAG_RAW;
        if (FAILED(device->CreateBuffer(&desc, nullptr, m_Visibility.GetAddressOf())) || FAILED(device->CreateUnorderedAccessView(m_Visibility.Get(), &view, m_VisibilityView.GetAddressOf()))
            || FAILED(device->CreateShaderResourceView(m_Visibility.Get(), &slots, m_SlotsView.GetAddressOf())))
        {
            m_Visibility.Reset();
            m_VisibilityView.Reset();
            m_SlotsView.Reset();
            return false;
        }

        m_VisibilityCapacity = bytes;
        return true;
    }

    auto GhostPartCull::EnsureArgs(ID3D11Device* device, std::uint32_t jobs) -> bool
    {
        const std::uint32_t bytes{ std::bit_ceil((std::max)(jobs * k_ArgsBytes, k_MinArgsBytes)) };
        if (m_Args != nullptr && bytes <= m_ArgsCapacity) return true;

        m_Args.Reset();
        m_ArgsView.Reset();
        m_ArgsCapacity = 0;
        D3D11_BUFFER_DESC desc{};
        desc.ByteWidth = bytes;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_UNORDERED_ACCESS;
        desc.MiscFlags = D3D11_RESOURCE_MISC_DRAWINDIRECT_ARGS | D3D11_RESOURCE_MISC_BUFFER_ALLOW_RAW_VIEWS;
        D3D11_UNORDERED_ACCESS_VIEW_DESC view{};
        view.Format = DXGI_FORMAT_R32_TYPELESS;
        view.ViewDimension = D3D11_UAV_DIMENSION_BUFFER;
        view.Buffer.NumElements = bytes / sizeof(std::uint32_t);
        view.Buffer.Flags = D3D11_BUFFER_UAV_FLAG_RAW;
        if (FAILED(device->CreateBuffer(&desc, nullptr, m_Args.GetAddressOf())) || FAILED(device->CreateUnorderedAccessView(m_Args.Get(), &view, m_ArgsView.GetAddressOf())))
        {
            m_Args.Reset();
            m_ArgsView.Reset();
            return false;
        }

        m_ArgsCapacity = bytes;
        return true;
    }

    auto GhostPartCull::GetSlotsView() const -> ID3D11ShaderResourceView*
    {
        return m_SlotsView.Get();
    }

    auto GhostPartCull::GetArgs() const -> ID3D11Buffer*
    {
        return m_Args.Get();
    }

    auto GhostPartCull::PatchArgs(ID3D11DeviceContext* context, std::uint32_t job, const GhostCullGeometry& geometry) -> void
    {
        if (m_Args == nullptr || context == nullptr) return;

        // The index count, then the start and the base vertex: the instances in between are the ones of the GPU.
        const UINT at{ job * k_ArgsBytes };
        const D3D11_BOX count{ .left = at, .top = 0, .front = 0, .right = at + 4, .bottom = 1, .back = 1 };
        context->UpdateSubresource(m_Args.Get(), 0, &count, &geometry.IndexCount, 0, 0);
        const std::array<std::uint32_t, 3> rest{ geometry.StartIndex, static_cast<std::uint32_t>(geometry.BaseVertex), 0 };
        const D3D11_BOX others{ .left = at + 8, .top = 0, .front = 0, .right = at + 20, .bottom = 1, .back = 1 };
        context->UpdateSubresource(m_Args.Get(), 0, &others, rest.data(), 0, 0);
    }

    auto GhostPartCull::OnFrame(ID3D11DeviceContext* context) -> void
    {
        while (m_StagingCount > 0 && context != nullptr)
        {
            ID3D11Buffer* staging{ m_Staging[m_StagingHead].Get() };
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const HRESULT result{ context->Map(staging, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &mapped) };
            if (result == DXGI_ERROR_WAS_STILL_DRAWING) return;

            if (SUCCEEDED(result) && mapped.pData != nullptr)
            {
                std::array<std::uint32_t, 5> values{};
                std::memcpy(values.data(), mapped.pData, sizeof(values));
                context->Unmap(staging, 0);
                m_Counts.Tested += values[0];
                m_Counts.NoBox += values[1];
                m_Counts.OutOfView += values[2];
                m_Counts.BehindDepth += values[3];
                m_Counts.Visible += values[4];
                ++m_Counts.Dispatches;
            }

            m_StagingHead = (m_StagingHead + 1) % m_Staging.size();
            --m_StagingCount;
        }
    }

    auto GhostPartCull::TakeCounts() -> GhostCullCounts
    {
        return std::exchange(m_Counts, GhostCullCounts{});
    }

    auto GhostPartCull::Run(ID3D11Device* device, ID3D11DeviceContext* context, std::span<ID3D11ShaderResourceView* const> views, ID3D11ShaderResourceView* geometry,
        std::uint32_t jobs, std::uint32_t threads, const GhostCullView& view, ID3D11Query* testedStamp) -> bool
    {
        if (device == nullptr || context == nullptr || geometry == nullptr || views.size() != k_CullShaderViews || jobs == 0 || threads == 0) return false;
        for (std::size_t index{ 0 }; index + 1 < views.size(); ++index)
        {
            if (views[index] == nullptr) return false;
        }
        if (view.IsHiZ && views.back() == nullptr) return false;
        if (!this->CreateResources(device) || !this->EnsureVisibility(device, threads) || !this->EnsureArgs(device, jobs)) return false;

        const std::uint32_t groups{ (threads + k_Threads - 1) / k_Threads };
        const std::uint32_t groupsX{ (std::min)(groups, k_MaxGroups) };
        const GhostCullConstants constants{ GhostPartCull::MakeConstants(view, threads, jobs, groupsX) };
        context->UpdateSubresource(m_Constants.Get(), 0, nullptr, &constants, 0, 0);
        const std::uint32_t compactGroupsX{ (std::min)(jobs, k_MaxGroups) };
        const std::array<std::uint32_t, 4> compactConstants{ jobs, compactGroupsX, 0, 0 };
        context->UpdateSubresource(m_CompactConstants.Get(), 0, nullptr, compactConstants.data(), 0, 0);
        const std::array<UINT, 4> zero{};
        context->ClearUnorderedAccessViewUint(m_CountersView.Get(), zero.data());

        // The compute state of the game goes back after the dispatches.
        ComPtr<ID3D11ComputeShader> savedShader{};
        context->CSGetShader(savedShader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Buffer> savedConstants{};
        context->CSGetConstantBuffers(0, 1, savedConstants.GetAddressOf());
        std::array<ID3D11ShaderResourceView*, k_CullShaderViews> savedViews{};
        context->CSGetShaderResources(0, k_CullShaderViews, savedViews.data());
        std::array<ID3D11UnorderedAccessView*, 2> savedUnordered{};
        context->CSGetUnorderedAccessViews(0, 2, savedUnordered.data());

        ID3D11Buffer* constantBuffer{ m_Constants.Get() };
        const std::array<ID3D11UnorderedAccessView*, 2> unordered{ m_VisibilityView.Get(), m_CountersView.Get() };
        const std::array<UINT, 2> keepCounts{ 0xFFFFFFFFu, 0xFFFFFFFFu };
        context->CSSetShader(m_Shader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &constantBuffer);
        context->CSSetShaderResources(0, k_CullShaderViews, views.data());
        context->CSSetUnorderedAccessViews(0, 2, unordered.data(), keepCounts.data());
        context->Dispatch(groupsX, (groups + groupsX - 1) / groupsX, 1);

        // The slots and the arguments: one group per job, from the verdicts just written. The timestamp between the two dispatches, when the meter gives one, splits
        // the time of the test from the one of the numbering.
        if (testedStamp != nullptr) context->End(testedStamp);
        const std::array<ID3D11UnorderedAccessView*, 2> noUnordered{};
        context->CSSetUnorderedAccessViews(0, 2, noUnordered.data(), nullptr);
        const std::array<ID3D11ShaderResourceView*, 3> compactViews{ views[5], views[3], geometry };
        ID3D11Buffer* compactBuffer{ m_CompactConstants.Get() };
        const std::array<ID3D11UnorderedAccessView*, 2> compactUnordered{ m_VisibilityView.Get(), m_ArgsView.Get() };
        context->CSSetShader(m_CompactShader.Get(), nullptr, 0);
        context->CSSetConstantBuffers(0, 1, &compactBuffer);
        context->CSSetShaderResources(0, static_cast<UINT>(compactViews.size()), compactViews.data());
        context->CSSetUnorderedAccessViews(0, 2, compactUnordered.data(), keepCounts.data());
        context->Dispatch(compactGroupsX, (jobs + compactGroupsX - 1) / compactGroupsX, 1);

        context->CSSetUnorderedAccessViews(0, 2, noUnordered.data(), nullptr);
        context->CSSetUnorderedAccessViews(0, 2, savedUnordered.data(), keepCounts.data());
        context->CSSetShaderResources(0, k_CullShaderViews, savedViews.data());
        ID3D11Buffer* restoredConstants{ savedConstants.Get() };
        context->CSSetConstantBuffers(0, 1, &restoredConstants);
        context->CSSetShader(savedShader.Get(), nullptr, 0);
        for (ID3D11ShaderResourceView* saved : savedViews)
        {
            if (saved != nullptr) saved->Release();
        }
        for (ID3D11UnorderedAccessView* saved : savedUnordered)
        {
            if (saved != nullptr) saved->Release();
        }

        // The counters go to the ring to be read a few frames later, without waiting. With every copy waiting these are lost (counted).
        if (m_StagingCount == m_Staging.size()) ++m_Counts.Skipped;
        else
        {
            context->CopyResource(m_Staging[(m_StagingHead + m_StagingCount) % m_Staging.size()].Get(), m_Counters.Get());
            ++m_StagingCount;
        }
        return true;
    }
}
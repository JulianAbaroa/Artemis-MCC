module;

#include <d3d11_1.h>
#include <wrl/client.h>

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
    using Engine::Render::DrawCapture::Type::BoundBuffer;
    using Engine::Render::DrawCapture::Type::BoundStage;
    using Engine::Render::DrawCapture::Type::DrawSnapshot;
    using Engine::Render::DrawCapture::Type::GhostGroupAction;
    using Engine::Render::DrawCapture::Type::GhostFramePlan;
    using Engine::Render::DrawCapture::Type::GhostPlanDifferences;
    using Engine::Render::DrawCapture::Type::GhostPlanGroup;
    using Engine::Render::DrawCapture::Type::GhostPlanSlot;
    using Engine::Render::DrawCapture::Type::ColorWatchBuffer;
    using Engine::Render::DrawCapture::Type::ColorWatchCounts;
    using Engine::Render::DrawCapture::Type::ColorWatchObject;
    using Engine::Render::DrawCapture::Type::ColorWatchExample;
    using Engine::Render::DrawCapture::Type::ColorWatchMode;
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceGroupKey;
    using Engine::Render::DrawCapture::Type::InstanceGroupKeyHash;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::InstanceMember;
    using Engine::Render::DrawCapture::Type::InstanceMode;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::InstanceVariant;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_ConstantAlignmentFloat4s;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_InstancePaletteFloat4s;
    using Engine::Render::DrawCapture::Type::k_ChangeColorTolerance;
    using Engine::Render::DrawCapture::Type::k_MaxColorWatchExamples;
    using Engine::Render::DrawCapture::Type::k_NoTeam;
    using Engine::Render::DrawCapture::Type::k_TeamColors;
    using Engine::Render::DrawCapture::Type::k_MaxCompareDraws;
    using Engine::Render::DrawCapture::Type::k_MaxDiagnosedRanges;
    using Engine::Render::DrawCapture::Type::k_MaxDiagnosedRows;
    using Engine::Render::DrawCapture::Type::k_MaxSnapshotWindow;
    using Engine::Render::DrawCapture::Type::k_SnapshotConstantSlots;
    using Engine::Render::DrawCapture::Type::k_SnapshotInputSlots;
    using Engine::Render::DrawCapture::Type::k_SnapshotViewSlots;
    using Engine::Render::DrawCapture::Type::k_InstanceRingBytes;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
    using Engine::Render::DrawCapture::Type::k_ShaderBytecodeMaxBytes;

    // The open group of this thread.
    thread_local Engine::Render::DrawCapture::System::GhostInstancing* t_Active{ nullptr };

    // The instance that watches the team color on this thread.
    thread_local Engine::Render::DrawCapture::System::GhostInstancing* t_Watch{ nullptr };

    // While the mod creates a variant on this thread, the creation is not kept as a shader of the game.
    thread_local bool t_IsOwnCreation{ false };

    std::atomic<bool> s_IsShaderHooked{ false };

    // The most notes kept while nobody takes them.
    constexpr std::size_t k_MaxInstanceNotes{ 256 };

    // The largest constant buffer whose writes are kept.
    constexpr std::uint32_t k_MaxCapturedBytes{ 65536 };

    constexpr std::uint32_t k_Float4Bytes{ 16 };

    // The floats of the translation in a row of the palette (the fourth column of a float3x4).
    constexpr std::array<std::size_t, 3> k_TranslationFloats{ 3, 7, 11 };

    constexpr std::size_t k_PaletteRowFloats{ k_PaletteRowBytes / sizeof(float) };

    // The floats of the start of a palette written when its rows are not found (its header and the first rows).
    constexpr std::size_t k_DumpPaletteFloats{ 54 };

    // The rotation of a row read by rows, in the order of a float3x4, and the same elements read by columns (a float4x3).
    constexpr std::array<std::size_t, 9> k_RowRotation{ 0, 1, 2, 4, 5, 6, 8, 9, 10 };
    constexpr std::array<std::size_t, 9> k_ColumnRotation{ 0, 3, 6, 1, 4, 7, 2, 5, 8 };
    constexpr std::array<std::size_t, 3> k_ColumnTranslation{ 9, 10, 11 };

    auto ReadFloat(std::span<const std::uint8_t> bytes, std::size_t offset) -> float
    {
        float value{ 0.0f };
        if (offset + sizeof(float) <= bytes.size()) std::memcpy(&value, bytes.data() + offset, sizeof(float));
        return value;
    }

    auto AppendFloats(std::string& text, std::span<const std::uint8_t> bytes, std::size_t offset, std::size_t count) -> void
    {
        for (std::size_t index{ 0 }; index < count && offset + (index + 1) * sizeof(float) <= bytes.size(); ++index)
        {
            text += std::format("{}{:.5g}", index == 0 ? "" : " ", ReadFloat(bytes, offset + index * sizeof(float)));
        }
    }

    // The floats of the header of a palette (before its first matrix).
    constexpr std::size_t k_HeaderFloats{ k_PaletteMatricesOffset / sizeof(float) };

    // How far two floats of a row may be and still count as the same.
    constexpr float k_RowTolerance{ 1.0e-3f };

    // The most notes of the diagnosis of a group, the draws of a Compare whose rows of cb12 are written, and the draws of a Compare whose buffers are compared.
    constexpr std::uint32_t k_MaxDiagNotes{ 2 };
    constexpr std::uint32_t k_MaxCompareRowNotes{ 3 };
    constexpr std::uint32_t k_MaxCompareBufferNotes{ 12 };

    // The most differing buffers written for one draw, and the rows of each.
    constexpr std::size_t k_MaxDifferingBuffers{ 12 };
    constexpr std::size_t k_MaxDifferingQuads{ 2 };

    // The floats and the words of a row of 16 bytes (a float4), as the log shows it.
    auto QuadText(std::span<const std::uint8_t> bytes, std::size_t row) -> std::string
    {
        std::string text{};
        AppendFloats(text, bytes, row * k_Float4Bytes, 4);
        text += " | ";
        for (std::size_t word{ 0 }; word < 4; ++word)
        {
            std::uint32_t value{ 0 };
            if ((row * k_Float4Bytes + (word + 1) * sizeof(value)) <= bytes.size()) std::memcpy(&value, bytes.data() + row * k_Float4Bytes + word * sizeof(value), sizeof(value));
            text += std::format("{}{:x}", word == 0 ? "" : " ", value);
        }
        return text;
    }

    auto DescribeBinding(const BoundBuffer& buffer) -> std::string
    {
        switch (buffer.Stage)
        {
        case BoundStage::Vertex: return std::format("VS cb{}", buffer.Slot);
        case BoundStage::Pixel: return std::format("PS cb{}", buffer.Slot);
        default: return std::format("IA vb{}", buffer.Slot);
        }
    }

    auto FindBinding(const DrawSnapshot& snapshot, BoundStage stage, std::uint8_t slot) -> const BoundBuffer*
    {
        const auto found{ std::ranges::find_if(snapshot.Buffers, [&](const BoundBuffer& buffer) { return buffer.Stage == stage && buffer.Slot == slot; }) };
        return found != snapshot.Buffers.end() ? &*found : nullptr;
    }

    auto RowText(std::span<const std::uint8_t> bytes, std::size_t row) -> std::string
    {
        std::string text{};
        AppendFloats(text, bytes, row * k_PaletteRowBytes, k_PaletteRowFloats);
        return text;
    }

    auto IsRowFound(const PaletteRowMatch& match, std::size_t row) -> bool
    {
        return row < match.Offsets.size() && match.Offsets[row] != k_NoPaletteRow;
    }

    // return: Whether two rows are the same (floats within the tolerance).
    auto AreRowsClose(std::span<const std::uint8_t> first, std::span<const std::uint8_t> second, std::size_t row) -> bool
    {
        if (std::memcmp(first.data() + row * k_PaletteRowBytes, second.data() + row * k_PaletteRowBytes, k_PaletteRowBytes) == 0) return true;
        for (std::size_t element{ 0 }; element < k_PaletteRowFloats; ++element)
        {
            const float difference{ std::fabs(ReadFloat(first, row * k_PaletteRowBytes + element * sizeof(float)) - ReadFloat(second, row * k_PaletteRowBytes + element * sizeof(float))) };
            if (!(difference <= k_RowTolerance)) return false;
        }
        return true;
    }

    // return: The largest distance of R * transpose(R) to the identity, R the rotation of the row (0 for a rotation).
    auto RotationError(std::span<const std::uint8_t> bytes, std::size_t row) -> float
    {
        std::array<float, 9> rotation{};
        for (std::size_t element{ 0 }; element < rotation.size(); ++element) rotation[element] = ReadFloat(bytes, row * k_PaletteRowBytes + k_RowRotation[element] * sizeof(float));

        float worst{ 0.0f };
        for (std::size_t first{ 0 }; first < 3; ++first)
        {
            for (std::size_t second{ 0 }; second < 3; ++second)
            {
                float dot{ 0.0f };
                for (std::size_t axis{ 0 }; axis < 3; ++axis) dot += rotation[first * 3 + axis] * rotation[second * 3 + axis];
                const float error{ std::fabs(dot - (first == second ? 1.0f : 0.0f)) };
                if (!std::isfinite(error)) return std::numeric_limits<float>::infinity();
                worst = (std::max)(worst, error);
            }
        }
        return worst;
    }

    // return: The first offset (steps of 4 bytes) where the row of the constants is in the palette, or "none".
    auto FindAnywhere(std::span<const std::uint8_t> palette, std::span<const std::uint8_t> constants, std::size_t row) -> std::string
    {
        for (std::size_t offset{ 0 }; offset + k_PaletteRowBytes <= palette.size(); offset += sizeof(float))
        {
            if (std::memcmp(palette.data() + offset, constants.data() + row * k_PaletteRowBytes, k_PaletteRowBytes) == 0) return std::format("{}", offset);
        }
        return "none";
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
        GhostInstancing::WatchMapped(resource, mapType, result, data);
        GhostInstancing* self{ t_Active };
        if (self == nullptr || self->m_IsEmitting || resource == nullptr || data == nullptr || FAILED(result)) return;
        // A group that keeps every buffer also keeps the writes of a ring (the memory of a no-overwrite map holds what was written before).
        if (mapType != D3D11_MAP_WRITE_DISCARD && !(self->m_IsCaptureAll && mapType == D3D11_MAP_WRITE_NO_OVERWRITE)) return;

        D3D11_RESOURCE_DIMENSION dimension{ D3D11_RESOURCE_DIMENSION_UNKNOWN };
        resource->GetType(&dimension);
        if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) return;

        D3D11_BUFFER_DESC desc{};
        static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
        const UINT kept{ static_cast<UINT>(self->m_IsCaptureAll ? (D3D11_BIND_CONSTANT_BUFFER | D3D11_BIND_VERTEX_BUFFER) : D3D11_BIND_CONSTANT_BUFFER) };
        if ((desc.BindFlags & kept) == 0 || desc.ByteWidth == 0 || desc.ByteWidth > k_MaxCapturedBytes) return;

        Engine::Render::DrawCapture::Type::InstanceCapture& slot{ self->AcquireCapture(resource) };
        slot.Data = data;
        slot.Size = desc.ByteWidth;
    }

    auto GhostInstancing::WatchMapped(ID3D11Resource* resource, D3D11_MAP mapType, HRESULT result, void* data) -> void
    {
        GhostInstancing* self{ t_Watch };
        if (self == nullptr || resource == nullptr || data == nullptr || FAILED(result)) return;
        if (mapType != D3D11_MAP_WRITE_DISCARD && mapType != D3D11_MAP_WRITE_NO_OVERWRITE && mapType != D3D11_MAP_WRITE) return;

        const auto found{ self->m_WatchBuffers.find(resource) };
        if (found == self->m_WatchBuffers.end()) return;

        found->second.Pending = data;
        found->second.LastWrite = ++self->m_WriteCount;
    }

    auto GhostInstancing::WatchUnmapped(ID3D11Resource* resource) -> void
    {
        GhostInstancing* self{ t_Watch };
        if (self == nullptr || resource == nullptr) return;

        const auto found{ self->m_WatchBuffers.find(resource) };
        if (found == self->m_WatchBuffers.end() || found->second.Pending == nullptr) return;

        try
        {
            const auto* source{ static_cast<const std::uint8_t*>(found->second.Pending) };
            found->second.Bytes.assign(source, source + found->second.Size);
        }
        catch (...)
        {
            found->second.Bytes.clear();
        }
        found->second.Pending = nullptr;
    }

    auto GhostInstancing::WatchUpdated(ID3D11Resource* resource, const D3D11_BOX* box, const void* data) -> void
    {
        GhostInstancing* self{ t_Watch };
        if (self == nullptr || resource == nullptr || data == nullptr) return;

        const auto found{ self->m_WatchBuffers.find(resource) };
        if (found == self->m_WatchBuffers.end()) return;

        try
        {
            ColorWatchBuffer& buffer{ found->second };
            const auto* source{ static_cast<const std::uint8_t*>(data) };
            if (box == nullptr) buffer.Bytes.assign(source, source + buffer.Size);
            else if (box->right > box->left && box->right <= buffer.Bytes.size()) std::memcpy(buffer.Bytes.data() + box->left, source, box->right - box->left);
            else return;

            buffer.LastWrite = ++self->m_WriteCount;
        }
        catch (...)
        {
        }
    }

    auto GhostInstancing::WatchDraw(ID3D11DeviceContext* context) -> void
    {
        GhostInstancing* self{ t_Watch };
        if (self == nullptr || !self->m_IsWatchOpen || context == nullptr) return;

        try
        {
            self->CheckColor(context);
        }
        catch (...)
        {
        }
    }

    auto GhostInstancing::SetWatching(bool isWatching) -> void
    {
        t_Watch = isWatching ? this : nullptr;
        if (!isWatching) m_IsWatchOpen = false;
    }

    auto GhostInstancing::WatchBegin(std::uint32_t slot, std::uint8_t team, ColorWatchMode mode, bool isColorPass) -> void
    {
        m_IsWatchOpen = t_Watch == this;
        if (!m_IsWatchOpen) return;

        m_WatchObject = ColorWatchObject{ .Slot = slot, .Team = team, .Mode = mode, .IsColorPass = isColorPass, .BeginWrites = m_WriteCount };
    }

    auto GhostInstancing::WatchEnd() -> void
    {
        if (!m_IsWatchOpen) return;

        m_IsWatchOpen = false;
        const ColorWatchObject& object{ m_WatchObject };
        ++m_WatchCounts.Objects;
        const auto team{ std::ranges::find(k_TeamColors, object.Team, &Engine::Render::DrawCapture::Type::TeamColor::Team) };
        if (team == k_TeamColors.end()) ++m_WatchCounts.Unmeasured;
        else if (!object.IsEvaluated)
        {
            if (object.IsWithoutBytes) ++m_WatchCounts.NoBytes;
            else ++m_WatchCounts.NoBuffer;
        }
        else
        {
            ++m_WatchCounts.Evaluated;
            const bool isSkipped{ m_WatchPrevious && object.FirstWrite <= m_WatchPreviousEnd };
            const bool isDuring{ object.FirstWrite > object.BeginWrites };
            if (isSkipped) ++m_WatchCounts.NoWrite;
            if (isDuring) ++m_WatchCounts.WrittenDuring;
            if (!object.IsMatching)
            {
                ++m_WatchCounts.Wrong;
                if (object.IsOtherTeam) ++m_WatchCounts.WrongOtherTeam;
                if (isSkipped) ++m_WatchCounts.WrongNoWrite;
                if (m_WatchCounts.Examples.size() < k_MaxColorWatchExamples)
                {
                    m_WatchCounts.Examples.push_back(ColorWatchExample{ .Slot = object.Slot, .Mode = object.Mode, .IsColorPass = object.IsColorPass, .Team = object.Team,
                        .Rows = object.FirstRows, .PreviousSlot = m_WatchPrevious ? m_WatchPrevious->Slot : 0u, .PreviousTeam = m_WatchPrevious ? m_WatchPrevious->Team : k_NoTeam,
                        .IsWrittenDuringDraw = isDuring, .IsWrittenSincePrevious = !isSkipped });
                }
            }
        }

        m_WatchPrevious = object;
        m_WatchPreviousEnd = m_WriteCount;
    }

    auto GhostInstancing::TakeWatch() -> ColorWatchCounts
    {
        m_WatchCounts.Buffers = static_cast<std::uint32_t>(m_WatchBuffers.size());
        return std::exchange(m_WatchCounts, ColorWatchCounts{});
    }

    auto GhostInstancing::CheckColor(ID3D11DeviceContext* context) -> void
    {
        ComPtr<ID3D11DeviceContext1> context1{};
        if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()))) || context1 == nullptr) return;

        ComPtr<ID3D11Buffer> bound{};
        UINT first{ 0 };
        UINT count{ 0 };
        context1->PSGetConstantBuffers1(0, 1, bound.GetAddressOf(), &first, &count);
        if (bound == nullptr) return;

        const void* key{ static_cast<ID3D11Resource*>(bound.Get()) };
        auto found{ m_WatchBuffers.find(key) };
        if (found == m_WatchBuffers.end())
        {
            D3D11_BUFFER_DESC desc{};
            bound->GetDesc(&desc);
            if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0 || desc.ByteWidth == 0 || desc.ByteWidth > k_MaxCapturedBytes) return;

            found = m_WatchBuffers.try_emplace(key, ColorWatchBuffer{ .Size = desc.ByteWidth }).first;
        }

        // Only a window of 64 bytes (the team color: two rows of a float4) is the color of the object.
        const std::size_t offset{ static_cast<std::size_t>(first) * k_Float4Bytes };
        const std::size_t window{ count != 0 ? static_cast<std::size_t>(count) * k_Float4Bytes : found->second.Size };
        if (window != 4 * k_Float4Bytes) return;

        const std::vector<std::uint8_t>& bytes{ found->second.Bytes };
        ColorWatchObject& object{ m_WatchObject };
        if (bytes.size() < offset + window)
        {
            object.IsWithoutBytes = true;
            return;
        }

        std::array<float, 6> rows{};
        for (std::size_t row{ 0 }; row < 2; ++row) std::memcpy(rows.data() + row * 3, bytes.data() + offset + row * k_Float4Bytes, 3 * sizeof(float));

        const auto isTeam = [&rows](const Engine::Render::DrawCapture::Type::TeamColor& known) -> bool
        {
            for (std::size_t index{ 0 }; index < rows.size(); ++index)
            {
                if (std::abs(known.Rgb[index % 3] - rows[index]) > k_ChangeColorTolerance) return false;
            }
            return true;
        };
        const auto team{ std::ranges::find(k_TeamColors, object.Team, &Engine::Render::DrawCapture::Type::TeamColor::Team) };
        if (team == k_TeamColors.end()) return;

        const bool isMatching{ isTeam(*team) };
        const bool isOther{ std::ranges::any_of(k_TeamColors, [&](const auto& known) { return known.Team != object.Team && isTeam(known); }) };
        if (!object.IsEvaluated)
        {
            object.FirstWrite = found->second.LastWrite;
            object.FirstRows = rows;
        }
        object.IsEvaluated = true;
        object.IsMatching = object.IsMatching || isMatching;
        object.IsOtherTeam = object.IsOtherTeam || isOther;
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

    auto GhostInstancing::OnUpdate(ID3D11Resource* resource, const D3D11_BOX* box, const void* data) -> void
    {
        GhostInstancing::WatchUpdated(resource, box, data);
        GhostInstancing* self{ t_Active };
        if (self == nullptr || !self->m_IsCaptureAll || self->m_IsEmitting || resource == nullptr || data == nullptr) return;

        D3D11_RESOURCE_DIMENSION dimension{ D3D11_RESOURCE_DIMENSION_UNKNOWN };
        resource->GetType(&dimension);
        if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) return;

        D3D11_BUFFER_DESC desc{};
        static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
        if ((desc.BindFlags & (D3D11_BIND_CONSTANT_BUFFER | D3D11_BIND_VERTEX_BUFFER)) == 0 || desc.ByteWidth == 0 || desc.ByteWidth > k_MaxCapturedBytes) return;

        try
        {
            // Without a box the whole buffer is written. With one (its left and right are bytes in a buffer) only the part of a buffer already kept is.
            if (box == nullptr)
            {
                InstanceCapture& slot{ self->AcquireCapture(resource) };
                slot.Data = nullptr;
                slot.Size = desc.ByteWidth;
                slot.Bytes.assign(static_cast<const std::uint8_t*>(data), static_cast<const std::uint8_t*>(data) + desc.ByteWidth);
                return;
            }

            const auto found{ std::ranges::find(self->m_Captured, resource, &InstanceCapture::Resource) };
            if (found == self->m_Captured.end() || found->Data != nullptr || box->right <= box->left || box->right > found->Bytes.size()) return;

            std::memcpy(found->Bytes.data() + box->left, data, box->right - box->left);
        }
        catch (...)
        {
        }
    }

    auto GhostInstancing::OnUnmap(ID3D11Resource* resource) -> void
    {
        GhostInstancing::WatchUnmapped(resource);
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
        m_DrawIndex = 0;
        m_DiagNotes = 0;
        m_IsDiagGroup = false;
        m_IsCaptureAll = false;
        if (mode == InstanceMode::Probe || mode == InstanceMode::Instance)
        {
            // The first group of a definition is diagnosed at its Probe, and one per window while the log of timings is on.
            const bool isNew{ mode == InstanceMode::Probe ? m_Diagnosed.insert(definitionTag).second : (m_IsDiagnosing && m_DiagnosedWindow.insert(definitionTag).second) };
            m_IsDiagGroup = isNew && members.size() >= 2 && members[1].Palette != nullptr;
            if (m_IsDiagGroup)
            {
                m_CompareDraws.clear();
                m_LeadSnapshots.clear();
                m_IsComparePending = false;
            }
        }
        m_IsCaptureAll = m_IsDiagGroup || mode == InstanceMode::Compare;
        for (Engine::Render::DrawCapture::Type::InstanceCapture& capture : m_Captured)
        {
            capture.Resource = nullptr;
            capture.Data = nullptr;
            capture.Bytes.clear();
        }
        m_CapturedCount = 0;
        m_IsEmitting = false;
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
        m_IsDiagGroup = false;
        m_IsCaptureAll = false;
        if (mode != InstanceMode::Probe) return false;

        // A group whose first object made no draw here (the engine left it out, or drew it another way) says nothing: the definition is checked again later.
        if (m_ProbeDraws == 0 && m_ProbeReason == InstanceFallback::None)
        {
            m_Diagnosed.erase(m_Tag);
            return false;
        }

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
        m_DiagnosedWindow.clear();
        return std::exchange(m_Notes, {});
    }

    auto GhostInstancing::SetDiagnosing(bool isDiagnosing) -> void
    {
        m_IsDiagnosing = isDiagnosing;
    }

    auto GhostInstancing::TakeCompare(std::uint32_t definitionTag) -> bool
    {
        const bool isPending{ m_IsComparePending && m_CompareTag == definitionTag };
        m_IsComparePending = false;
        return isPending;
    }

    auto GhostInstancing::Release() -> void
    {
        m_Ring.Reset();
        m_RingNext = 0;
        m_Variants.clear();
        m_Tags.clear();
        m_Dumped.clear();
        m_WatchBuffers.clear();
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

    auto GhostInstancing::CompareSlots(std::span<const GhostPlanSlot> planned, std::span<const GhostPlanSlot> now, GhostPlanDifferences& totals) -> void
    {
        const auto firstsOf = [](std::span<const GhostPlanSlot> slots)
        {
            std::unordered_map<InstanceGroupKey, std::uint32_t, InstanceGroupKeyHash> firsts{};
            for (const GhostPlanSlot& entry : slots)
            {
                if (entry.IsVisible && entry.HasPalette) firsts.try_emplace(entry.Key, entry.Slot);
            }
            return firsts;
        };
        const auto plannedFirsts{ firstsOf(planned) };
        const auto nowFirsts{ firstsOf(now) };

        bool isDiffering{ false };
        for (std::size_t index{ 0 }; index < planned.size() && index < now.size(); ++index)
        {
            const GhostPlanSlot& before{ planned[index] };
            const GhostPlanSlot& after{ now[index] };
            if (before.Slot != after.Slot) break;

            ++totals.Slots;
            if (before.IsVisible != after.IsVisible)
            {
                ++totals.Culling;
                isDiffering = true;
            }
            else if (!before.IsVisible) continue;
            else if (before.Key.Level != after.Key.Level)
            {
                ++totals.Level;
                isDiffering = true;
            }
            else if (!before.HasPalette) continue;
            else if (!(before.Key == after.Key))
            {
                ++totals.Group;
                isDiffering = true;
            }
            else if (plannedFirsts.at(before.Key) != nowFirsts.at(after.Key))
            {
                ++totals.First;
                isDiffering = true;
            }
        }

        ++totals.Passes;
        if (isDiffering) ++totals.PassesDiffering;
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

    auto GhostInstancing::DescribeUnmatchedRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> lead,
        std::span<const std::uint8_t> member) -> std::string
    {
        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        std::vector<std::pair<std::size_t, std::size_t>> ranges{};
        std::size_t missing{ 0 };
        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            if (IsRowFound(match, row)) continue;

            ++missing;
            if (!ranges.empty() && ranges.back().second + 1 == row) ranges.back().second = row;
            else ranges.emplace_back(row, row);
        }
        if (missing == 0) return {};

        std::string text{ std::format("constants {} bytes = {} rows + {} bytes, {} rows found in the palette and {} not found in {} ranges (", constants.size(), rows,
            constants.size() % k_PaletteRowBytes, rows - missing, missing, ranges.size()) };
        for (std::size_t range{ 0 }; range < ranges.size() && range < k_MaxDiagnosedRanges; ++range)
        {
            text += std::format("{}{}-{}", range == 0 ? "" : ", ", ranges[range].first, ranges[range].second);
        }
        text += std::format("{}), palette of the first object {} bytes, of the second {} bytes, header of the first [", ranges.size() > k_MaxDiagnosedRanges ? ", ..." : "", lead.size(), member.size());
        AppendFloats(text, lead, 0, k_HeaderFloats);
        text += "], header of the second [";
        AppendFloats(text, member, 0, k_HeaderFloats);
        text += "]";

        std::vector<std::uint8_t> written(constants.size(), 0);
        GhostInstancing::BuildMemberRows(constants, match, member, written);
        for (std::size_t range{ 0 }; range < ranges.size() && range < k_MaxDiagnosedRows; ++range)
        {
            const std::size_t row{ ranges[range].first };
            text += std::format("; row {}: constants [{}], rotation error {:.3g}, those bytes in the palette of the first object at {}, of the second at {}, the second gets [{}]", row,
                RowText(constants, row), RotationError(constants, row), FindAnywhere(lead, constants, row), FindAnywhere(member, constants, row), RowText(written, row));
        }
        return text;
    }

    auto GhostInstancing::DescribeMemberComparison(std::span<const std::uint8_t> lead, std::span<const std::uint8_t> real, const PaletteRowMatch& match,
        std::span<const std::uint8_t> member, const Vec3& delta) -> std::string
    {
        if (lead.size() != real.size()) return std::format("the constants of the second object are {} bytes, those of the first {} bytes", real.size(), lead.size());

        const std::size_t rows{ lead.size() / k_PaletteRowBytes };
        std::vector<std::uint8_t> written(lead.size(), 0);
        GhostInstancing::BuildMemberRows(lead, match, member, written);

        std::size_t wrongFound{ 0 };
        std::size_t wrongCopied{ 0 };
        std::size_t differFound{ 0 };
        std::size_t differCopied{ 0 };
        std::vector<std::size_t> firstWrong{};
        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            const bool isFound{ IsRowFound(match, row) };
            if (!AreRowsClose(lead, real, row)) ++(isFound ? differFound : differCopied);
            if (AreRowsClose(written, real, row)) continue;

            ++(isFound ? wrongFound : wrongCopied);
            if (firstWrong.size() < k_MaxDiagnosedRows) firstWrong.push_back(row);
        }

        const std::size_t tail{ rows * k_PaletteRowBytes };
        const bool isTailSame{ std::memcmp(lead.data() + tail, real.data() + tail, lead.size() - tail) == 0 };
        std::string text{ std::format("second object, root difference {:.3f} {:.3f} {:.3f}, {} rows: BuildMemberRows writes {} rows wrong (rows of the palette {}, rows copied from the first object {}), "
            "the rows that differ from the first object {} (rows of the palette {}, rows copied {}), the tail of {} bytes is {}", delta.X, delta.Y, delta.Z, rows,
            wrongFound + wrongCopied, wrongFound, wrongCopied, differFound + differCopied, differFound, differCopied, lead.size() - tail, isTailSame ? "the same" : "different") };
        for (const std::size_t row : firstWrong)
        {
            text += std::format("; row {} ({}): real [{}], written [{}], first object [{}]", row, IsRowFound(match, row) ? "in the palette" : "copied", RowText(real, row),
                RowText(written, row), RowText(lead, row));
        }
        return text;
    }

    auto GhostInstancing::TakeSnapshot(ID3D11DeviceContext1* context) const -> DrawSnapshot
    {
        DrawSnapshot snapshot{};
        const auto add = [&](BoundStage stage, std::size_t slot, ID3D11Buffer* buffer, UINT first, UINT count, UINT stride) -> void
        {
            if (buffer == nullptr) return;

            BoundBuffer entry{ .Stage = stage, .Slot = static_cast<std::uint8_t>(slot), .Resource = buffer, .First = first, .Stride = stride };
            if (const std::vector<std::uint8_t>* bytes{ this->FindCaptured(buffer) })
            {
                const bool isInput{ stage == BoundStage::Input };
                const std::size_t begin{ isInput ? static_cast<std::size_t>(first) : static_cast<std::size_t>(first) * k_Float4Bytes };
                if (begin < bytes->size())
                {
                    std::size_t length{ bytes->size() - begin };
                    if (!isInput && count != 0) length = (std::min)(length, static_cast<std::size_t>(count) * k_Float4Bytes);
                    length = (std::min)(length, k_MaxSnapshotWindow);
                    entry.Bytes.assign(bytes->begin() + static_cast<std::ptrdiff_t>(begin), bytes->begin() + static_cast<std::ptrdiff_t>(begin + length));
                    entry.IsCaptured = true;
                }
            }
            snapshot.Buffers.push_back(std::move(entry));
        };

        for (const BoundStage stage : { BoundStage::Vertex, BoundStage::Pixel })
        {
            std::array<ID3D11Buffer*, k_SnapshotConstantSlots> buffers{};
            std::array<UINT, k_SnapshotConstantSlots> firsts{};
            std::array<UINT, k_SnapshotConstantSlots> counts{};
            if (stage == BoundStage::Vertex) context->VSGetConstantBuffers1(0, k_SnapshotConstantSlots, buffers.data(), firsts.data(), counts.data());
            else context->PSGetConstantBuffers1(0, k_SnapshotConstantSlots, buffers.data(), firsts.data(), counts.data());

            for (std::size_t slot{ 0 }; slot < buffers.size(); ++slot)
            {
                add(stage, slot, buffers[slot], firsts[slot], counts[slot], 0);
                if (buffers[slot] != nullptr) buffers[slot]->Release();
            }
        }

        std::array<ID3D11Buffer*, k_SnapshotInputSlots> inputs{};
        std::array<UINT, k_SnapshotInputSlots> strides{};
        std::array<UINT, k_SnapshotInputSlots> offsets{};
        context->IAGetVertexBuffers(0, k_SnapshotInputSlots, inputs.data(), strides.data(), offsets.data());
        for (std::size_t slot{ 0 }; slot < inputs.size(); ++slot)
        {
            add(BoundStage::Input, slot, inputs[slot], offsets[slot], 0, strides[slot]);
            if (inputs[slot] != nullptr) inputs[slot]->Release();
        }

        std::array<ID3D11ShaderResourceView*, k_SnapshotViewSlots> views{};
        context->PSGetShaderResources(0, k_SnapshotViewSlots, views.data());
        for (std::size_t slot{ 0 }; slot < views.size(); ++slot)
        {
            snapshot.Views[slot] = views[slot];
            if (views[slot] != nullptr) views[slot]->Release();
        }
        return snapshot;
    }

    auto GhostInstancing::DescribeBufferDifferences(const DrawSnapshot& first, const DrawSnapshot& second) -> std::string
    {
        std::vector<std::pair<BoundStage, std::uint8_t>> keys{};
        for (const DrawSnapshot* snapshot : { &first, &second })
        {
            for (const BoundBuffer& buffer : snapshot->Buffers) keys.emplace_back(buffer.Stage, buffer.Slot);
        }
        std::ranges::sort(keys);
        keys.erase(std::ranges::unique(keys).begin(), keys.end());

        std::string differing{};
        std::string equal{};
        std::string unseen{};
        std::size_t written{ 0 };
        for (const auto& [stage, slot] : keys)
        {
            const BoundBuffer* a{ FindBinding(first, stage, slot) };
            const BoundBuffer* b{ FindBinding(second, stage, slot) };
            const std::string name{ DescribeBinding(a != nullptr ? *a : *b) };
            std::string text{};
            if (a == nullptr || b == nullptr)
            {
                text = std::format("{} bound only in the {} object", name, a != nullptr ? "first" : "second");
            }
            else if (a->IsCaptured && b->IsCaptured)
            {
                const std::size_t rows{ (std::min)(a->Bytes.size(), b->Bytes.size()) / k_Float4Bytes };
                std::size_t different{ 0 };
                std::string quads{};
                for (std::size_t row{ 0 }; row < rows; ++row)
                {
                    if (std::memcmp(a->Bytes.data() + row * k_Float4Bytes, b->Bytes.data() + row * k_Float4Bytes, k_Float4Bytes) == 0) continue;

                    if (++different <= k_MaxDifferingQuads) quads += std::format("; row {} [{}] first, [{}] second", row, QuadText(a->Bytes, row), QuadText(b->Bytes, row));
                }

                const bool isSameWindow{ a->First == b->First && a->Bytes.size() == b->Bytes.size() };
                if (different == 0 && isSameWindow)
                {
                    equal += std::format("{}{}", equal.empty() ? "" : ", ", name);
                    continue;
                }
                text = std::format("{} ({} bytes{}{}): {} of {} rows differ{}", name, a->Bytes.size(), a->Bytes.size() != b->Bytes.size() ? std::format(" and {}", b->Bytes.size()) : "",
                    a->First != b->First ? std::format(", bound from {} and {}", a->First, b->First) : "", different, rows, quads);
            }
            else if (a->Resource != b->Resource || a->First != b->First)
            {
                text = std::format("{} another buffer or offset (from {} and {}), bytes seen: first {}, second {}", name, a->First, b->First, a->IsCaptured ? "yes" : "no",
                    b->IsCaptured ? "yes" : "no");
            }
            else
            {
                unseen += std::format("{}{}", unseen.empty() ? "" : ", ", name);
                continue;
            }

            if (written++ < k_MaxDifferingBuffers) differing += std::format("; {}", text);
        }

        std::string views{};
        for (std::size_t slot{ 0 }; slot < first.Views.size(); ++slot)
        {
            if (first.Views[slot] != second.Views[slot]) views += std::format("{}{}", views.empty() ? "" : ", ", slot);
        }

        return std::format("differing buffers {}{}{}; equal {}; same buffer, bytes not seen {}; pixel views that differ {}", written, written > k_MaxDifferingBuffers ? " (not all written)" : "",
            differing, equal.empty() ? "none" : equal, unseen.empty() ? "none" : unseen, views.empty() ? "none" : views);
    }

    auto GhostInstancing::DiagnoseLead(ID3D11DeviceContext1* context, std::uint32_t drawIndex, std::span<const std::uint8_t> constants, const PaletteRowMatch& match) -> void
    {
        if (drawIndex < k_MaxCompareDraws)
        {
            if (m_CompareDraws.size() <= drawIndex)
            {
                m_CompareDraws.resize(drawIndex + 1);
                m_LeadSnapshots.resize(drawIndex + 1);
            }
            m_CompareDraws[drawIndex].assign(constants.begin(), constants.end());
            m_LeadSnapshots[drawIndex] = this->TakeSnapshot(context);
            m_IsComparePending = true;
            m_CompareTag = m_Tag;
        }

        if (m_DiagNotes >= k_MaxDiagNotes || m_Notes.size() >= k_MaxInstanceNotes || m_Members.size() < 2 || m_Members[1].Palette == nullptr) return;

        std::string text{ GhostInstancing::DescribeUnmatchedRows(constants, match, *m_Members[0].Palette, *m_Members[1].Palette) };
        if (text.empty()) return;

        ++m_DiagNotes;
        m_Notes.push_back(std::format("definition {:X} {} diagnosis, draw {} of a group of {}: {}", m_Tag, m_Mode == InstanceMode::Probe ? "probe" : "window", drawIndex, m_Members.size(), text));
    }

    auto GhostInstancing::CompareDraw(ID3D11DeviceContext* context) -> bool
    {
        const std::uint32_t drawIndex{ m_DrawIndex++ };
        if (drawIndex >= m_CompareDraws.size() || m_CompareDraws[drawIndex].empty() || m_Members.size() < 2 || m_Members[0].Palette == nullptr || m_Members[1].Palette == nullptr) return false;
        if (m_Notes.size() + 2 > k_MaxInstanceNotes || m_DiagNotes >= k_MaxCompareBufferNotes) return false;

        ComPtr<ID3D11DeviceContext1> context1{};
        if (FAILED(context->QueryInterface(IID_PPV_ARGS(context1.GetAddressOf()))) || context1 == nullptr) return false;

        // The first object is in members[1] here and the object compared in members[0].
        const InstanceMember& other{ m_Members[0] };
        const InstanceMember& lead{ m_Members[1] };

        ComPtr<ID3D11Buffer> bound{};
        UINT firstConstant{ 0 };
        UINT constantCount{ 0 };
        context1->VSGetConstantBuffers1(k_PaletteSlot, 1, bound.GetAddressOf(), &firstConstant, &constantCount);
        const std::vector<std::uint8_t>* real{ bound != nullptr ? this->FindCaptured(bound.Get()) : nullptr };
        if (real != nullptr && m_DiagNotes < k_MaxCompareRowNotes)
        {
            const std::vector<std::uint8_t>& leadConstants{ m_CompareDraws[drawIndex] };
            const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(leadConstants, *lead.Palette) };
            const Vec3 delta{ .X = other.Root.X - lead.Root.X, .Y = other.Root.Y - lead.Root.Y, .Z = other.Root.Z - lead.Root.Z };
            m_Notes.push_back(std::format("definition {:X} compare, draw {}: {}", m_Tag, drawIndex, GhostInstancing::DescribeMemberComparison(leadConstants, *real, match, *other.Palette, delta)));
        }

        m_Notes.push_back(std::format("definition {:X} compare buffers, draw {}, first object slot {} team {}, second object slot {} team {} ({} team): {}", m_Tag, drawIndex, lead.Slot,
            static_cast<std::uint32_t>(lead.Team), other.Slot, static_cast<std::uint32_t>(other.Team), other.Team == lead.Team ? "same" : "other",
            GhostInstancing::DescribeBufferDifferences(m_LeadSnapshots[drawIndex], this->TakeSnapshot(context1.Get()))));
        ++m_DiagNotes;
        return false;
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
        default: return "unknown";
        }
    }

    auto GhostInstancing::DescribeRowMismatch(std::span<const std::uint8_t> constants, std::span<const std::uint8_t> palette, const Vec3& root) -> std::string
    {
        std::string text{ std::format("root {:.3f} {:.3f} {:.3f}, constants of {} bytes, rows 0 to 2:", root.X, root.Y, root.Z, constants.size()) };
        for (std::size_t row{ 0 }; row < 3 && (row + 1) * k_PaletteRowBytes <= constants.size(); ++row)
        {
            text += " [";
            AppendFloats(text, constants, row * k_PaletteRowBytes, k_PaletteRowFloats);
            text += "]";
        }
        text += std::format(", palette of {} bytes, its first {} floats: [", palette.size(), k_DumpPaletteFloats);
        AppendFloats(text, palette, 0, k_DumpPaletteFloats);
        text += "]";
        if (constants.size() < k_PaletteRowBytes) return text;

        // The place of the palette (4 byte steps) whose rotation is nearest to the one of the first row, the elements read through rotation.
        const auto describeNearest = [&](const std::array<std::size_t, 9>& rotation, const std::array<std::size_t, 3>& translation) -> std::string
        {
            const float infinity{ std::numeric_limits<float>::infinity() };
            float best{ infinity };
            std::size_t bestOffset{ 0 };
            for (std::size_t offset{ 0 }; offset + k_PaletteRowBytes <= palette.size(); offset += sizeof(float))
            {
                float worst{ 0.0f };
                for (std::size_t element{ 0 }; element < rotation.size(); ++element)
                {
                    const float difference{ std::fabs(ReadFloat(palette, offset + rotation[element] * sizeof(float)) - ReadFloat(constants, k_RowRotation[element] * sizeof(float))) };
                    worst = std::isfinite(difference) ? (std::max)(worst, difference) : infinity;
                }
                if (worst < best)
                {
                    best = worst;
                    bestOffset = offset;
                }
            }
            if (!std::isfinite(best)) return "none";

            const auto moved = [&](std::size_t axis) -> float
            {
                return ReadFloat(constants, k_TranslationFloats[axis] * sizeof(float)) - ReadFloat(palette, bestOffset + translation[axis] * sizeof(float));
            };
            return std::format("offset {}, rotation differs by {:.5g}, translation minus the palette {:.3f} {:.3f} {:.3f}", bestOffset, best, moved(0), moved(1), moved(2));
        };

        text += std::format(", nearest to row 0 read by rows: {}, read by columns: {}", describeNearest(k_RowRotation, k_TranslationFloats),
            describeNearest(k_ColumnRotation, k_ColumnTranslation));
        return text;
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

    auto GhostInstancing::Draw(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> bool
    {
        if (m_Mode == InstanceMode::Compare) return this->CompareDraw(context);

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

        const std::vector<std::uint8_t>& lead{ *m_Members.front().Palette };
        const PaletteRowMatch match{ GhostInstancing::FindPaletteRows(*constants, lead) };
        const auto rows{ static_cast<std::uint32_t>(constants->size() / k_PaletteRowBytes) };
        if (m_IsDiagGroup) this->DiagnoseLead(context1.Get(), drawIndex, *constants, match);
        if (match.Rows == 0)
        {
            if (m_Dumped.insert(m_Tag).second && m_Notes.size() < k_MaxInstanceNotes)
            {
                m_Notes.push_back(std::format("definition {:X} rows not found, {}", m_Tag, GhostInstancing::DescribeRowMismatch(*constants, lead, m_Members.front().Root)));
            }
            return this->Fail(InstanceFallback::NoRowMatch, std::format("{} rows, palette of {} bytes", rows, lead.size()));
        }

        const auto step{ static_cast<std::uint32_t>((constants->size() + k_Float4Bytes - 1) / k_Float4Bytes) };
        const std::uint32_t batch{ GhostInstancing::ChooseBatch(step) };
        if (batch == 0) return this->Fail(InstanceFallback::TooLarge, std::format("{} float4", step));

        ComPtr<ID3D11VertexShader> shader{};
        context->VSGetShader(shader.GetAddressOf(), nullptr, nullptr);
        ComPtr<ID3D11Device> device{};
        context->GetDevice(device.GetAddressOf());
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

        if (m_Ring == nullptr)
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
        ID3D11Buffer* ring{ m_Ring.Get() };
        std::size_t drawn{ 0 };

        m_IsEmitting = true;
        while (drawn < m_Members.size())
        {
            const auto count{ static_cast<std::uint32_t>((std::min)(static_cast<std::size_t>(batch), m_Members.size() - drawn)) };

            // The window of a batch is 4096 float4 from a multiple of 16: when it would pass the end of the ring, the ring starts again with a discard.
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
                if (drawn + index == 0 || member.Palette == nullptr)
                {
                    std::memcpy(out.data(), constants->data(), constants->size());
                    continue;
                }

                m_Counts.LeadRows += GhostInstancing::BuildMemberRows(*constants, match, *member.Palette, out);
            }
            context->Unmap(ring, 0);

            UINT first{ m_RingNext };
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
            m_RingNext += (used + k_ConstantAlignmentFloat4s - 1) / k_ConstantAlignmentFloat4s * k_ConstantAlignmentFloat4s;
            m_Counts.CopiedBytes += static_cast<std::uint64_t>(count) * constants->size();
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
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
    using Engine::Render::DrawCapture::Type::InstanceCell;
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::InstanceMember;
    using Engine::Render::DrawCapture::Type::InstanceMode;
    using Engine::Render::DrawCapture::Type::InstanceTagState;
    using Engine::Render::DrawCapture::Type::InstanceVariant;
    using Engine::Render::DrawCapture::Type::PaletteRowMatch;

    using Engine::Render::DrawCapture::Type::k_ConstantAlignmentFloat4s;
    using Engine::Render::DrawCapture::Type::k_GhostLodLevels;
    using Engine::Render::DrawCapture::Type::k_InstancePaletteFloat4s;
    using Engine::Render::DrawCapture::Type::k_InstanceRingBytes;
    using Engine::Render::DrawCapture::Type::k_NoPaletteRow;
    using Engine::Render::DrawCapture::Type::k_PaletteMatricesOffset;
    using Engine::Render::DrawCapture::Type::k_PaletteRowBytes;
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
        if (self == nullptr || self->m_IsEmitting || resource == nullptr || data == nullptr || FAILED(result) || mapType != D3D11_MAP_WRITE_DISCARD) return;

        D3D11_RESOURCE_DIMENSION dimension{ D3D11_RESOURCE_DIMENSION_UNKNOWN };
        resource->GetType(&dimension);
        if (dimension != D3D11_RESOURCE_DIMENSION_BUFFER) return;

        D3D11_BUFFER_DESC desc{};
        static_cast<ID3D11Buffer*>(resource)->GetDesc(&desc);
        if ((desc.BindFlags & D3D11_BIND_CONSTANT_BUFFER) == 0 || desc.ByteWidth == 0 || desc.ByteWidth > k_MaxCapturedBytes) return;

        // The same buffer keeps its slot (its last write is the one a draw reads), a new one takes the next.
        const auto found{ std::ranges::find(self->m_Captured, resource, &Engine::Render::DrawCapture::Type::InstanceCapture::Resource) };
        Engine::Render::DrawCapture::Type::InstanceCapture& slot{ found != self->m_Captured.end() ? *found
                                                                                                  : self->m_Captured[self->m_CapturedCount++ % self->m_Captured.size()] };
        if (found == self->m_Captured.end()) slot.Bytes.clear();

        slot.Resource = resource;
        slot.Data = data;
        slot.Size = desc.ByteWidth;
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
        m_Variants.clear();
        m_Tags.clear();
        m_Dumped.clear();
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

    auto GhostInstancing::BuildMemberRows(std::span<const std::uint8_t> constants, const PaletteRowMatch& match, std::span<const std::uint8_t> palette, const Vec3& delta,
        std::span<std::uint8_t> out) -> std::uint32_t
    {
        if (out.size() < constants.size()) return 0;

        const std::size_t rows{ constants.size() / k_PaletteRowBytes };
        std::uint32_t moved{ 0 };
        for (std::size_t row{ 0 }; row < rows; ++row)
        {
            std::uint8_t* target{ out.data() + row * k_PaletteRowBytes };
            const std::size_t source{ row < match.Offsets.size() ? static_cast<std::size_t>(match.Offsets[row]) : static_cast<std::size_t>(k_NoPaletteRow) };
            if (source != k_NoPaletteRow && source + k_PaletteRowBytes <= palette.size())
            {
                std::memcpy(target, palette.data() + source, k_PaletteRowBytes);
                continue;
            }

            std::array<float, k_PaletteRowBytes / sizeof(float)> values{};
            std::memcpy(values.data(), constants.data() + row * k_PaletteRowBytes, k_PaletteRowBytes);
            values[k_TranslationFloats[0]] += delta.X;
            values[k_TranslationFloats[1]] += delta.Y;
            values[k_TranslationFloats[2]] += delta.Z;
            std::memcpy(target, values.data(), k_PaletteRowBytes);
            ++moved;
        }

        const std::size_t tail{ rows * k_PaletteRowBytes };
        if (tail < constants.size()) std::memcpy(out.data() + tail, constants.data() + tail, constants.size() - tail);
        return moved;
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
        ++m_Counts.TemplateDraws;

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
        const Vec3& leadRoot{ m_Members.front().Root };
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

                const Vec3 delta{ .X = member.Root.X - leadRoot.X, .Y = member.Root.Y - leadRoot.Y, .Z = member.Root.Z - leadRoot.Z };
                m_Counts.MovedRows += GhostInstancing::BuildMemberRows(*constants, match, *member.Palette, delta, out);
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
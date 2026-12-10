module;

#include <d3d11.h>
#include <wrl/client.h>

module Engine.Render.DrawCapture.System;
import :InstanceVariants;

import Common.Dxbc.Type;
import Common.Dxbc.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::InstanceFallback;
    using Engine::Render::DrawCapture::Type::InstanceVariant;
    using Engine::Render::DrawCapture::Type::k_PaletteSlot;
}

namespace Engine::Render::DrawCapture::System
{
    auto InstanceVariants::Get(ID3D11Device* device, const Engine::Render::DrawCapture::State::ShaderBytecodeStore& store, ID3D11VertexShader* original, std::uint32_t step) noexcept
        -> InstanceVariant
    {
        try
        {
            const auto key{ std::make_pair(reinterpret_cast<std::uintptr_t>(original), step) };
            if (const auto found{ m_Entries.find(key) }; found != m_Entries.end())
            {
                return InstanceVariant{ .Shader = found->second.Shader.Get(), .Reason = found->second.Reason };
            }

            Entry entry{};
            InstanceVariant result{ .IsNew = true };
            const auto refuse = [&](InstanceFallback reason, std::string detail)
            {
                entry.Reason = reason;
                result.Reason = reason;
                result.Detail = std::move(detail);
            };

            const auto bytecode{ store.Find(original) };
            if (device == nullptr || original == nullptr)
            {
                refuse(InstanceFallback::NoBytecode, "no device or no shader");
            }
            else if (!bytecode)
            {
                refuse(InstanceFallback::NoBytecode, "the bytecode was not kept (the shader was created before the hook, or it was over the cap)");
            }
            else
            {
                const auto patch{ Common::Dxbc::System::PatchInstancing(*bytecode, k_PaletteSlot, step) };
                const auto validation{ patch.Error == Common::Dxbc::Type::DxbcPatchError::None ? Common::Dxbc::System::ValidateDxbc(patch.Bytes)
                                                                                               : Common::Dxbc::Type::DxbcValidation::Valid };
                if (patch.Error != Common::Dxbc::Type::DxbcPatchError::None)
                {
                    refuse(InstanceFallback::PatchRefused, std::format("patch refused: {}", Common::Dxbc::System::DescribeDxbcPatchError(patch.Error)));
                }
                else if (validation != Common::Dxbc::Type::DxbcValidation::Valid)
                {
                    refuse(InstanceFallback::PatchRefused, std::format("patched container is not valid: {}", Common::Dxbc::System::DescribeDxbcValidation(validation)));
                }
                else
                {
                    // Our own creation: the hook of CreateVertexShader does not keep or count it.
                    HRESULT created{ E_FAIL };
                    {
                        const Engine::Render::DrawCapture::State::OwnShaderCreation own{};
                        created = device->CreateVertexShader(patch.Bytes.data(), patch.Bytes.size(), nullptr, entry.Shader.GetAddressOf());
                    }

                    if (FAILED(created) || entry.Shader == nullptr)
                    {
                        entry.Shader.Reset();
                        refuse(InstanceFallback::DeviceRefused, std::format("the device refused the patched shader ({} bytes, HRESULT {:#010x})", patch.Bytes.size(), static_cast<std::uint32_t>(created)));
                    }
                }
            }

            result.Shader = entry.Shader.Get();
            m_Entries.emplace(key, std::move(entry));
            return result;
        }
        catch (...)
        {
            return InstanceVariant{ .Reason = InstanceFallback::PatchRefused };
        }
    }

    auto InstanceVariants::Clear() -> void
    {
        m_Entries.clear();
    }

    auto InstanceVariants::GetMade() const -> std::uint32_t
    {
        return static_cast<std::uint32_t>(std::ranges::count_if(m_Entries, [](const auto& item) { return item.second.Shader != nullptr; }));
    }

    auto InstanceVariants::GetRefused() const -> std::uint32_t
    {
        return static_cast<std::uint32_t>(m_Entries.size()) - this->GetMade();
    }
}
module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :GhostBoxPass;

import Common.Math.Type;
import Engine.Render.Type;
import Engine.Render.System;
import DevTools.Viewer.Geometry.System;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using DevTools::Viewer::Geometry::System::AppendLine;
    using DevTools::Viewer::Style::Type::Color;
    using Engine::Render::Type::Vertex;
    using Engine::Render::Type::VertexLayout;

    constexpr UINT k_InitialCapacity{ 4096 };

    // One color per definition (a few saturated ones, the definitions are few).
    constexpr std::array<Color, 6> k_Colors{ Color{ 1.0f, 0.25f, 0.25f }, Color{ 0.25f, 1.0f, 0.35f }, Color{ 0.3f, 0.55f, 1.0f }, Color{ 1.0f, 0.9f, 0.2f },
        Color{ 1.0f, 0.4f, 1.0f }, Color{ 0.2f, 1.0f, 1.0f } };

    // return: The twelve edges of the box.
    auto AppendWireBox(std::vector<Vertex>& vertices, const Vec3& low, const Vec3& high, const Color& color) -> void
    {
        for (std::size_t corner{ 0 }; corner < 8; ++corner)
        {
            for (std::size_t axis{ 1 }; axis <= 4; axis <<= 1)
            {
                if ((corner & axis) != 0) continue;

                const auto point = [&](std::size_t bits) -> Vec3 { return { (bits & 1) != 0 ? high.X : low.X, (bits & 2) != 0 ? high.Y : low.Y, (bits & 4) != 0 ? high.Z : low.Z }; };
                AppendLine(vertices, point(corner), point(corner | axis), color);
            }
        }
    }
}

namespace DevTools::Viewer::Map::System
{
    auto GhostBoxPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context, std::span<const GhostBoxDrawn> boxes) -> void
    {
        m_VertexCount = 0;
        if (!device || !context || boxes.empty()) return;

        std::vector<Vertex> vertices{};
        for (const GhostBoxDrawn& box : boxes) AppendWireBox(vertices, box.Min, box.Max, k_Colors[(box.Definition * 2654435761u >> 16) % k_Colors.size()]);
        if (vertices.empty()) return;

        const UINT needed{ static_cast<UINT>(vertices.size()) };
        if (!Engine::Render::System::GrowDynamicVertexBuffer(device, needed, k_InitialCapacity, m_VertexBuffer, m_Capacity, "[GhostBoxPass]", m_Log)) return;
        if (!Engine::Render::System::UploadDynamicVertices(context, m_VertexBuffer.Get(), vertices, "[GhostBoxPass]", m_Log)) return;

        m_VertexCount = needed;
    }

    auto GhostBoxPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context || !m_VertexBuffer || m_VertexCount == 0) return;
        if (!pipeline.BindLines(context, VertexLayout::Colored)) return;

        Engine::Render::System::DrawVertexBuffer(context, m_VertexBuffer.Get(), m_VertexCount, D3D11_PRIMITIVE_TOPOLOGY_LINELIST);
    }

    auto GhostBoxPass::Release() -> void
    {
        m_VertexBuffer.Reset();
        m_Capacity = 0;
        m_VertexCount = 0;
    }
}
module;

#include <d3d11.h>

module DevTools.Viewer.Map.System;
import :DynamicPass;

import Common.Engine.Type;
import Common.Math.System;
import Engine.Render.Type;
import Engine.Render.System;
import DevTools.Viewer.Interpolation.Type;
import DevTools.Viewer.Selection.State;
import DevTools.Viewer.Style.Type;
import std;

namespace
{
    using Engine::Render::Type::MeshInstance;
    using DevTools::Viewer::Style::Type::Color;

    using Engine::Render::Type::SurfaceMode;
    using Engine::Render::Type::VertexLayout;

    using DevTools::Viewer::Interpolation::Type::ObjectDelta;
    using DevTools::Viewer::Map::Type::HandleSetKeyOf;
    using DevTools::Viewer::Options::Type::CollidableDraw;
    using DevTools::Viewer::Options::Type::DecideCollidableDraw;
    using DevTools::Viewer::Style::Type::k_Selected;
    using Common::Engine::Type::k_NoHandle;

    constexpr UINT k_InitialGeometryVertices{ 1u << 16 };
    constexpr UINT k_InitialInstances{ 512 };
    constexpr std::uint32_t k_Invalid{ (std::numeric_limits<std::uint32_t>::max)() };
}

namespace DevTools::Viewer::Map::System
{
    auto DynamicPass::Upload(ID3D11Device* device, ID3D11DeviceContext* context,
        const std::shared_ptr<const Collidables>& collidables,
        const PaletteService& palette, std::uint32_t selectedHandle,
        const std::unordered_set<std::uint32_t>& translucentHandles,
        const std::unordered_set<std::uint32_t>& hiddenHandles, const FramePoses& poses,
        const std::unordered_set<std::uint32_t>& playerBodyHandles, bool showObjects, bool showBodies, bool isLineLayerOn) -> void
    {
        if (!device || !context) return;

        // note: The hidden set is part of the gate: it changes with the camera mode and with the respawn of the followed player.
        const std::uint32_t hiddenKey{ HandleSetKeyOf(hiddenHandles) };

        // note: The revision of the poses changes with the tick fraction, so while the game interpolates the instances are rebuilt every frame.
        const std::uint32_t gateKey = selectedHandle ^ (translucentHandles.empty() ? 0u : 0x5A5A5A5Au) ^ hiddenKey ^ poses.Revision ^
            (HandleSetKeyOf(playerBodyHandles) * 3u) ^ (showObjects ? 0x1000193u : 0u) ^ (showBodies ? 0x2000327u : 0u) ^ (isLineLayerOn ? 0x4000F1Bu : 0u);

        if (m_IsUploaded && collidables == m_UploadedScene && gateKey == m_UploadedKey) return;

        m_UploadedScene = collidables;
        m_UploadedKey = gateKey;
        m_IsUploaded = true;

        for (const std::uint32_t index : m_Active) m_Geometries[index].Bucket.clear();
        for (const std::uint32_t index : m_ActiveTranslucent) m_Geometries[index].TranslucentBucket.clear();
        for (const std::uint32_t index : m_ActiveDepth) m_Geometries[index].DepthBucket.clear();
        m_Active.clear();
        m_ActiveTranslucent.clear();
        m_ActiveDepth.clear();
        m_Draws.clear();
        m_TranslucentDraws.clear();
        m_DepthDraws.clear();
        m_InstanceScratch.clear();
        m_InstanceCount = 0;

        if (!collidables || collidables->empty()) return;

        auto resolve = [&](const auto* mesh) -> std::uint32_t
        {
            const auto [it, inserted] = m_GeometryIndex.try_emplace(
                static_cast<const void*>(mesh), k_Invalid);
            if (!inserted) return it->second;

            const auto& triangles = mesh->Triangles;
            if (triangles.empty()) return k_Invalid;

            Geometry geometry{};
            geometry.FirstVertex = m_GeometryTotal;
            geometry.VertexCount = static_cast<UINT>(triangles.size() * 3);

            m_PendingVertices.reserve(m_PendingVertices.size() + triangles.size() * 9);

            auto add = [&](const auto& point)
            {
                m_PendingVertices.push_back(point.X);
                m_PendingVertices.push_back(point.Y);
                m_PendingVertices.push_back(point.Z);
            };

            for (const auto& triangle : triangles)
            {
                add(triangle.A);
                add(triangle.B);
                add(triangle.C);
            }

            m_GeometryTotal += geometry.VertexCount;

            const auto index = static_cast<std::uint32_t>(m_Geometries.size());
            m_Geometries.push_back(std::move(geometry));
            it->second = index;
            return index;
        };

        for (const auto& collidable : *collidables)
        {
            if (collidable.Parts.empty() || hiddenHandles.contains(collidable.Handle)) continue;

            const bool isSelected = selectedHandle != k_NoHandle &&
                collidable.Handle == selectedHandle;

            const bool isTranslucent = translucentHandles.contains(collidable.Handle);
            const CollidableDraw mode{ DecideCollidableDraw(isTranslucent, playerBodyHandles.contains(collidable.Handle), showObjects, showBodies, isLineLayerOn) };
            if (mode == CollidableDraw::None) continue;
            const bool isDepthOnly{ mode == CollidableDraw::DepthOnly };

            const Color color = isSelected ? k_Selected : palette.ColorOf(collidable.Handle);

            const ObjectDelta* delta{ poses.Find(collidable.Handle) };

            for (const auto& part : collidable.Parts)
            {
                if (!part.Source) continue;

                const std::uint32_t index = resolve(part.Source);
                if (index == k_Invalid) continue;

                MeshInstance instance{};
                instance.Transform = delta ? Common::Math::System::MoveRowMajor3x4(part.Transform, delta->Transform) : part.Transform;
                instance.R = color.R;
                instance.G = color.G;
                instance.B = color.B;

                Geometry& geometry = m_Geometries[index];
                auto& bucket = isDepthOnly ? geometry.DepthBucket : isTranslucent ? geometry.TranslucentBucket : geometry.Bucket;

                if (bucket.empty()) (isDepthOnly ? m_ActiveDepth : isTranslucent ? m_ActiveTranslucent : m_Active).push_back(index);
                bucket.push_back(instance);
            }
        }

        if (m_Active.empty() && m_ActiveTranslucent.empty() && m_ActiveDepth.empty()) return;

        if (!this->FlushGeometry(device, context)) return;

        auto emit = [&](const std::vector<std::uint32_t>& active, int kind,
            std::vector<DrawRange>& draws)
        {
            for (const std::uint32_t index : active)
            {
                const Geometry& geometry = m_Geometries[index];
                const auto& bucket = kind == 2 ? geometry.DepthBucket : kind == 1 ? geometry.TranslucentBucket : geometry.Bucket;

                DrawRange range{};
                range.FirstVertex = geometry.FirstVertex;
                range.VertexCount = geometry.VertexCount;
                range.FirstInstance = static_cast<UINT>(m_InstanceScratch.size());
                range.InstanceCount = static_cast<UINT>(bucket.size());

                m_InstanceScratch.insert(m_InstanceScratch.end(), bucket.begin(), bucket.end());
                draws.push_back(range);
            }
        };

        emit(m_Active, 0, m_Draws);
        emit(m_ActiveTranslucent, 1, m_TranslucentDraws);
        emit(m_ActiveDepth, 2, m_DepthDraws);

        this->UploadInstances(device, context);

        if (m_InstanceCount == 0)
        {
            m_Draws.clear();
            m_TranslucentDraws.clear();
            m_DepthDraws.clear();
        }
    }

    auto DynamicPass::FlushGeometry(ID3D11Device* device, ID3D11DeviceContext* context) -> bool
    {
        if (m_PendingVertices.empty()) return m_GeometryBuffer != nullptr;

        if (m_GeometryTotal > m_GeometryCapacity || !m_GeometryBuffer)
        {
            UINT capacity = m_GeometryCapacity ? m_GeometryCapacity : k_InitialGeometryVertices;
            while (capacity < m_GeometryTotal) capacity *= 2;

            D3D11_BUFFER_DESC desc{};
            desc.ByteWidth = capacity * GpuPipeline::k_UnitVertexStride;
            desc.Usage = D3D11_USAGE_DEFAULT;
            desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;

            ComPtr<ID3D11Buffer> grown{};
            if (FAILED(device->CreateBuffer(&desc, nullptr, grown.GetAddressOf())))
            {
                m_Log.Message("[DynamicPass] ERROR: Failed to create the geometry buffer.");
                return false;
            }

            if (m_GeometryBuffer && m_GeometryUploaded > 0)
            {
                D3D11_BOX box{};
                box.right = m_GeometryUploaded * GpuPipeline::k_UnitVertexStride;
                box.bottom = 1;
                box.back = 1;

                context->CopySubresourceRegion(grown.Get(), 0, 0, 0, 0,
                    m_GeometryBuffer.Get(), 0, &box);
            }

            m_GeometryBuffer = std::move(grown);
            m_GeometryCapacity = capacity;
        }

        D3D11_BOX target{};
        target.left = m_GeometryUploaded * GpuPipeline::k_UnitVertexStride;
        target.right = m_GeometryTotal * GpuPipeline::k_UnitVertexStride;
        target.bottom = 1;
        target.back = 1;

        context->UpdateSubresource(m_GeometryBuffer.Get(), 0, &target,
            m_PendingVertices.data(), 0, 0);

        m_GeometryUploaded = m_GeometryTotal;
        m_PendingVertices.clear();
        return true;
    }

    auto DynamicPass::UploadInstances(ID3D11Device* device, ID3D11DeviceContext* context) -> void
    {
        m_InstanceCount = 0;

        const UINT total = static_cast<UINT>(m_InstanceScratch.size());
        if (total == 0) return;

        if (!m_InstanceBuffer.Update(device, context, m_InstanceScratch.data(), total,
            GpuPipeline::k_MeshInstanceStride, k_InitialInstances, "[DynamicPass]", m_Log))
        {
            return;
        }

        m_InstanceCount = total;
    }

    auto DynamicPass::GetInstanceCount() const -> UINT
    {
        return m_InstanceCount;
    }

    auto DynamicPass::GetDrawCount() const -> UINT
    {
        return static_cast<UINT>(m_Draws.size());
    }

    auto DynamicPass::Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context || !m_GeometryBuffer || !m_InstanceBuffer.Get() || m_Draws.empty()) return;

        if (!pipeline.Bind(context, VertexLayout::MeshInstanced)) return;

        this->DrawRanges(context, m_Draws);
    }

    auto DynamicPass::DrawDepthOnly(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void
    {
        if (!context || !m_GeometryBuffer || !m_InstanceBuffer.Get() || m_DepthDraws.empty()) return;

        if (!pipeline.Bind(context, VertexLayout::MeshInstanced, SurfaceMode::DepthOnly)) return;

        this->DrawRanges(context, m_DepthDraws);
    }

    auto DynamicPass::DrawRanges(ID3D11DeviceContext* context, const std::vector<DrawRange>& ranges) const -> void
    {
        ID3D11Buffer* buffers[2] = { m_GeometryBuffer.Get(), m_InstanceBuffer.Get() };
        const UINT strides[2] = { GpuPipeline::k_UnitVertexStride, GpuPipeline::k_MeshInstanceStride };
        const UINT offsets[2] = { 0, 0 };

        context->IASetVertexBuffers(0, 2, buffers, strides, offsets);
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        for (const DrawRange& range : ranges)
        {
            context->DrawInstanced(range.VertexCount, range.InstanceCount,
                range.FirstVertex, range.FirstInstance);
        }
    }

    auto DynamicPass::DrawTranslucent(ID3D11DeviceContext* context, GpuPipeline& pipeline, float alpha) -> void
    {
        if (!context || !m_GeometryBuffer || !m_InstanceBuffer.Get() || m_TranslucentDraws.empty()) return;

        if (!pipeline.Bind(context, VertexLayout::MeshInstanced, SurfaceMode::Translucent, alpha)) return;

        this->DrawRanges(context, m_TranslucentDraws);
    }

    auto DynamicPass::Release() -> void
    {
        m_GeometryBuffer.Reset();
        m_InstanceBuffer.Release();

        m_GeometryCapacity = 0;
        m_GeometryUploaded = 0;
        m_GeometryTotal = 0;
        m_InstanceCount = 0;

        m_UploadedScene.reset();
        m_UploadedKey = 0;
        m_IsUploaded = false;

        m_GeometryIndex.clear();
        std::vector<Geometry>().swap(m_Geometries);
        std::vector<std::uint32_t>().swap(m_Active);
        std::vector<std::uint32_t>().swap(m_ActiveTranslucent);
        std::vector<std::uint32_t>().swap(m_ActiveDepth);
        std::vector<float>().swap(m_PendingVertices);
        std::vector<MeshInstance>().swap(m_InstanceScratch);
        std::vector<DrawRange>().swap(m_Draws);
        std::vector<DrawRange>().swap(m_TranslucentDraws);
        std::vector<DrawRange>().swap(m_DepthDraws);
    }
}
module;

#include <d3d11.h>
#include <wrl/client.h>

export module DevTools.Viewer.Map.System:GhostBoxPass;

import Common.Log.System;
import Engine.Render.System;
import Engine.Render.DrawCapture.Type;
import std;

export namespace DevTools::Viewer::Map::System
{
    // Draws the boxes of the parts of the ghost objects nearest to the eye (GR9a D): the wire box of each part in the world, one color per definition, so the box can
    // be seen around the part as it moves. The boxes come from the render thread of the engine (EntryInjectionStore), made from the palette of each object.
    class GhostBoxPass
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;

        using GpuPipeline = Engine::Render::System::GpuPipeline;

        using GhostBoxDrawn = Engine::Render::DrawCapture::Type::GhostBoxDrawn;

    public:
        explicit GhostBoxPass(Log& log) : m_Log(log) {}
        ~GhostBoxPass() = default;

        GhostBoxPass(const GhostBoxPass&) = delete;
        auto operator=(const GhostBoxPass&) -> GhostBoxPass& = delete;

        // Rebuilds the lines from the boxes. Draws nothing when there are none.
        auto Upload(ID3D11Device* device, ID3D11DeviceContext* context, std::span<const GhostBoxDrawn> boxes) -> void;

        auto Draw(ID3D11DeviceContext* context, GpuPipeline& pipeline) -> void;

        auto Release() -> void;

    private:
        Log& m_Log;

        ComPtr<ID3D11Buffer> m_VertexBuffer{};
        UINT m_Capacity{ 0 };
        UINT m_VertexCount{ 0 };
    };
}
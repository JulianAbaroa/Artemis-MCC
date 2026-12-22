module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.System:GpuPipeline;

import Common.Math.Type;
import Common.Log.System;
import Engine.Render.Type;
import std;

export namespace Engine::Render::System
{
    // Shaders, input layouts and fixed states of the map drawing.
    // Initialize it once, call UpdateCamera and Bind before each draw, and Release it on shutdown.
    class GpuPipeline
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using Log = Common::Log::System::Log;

        using Vertex = Engine::Render::Type::Vertex;
        using SphereInstance = Engine::Render::Type::SphereInstance;
        using MeshInstance = Engine::Render::Type::MeshInstance;
        using VertexLayout = Engine::Render::Type::VertexLayout;
        using SurfaceMode = Engine::Render::Type::SurfaceMode;
        using SceneStage = Engine::Render::Type::SceneStage;

        using Matrix = Common::Math::Type::Matrix;
        using Vec3 = Common::Math::Type::Vec3;
        using CameraConstants = Engine::Render::Type::CameraConstants;

        using MaskContext = Engine::Render::Type::MaskContext;

    public:
        // Strides of the vertex buffers.
        static constexpr UINT k_VertexStride{ sizeof(Vertex) };                 // Colored
        static constexpr UINT k_UnitVertexStride{ 3 * sizeof(float) };          // position only, slot 0 of the instanced layouts
        static constexpr UINT k_InstanceStride{ sizeof(SphereInstance) };       // SphereInstanced, slot 1
        static constexpr UINT k_MeshInstanceStride{ sizeof(MeshInstance) };     // MeshInstanced, slot 1

        explicit GpuPipeline(Log& log) : m_Log(log) {}
        ~GpuPipeline() = default;

        GpuPipeline(const GpuPipeline&) = delete;
        auto operator=(const GpuPipeline&) -> GpuPipeline& = delete;

        // Compiles the shaders and creates the buffers and states. Does nothing if already ready.
        // return: False if anything fails. Everything created is released.
        auto Initialize(ID3D11Device* device) -> bool;

        // Uploads the view projection matrix and the eye to the camera constant buffer, with the depth pull of SetDepthPull.
        auto UpdateCamera(ID3D11DeviceContext* context, const Matrix& viewProjection, const Vec3& eye) -> void;

        // Uploads the first person mask to the pixel stage and binds its depth copies (VW.6.y.2 B). The pixel shader skips the pixels
        // where the two copies differ, which are the pixels the game draws the first person arms on. With a mask that is not valid it
        // binds "mask off" and the shader skips nothing.
        // param targetWidth: Size of the render target, the mask is scaled by the ratio of the sizes when they differ.
        // param colorScale: The factor every pixel shader output RGB is multiplied by (FrameContext::ColorScale, VW.6.z.2). Alpha is not touched.
        // note: Call it before the draws and ClearMask after them. Does nothing if not ready.
        auto UpdateMask(ID3D11DeviceContext* context, const MaskContext& mask, std::uint32_t targetWidth, std::uint32_t targetHeight,
            float colorScale) -> void;

        // Unbinds the depth copies of the pixel stage, so the next CopyResource into them finds them free. Does nothing if not ready.
        auto ClearMask(ID3D11DeviceContext* context) -> void;

        // Sets the stage of the frame the next Bind and BindLines belong to (DA0414). The surfaces that write depth are drawn in the Opaque stage and the rest in
        // the Translucent one (DrawsInStage), and without a Translucent stage the Opaque one draws all. Without a call the stage is Opaque with no Translucent
        // stage, so everything is drawn.
        // param hasTranslucentStage: Whether the Translucent stage exists in this session (FrameContext::HasTranslucentStage).
        auto SetStage(SceneStage stage, bool hasTranslucentStage) -> void;

        // Sets the shaders and the states of the layout and surface for the next draws.
        // param alpha: Opacity of the Translucent surface. Ignored by the others.
        // return: False when nothing was bound because the surface is not drawn in the current stage or the pipeline is not ready: the pass skips its
        // draw. True when it is bound.
        // note: The caller binds the vertex buffers.
        [[nodiscard]] auto Bind(ID3D11DeviceContext* context, VertexLayout layout,
            SurfaceMode surface = SurfaceMode::Opaque, float alpha = 1.0f) -> bool;

        // Depth pull (DA0414): the vertex shaders give each vertex the depth it would have if it were wu world units closer to the eye (never past 0.9 of
        // its distance), with the same x, y and w. The depth of the game is about near over distance, so a rasterizer bias is not uniform in it and a pull in
        // world units is. 0 leaves the depth as it is. Negative values count as 0.
        // note: The value reaches the shader at the next Bind, or at the next UpdateCamera. It allocates nothing. MapService sets it before each pass.
        auto SetDepthPull(float wu) -> void;

        // Sets the width of the lines BindLines draws, in pixels at 1080 of height. It is scaled by the height of the target given to UpdateMask.
        auto SetLineWidth(float widthAtReference) -> void;

        // Like Bind, for the passes that draw a LINELIST: the geometry shader expands each segment to a rectangle of the line width in screen pixels
        // (VW.18, DA0385). The segment is clipped to the near plane before the divide, and each end keeps its own depth, so the depth test is the one of Bind.
        // The next Bind unbinds the geometry shader.
        // param alpha: Opacity of the Translucent surface (DA0403: a pass draws each block of its lines with its own opacity). Ignored by the others.
        // param widthScale: Factor of the line width of this call (DA0403: thin rays, thick bars). 1 is the width of SetLineWidth.
        // note: If the line shaders did not compile or were not created (logged once at Initialize), it is a plain Bind and the lines are one pixel wide.
        // return: Like Bind, False when the surface is not drawn in the current stage or the pipeline is not ready.
        [[nodiscard]] auto BindLines(ID3D11DeviceContext* context, VertexLayout layout, SurfaceMode surface = SurfaceMode::Opaque, float alpha = 1.0f,
            float widthScale = 1.0f) -> bool;

        auto Release() -> void;

    private:
        auto UploadCamera(ID3D11DeviceContext* context) -> void;

        Log& m_Log;

        bool m_IsReady{ false };
        SceneStage m_Stage{ SceneStage::Opaque };
        bool m_IsTranslucentStagePresent{ false };
        bool m_IsLineReady{ false };
        float m_LineWidth{ 1.0f };
        std::uint32_t m_TargetHeight{ 0 };
        std::uint32_t m_TargetWidth{ 0 };

        ComPtr<ID3D11VertexShader> m_VertexShader{};
        ComPtr<ID3D11PixelShader> m_PixelShader{};
        ComPtr<ID3D11GeometryShader> m_LineGeometryShader{};
        ComPtr<ID3D11PixelShader> m_LinePixelShader{};
        ComPtr<ID3D11InputLayout> m_InputLayout{};

        ComPtr<ID3D11VertexShader> m_InstancedVertexShader{};
        ComPtr<ID3D11InputLayout> m_InstancedInputLayout{};

        ComPtr<ID3D11VertexShader> m_MeshVertexShader{};
        ComPtr<ID3D11InputLayout> m_MeshInputLayout{};

        ComPtr<ID3D11Buffer> m_CameraBuffer{};
        CameraConstants m_Camera{};
        bool m_IsCameraDirty{ false };
        ComPtr<ID3D11Buffer> m_MaskBuffer{};
        ComPtr<ID3D11Buffer> m_LineBuffer{};

        ComPtr<ID3D11RasterizerState> m_Rasterizer{};
        ComPtr<ID3D11RasterizerState> m_DepthOnlyRasterizer{};
        ComPtr<ID3D11RasterizerState> m_WireframeRasterizer{};
        ComPtr<ID3D11DepthStencilState> m_DepthState{};
        ComPtr<ID3D11DepthStencilState> m_OverlayDepthState{};
        ComPtr<ID3D11BlendState> m_BlendState{};
        ComPtr<ID3D11BlendState> m_TranslucentBlendState{};
        ComPtr<ID3D11BlendState> m_NoColorBlendState{};

        auto CompileShaders(ID3D11Device* device) -> bool;
        auto CompileLineShaders(ID3D11Device* device) -> bool;
        auto CreateBuffers(ID3D11Device* device) -> bool;
        auto CreateStates(ID3D11Device* device) -> bool;
    };
}
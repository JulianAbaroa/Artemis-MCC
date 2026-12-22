module;

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

export module Engine.Render.Type;

import std;

export namespace Engine::Render::Type
{
    using PresentFunction = auto(__stdcall*)(IDXGISwapChain* swapChain,
        UINT syncInterval, UINT flags) -> HRESULT;

    using ResizeBuffersFunction = auto(__stdcall*)(IDXGISwapChain* swapChain,
        UINT bufferCount, UINT width, UINT height, DXGI_FORMAT newFormat,
        UINT swapChainFlags) -> HRESULT;

    // A HUD pass of the game (chud): void(uint32 user).
    using ChudDrawFunction = auto(__fastcall*)(std::uint32_t user) -> void;

    // The first person model pass of the game: void(void* camera, uint32 user, uint8 pass).
    using FirstPersonModelFunction = auto(__fastcall*)(void* camera, std::uint32_t user, std::uint8_t pass) -> void;

    // The pass 0x26DA08 between the entry and the exit of the first person draw: void(void* view, int32 pass).
    using FirstPersonDepthPassFunction = auto(__fastcall*)(void* view, std::int32_t pass) -> void;

    // The opaque color pass of the view 0x26E500: void(void* view).
    using OpaqueColorPassFunction = auto(__fastcall*)(void* view) -> void;

    // The game's test of a first person unit: bool(uint32 user, uint32 objectHandle).
    using IsFirstPersonUnitFunction = auto(__fastcall*)(std::uint32_t user, std::uint32_t objectHandle) -> bool;

    // The pass of the game that draws the transparent geometry after the opaque color pass (0x26ED8C), once per view.
    using TransparentPassFunction = auto(__fastcall*)(void* view) -> void;

    // TEMPORAL RE-H1: the pass list of objects 0x29A600, which draws the visible entries of one pass: void(uint32 pass, uint8 defer, uint8 mask, uint32 flags).
    using PassListFunction = auto(__fastcall*)(std::uint32_t pass, std::uint8_t defer, std::uint8_t mask, std::uint32_t flags) -> void;

    // Why the last completed frame did or did not draw the overlay at the scene point (the exit of the opaque color pass 0x26E500).
    enum class SceneStatus : std::uint8_t
    {
        NoSceneCall,        // the opaque color pass was not called in the frame (menu, pause without a draw) or its hook is not installed
        NotRequested,       // the Viewer did not request a scene draw (inactive): the call returned before measuring anything
        Drawn,              // a handler drew
        OtherThread,        // the pass ran on a thread other than Present
        NotReady,           // no targets, resizing or shutting down
        TargetMismatch,     // the bound target is not a texture of the size of the back buffer
        OtherDevice,        // the bound target belongs to another device than the store's
        SplitViewport,      // viewport 0 is not the whole target (split screen)
        Multisampled,       // the bound target has more than one sample
        Declined,           // the handlers did not draw
        OpaqueNotDrawn,     // the translucent stage found no draw of the opaque stage in the frame, so there is no depth of the overlay to follow
        TranslucentNoGameDepth, // the opaque stage drew in the depth of the game but the translucent point has no depth stencil bound: nothing is drawn there
        Failed              // a handler threw
    };

    // Where the overlay was drawn in the last completed Present frame.
    enum class DrawPlace : std::uint8_t
    {
        None,       // nowhere: the reason is the SceneStatus
        Scene       // inside the frame, at the exit of the opaque color pass 0x26E500
    };

    // What the scene point measured about the render target bound in slot 0 and the viewport. Only reads, never drawn from.
    struct SceneTargetSample
    {
        bool IsSameThread{ false };     // it ran on the thread of Present. When false the next fields are not read
        bool HasTarget{ false };        // a render target was bound in slot 0
        bool IsSameDevice{ false };     // that target belongs to the device of the store
        bool HasViewport{ false };
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };
        std::uint32_t Format{ 0 };      // DXGI_FORMAT of the target view
        std::uint32_t SampleCount{ 1 }; // samples of the target texture
        float ViewportX{ 0.0f }, ViewportY{ 0.0f }, ViewportWidth{ 0.0f }, ViewportHeight{ 0.0f };
    };

    // Name of a DXGI format the render passes use (color and depth). return: Null for the others.
    inline auto FormatName(std::uint32_t format) -> const char*
    {
        switch (format)
        {
        case DXGI_FORMAT_R8G8B8A8_TYPELESS:         return "R8G8B8A8_TYPELESS";
        case DXGI_FORMAT_R8G8B8A8_UNORM:            return "R8G8B8A8_UNORM";
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:       return "R8G8B8A8_UNORM_SRGB";
        case DXGI_FORMAT_B8G8R8A8_UNORM:            return "B8G8R8A8_UNORM";
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:       return "B8G8R8A8_UNORM_SRGB";
        case DXGI_FORMAT_R10G10B10A2_UNORM:         return "R10G10B10A2_UNORM";
        case DXGI_FORMAT_R16G16B16A16_FLOAT:        return "R16G16B16A16_FLOAT";
        case DXGI_FORMAT_R11G11B10_FLOAT:           return "R11G11B10_FLOAT";
        case DXGI_FORMAT_R32_TYPELESS:              return "R32_TYPELESS";
        case DXGI_FORMAT_D32_FLOAT:                 return "D32_FLOAT";
        case DXGI_FORMAT_R32_FLOAT:                 return "R32_FLOAT";
        case DXGI_FORMAT_R24G8_TYPELESS:            return "R24G8_TYPELESS";
        case DXGI_FORMAT_D24_UNORM_S8_UINT:         return "D24_UNORM_S8_UINT";
        case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:     return "R24_UNORM_X8_TYPELESS";
        case DXGI_FORMAT_R32G8X24_TYPELESS:         return "R32G8X24_TYPELESS";
        case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:      return "D32_FLOAT_S8X24_UINT";
        case DXGI_FORMAT_R16_TYPELESS:              return "R16_TYPELESS";
        case DXGI_FORMAT_D16_UNORM:                 return "D16_UNORM";
        default:                                    return nullptr;
        }
    }

    // The color target in slot 0: its texture and its view.
    struct ColorTargetInfo
    {
        bool HasTarget{ false };
        bool IsSameDevice{ false };     // the target belongs to the device of the store
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };
        std::uint32_t ResourceFormat{ 0 };  // DXGI_FORMAT of the texture
        std::uint32_t ViewFormat{ 0 };      // DXGI_FORMAT of the view (0 = same as the texture)
        std::uint32_t SampleCount{ 1 };     // samples of the texture
    };

    // Layout of the vertex data of a draw. Each one has its own input layout and vertex shader.
    enum class VertexLayout : std::uint8_t
    {
        Colored,            // Vertex per vertex
        SphereInstanced,    // unit mesh positions plus a SphereInstance per instance
        MeshInstanced       // unit mesh positions plus a MeshInstance per instance
    };

    // How a draw is blended and depth tested.
    enum class SurfaceMode : std::uint8_t
    {
        Opaque,         // depth test and depth write (the depth is reversed: near 1, far 0, the test is greater or equal)
        Overlay,        // depth test without depth write
        Translucent,    // depth test without depth write, blended by alpha
        DepthOnly,      // depth test and depth write, no color written, pushed away from the camera so the wireframe of the same mesh wins
        Wireframe       // depth test without depth write, wireframe lines (the depth pull of the vertex shaders applies, as to every surface)
    };

    // Depth pull (DA0414): the constant buffer b0 of the vertex shaders, 80 bytes as the shader declares it. The shader gives each vertex
    // the depth it would have if it were Pull world units closer to the eye, with the same x, y and w.
    struct CameraConstants
    {
        std::array<float, 16> ViewProjection{};
        float EyeX{};
        float EyeY{};
        float EyeZ{};
        float Pull{};       // world units, 0 leaves the depth as it is
    };
    static_assert(sizeof(CameraConstants) == 80);

    // The depth pull in world units of the models of the objects (bipeds, vehicles, weapons, they stand for the real object, so they must win its depth)
    // and of everything else (lines and the rest, small so they do not show through near walls). Measured in game (DA0414).
    inline constexpr float k_DepthPullObjects{ 0.15f };
    inline constexpr float k_DepthPullLines{ 0.02f };

    // The pull never gets closer to the eye than this fraction of the distance, so a point never crosses the camera.
    inline constexpr float k_MaxPullFraction{ 0.9f };

    // Distances under this are not pulled, the direction to the eye is undefined there.
    inline constexpr float k_MinPullDistance{ 0.0001f };

    // return: How far a point at the given distance from the eye is moved toward it: the pull bounded by the fraction of the distance, 0 for a pull
    // that is not positive. Mirrors the vertex shaders.
    constexpr auto PulledDistance(float distance, float pull) -> float
    {
        if (!(pull > 0.0f) || !(distance > k_MinPullDistance)) return 0.0f;

        const float limit{ k_MaxPullFraction * distance };
        return pull < limit ? pull : limit;
    }

    // return: The point moved toward the eye by PulledDistance. Mirrors the vertex shaders.
    inline auto PullTowardEye(const std::array<float, 3>& point, const std::array<float, 3>& eye, float pull) -> std::array<float, 3>
    {
        const float dx{ eye[0] - point[0] };
        const float dy{ eye[1] - point[1] };
        const float dz{ eye[2] - point[2] };
        const float distance{ std::sqrt(dx * dx + dy * dy + dz * dz) };
        const float moved{ PulledDistance(distance, pull) };
        if (moved == 0.0f) return point;

        const float scale{ moved / distance };
        return { point[0] + dx * scale, point[1] + dy * scale, point[2] + dz * scale };
    }

    // The two points of the frame where the overlay draws (DA0414): the exit of the opaque color pass 0x26E500 and the exit of the transparent pass 0x26ED8C.
    enum class SceneStage : std::uint8_t
    {
        Opaque,         // the world is drawn, the sky and the transparents are not: the surfaces that write depth
        Translucent     // the game transparents (ocean, sky, glass) are drawn: the surfaces that do not write depth
    };

    inline constexpr std::size_t k_SceneStageCount{ 2 };

    // The one rule that shares the surfaces between the two stages. A surface that writes depth (Opaque, DepthOnly) draws in the Opaque stage, the others
    // (Translucent, Overlay, Wireframe) in the Translucent one, where the transparents of the game no longer paint over them. Without the Translucent
    // stage (its hook is not installed) the Opaque stage draws everything.
    // param hasTranslucentStage: Whether the Translucent stage exists in this session.
    // return: Whether a surface is drawn in the stage.
    constexpr auto DrawsInStage(SceneStage stage, SurfaceMode surface, bool hasTranslucentStage) -> bool
    {
        if (!hasTranslucentStage) return stage == SceneStage::Opaque;

        const bool writesDepth{ surface == SurfaceMode::Opaque || surface == SurfaceMode::DepthOnly };
        return writesDepth == (stage == SceneStage::Opaque);
    }

    struct Vertex
    {
        float X{}, Y{}, Z{};
        float R{}, G{}, B{};
    };

    // Sphere drawn by instancing a unit sphere.
    struct SphereInstance
    {
        float X{}, Y{}, Z{}, Radius{};  // center and radius
        float R{}, G{}, B{};
    };

    // Mesh drawn by instancing a unit mesh.
    struct MeshInstance
    {
        std::array<float, 12> Transform{};  // 3 rows of 4 floats, the last row is implicit
        float R{}, G{}, B{};
        float Padding{};                    // pads the instance to 64 bytes
    };

    // Addresses of the IDXGISwapChain methods to hook. Null when not located.
    struct SwapChainAddresses
    {
        void* Present{ nullptr };
        void* ResizeBuffers{ nullptr };
    };

    // The passes of 0x26DA08 that draw the first person arms and weapon in the depth of the view (VW.6.y.2 A5, A6, E). The game draws them in
    // the first call with pass 0xB, or, when a mesh of the previous frame sets a flag of its shader (a Ghost, a Revenant, the fuel rod), in the
    // first call with pass 0 after the scene. The overlay mask is made around both.
    inline constexpr std::int32_t k_FirstPersonMaskPass{ 0xB };
    inline constexpr std::int32_t k_FirstPersonZeroPass{ 0 };

    // The copies of the overlay mask: the depth around the call with pass 0xB and the depth around the call with pass 0. Each one is a pair of
    // textures taken before and after the call.
    enum class MaskPairKind : std::uint8_t
    {
        DepthB,
        DepthZero
    };

    inline constexpr std::size_t k_MaskPairCount{ 2 };

    // Fixed slots of the overlay mask in the pixel stage of the map shaders (VW.6.y.2 B, E): the before and after copy of each pair
    // (shader resources, consecutive from slot 0 in the order of MaskPairKind) and the constant buffer with the sizes and flags.
    inline constexpr UINT k_MaskSlotCount{ static_cast<UINT>(k_MaskPairCount) * 2 };
    inline constexpr UINT k_MaskBufferSlot{ 1 };

    // Slot of the constant buffer of the line geometry shader (VW.18, DA0385): the size of the target and the half width of the line in pixels.
    inline constexpr UINT k_LineBufferSlot{ 2 };

    // The height of the target the width of a line is chosen for: the width scales with the real height, so a video at another resolution looks the same.
    inline constexpr float k_LineReferenceHeight{ 1080.0f };

    // return: The width in pixels of a line of the given width at the reference height, in a target of the given height. Never under one pixel, and one
    // pixel for a target without height.
    constexpr auto ScaledLineWidth(float widthAtReference, std::uint32_t targetHeight) -> float
    {
        if (targetHeight == 0) return 1.0f;

        const float scaled{ widthAtReference * static_cast<float>(targetHeight) / k_LineReferenceHeight };
        return scaled < 1.0f ? 1.0f : scaled;
    }

    // return: The shader resource slot of the copy before (PreSlot) or after (PostSlot) the call of the pair.
    constexpr auto MaskPreSlot(MaskPairKind kind) -> UINT
    {
        return static_cast<UINT>(kind) * 2;
    }

    constexpr auto MaskPostSlot(MaskPairKind kind) -> UINT
    {
        return static_cast<UINT>(kind) * 2 + 1;
    }

    // What to do with the mask textures of a pair at Present (RenderService::PlanMask).
    enum class MaskPlan : std::uint8_t
    {
        Keep,       // nothing to do
        Create,     // make the textures (again) from the wanted description
        Release     // the mask is not requested any more
    };

    // Where the pass 0 copy takes its resource from (VW.6.y.2 E).
    enum class MaskSource : std::uint8_t
    {
        Bound,      // the depth stencil bound at the entry of the call
        Saved,      // none bound: the one of the call with pass 0xB of the same frame (the same resource in the whole view)
        None        // neither: the pair is not copied in this call
    };

    // return: The resource the pass 0 copy uses. The bound one wins, as the game writes there when it binds one.
    constexpr auto ChooseZeroMaskSource(bool isBound, bool isSaved) -> MaskSource
    {
        if (isBound) return MaskSource::Bound;
        return isSaved ? MaskSource::Saved : MaskSource::None;
    }

    // One pair of copies of the mask for the overlay. Without IsValid the pair is not used.
    struct MaskPairView
    {
        bool IsValid{ false };                                  // the copies were taken in the frame this context is for
        ID3D11ShaderResourceView* Pre{ nullptr };               // the texture at the entry of the call
        ID3D11ShaderResourceView* Post{ nullptr };              // the texture at the exit of the call
        std::uint32_t Width{ 0 };                               // size of the copies, which may differ from the target
        std::uint32_t Height{ 0 };
    };

    // The textures of one pair of the overlay mask (VW.6.y.2 B, E): the copy before and after the call, their shader resource views, the
    // description of the resource the pair is made from, the description wanted and whether a creation was attempted for it.
    // note: Touched on the thread of Present only (the detours copy there too), no lock.
    struct MaskTextures
    {
        Microsoft::WRL::ComPtr<ID3D11Texture2D> Pre{};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> Post{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> PreView{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> PostView{};
        Microsoft::WRL::ComPtr<ID3D11Resource> Source{};        // the resource of the call in flight, so the exit copies the same one
        D3D11_TEXTURE2D_DESC Desc{};                            // the description of the last attempt
        std::optional<D3D11_TEXTURE2D_DESC> Wanted{};           // the description noted when the copies could not be taken
        bool IsAttempted{ false };
    };

    // The first person arms as pairs of copies taken around the passes that draw them (VW.6.y.2 B, E). The overlay skips the texels where any
    // valid pair differs between its two copies.
    struct MaskContext
    {
        std::array<MaskPairView, k_MaskPairCount> Pairs{};
    };

    // The constant buffer b1 of the pixel shader, 32 bytes as the shader declares it.
    struct MaskConstants
    {
        std::uint32_t DepthBWidth{ 1 };
        std::uint32_t DepthBHeight{ 1 };
        std::uint32_t DepthZeroWidth{ 1 };
        std::uint32_t DepthZeroHeight{ 1 };
        std::uint32_t TargetWidth{ 1 };
        std::uint32_t TargetHeight{ 1 };
        std::uint32_t ValidFlags{ 0 };      // bit i: the pair of MaskPairKind i is used
        float ColorScale{ 1.0f };           // the pixel shader multiplies the RGB it outputs by it (VW.6.z.2)
    };
    static_assert(sizeof(MaskConstants) == 32);

    // return: Whether the pair can be sampled: valid, both views, a size and a target size, so the shader never divides by zero.
    constexpr auto IsMaskPairUsable(const MaskPairView& pair, std::uint32_t targetWidth, std::uint32_t targetHeight) -> bool
    {
        return pair.IsValid && pair.Pre != nullptr && pair.Post != nullptr && pair.Width != 0 && pair.Height != 0 && targetWidth != 0 &&
            targetHeight != 0;
    }

    // Makes the constants of the pixel shader of a mask.
    // param colorScale: The factor of the RGB output (the scene color scale, 1 outside the scene). It does not depend on the mask.
    // return: The flags hold the usable pairs only, and the sizes of a pair that is not usable stay 1.
    inline auto MakeMaskConstants(const MaskContext& mask, std::uint32_t targetWidth, std::uint32_t targetHeight, float colorScale = 1.0f)
        -> MaskConstants
    {
        MaskConstants constants{};
        constants.ColorScale = colorScale;

        for (std::size_t i{ 0 }; i < k_MaskPairCount; ++i)
        {
            const MaskPairView& pair{ mask.Pairs[i] };
            if (!IsMaskPairUsable(pair, targetWidth, targetHeight)) continue;

            constants.ValidFlags |= 1u << i;

            switch (static_cast<MaskPairKind>(i))
            {
            case MaskPairKind::DepthB:
                constants.DepthBWidth = pair.Width;
                constants.DepthBHeight = pair.Height;
                break;

            case MaskPairKind::DepthZero:
                constants.DepthZeroWidth = pair.Width;
                constants.DepthZeroHeight = pair.Height;
                break;
            }
        }

        if (constants.ValidFlags != 0)
        {
            constants.TargetWidth = targetWidth;
            constants.TargetHeight = targetHeight;
        }

        return constants;
    }

    // What the handlers receive on each render event.
    struct FrameContext
    {
        ID3D11Device* Device{ nullptr };
        ID3D11DeviceContext* Context{ nullptr };
        ID3D11RenderTargetView* RenderTarget{ nullptr };
        ID3D11DepthStencilView* DepthStencil{ nullptr };  // may be null if its creation failed
        bool IsGameDepth{ false };  // DepthStencil is the depth of the game: the overlay must not clear it
        SceneStage Stage{ SceneStage::Opaque };     // the point of the frame the scene handlers run at
        bool HasTranslucentStage{ false };          // the Translucent stage exists in this session, so the surfaces are shared between the stages
        HWND Window{ nullptr };

        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };

        MaskContext Mask{};     // the first person mask of this frame, used by the overlay passes

        // Factor the 3D passes of the overlay multiply the RGB they output by (VW.6.z.2). 1 everywhere but at the scene point, where the HDR target is not
        // in the 0..1 range of the back buffer.
        float ColorScale{ 1.0f };
    };

    using FrameHandler = std::function<void(const FrameContext&)>;

    // Handler that draws the 3D passes of the overlay at the scene point. return: True if it drew.
    using SceneHandler = std::function<bool(const FrameContext&)>;

    // A read-only probe at the exit of a pass of the scene points (RE-G1c): it gets the stage.
    using SceneProbeHandler = std::function<void(SceneStage)>;
    using ShutdownCallback = std::function<void()>;

    // CPU time of the last Present on its thread, to tell the work of the frame from the wait for the GPU.
    struct PresentTimes
    {
        // The work of Artemis inside the hook before the call of the game (frame boundaries and the Viewer overlay).
        float ArtemisMicroseconds{ 0.0f };
        // The call of the original Present: long when the GPU is behind (the queue of frames is full) or for the vertical sync.
        float PresentMicroseconds{ 0.0f };
    };

    // Longest wait of a render hook for the frame in flight when it is removed.
    inline constexpr std::chrono::milliseconds k_IdleTimeout{ 1000 };

    // Time between disabling the hooks of a detour and draining them: a thread past the jump but not yet inside its HookScope reaches the scope first.
    inline constexpr std::chrono::milliseconds k_DisableGrace{ 20 };

    // Whether a copy made from a can take the content of a texture of description b.
    inline auto IsSameTextureDesc(const D3D11_TEXTURE2D_DESC& a, const D3D11_TEXTURE2D_DESC& b) -> bool
    {
        return a.Width == b.Width && a.Height == b.Height && a.MipLevels == b.MipLevels && a.ArraySize == b.ArraySize &&
            a.Format == b.Format && a.SampleDesc.Count == b.SampleDesc.Count && a.SampleDesc.Quality == b.SampleDesc.Quality;
    }

    // Which depth stencil the scene point gave the overlay in the last frame.
    enum class SceneDepthMode : std::uint8_t
    {
        Own,                // the depth of the overlay (the game bound no depth stencil), the fallback
        GameBound,          // the depth stencil the game had bound, writable
        GameWritableView,   // a view of the resource of the game depth made by the render service, because the bound one is read only (Opaque stage)
        GameReadOnly,       // the read only depth stencil the game had bound, as it is: the Translucent stage writes no depth, so it needs no writable view
        Failed              // the view could not be made, the depth of the overlay is used
    };

    // return: How a stage of the scene gets the game depth. Failed is never returned: it is what a creation that fails turns GameWritableView into.
    // note: Only the Opaque stage writes depth, so only it needs a writable view when the bound depth stencil is read only. Binding a writable view of the
    // resource unbinds it from any shader resource slot the game reads it in, and the state guard restores only some of them, so the Translucent stage
    // uses the read only one as it is.
    constexpr auto ChooseSceneDepthMode(bool hasDepthStencil, bool isReadOnly, SceneStage stage) -> SceneDepthMode
    {
        if (!hasDepthStencil) return SceneDepthMode::Own;
        if (!isReadOnly) return SceneDepthMode::GameBound;

        return stage == SceneStage::Translucent ? SceneDepthMode::GameReadOnly : SceneDepthMode::GameWritableView;
    }

    // return: Whether the flags of a depth stencil view make the depth read only.
    constexpr auto IsReadOnlyDepth(std::uint32_t flags) -> bool
    {
        return (flags & D3D11_DSV_READ_ONLY_DEPTH) != 0;
    }

    constexpr auto SceneDepthModeName(SceneDepthMode mode) -> const char*
    {
        switch (mode)
        {
        case SceneDepthMode::Own: return "own";
        case SceneDepthMode::GameBound: return "game, bound view";
        case SceneDepthMode::GameWritableView: return "game, writable view";
        case SceneDepthMode::GameReadOnly: return "game, read only view";
        case SceneDepthMode::Failed: return "failed, own";
        }

        return "?";
    }
}
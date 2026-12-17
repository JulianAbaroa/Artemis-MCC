module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostOcclusion;

import :GhostHiZ;

import Common.Math.Type;
import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostOcclusionSlot;

    using Engine::Render::DrawCapture::Type::k_GhostOcclusionRingFrames;
}

export namespace Engine::Render::DrawCapture::System
{
    // The occlusion of the ghosts by depth (R3 GPU, oclusion). At the end of the color pass of the ghosts the depth of the game is copied, a compute shader
    // writes the farthest depth of each tile of the viewport (reversed Z: the smallest value) and the tiles go to a staging copy of a ring. The start of each
    // frame maps the oldest waiting copy without waiting (DO_NOT_WAIT), builds the levels of the grid from it and keeps it with the camera of its frame. The
    // list of the frame asks IsOccluded of each object in the view: a sphere behind every tile it covers was hidden in that frame.
    // note: Render thread only, immediate context of the game. Nothing is made until the first capture, and Release (device change, Stop) lets it all go.
    // The compute state of the game goes back after the dispatch.
    class GhostOcclusion
    {
    private:
        using Vec3 = Common::Math::Type::Vec3;
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;
        using GhostOcclusionCounts = Engine::Render::DrawCapture::Type::GhostOcclusionCounts;
        using GhostOcclusionGrid = Engine::Render::DrawCapture::Type::GhostOcclusionGrid;

    public:
        GhostOcclusion() = default;
        ~GhostOcclusion() = default;

        GhostOcclusion(const GhostOcclusion&) = delete;
        auto operator=(const GhostOcclusion&) -> GhostOcclusion& = delete;

        // The start of a frame: a device other than the one of the resources lets them go, then the waiting readbacks that are ready are taken, the oldest
        // first, and the newest becomes the grid.
        auto OnFrame(ID3D11Device* device, ID3D11DeviceContext* context) -> void;

        // Takes the depth bound to the context (the one the ghosts were colored with) for the frame and camera given. Does nothing without a depth bound, with
        // every slot waiting, or after a failure (counted).
        auto Capture(ID3D11Device* device, ID3D11DeviceContext* context, std::uint32_t frame, const GameCamera& camera) -> void;

        // return: The newest grid and the camera of its frame, when it is at most k_GhostOcclusionMaxAge frames older than frame and the camera has not moved
        // nor turned past k_GhostOcclusionMaxMove and k_GhostOcclusionMinTurnDot since (counted either way). Null otherwise.
        auto UseGrid(std::uint32_t frame, const std::optional<GameCamera>& camera) -> const GhostOcclusionGrid*;

        // return: The camera of the grid UseGrid gave.
        auto GetGridCamera() const -> const GameCamera&;

        // GR9b A: asks for the Hi-Z pyramid on the GPU to be made after each capture (off by default: nothing is made and Capture is as before).
        auto SetBuildingPyramid(bool isBuilding) -> void;

        // return: The pyramid of the last capture and its camera. Valid when IsReady, and only on the render thread.
        auto GetPyramid() const -> const GhostHiZ&;

        // Counts one object tested, and found behind the depth or not.
        auto CountTest(bool isOccluded) -> void;

        // return: What the occlusion did since the last call. Forgets it.
        auto TakeCounts() -> GhostOcclusionCounts;

        // return: A line on the depth taken (its format and size, the viewport and the grid) or why there is none, for the log.
        auto Describe() const -> std::string;

        // Lets go of every resource and forgets the grid.
        auto Release() -> void;

        // Builds the levels of the grid from its level 0 (Widths, Heights and Levels hold only that level).
        static auto BuildLevels(GhostOcclusionGrid& grid) -> void;

        // return: Whether the sphere is behind every tile it covers for the camera: its nearest depth (reversed Z: the largest) is smaller than the farthest
        // depth of the tiles under its rectangle on the screen, grown by one tile. A sphere that reaches the camera, leaves the viewport or has no radius is not.
        static auto IsOccluded(const GhostOcclusionGrid& grid, const GameCamera& camera, const Vec3& center, float radius) -> bool;

        // return: The level where the tiles x0..x1 by y0..y1 (level 0 indexes, inclusive) are at most 2 by 2 values, or the last level when none is. The shader of the
        // test on the GPU does the same.
        static auto ChooseLevel(std::uint32_t x0, std::uint32_t y0, std::uint32_t x1, std::uint32_t y1, std::size_t levelCount) -> std::size_t;

        // return: The game depth (reversed Z) of a point at that distance along the view: (M22 * -distance + M32) / distance.
        static auto ToGameDepth(const GameCamera& camera, float distance) -> float;

    private:
        std::array<GhostOcclusionSlot, k_GhostOcclusionRingFrames> m_Slots{};
        std::array<GameCamera, k_GhostOcclusionRingFrames> m_SlotCameras{};
        // The device the resources were made on (identity only, never called through).
        ID3D11Device* m_Device{ nullptr };
        bool m_IsUnavailable{ false };
        bool m_IsBuildingPyramid{ false };
        GhostHiZ m_HiZ{};
        std::string m_Reason{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_Shader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Constants{};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_DepthCopy{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_DepthView{};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_Tiles{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_TilesView{};
        D3D11_TEXTURE2D_DESC m_DepthDesc{};
        std::uint32_t m_TilesWidth{ 0 };
        std::uint32_t m_TilesHeight{ 0 };
        std::size_t m_Next{ 0 };
        bool m_IsGridReady{ false };
        GhostOcclusionGrid m_Grid{};
        GameCamera m_GridCamera{};
        GhostOcclusionCounts m_Counts{};

        // return: Whether the shader and its constants exist (made now if needed). A failure leaves the occlusion unavailable until Release.
        auto CreateShader(ID3D11Device* device) -> bool;

        // return: Whether the copy of the depth, its view and the tiles fit the depth and viewport given (made again when they do not).
        auto EnsureTextures(ID3D11Device* device, const D3D11_TEXTURE2D_DESC& depth, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> bool;

        // Takes the oldest waiting readback when it is ready. return: Whether one was taken.
        auto TakeReadback(ID3D11DeviceContext* context) -> bool;
    };
}
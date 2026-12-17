module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostHiZ;

import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // The Hi-Z pyramid of the depth on the GPU (GR9b A): from the tiles of GhostOcclusion (the farthest depth of each tile, reversed Z: the smallest value) one
    // texture of mips where level k holds, per texel, the smallest value of the tiles it covers (the same values as GhostOcclusion::BuildLevels, which is its
    // reference). The texture is as large as the next power of two of each side, only the real size of each level is written, and a texel outside it is not read.
    // Nothing goes back to the CPU. The first Build of a device runs SelfTest, and a failure leaves the pyramid unavailable until Release.
    // note: Render thread only, immediate context of the game. The compute state of the game goes back after the dispatches.
    class GhostHiZ
    {
    private:
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;
        using GhostHiZInfo = Engine::Render::DrawCapture::Type::GhostHiZInfo;

    public:
        GhostHiZ() = default;
        ~GhostHiZ() = default;

        GhostHiZ(const GhostHiZ&) = delete;
        auto operator=(const GhostHiZ&) -> GhostHiZ& = delete;

        // Copies the tiles into level 0 and reduces the other levels, one dispatch each.
        // param tiles: A texture R32_FLOAT of tilesWidth by tilesHeight, no longer written while this runs.
        // return: Whether the pyramid is ready for that frame and camera (false: no device, a failure, or the self test failed).
        auto Build(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11Texture2D* tiles, std::uint32_t tilesWidth, std::uint32_t tilesHeight, std::uint32_t frame,
            const std::array<float, 4>& viewport, const GameCamera& camera) -> bool;

        // return: Whether Build made the pyramid and it still holds.
        auto IsReady() const -> bool;

        // return: The frame, viewport and camera of the pyramid. Valid when IsReady.
        auto GetInfo() const -> const GhostHiZInfo&;

        // return: A view of every level (Load(x, y, level)), or null when it is not ready. Not owned.
        auto GetView() const -> ID3D11ShaderResourceView*;

        // return: Why the pyramid cannot be made, or empty.
        auto GetReason() const -> const std::string&;

        // Lets go of every resource and forgets the frame.
        auto Release() -> void;

        // Makes a pyramid of tiles with known values and compares every level, read back, with GhostOcclusion::BuildLevels. The default size is odd on both sides, so
        // every level has a last row and column of its own.
        // return: Empty when they are equal, otherwise what failed.
        static auto SelfTest(ID3D11Device* device, ID3D11DeviceContext* context, std::uint32_t tilesWidth = 37, std::uint32_t tilesHeight = 19) -> std::string;

        // return: How many levels a pyramid of tiles of that size has (down to 1 by 1).
        static auto CountLevels(std::uint32_t width, std::uint32_t height) -> std::uint32_t;

    private:
        // The device the resources were made on (identity only, never called through).
        ID3D11Device* m_Device{ nullptr };
        bool m_IsTested{ false };
        bool m_IsUnavailable{ false };
        bool m_IsReady{ false };
        std::string m_Reason{};
        GhostHiZInfo m_Info{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_Shader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Constants{};
        Microsoft::WRL::ComPtr<ID3D11Texture2D> m_Pyramid{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_View{};
        std::vector<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>> m_LevelViews{};
        std::vector<Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView>> m_LevelUnordered{};
        std::uint32_t m_Width{ 0 };
        std::uint32_t m_Height{ 0 };

        // return: Whether the shader and its constants exist (made now if needed).
        auto CreateShader(ID3D11Device* device) -> bool;

        // return: Whether the texture and its views fit tiles of that size (made again when they do not).
        auto EnsureTexture(ID3D11Device* device, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> bool;

        // The copy of the tiles and the dispatches, with no test and no check of the state.
        auto Reduce(ID3D11DeviceContext* context, ID3D11Texture2D* tiles, std::uint32_t tilesWidth, std::uint32_t tilesHeight) -> void;
    };
}
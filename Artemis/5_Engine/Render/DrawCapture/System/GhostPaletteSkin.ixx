module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostPaletteSkin;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // GR9b G: the palettes of the members of the groups built from nodes, built on the GPU. The CPU uploads the nodes of each member (and once the layout of its
    // definition) instead of its whole palette, and one dispatch writes the palettes into the buffer the rows read: one thread per float4 of a palette, which finds
    // its job (one per member) by binary search like the rows do. A word of a palette is the one of the palette of the first object of the group, except the header
    // of the layout and the matrices after it, each one composed from the node of the member and the inverse of the layout (the arithmetic of ComposeSkin, in the same
    // order and without fused operations, so the GPU gives the same floats as the CPU).
    // The pure functions are the reference of the shader, the same arithmetic one word at a time.
    // GR9b G2: the nodes of the members are packed (PackNode, 32 bytes instead of 52), only the ones the matrices use, and each group of the dispatch starts its search
    // from the job of its first thread (a table the CPU writes) instead of searching all the jobs. A packed palette is not the one of the CPU to the bit: the axes are
    // rounded to 1 / 32767 and up is made again, which moves a matrix by about 1e-4 of its size.
    // note: Render thread only, immediate context of the game. The compute state of the game goes back after the dispatch.
    class GhostPaletteSkin
    {
    private:
        using GhostSkinJob = Engine::Render::DrawCapture::Type::GhostSkinJob;
        using GhostSkinLayout = Engine::Render::DrawCapture::Type::GhostSkinLayout;
        using BoneMatrix = Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;

    public:
        GhostPaletteSkin() = default;
        ~GhostPaletteSkin() = default;

        GhostPaletteSkin(const GhostPaletteSkin&) = delete;
        auto operator=(const GhostPaletteSkin&) -> GhostPaletteSkin& = delete;

        // return: Whether the palettes of a layout can be built on the GPU: it is valid, its header, nodes and inverses have their sizes and every matrix has a node of it.
        static auto IsLayoutSkinnable(const GhostSkinLayout& layout) -> bool;

        // return: Whether the palette of a member can be built on the GPU from a layout that can (IsLayoutSkinnable): the member has a node for each node of the layout and
        // the header and the matrices fit in the palette of the first object (of leadBytes bytes) from headerOffset, a multiple of 4.
        static auto CanSkin(const GhostSkinLayout& layout, std::size_t nodes, std::size_t leadBytes, std::size_t headerOffset) -> bool;

        // Writes a node packed as the shader reads it (k_SkinPackedNodeBytes): the scale, the translation, then forward and left as signed 16 bit numbers of
        // k_SkinAxisUnit, each axis in two words (the third number alone in the low half of the second). A mirrored rotation is written turned with the scale negated,
        // so forward x left is always up.
        // param out: k_SkinPackedNodeBytes bytes.
        static auto PackNode(const BoneMatrix& node, std::uint8_t* out) -> void;

        // return: The 32 bit word at byte at (a multiple of 4) of the palette of a job, read from the source as the shader reads it.
        static auto ReadWord(std::span<const std::uint8_t> source, const GhostSkinJob& job, std::uint32_t at) -> std::uint32_t;

        // Writes what the shader writes for the jobs (the reference of the shader): every float4 of the palette of each job at its destination of out.
        // param out: The buffer of the palettes, at least to the end of the last job.
        static auto BuildReference(std::span<const std::uint8_t> source, std::span<const GhostSkinJob> jobs, std::span<std::uint8_t> out) -> void;

        // Builds the palettes of the jobs with one dispatch. The compute state of the engine is put back.
        // param source: The view of the source (the jobs at jobsOffset, k_SkinJobBytes each, and the data they point at).
        // param palettes: The buffer of the palettes, written at the destination of each job.
        // param threads: The float4 of the palettes of all the jobs (the last job ends there).
        // param groupsOffset: Where the job of the first thread of each group of k_SkinGroupThreads is in the source (one word each).
        // return: Whether it ran. A failure leaves the palettes of the jobs unwritten.
        auto Run(ID3D11Device* device, ID3D11DeviceContext* context, ID3D11ShaderResourceView* source, ID3D11UnorderedAccessView* palettes, std::uint32_t jobs,
            std::uint32_t threads, std::uint32_t jobsOffset, std::uint32_t groupsOffset) -> bool;

        // return: Why the last Run that failed did (empty before any failure).
        auto GetReason() const -> const std::string&;

        // Lets go of every resource.
        auto Release() -> void;

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_Shader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Constants{};
        std::string m_Reason{};

        // return: Whether the shader and its constants exist (made now if needed).
        auto CreateResources(ID3D11Device* device) -> bool;
    };
}
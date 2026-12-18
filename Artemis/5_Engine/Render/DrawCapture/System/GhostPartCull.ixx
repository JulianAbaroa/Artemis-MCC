module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GhostPartCull;

import :GhostHiZ;
import :GhostOcclusion;

import Engine.Base.Memory.Type;
import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // The culling of the parts of the ghosts on the GPU (GR9b B): for each member of each job of the frame, the world box of its part (the union over the matrices the part
    // uses, made from the rows of the member, a bit larger) is tested against the view of the frame and against the pyramid of the depth of the frame before (GhostHiZ,
    // projected with ITS camera). The verdict of each member goes to a list (1 visible, 0 not), job after job, and a few counters are added up. Anything that cannot be
    // tested (no box, rows that do not reach, a box that crosses the near plane, no pyramid, a value that is not a number) is visible.
    // The pure functions are the reference of the shader, the same arithmetic one member at a time.
    // note: Render thread only, immediate context of the game. The compute state of the game goes back after the dispatch.
    class GhostPartCull
    {
    private:
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;
        using GhostCullConstants = Engine::Render::DrawCapture::Type::GhostCullConstants;
        using GhostCullJob = Engine::Render::DrawCapture::Type::GhostCullJob;
        using GhostCullVerdict = Engine::Render::DrawCapture::Type::GhostCullVerdict;
        using GhostCullView = Engine::Render::DrawCapture::Type::GhostCullView;
        using GhostOcclusionGrid = Engine::Render::DrawCapture::Type::GhostOcclusionGrid;
        using GhostPartBox = Engine::Render::DrawCapture::Type::GhostPartBox;
        using GhostRowJob = Engine::Render::DrawCapture::Type::GhostRowJob;

    public:
        GhostPartCull() = default;
        ~GhostPartCull() = default;

        GhostPartCull(const GhostPartCull&) = delete;
        auto operator=(const GhostPartCull&) -> GhostPartCull& = delete;

        // Writes the box of a part at the end of the table the shader reads: a record (where its matrices start and how many), then one entry per matrix (its index in the
        // palette and its box in the space of the model).
        // return: Where the record is in the table (a multiple of 16), or k_NoPartBox for a box with no matrix or with more than the shader reads.
        static auto PackBox(std::vector<std::uint8_t>& table, const GhostPartBox& box) -> std::uint32_t;

        // Makes the jobs of the culling, one for each job of the rows (the same order), with where its members start in the list of the visibility.
        // param boxes: The box of each job (k_NoPartBox for none), as many as the jobs.
        // return: The members of all the jobs, which is the threads of the dispatch.
        static auto BuildCullJobs(std::span<const std::uint32_t> boxes, std::span<const GhostRowJob> jobs, std::vector<GhostCullJob>& out) -> std::uint32_t;

        // return: The view of a frame: its camera, and the pyramid when it is made, not older than k_CullMaxPyramidAge frames and its camera can be projected with.
        static auto MakeView(const GameCamera& camera, const GhostHiZ& pyramid, std::uint32_t frame) -> GhostCullView;

        // return: The constants of the dispatch for the view and the sizes.
        static auto MakeConstants(const GhostCullView& view, std::uint32_t threads, std::uint32_t jobs, std::uint32_t groupsX) -> GhostCullConstants;

        // return: What the test says of one member of a part: its box (the record at boxOffset of the table) from its rows (the constant buffer of the palette of the draw
        // as the rows of the job build it, a matrix every 48 bytes) against the view, and against the grid (the levels of the pyramid on the CPU, null for none) when the
        // view has a pyramid.
        static auto TestMember(const GhostCullView& view, const GhostOcclusionGrid* grid, std::span<const std::uint8_t> table, std::uint32_t boxOffset,
            std::span<const std::uint8_t> rows) -> GhostCullVerdict;

        // Tests every member of every job with one dispatch and writes the verdicts and the counters (zeroed first). The views are in the order of the shader: the
        // palettes, the table, the maps, the jobs of the rows, the boxes, the jobs of the culling and the pyramid (null with no pyramid in the view).
        // param threads: The sum of the members of the jobs, at least 1.
        // return: Whether it ran. A failure leaves nothing to use (the caller does not cull).
        auto Run(ID3D11Device* device, ID3D11DeviceContext* context, std::span<ID3D11ShaderResourceView* const> views, std::uint32_t jobs, std::uint32_t threads,
            const GhostCullView& view) -> bool;

        // return: The list of the verdicts of the last Run (one 32 bit value per member) and its counters (k_CullCounters values), null before the first.
        auto GetVisibility() const -> ID3D11Buffer*;
        auto GetCounters() const -> ID3D11Buffer*;

        // Lets go of every resource.
        auto Release() -> void;

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_Shader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Constants{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Visibility{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_VisibilityView{};
        std::uint32_t m_VisibilityCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Counters{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_CountersView{};

        // return: Whether the shader, its constants and the counters exist (made now if needed).
        auto CreateResources(ID3D11Device* device) -> bool;

        // return: Whether the list of the verdicts holds that many members (made larger when it does not).
        auto EnsureVisibility(ID3D11Device* device, std::uint32_t members) -> bool;
    };
}
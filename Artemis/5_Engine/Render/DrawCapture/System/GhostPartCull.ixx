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
    // projected with ITS camera). The verdict of each member goes to a list (1 visible, 0 not), job after job, and a few counters are added up. A second dispatch, one
    // thread per job, turns the list into slots (the visible members of a job numbered 0, 1, 2 in order, the others 0xFFFFFFFF) and writes the arguments of the indirect draw
    // of each job: the geometry the CPU gave (an index count, a start and a base vertex) with the number of visible members as the instances. Anything that cannot be
    // tested (no box, rows that do not reach, a box that crosses the near plane, no pyramid, a value that is not a number) is visible.
    // The pure functions are the reference of the shader, the same arithmetic one member at a time.
    // note: Render thread only, immediate context of the game. The compute state of the game goes back after the dispatch.
    class GhostPartCull
    {
    private:
        using GameCamera = Engine::Base::Memory::Type::GameCamera::GameCamera;
        using GhostCullConstants = Engine::Render::DrawCapture::Type::GhostCullConstants;
        using GhostCullCounts = Engine::Render::DrawCapture::Type::GhostCullCounts;
        using GhostCullGeometry = Engine::Render::DrawCapture::Type::GhostCullGeometry;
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

        // Tests every member of every job with one dispatch, then numbers the visible ones and writes the arguments of the draws with another, and keeps the counters
        // (zeroed first, a copy goes to a ring for TakeCounts). The views are in the order of the shader: the palettes, the table, the maps, the jobs of the rows, the
        // boxes, the jobs of the culling and the pyramid (null with no pyramid in the view).
        // param geometry: The geometry of each job (GhostCullGeometry, 16 bytes each, as many as the jobs).
        // param threads: The sum of the members of the jobs, at least 1.
        // param testedStamp: A timestamp query ended between the two dispatches (GhostGpuMeter), null for none.
        // return: Whether it ran. A failure leaves nothing to use (the caller does not cull).
        auto Run(ID3D11Device* device, ID3D11DeviceContext* context, std::span<ID3D11ShaderResourceView* const> views, ID3D11ShaderResourceView* geometry, std::uint32_t jobs,
            std::uint32_t threads, const GhostCullView& view, ID3D11Query* testedStamp) -> bool;

        // return: The slots of the last Run (one 32 bit value per member, job after job), as a buffer and as a view for the shader of the rows, null before the first.
        auto GetVisibility() const -> ID3D11Buffer*;
        auto GetSlotsView() const -> ID3D11ShaderResourceView*;

        // return: The counters of the last Run (k_CullCounters values), null before the first.
        auto GetCounters() const -> ID3D11Buffer*;

        // return: The buffer of the arguments of the indirect draws (20 bytes for each job, in the order of the jobs), null before the first Run.
        auto GetArgs() const -> ID3D11Buffer*;

        // Writes the geometry of the arguments of a job again from the CPU (the instances stay as the GPU wrote them). It is for a draw whose geometry changed since the frame was
        // listed.
        auto PatchArgs(ID3D11DeviceContext* context, std::uint32_t job, const GhostCullGeometry& geometry) -> void;

        // The start of a frame: takes the counters of the dispatches that are ready, without waiting.
        auto OnFrame(ID3D11DeviceContext* context) -> void;

        // return: The counters added up since the last call. Forgets them.
        auto TakeCounts() -> GhostCullCounts;

        // Lets go of every resource.
        auto Release() -> void;

    private:
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_Shader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Constants{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Visibility{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_VisibilityView{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_SlotsView{};
        Microsoft::WRL::ComPtr<ID3D11ComputeShader> m_CompactShader{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_CompactConstants{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Args{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_ArgsView{};
        std::uint32_t m_ArgsCapacity{ 0 };
        // The copies of the counters waiting to be read: a ring of k_CullStaging, the oldest at m_StagingHead.
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, 4> m_Staging{};
        std::size_t m_StagingHead{ 0 };
        std::size_t m_StagingCount{ 0 };
        GhostCullCounts m_Counts{};
        std::uint32_t m_VisibilityCapacity{ 0 };
        Microsoft::WRL::ComPtr<ID3D11Buffer> m_Counters{};
        Microsoft::WRL::ComPtr<ID3D11UnorderedAccessView> m_CountersView{};

        // return: Whether the shader, its constants and the counters exist (made now if needed).
        auto CreateResources(ID3D11Device* device) -> bool;

        // return: Whether the list of the verdicts holds that many members (made larger when it does not).
        auto EnsureVisibility(ID3D11Device* device, std::uint32_t members) -> bool;

        // return: Whether the buffer of the arguments holds that many jobs (made larger when it does not).
        auto EnsureArgs(ID3D11Device* device, std::uint32_t jobs) -> bool;
    };
}
module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.Type;

import Common.Math.Type;
import std;

export namespace Engine::Render::DrawCapture::Type
{
    // TEMPORAL RE-G2a (D422): the draw calls the engine emits for one object in a frame, read from the immediate context of the device. Everything here is
    // read only: nothing the capture does changes what is drawn. It all goes when RE-G2 closes.

    // The four draw methods of ID3D11DeviceContext that are hooked, by name of the method.
    using DrawIndexedFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT indexCount, UINT startIndex, INT baseVertex) -> void;
    using DrawFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT vertexCount, UINT startVertex) -> void;
    using DrawIndexedInstancedFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT indexCountPerInstance, UINT instanceCount, UINT startIndex,
        INT baseVertex, UINT startInstance) -> void;
    using DrawInstancedFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT vertexCountPerInstance, UINT instanceCount, UINT startVertex,
        UINT startInstance) -> void;

    // Index of each method in the vtable of ID3D11DeviceContext.
    inline constexpr std::size_t k_DrawIndexedSlot{ 12 };
    inline constexpr std::size_t k_DrawSlot{ 13 };
    inline constexpr std::size_t k_DrawIndexedInstancedSlot{ 20 };
    inline constexpr std::size_t k_DrawInstancedSlot{ 21 };

    // Draws kept per frame. The rest of the frame is counted and not kept.
    inline constexpr std::size_t k_MaxDraws{ 20000 };

    // Slots of the pipeline that are read.
    inline constexpr std::size_t k_VertexBufferSlots{ 4 };
    inline constexpr std::size_t k_ConstantBufferSlots{ 14 };
    inline constexpr std::size_t k_ResourceSlots{ 16 };
    inline constexpr std::size_t k_TargetSlots{ 8 };

    // Bytes copied to staging for a constant buffer and for a buffer shader resource of the vertex shader.
    inline constexpr std::uint32_t k_StagedConstantBytes{ 64 * 1024 };
    inline constexpr std::uint32_t k_StagedResourceBytes{ 4 * 1024 };

    // Caps of the staging of one capture: the bytes kept and the draws that are staged. A draw past a cap is listed and not staged.
    inline constexpr std::uint64_t k_MaxStagedBytes{ 16ull * 1024 * 1024 };
    inline constexpr std::uint32_t k_MaxStagedDraws{ 512 };

    // Frame boundaries the capture counts after it saw the hide (or the show) applied before it records the next frame, so the frames in between are not
    // recorded: the render reads a mirror of the objects that may be a frame behind the game thread. Boundaries it waits for the game thread to apply the
    // hide before it gives up.
    inline constexpr std::uint32_t k_SettleFrames{ 3 };
    inline constexpr std::uint32_t k_ApplyTimeoutFrames{ 300 };

    // The kinds of pass of the game that mark the draws, and the mark of a draw outside all of them.
    enum class PassKind : std::uint8_t
    {
        None,
        Depth,
        Opaque,
        Transparent
    };

    inline constexpr std::int32_t k_NoPassMark{ 0 };

    enum class DrawKind : std::uint8_t
    {
        DrawIndexed,
        Draw,
        DrawIndexedInstanced,
        DrawInstanced
    };

    // The arguments of a draw call. Count is the index or the vertex count per instance. An uninstanced draw has one instance.
    struct DrawArguments
    {
        DrawKind Kind{ DrawKind::DrawIndexed };
        std::uint32_t Count{ 0 };
        std::uint32_t InstanceCount{ 1 };
        std::uint32_t Start{ 0 };
        std::int32_t BaseVertex{ 0 };
        std::uint32_t StartInstance{ 0 };
    };

    // What identifies a draw from one frame to the next: the shaders, the layout, the first vertex buffer, the index buffer and the arguments.
    struct DrawSignature
    {
        std::uint64_t VertexShader{ 0 };
        std::uint64_t PixelShader{ 0 };
        std::uint64_t InputLayout{ 0 };
        std::uint64_t VertexBuffer{ 0 };
        std::uint64_t IndexBuffer{ 0 };
        std::uint32_t IndexFormat{ 0 };
        DrawKind Kind{ DrawKind::DrawIndexed };
        std::uint32_t Count{ 0 };
        std::uint32_t InstanceCount{ 1 };
        std::uint32_t Start{ 0 };
        std::int32_t BaseVertex{ 0 };

        auto operator<=>(const DrawSignature&) const = default;
    };

    // A draw with the pass of the game it was issued in.
    struct DrawBrief
    {
        DrawSignature Signature{};
        std::int32_t Pass{ k_NoPassMark };
    };

    // How many draws of a frame have each signature.
    struct SignatureCounts : std::map<DrawSignature, std::size_t>
    {
        using map::map;
    };

    struct VertexBufferBinding
    {
        std::uint64_t Buffer{ 0 };
        std::uint32_t Stride{ 0 };
        std::uint32_t Offset{ 0 };
        std::uint32_t ByteWidth{ 0 };
    };

    struct IndexBufferBinding
    {
        std::uint64_t Buffer{ 0 };
        std::uint32_t Format{ 0 };
        std::uint32_t Offset{ 0 };
        std::uint32_t ByteWidth{ 0 };
    };

    struct ConstantBufferBinding
    {
        std::uint64_t Buffer{ 0 };
        std::uint32_t ByteWidth{ 0 };
    };

    // A shader resource view: the resource, the dimension and format of the view and, for a buffer, its size and the range of the view.
    struct ResourceBinding
    {
        std::uint64_t Resource{ 0 };
        std::uint32_t Dimension{ 0 };
        std::uint32_t Format{ 0 };
        bool IsBuffer{ false };
        std::uint32_t ByteWidth{ 0 };
        std::uint32_t FirstElement{ 0 };
        std::uint32_t NumElements{ 0 };
    };

    struct TargetBinding
    {
        std::uint32_t Format{ 0 };
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };
    };

    struct DepthBinding
    {
        std::uint32_t Format{ 0 };
        std::uint32_t Flags{ 0 };
    };

    // Which binding a staged copy was taken from.
    enum class StagedKind : std::uint8_t
    {
        VertexConstant,
        PixelConstant,
        VertexResource
    };

    // The bytes of a buffer bound at the draw. Size is the ByteWidth of the buffer, Bytes holds the part that was copied.
    struct StagedBuffer
    {
        StagedKind Kind{ StagedKind::VertexConstant };
        std::uint32_t Slot{ 0 };
        std::uint64_t Buffer{ 0 };
        std::uint32_t Size{ 0 };
        std::vector<std::uint8_t> Bytes{};

        // The bytes are the same as the last copy of this buffer, which the draw at RepeatOf holds: they are not kept again.
        bool IsRepeat{ false };
        std::uint32_t RepeatOf{ 0 };
    };

    // The last copy kept of a buffer: the hash of its bytes and the position of the draw that holds them.
    struct StagedMemo
    {
        std::size_t Hash{ 0 };
        std::uint32_t Position{ 0 };
    };

    // What the staging of a capture has kept so far, by buffer, so a buffer that did not change is not kept twice.
    struct StagingLedger
    {
        std::map<std::uint64_t, StagedMemo> Last{};
        std::uint64_t Bytes{ 0 };
    };

    // A draw of the frame with all the state the capture reads.
    struct DrawRecord
    {
        DrawBrief Brief{};
        std::uint32_t Position{ 0 };
        bool IsDifference{ false };
        bool IsPredicated{ false };
        std::uint32_t Topology{ 0 };
        std::uint64_t GeometryShader{ 0 };
        std::uint64_t HullShader{ 0 };
        std::uint64_t DomainShader{ 0 };
        std::array<VertexBufferBinding, k_VertexBufferSlots> VertexBuffers{};
        IndexBufferBinding IndexBuffer{};
        std::array<ConstantBufferBinding, k_ConstantBufferSlots> VertexConstants{};
        std::array<ConstantBufferBinding, k_ConstantBufferSlots> PixelConstants{};
        std::array<ResourceBinding, k_ResourceSlots> VertexResources{};
        std::array<ResourceBinding, k_ResourceSlots> PixelResources{};
        std::array<TargetBinding, k_TargetSlots> Targets{};
        DepthBinding Depth{};
        std::uint64_t BlendState{ 0 };
        std::uint64_t DepthStencilState{ 0 };
        std::uint64_t RasterizerState{ 0 };
        std::vector<StagedBuffer> Staged{};
    };

    // The text of the description of each state object the draws used, once per pointer.
    struct StateDescriptions : std::map<std::uint64_t, std::string>
    {
        using map::map;
    };

    // Where the capture is. FrameA and FrameB only count and sign the draws, FrameC reads all the state.
    enum class DrawCaptureState : std::uint8_t
    {
        Idle,
        FrameA,
        Hiding,
        FrameB,
        Showing,
        FrameC,
        Done,
        Failed
    };

    // What the draw hooks do with the draw they see.
    enum class DrawCaptureMode : std::uint8_t
    {
        None,
        Signatures,
        Full
    };

    // Whether a draw of the difference is staged.
    enum class StageDecision : std::uint8_t
    {
        Stage,
        SkipUnmarked,
        SkipByCap
    };

    // What the capture does to the object at a frame boundary.
    enum class DrawCaptureHide : std::uint8_t
    {
        None,
        Hide,
        Show
    };

    enum class DrawCaptureFailure : std::uint8_t
    {
        None,
        HideUnavailable,
        TargetLost,
        Cancelled,
        Timeout,
        HideFault
    };

    // The state of the capture and the frames it has waited, at a frame boundary.
    struct DrawCaptureProgress
    {
        DrawCaptureState State{ DrawCaptureState::Idle };
        std::uint32_t Waited{ 0 };
        std::uint32_t Settled{ 0 };
        bool IsHideAsked{ false };
    };

    // What is known at a frame boundary.
    struct DrawCaptureInput
    {
        bool IsRequested{ false };
        bool IsCancelled{ false };
        bool IsHideAvailable{ false };
        bool IsHideFaulted{ false };
        bool IsTargetLost{ false };
        bool IsHideApplied{ false };
        bool IsShowApplied{ false };
    };

    struct DrawCaptureStep
    {
        DrawCaptureProgress Next{};
        DrawCaptureHide Hide{ DrawCaptureHide::None };
        DrawCaptureFailure Failure{ DrawCaptureFailure::None };
    };

    // What the panel shows of the last capture.
    struct DrawCaptureStatus
    {
        DrawCaptureState State{ DrawCaptureState::Idle };
        DrawCaptureFailure Failure{ DrawCaptureFailure::None };
        std::uint32_t DrawsA{ 0 };
        std::uint32_t DrawsB{ 0 };
        std::uint32_t DrawsC{ 0 };
        std::uint32_t Difference{ 0 };
        std::string Path{};
    };

    // The draws of each frame in one pass of the game. The difference is what frame A or frame C has and frame B does not.
    struct PassCounts
    {
        std::uint32_t FrameA{ 0 };
        std::uint32_t FrameB{ 0 };
        std::uint32_t FrameC{ 0 };
        std::uint32_t DifferenceAB{ 0 };
        std::uint32_t DifferenceCB{ 0 };
    };

    struct PassCountsByMark : std::map<std::int32_t, PassCounts>
    {
        using map::map;
    };

    // The numbers of a finished capture. The difference A - B is the one that counts, C - B is the one the file dumps (it is the same when the scene did not
    // change between the frames).
    struct DrawCaptureSummary
    {
        std::uint32_t DrawsA{ 0 };
        std::uint32_t DrawsB{ 0 };
        std::uint32_t DrawsC{ 0 };
        std::uint32_t DifferenceAB{ 0 };
        std::uint32_t DifferenceCB{ 0 };
        PassCountsByMark ByPass{};
    };

    // Everything a finished capture holds, for the file.
    struct DrawCaptureResult
    {
        std::uint32_t Target{ 0 };
        std::vector<DrawBrief> FrameA{};
        std::vector<DrawBrief> FrameB{};
        std::vector<DrawRecord> FrameC{};
        std::uint32_t DroppedA{ 0 };
        std::uint32_t DroppedB{ 0 };
        std::uint32_t DroppedC{ 0 };
        std::uint32_t StagedDraws{ 0 };
        std::uint64_t StagedBytes{ 0 };
        std::uint32_t SkippedUnmarked{ 0 };
        std::uint32_t SkippedByCap{ 0 };
        StateDescriptions States{};
        bool HasSourceNodes{ false };
        std::uint32_t SourceNodes{ 0 };
        Common::Math::Type::Vec3 SourceFirst{};
        Common::Math::Type::Vec3 SourceHead{};
    };
}
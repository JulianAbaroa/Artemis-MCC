module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.Type;

import Common.Dxbc.Type;
import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Puppet.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Common::Engine::Type::k_NoHandle;
}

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
    inline constexpr std::size_t k_SamplerSlots{ 16 };
    inline constexpr std::size_t k_ViewportSlots{ 16 };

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

    // What the CPU shadow of the capture knows of the bytes a constant buffer holds (RE-G2d.A): Static = the buffer was never written while the capture ran,
    // Hashed = the last write was a whole one and Hash is its FNV-1a 64, Partial = the last write was partial (NO_OVERWRITE, UpdateSubresource with a box, a Map that
    // is not DISCARD) and the content is not known.
    enum class WriteState : std::uint8_t
    {
        Static,
        Hashed,
        Partial
    };

    // A constant buffer bound at a draw, with the shadow state it had at that draw.
    struct ConstantBufferBinding
    {
        std::uint64_t Buffer{ 0 };
        std::uint32_t ByteWidth{ 0 };
        WriteState State{ WriteState::Static };
        std::uint64_t Hash{ 0 };
    };

    // The first viewport and the first scissor rectangle bound at a draw.
    struct ViewportBinding
    {
        float X{ 0 };
        float Y{ 0 };
        float Width{ 0 };
        float Height{ 0 };
        float MinDepth{ 0 };
        float MaxDepth{ 0 };

        auto operator==(const ViewportBinding&) const -> bool = default;
    };

    struct ScissorBinding
    {
        std::int32_t Left{ 0 };
        std::int32_t Top{ 0 };
        std::int32_t Right{ 0 };
        std::int32_t Bottom{ 0 };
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

    // A render target view: its pointer and the format and size of its texture.
    struct TargetBinding
    {
        std::uint32_t Format{ 0 };
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };
        std::uint64_t View{ 0 };
    };

    struct DepthBinding
    {
        std::uint32_t Format{ 0 };
        std::uint32_t Flags{ 0 };
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };
        std::uint64_t View{ 0 };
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

        // RE-G2d.A: samplers of both stages, the first viewport and scissor with the counts bound, the blend factor, the sample mask, the stencil reference, and
        // the segment of the draw in its frame (-1 before the segments are made).
        std::array<std::uint64_t, k_SamplerSlots> VertexSamplers{};
        std::array<std::uint64_t, k_SamplerSlots> PixelSamplers{};
        std::uint32_t ViewportCount{ 0 };
        ViewportBinding Viewport{};
        std::uint32_t ScissorCount{ 0 };
        ScissorBinding Scissor{};
        std::array<float, 4> BlendFactor{};
        std::uint32_t SampleMask{ 0 };
        std::uint32_t StencilRef{ 0 };
        std::int32_t Segment{ -1 };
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

    // ---- RE-G2d.A: the CPU shadow of the buffers, the segments of a frame and the class of each slot ----

    // How a buffer was mapped for writing. Only DISCARD gives a whole write whose bytes are known.
    enum class ShadowMapKind : std::uint8_t
    {
        Discard,
        NoOverwrite,
        Other
    };

    // The CPU shadow of one buffer that has the bind flag of a constant buffer or of a vertex buffer: the state and hash of its last write (constant buffers),
    // a copy of up to k_StagedConstantBytes bytes of it, and the writes of the frame by kind. Mapped is the pointer of a Map that has not been unmapped yet.
    struct BufferShadow
    {
        std::uint32_t ByteWidth{ 0 };
        std::uint32_t BindFlags{ 0 };
        WriteState State{ WriteState::Static };
        std::uint64_t Hash{ 0 };
        std::vector<std::uint8_t> Bytes{};
        std::uint32_t Writes{ 0 };
        std::uint32_t Discards{ 0 };
        std::uint32_t NoOverwrites{ 0 };
        std::uint32_t Updates{ 0 };
        void* Mapped{ nullptr };
        ShadowMapKind MapKind{ ShadowMapKind::Other };
    };

    struct BufferShadows : std::map<std::uint64_t, BufferShadow>
    {
        using map::map;
    };

    // What the capture knows of a resource a write was seen on, found once per pointer: its size and bind flags, and whether it is a buffer that is shadowed.
    struct BufferInfo
    {
        std::uint32_t ByteWidth{ 0 };
        std::uint32_t BindFlags{ 0 };
        bool IsShadowed{ false };
    };

    struct BufferInfos : std::map<std::uint64_t, BufferInfo>
    {
        using map::map;
    };

    // The shadow bytes a draw of the target saw in a constant buffer, kept once per (buffer, hash).
    struct ShadowCopyKey
    {
        std::uint64_t Buffer{ 0 };
        std::uint64_t Hash{ 0 };

        auto operator<=>(const ShadowCopyKey&) const = default;
    };

    struct ShadowCopies : std::map<ShadowCopyKey, std::vector<std::uint8_t>>
    {
        using map::map;
    };

    // What one buffer did in frame C of the capture, from its shadow.
    struct BufferWrites
    {
        std::uint32_t ByteWidth{ 0 };
        std::uint32_t BindFlags{ 0 };
        WriteState State{ WriteState::Static };
        std::uint32_t Writes{ 0 };
        std::uint32_t Discards{ 0 };
        std::uint32_t NoOverwrites{ 0 };
        std::uint32_t Updates{ 0 };
    };

    struct BufferWritesByBuffer : std::map<std::uint64_t, BufferWrites>
    {
        using map::map;
    };

    // What it cost to read a frame: the draws read and the microseconds in them, the writes the shadow saw and the microseconds in those.
    struct FrameCost
    {
        std::uint32_t Draws{ 0 };
        std::uint64_t ReadMicroseconds{ 0 };
        std::uint32_t ShadowCalls{ 0 };
        std::uint64_t ShadowMicroseconds{ 0 };
    };

    // Frames A, B and C are the indices of the costs.
    inline constexpr std::size_t k_CostFrames{ 3 };

    // The kinds of slot a draw binds that are classified.
    enum class SlotKind : std::uint8_t
    {
        VertexConstant,
        PixelConstant,
        VertexResource,
        PixelResource,
        VertexSampler,
        PixelSampler,
        VertexBuffer,
        IndexBuffer,
        VertexShader,
        PixelShader,
        GeometryShader,
        HullShader,
        DomainShader,
        InputLayout,
        BlendState,
        DepthStencilState,
        RasterizerState
    };

    struct SlotId
    {
        SlotKind Kind{ SlotKind::VertexConstant };
        std::uint32_t Index{ 0 };

        auto operator<=>(const SlotId&) const = default;
    };

    // What a draw has bound in a slot: the pointer (0 = nothing), the shadow state and hash of a constant buffer and, for the slots that have it, the part of the
    // resource that is bound (the offset of a vertex or index buffer, the range of a buffer view).
    struct SlotValue
    {
        std::uint64_t Pointer{ 0 };
        WriteState State{ WriteState::Static };
        std::uint64_t Hash{ 0 };
        std::uint64_t Extra{ 0 };
    };

    // Global = every draw of the segment that binds the slot binds the same, so it is taken live. Object = the draws of the target bind the same and some other
    // draw of the segment does not. Draw = it changes between the draws of the target. Absent = the target does not bind it.
    enum class SlotClassKind : std::uint8_t
    {
        Absent,
        Global,
        Object,
        Draw
    };

    // The class of one slot in a segment. IsUncertain: a value it compared had a partial write, so the class comes from the pointer only.
    struct SlotClass
    {
        SlotId Slot{};
        SlotClassKind Kind{ SlotClassKind::Absent };
        bool IsUncertain{ false };
        std::uint32_t ValuesInSegment{ 0 };
        std::uint32_t ValuesInTarget{ 0 };
    };

    struct SegmentClasses
    {
        std::int32_t Segment{ -1 };
        std::vector<SlotClass> Slots{};
    };

    // Format and size of a target of a segment.
    struct TargetShape
    {
        std::uint32_t Format{ 0 };
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };

        auto operator==(const TargetShape&) const -> bool = default;
    };

    // What a segment is made of apart from the pointers: the formats and sizes of its targets and depth stencil, and its viewport. The pointers can change from
    // one frame to the next, the shape does not.
    struct SegmentShape
    {
        std::array<TargetShape, k_TargetSlots> Targets{};
        TargetShape Depth{};
        ViewportBinding Viewport{};

        // RE-G2d.C: the pass mark of the draw, which only the recipe sets (the shapes of the segments of A keep none), so the opaque and the transparent draws that
        // go to the same targets are different shapes.
        std::int32_t Pass{ k_NoPassMark };

        auto operator==(const SegmentShape&) const -> bool = default;
    };

    // What a run of draws shares to be one segment: the pointers of the target views, of the depth stencil view and the first viewport.
    struct SegmentKey
    {
        std::array<std::uint64_t, k_TargetSlots> Targets{};
        std::uint64_t Depth{ 0 };
        ViewportBinding Viewport{};

        auto operator==(const SegmentKey&) const -> bool = default;
    };

    // Draws in a row with the same key. First is the index of its first draw in the frame list, Pass the mark of that draw and TargetDraws the draws of the
    // difference it has.
    struct DrawSegment
    {
        std::int32_t Index{ 0 };
        std::uint32_t First{ 0 };
        std::uint32_t Count{ 0 };
        SegmentKey Key{};
        SegmentShape Shape{};
        std::int32_t Pass{ k_NoPassMark };
        std::uint32_t TargetDraws{ 0 };
    };

    // The segment of frame B a segment of frame C pairs with (the one of the same shape in the same order), Match -1 when there is none. FirstDraw is the position of
    // its first draw in B. SameShapeInC and SameShapeInB are how many segments of that shape each frame has: when they differ the pairing is a guess.
    struct SegmentPair
    {
        std::int32_t Segment{ -1 };
        std::int32_t Match{ -1 };
        std::uint32_t FirstDraw{ 0 };
        bool ArePointersSame{ false };
        std::uint32_t SameShapeInC{ 0 };
        std::uint32_t SameShapeInB{ 0 };
    };

    // The segments of each frame, the class of every slot in the segments that have draws of the target, and the pair in frame B of each of those.
    struct SegmentAnalysis
    {
        std::vector<DrawSegment> SegmentsA{};
        std::vector<DrawSegment> SegmentsB{};
        std::vector<DrawSegment> SegmentsC{};
        std::vector<SegmentClasses> Classes{};
        std::vector<SegmentPair> Pairs{};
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

        // RE-G2d.A: the full state of every draw of frames A and B (same order as FrameA and FrameB), the cost of reading each frame, the shadow bytes the draws of
        // the target saw, what each buffer did in frame C and the analysis of the segments.
        std::vector<DrawRecord> StateA{};
        std::vector<DrawRecord> StateB{};
        std::array<FrameCost, k_CostFrames> Cost{};
        ShadowCopies Copies{};
        BufferWritesByBuffer Writes{};
        SegmentAnalysis Analysis{};
    };

    // ---- RE-G2b (D423): what is left of the draw clone (removed on 2026-12-12, A23 sec. 12) that the capture and the recipe use ----

    // The methods of ID3D11DeviceContext that the capture also hooks: the writes of a constant buffer.
    using MapFunction = auto(__stdcall*)(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource, D3D11_MAP mapType, UINT mapFlags,
        D3D11_MAPPED_SUBRESOURCE* mapped) -> HRESULT;
    using UnmapFunction = auto(__stdcall*)(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT subresource) -> void;
    using UpdateSubresourceFunction = auto(__stdcall*)(ID3D11DeviceContext* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
        const void* srcData, UINT srcRowPitch, UINT srcDepthPitch) -> void;
    using UpdateSubresource1Function = auto(__stdcall*)(ID3D11DeviceContext1* context, ID3D11Resource* resource, UINT dstSubresource, const D3D11_BOX* dstBox,
        const void* srcData, UINT srcRowPitch, UINT srcDepthPitch, UINT copyFlags) -> void;

    // Index of each method in the vtable of ID3D11DeviceContext (UpdateSubresource1 in that of ID3D11DeviceContext1).
    inline constexpr std::size_t k_MapSlot{ 14 };
    inline constexpr std::size_t k_UnmapSlot{ 15 };
    inline constexpr std::size_t k_UpdateSubresourceSlot{ 48 };
    inline constexpr std::size_t k_UpdateSubresource1Slot{ 116 };

    // The vertex shader slot of the skinning palette, the size of one matrix (float3x4) and the largest palette that is taken (the largest seen is 3360).
    inline constexpr UINT k_PaletteSlot{ 12 };
    inline constexpr std::uint32_t k_PaletteStride{ 48 };

    // Bytes of a constant (a float4) in a constant buffer.
    inline constexpr std::uint32_t k_ConstantBytes{ 16 };
    inline constexpr std::uint32_t k_MaxPaletteBytes{ 4096 };

    // Ghosts of a draw, and draws the ghosts may add in a frame (the names come from the draw clone, removed on 2026-12-12, A23 sec. 12).
    inline constexpr std::uint32_t k_MaxClones{ 256 };
    inline constexpr std::uint32_t k_MaxCloneDraws{ 32768 };

    // RE-G2c: a palette entry matches the skin of a node when its translation is within a tolerance (wu) and each element of its rotation times its scale within
    // another. RE-G2c.2: with the interpolation slot of the object the entry is measured against the segment the skin moves along between the two frames
    // of the slot (the render draws the pose interpolated between them), with k_MatchTranslation and k_MatchRotation. Without a slot it is measured against the
    // skin of the mirror, which is one tick old, with the wider k_MirrorMatchTranslation and k_MirrorMatchRotation. A list of c matrices only matches a palette of
    // ByteWidth bytes when c * k_PaletteStride is more than ByteWidth / k_CoverageDivisor. The model is read again every
    // k_ModeRetryFrames frames while it does not read.
    inline constexpr float k_MatchTranslation{ 0.03f };
    inline constexpr float k_MatchRotation{ 0.03f };
    inline constexpr float k_MirrorMatchTranslation{ 0.30f };
    inline constexpr float k_MirrorMatchRotation{ 0.08f };
    inline constexpr std::size_t k_CoverageDivisor{ 2 };
    inline constexpr std::uint32_t k_ModeRetryFrames{ 60 };

    // Frames the GPU timing window averages.
    inline constexpr std::size_t k_CloneWindowFrames{ 60 };

    // The originals the recipe calls: its own draws and the map of its buffers never go through the hooks.
    struct CloneCalls
    {
        MapFunction Map{ nullptr };
        UnmapFunction Unmap{ nullptr };
        DrawIndexedFunction DrawIndexed{ nullptr };
        DrawIndexedInstancedFunction DrawIndexedInstanced{ nullptr };

        // P8: the draws of the recipe that are not indexed (the flag cloth).
        DrawFunction Draw{ nullptr };
    };

    // TEMPORAL RE-G2c (D424): the palette of the target from matrices of our own. A skin is the float3x4 the engine writes in cb12 for a node, by rows (A23 sec. 6).
    struct SkinMatrix
    {
        std::array<float, 12> Values{};
    };

    // Where the fields the palette map needs are in the model (mode) tag in memory. They are the offsets of the tag of the map (Blam.Map, which the engine cannot import).
    // A block is a count (int32) and the dir of its elements (u32) right after it.
    inline constexpr std::size_t k_ModeFlagsOffset{ 0x04 };
    inline constexpr std::size_t k_ModeNodesOffset{ 0x30 };
    inline constexpr std::size_t k_ModeNodeSize{ 0x60 };
    inline constexpr std::size_t k_ModeNodeInverseOffset{ 0x28 };
    inline constexpr std::size_t k_ModeMeshesOffset{ 0x68 };
    inline constexpr std::size_t k_ModeMeshSize{ 0x5C };
    inline constexpr std::size_t k_ModeMeshRigidNodeOffset{ 0x2E };
    inline constexpr std::size_t k_ModeNodeMapsOffset{ 0xB0 };
    inline constexpr std::size_t k_ModeNodeMapSize{ 0x0C };
    inline constexpr std::size_t k_ModeBlockDirOffset{ 4 };
    inline constexpr std::size_t k_ModeHeaderBytes{ k_ModeNodeMapsOffset + 8 };

    // What reading the model (mode tag) of the target gave.
    enum class ModeStatus : std::uint8_t
    {
        NotRead,
        NoTag,
        Unresolved,
        BadMode,
        NodeMismatch,
        Ok
    };

    // The matrices of a palette: the node of each one, in order. Mesh is the mesh of the model it comes from, -1 for the list of the node 0 alone.
    struct PaletteList
    {
        std::int32_t Mesh{ -1 };
        std::vector<std::uint8_t> Nodes{};
    };

    // What of the model of the target the palette map needs, kept while its tag does not change: the inverse matrices of the nodes and the palette lists.
    struct ModeLayout
    {
        ModeStatus Status{ ModeStatus::NotRead };
        std::uint32_t Tag{ 0 };
        std::uint16_t Flags{ 0 };
        bool HasNodeMaps{ false };
        std::uint32_t NodeCount{ 0 };
        std::uint32_t MeshCount{ 0 };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Inverses{};

        // The list [0] first, then the one of each mesh that has matrices.
        std::vector<PaletteList> Lists{};

        // The indices of the lists that are tried, by number of matrices from the most, without the repeated ones.
        std::vector<std::uint32_t> MatchOrder{};
    };

    // What the model says about its meshes before the lists are built from it. RigidNodes has one entry per mesh (-1 for none), NodeMaps one list per mesh when the
    // model has node maps and none otherwise.
    struct ModeShape
    {
        std::uint32_t NodeCount{ 0 };
        std::vector<std::int8_t> RigidNodes{};
        std::vector<std::vector<std::uint8_t>> NodeMaps{};
    };

    // The model of the target is read with these four functions (the game memory behind them is guarded): the matrices of the mirror and the tag of the model,
    // the address of a tag, the address of a dir and a guarded copy. A missing one makes the identification by content unavailable.
    using ReadMatricesFunction = std::function<bool(std::uint32_t handle, Engine::Base::Puppet::Type::MirrorMatrices& output)>;
    using ResolveTagFunction = std::function<std::uintptr_t(std::uint32_t tag)>;
    using ResolveDataFunction = std::function<std::uintptr_t(std::uint32_t dir)>;
    using ReadMemoryFunction = std::function<bool(std::uintptr_t address, void* destination, std::size_t bytes)>;

    // RE-G2c.3: the render context of the calling thread read now, and the matrices of an object read against a given context.
    using ReadContextFunction = std::function<Engine::Base::Puppet::Type::RenderContextView()>;
    using ReadMatricesInFunction = std::function<bool(const Engine::Base::Puppet::Type::RenderContextView& context, std::uint32_t handle,
        Engine::Base::Puppet::Type::MirrorMatrices& output)>;

    struct TargetSources
    {
        ReadMatricesFunction ReadMatrices{};

        // RE-G2c.3: both are needed for the late read, without them the set is the one of Present.
        ReadContextFunction ReadContext{};
        ReadMatricesInFunction ReadMatricesIn{};
        ResolveTagFunction ResolveTag{};
        ResolveDataFunction ResolveData{};
        ReadMemoryFunction Read{};
    };

    // RE-G2c.2: the objects whose palettes the recipe follows are the target and its children (weapons, armor ability), at most k_MaxSetObjects, down to
    // k_MaxSetDepth levels of children. The links of an object in the mirror.
    inline constexpr std::size_t k_MaxSetObjects{ 8 };
    inline constexpr std::size_t k_MaxSetDepth{ 2 };

    struct ObjectLinks
    {
        bool IsRead{ false };
        std::uint32_t Child{ k_NoHandle };
        std::uint32_t NextSibling{ k_NoHandle };
    };

    // Reads an object of the set and gives its links. It is called once for each handle the walk takes.
    using ReadLinksFunction = std::function<ObjectLinks(std::uint32_t handle)>;

    // What the recipe knows of one object of the set in the frame: its matrices and slot, its model (owned by the cache of models, which outlives the frame) and
    // the skins computed from them. Skins are the ones of the mirror (one tick), SlotCurrent and SlotPrevious the ones of the two frames of the slot.
    struct SetObject
    {
        std::uint32_t Handle{ k_NoHandle };
        Engine::Base::Puppet::Type::MirrorMatrices Mirror{};
        const ModeLayout* Mode{ nullptr };
        bool IsSkinned{ false };
        bool HasSlot{ false };
        std::vector<SkinMatrix> Skins{};
        std::vector<SkinMatrix> SlotCurrent{};
        std::vector<SkinMatrix> SlotPrevious{};
    };

    // The model of a tag, kept while the recipe is on, and the frames since it last failed to read.
    struct ModeEntry
    {
        ModeLayout Mode{};
        std::uint32_t Age{ 0 };
    };

    struct ModeCache : std::map<std::uint32_t, ModeEntry>
    {
        using map::map;
    };

    // Where an entry of a palette is on the segment between the two skins of a node: the fraction t in [0, 1] of the closest point and the distance to it (the
    // translation in wu and the largest of the 9 rotation elements).
    struct EntryMeasure
    {
        float T{ 0.0f };
        float Translation{ 0.0f };
        float Rotation{ 0.0f };
    };

    // The best list a palette written near the target matched. Errors are the largest of its entries (translation in wu, rotation as an element of the matrix).
    struct PaletteMatch
    {
        bool IsMatch{ false };
        std::int32_t List{ -1 };
        std::uint32_t Count{ 0 };
        float TranslationError{ 0.0f };
        float RotationError{ 0.0f };

        // RE-G2c.2: the object of the set the list belongs to, whether it was measured against the segment of its slot, and, with no match, whether a list that
        // was left out because it covers too little of the palette would have matched.
        std::int32_t Object{ -1 };
        bool HasSlot{ false };
        bool IsShortRejected{ false };
    };

    // P8 (flag cloth): how far from node 0 of an object of one node a palette of one matrix that matches no list may be and still follow that object, in wu. The
    // cloth of a flag is drawn with a matrix of its own about 0.3 wu from the skin of the flag.
    inline constexpr float k_AttachedReach{ 1.0f };

    // A palette of one matrix that follows node 0 of an object of the set: the object and the matrix of the palette in the space of that skin (the palette is
    // the skin of node 0 times Local).
    struct AttachedMatch
    {
        bool IsMatch{ false };
        std::int32_t Object{ -1 };
        SkinMatrix Local{};

        // How far the translation of the palette is from the one of node 0, in wu (for the log).
        float Distance{ 0.0f };

        // The inverse of the skin of node 0 (the place of a part whose vertices are in world space, WorldPlace of RecipeDraw).
        SkinMatrix Inverse{};
    };

    // ---- TEMPORAL RE-G2d.B (D425): the recipe of each draw of the target, emitted without the engine drawing the original ----

    // The target and its children read in a frame (RE-G2c.2): the objects with their models, skins and slots, the models read so far, and the set that was put aside
    // while the late read of RE-G2c.3 tries. Only the first Count objects are the frame's, the others keep their vectors to be reused. Each Mode points into Modes.
    struct TargetSet
    {
        std::vector<SetObject> Objects{};
        std::size_t Count{ 0 };
        ModeCache Modes{};
        bool IsSkinned{ false };
        std::vector<SetObject> Aside{};
        std::size_t AsideCount{ 0 };
        bool IsAsideSkinned{ false };
    };

    // The methods of ID3D11DeviceContext that the recipe hooks to know the segment of each draw without reading the state: the render targets (with and without
    // unordered access views) and the viewports.
    using OMSetRenderTargetsFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT numViews, ID3D11RenderTargetView* const* renderTargetViews,
        ID3D11DepthStencilView* depthStencilView) -> void;
    using OMSetRenderTargetsAndUnorderedAccessViewsFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT numRenderTargetViews,
        ID3D11RenderTargetView* const* renderTargetViews, ID3D11DepthStencilView* depthStencilView, UINT uavStartSlot, UINT numUavs,
        ID3D11UnorderedAccessView* const* unorderedAccessViews, const UINT* uavInitialCounts) -> void;
    using RSSetViewportsFunction = auto(__stdcall*)(ID3D11DeviceContext* context, UINT numViewports, const D3D11_VIEWPORT* viewports) -> void;

    inline constexpr std::size_t k_OMSetRenderTargetsSlot{ 33 };
    inline constexpr std::size_t k_OMSetRenderTargetsAndUavsSlot{ 34 };
    inline constexpr std::size_t k_RSSetViewportsSlot{ 44 };

    // IN.1 B: the method of ID3D11Device that the shader bytecode store hooks to keep a copy of the bytecode of each vertex shader the game creates, and its slot in
    // the vtable of the device. The copies together may not pass k_ShaderBytecodeMaxBytes.
    using CreateVertexShaderFunction = auto(__stdcall*)(ID3D11Device* device, const void* shaderBytecode, SIZE_T bytecodeLength, ID3D11ClassLinkage* classLinkage,
        ID3D11VertexShader** vertexShader) -> HRESULT;
    inline constexpr std::size_t k_CreateVertexShaderSlot{ 12 };
    inline constexpr std::uint64_t k_ShaderBytecodeMaxBytes{ 64ull * 1024 * 1024 };

    // What the shader bytecode store has seen: the creations of vertex shaders (all, and since the last map load), the copies it keeps with their bytes, the ones it
    // did not keep because of the cap, and whether the hook is installed.
    struct ShaderBytecodeCounts
    {
        bool IsHooked{ false };
        std::uint32_t Created{ 0 };
        std::uint32_t CreatedSinceLoad{ 0 };
        std::uint32_t Stored{ 0 };
        std::uint64_t Bytes{ 0 };
        std::uint32_t Dropped{ 0 };
    };

    // The three hooks the emission needs to know what is bound, as bits.
    inline constexpr std::uint32_t k_RecipeHookTargets{ 1 };
    inline constexpr std::uint32_t k_RecipeHookTargetsAndUavs{ 2 };
    inline constexpr std::uint32_t k_RecipeHookViewports{ 4 };
    inline constexpr std::uint32_t k_RecipeAllHooks{ 7 };

    // Caps of a recipe: draws, shapes, bytes of the copies it owns, and bytes copied from a per object vertex buffer.
    inline constexpr std::size_t k_RecipeMaxDraws{ 1024 };
    inline constexpr std::size_t k_RecipeMaxShapes{ 16 };
    inline constexpr std::uint64_t k_RecipeMaxCopyBytes{ 16ull * 1024 * 1024 };
    inline constexpr std::uint32_t k_RecipeVertexCopyBytes{ 4096 };

    // P8: most bytes of one vertex buffer a plain Draw of the recipe copies (its Start + Count vertices). The flag cloth reads about 17 KB.
    inline constexpr std::uint32_t k_RecipeMaxStreamedBytes{ 262144 };

    // Most shapes a recipe holds with the objects added to it (one class of object each, AddToRecipe): the emission marks the shapes emitted in a frame with one bit
    // each of a 32 bit mask.
    inline constexpr std::size_t k_RecipeMaxBookShapes{ 32 };

    // The constant buffer slots of the pixel and vertex stage a recipe knows are the ones of the capture. The vertex buffer slots that are copied start at 1.
    inline constexpr std::size_t k_RecipeFirstCopiedVertexSlot{ 1 };

    // Why a draw of the target is not in the recipe.
    enum class RecipeExclusion : std::uint8_t
    {
        None,
        OtherShader,
        NotIndexed,
        NoPalette,
        NotEmittableShape,
        TooManyDraws,
        NoMatch,
        NoCopy,
        TooManyBytes
    };

    inline constexpr std::size_t k_RecipeExclusionCount{ 9 };

    // Where the constant buffer of a slot comes from when the recipe is emitted: Live (the one bound at the anchor), Engine (the buffer of the engine, kept by
    // reference, for a buffer that was never written in the capture), Copy (our own buffer made from the CPU shadow), GpuCopy (our own buffer copied on the GPU
    // at the draw, for a partial write), Palette (written by the emitter) or Empty (nothing is bound).
    enum class RecipeSource : std::uint8_t
    {
        Live,
        Engine,
        Copy,
        GpuCopy,
        Palette,
        Empty
    };

    // A shape of the recipe: the shape of the segments it covers, the largest segment of that shape in frame C with draws of the target (its classes give which
    // slots are live), and the draws of the target in it.
    struct RecipeShape
    {
        SegmentShape Shape{};
        std::int32_t Largest{ -1 };
        std::vector<SlotClass> Classes{};
        std::uint32_t Draws{ 0 };
    };

    // The shape and exclusion of a draw of the target. Record is its index in the records of the capture.
    struct RecipePlanDraw
    {
        std::uint32_t Record{ 0 };
        std::int32_t Shape{ -1 };
        RecipeExclusion Exclusion{ RecipeExclusion::None };
    };

    // Draws of the target in a segment whose shape cannot be emitted (no pair in the hidden frame), by shape.
    struct ExcludedShape
    {
        SegmentShape Shape{};
        std::uint32_t Draws{ 0 };
    };

    struct RecipePlan
    {
        std::vector<RecipeShape> Shapes{};
        std::vector<RecipePlanDraw> Draws{};
        std::array<std::uint32_t, k_RecipeExclusionCount> Excluded{};
        std::vector<ExcludedShape> OutOfShape{};
    };

    // The slots of a shape that are taken live from the anchor, from the GLOBAL class of the largest segment. A slot without a class is not live.
    struct RecipeLive
    {
        std::array<bool, k_ConstantBufferSlots> VertexConstants{};
        std::array<bool, k_ConstantBufferSlots> PixelConstants{};
        std::array<bool, k_ResourceSlots> VertexResources{};
        std::array<bool, k_ResourceSlots> PixelResources{};
        std::array<bool, k_SamplerSlots> VertexSamplers{};
        std::array<bool, k_SamplerSlots> PixelSamplers{};
        std::array<bool, k_VertexBufferSlots> VertexBuffers{};
        bool IsIndexBuffer{ false };
        bool IsVertexShader{ false };
        bool IsPixelShader{ false };
        bool IsInputLayout{ false };
        bool IsBlendState{ false };
        bool IsDepthStencilState{ false };
        bool IsRasterizerState{ false };
    };

    // P6: a team that is not known (a ghost without objects, a constant buffer without the team color).
    inline constexpr std::uint8_t k_NoTeam{ 0xFF };

    // One draw of the recipe: everything the emission binds (references kept by us), the arguments, and what the emitter needs for the palette. At capture the
    // own copies the draw needed on the GPU are made too (OwnVertex, OwnPixel for partial constant buffers and VertexCopies for per object vertex buffers).
    struct RecipeDraw
    {
        DrawArguments Arguments{};
        std::uint32_t Topology{ 0 };
        std::int32_t Pass{ k_NoPassMark };
        bool HasOtherShader{ false };
        Microsoft::WRL::ComPtr<ID3D11VertexShader> VertexShader{};
        Microsoft::WRL::ComPtr<ID3D11PixelShader> PixelShader{};
        Microsoft::WRL::ComPtr<ID3D11InputLayout> Layout{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, k_VertexBufferSlots> VertexBuffers{};
        std::array<UINT, k_VertexBufferSlots> Strides{};
        std::array<UINT, k_VertexBufferSlots> Offsets{};
        Microsoft::WRL::ComPtr<ID3D11Buffer> IndexBuffer{};
        DXGI_FORMAT IndexFormat{ DXGI_FORMAT_UNKNOWN };
        UINT IndexOffset{ 0 };
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, k_ConstantBufferSlots> VertexConstants{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, k_ConstantBufferSlots> PixelConstants{};
        std::array<UINT, k_ConstantBufferSlots> VertexFirst{};
        std::array<UINT, k_ConstantBufferSlots> VertexCount{};
        std::array<UINT, k_ConstantBufferSlots> PixelFirst{};
        std::array<UINT, k_ConstantBufferSlots> PixelCount{};
        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, k_ResourceSlots> VertexResources{};
        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, k_ResourceSlots> PixelResources{};
        std::array<Microsoft::WRL::ComPtr<ID3D11SamplerState>, k_SamplerSlots> VertexSamplers{};
        std::array<Microsoft::WRL::ComPtr<ID3D11SamplerState>, k_SamplerSlots> PixelSamplers{};

        // The resource behind each kept shader resource view (0 = none or live), to tell when a view reads what the game has bound as a target.
        std::array<std::uint64_t, k_ResourceSlots> VertexResourceIds{};
        std::array<std::uint64_t, k_ResourceSlots> PixelResourceIds{};
        Microsoft::WRL::ComPtr<ID3D11BlendState> Blend{};
        std::array<float, 4> BlendFactor{};
        UINT SampleMask{ 0xFFFFFFFF };
        Microsoft::WRL::ComPtr<ID3D11DepthStencilState> DepthStencil{};
        UINT StencilRef{ 0 };
        Microsoft::WRL::ComPtr<ID3D11RasterizerState> Rasterizer{};

        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, k_ConstantBufferSlots> OwnVertex{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, k_ConstantBufferSlots> OwnPixel{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, k_VertexBufferSlots> VertexCopies{};
        std::uint64_t CopyBytes{ 0 };

        // The palette bytes of the draw (the shadow of cb12), the object of the set it belongs to (by handle) and the list of nodes that matched.
        std::vector<std::byte> Palette{};
        std::uint32_t ObjectHandle{ k_NoHandle };
        std::int32_t List{ -1 };

        // P8 (flag cloth): a palette that follows node 0 of its object at a fixed place (MatchAttachedPalette): the emitter writes the skin of node 0 times this.
        std::optional<SkinMatrix> Attachment{};

        // P8 (2026-12-13): for an attached plain draw whose vertices come from a buffer the game writes every frame (the cloth, simulated by the CPU of the game
        // in world space, with a vertex shader that reads no palette), the inverse of the skin of node 0 at capture. With our cloth shader (WorldClothShaders) the
        // emitter writes the skin of node 0 of the ghost times this, which moves the captured vertices from the flag at capture to the flag of the ghost.
        std::optional<SkinMatrix> WorldPlace{};

        // P8: the vertex buffer slots whose copy was made from a buffer the game writes every frame (the ring buffer of a cloth), a bit per slot. Those are
        // drawn from the copy whatever the class of the slot.
        std::uint32_t StreamedVertexSlots{ 0 };

        // P6, team color: the shadow bytes of the pixel cb0 of the draw when that buffer carries the team color of the target (TeamSlots says at which of
        // k_TeamColorOffsets) and the team of that color, so a ghost of another team is drawn with a copy of it that has its own color. Empty, 0 and k_NoTeam when
        // it does not.
        std::vector<std::byte> TeamConstants{};
        std::uint8_t TeamSlots{ 0 };
        std::uint8_t TeamOfConstants{ k_NoTeam };
    };

    // Everything the emission binds as the engine had it, to put it back exactly: the state of a draw plus the shaders the recipe does not use and the predicate.
    struct EmissionSaved
    {
        RecipeDraw State{};
        Microsoft::WRL::ComPtr<ID3D11GeometryShader> GeometryShader{};
        Microsoft::WRL::ComPtr<ID3D11HullShader> HullShader{};
        Microsoft::WRL::ComPtr<ID3D11DomainShader> DomainShader{};
        Microsoft::WRL::ComPtr<ID3D11Predicate> Predicate{};
        BOOL PredicateValue{ FALSE };
    };

    struct RecipeShapeData
    {
        SegmentShape Shape{};
        RecipeLive Live{};
        std::vector<RecipeDraw> Draws{};
        std::uint32_t LiveSlots{ 0 };
        std::uint32_t CopiedSlots{ 0 };
    };

    // What the capture of a recipe hands to the emitter: the records of the draws of the target (in frame C order), the objects it kept for each, the analysis
    // of the segments and the shadow bytes of the target.
    struct RecipeCapture
    {
        std::uint32_t Target{ k_NoHandle };
        std::vector<DrawRecord> Records{};
        std::vector<RecipeDraw> Draws{};
        SegmentAnalysis Analysis{};
        ShadowCopies Copies{};

        // P6: the capture of an object to add to the recipe there is (a flag), not a recipe of its own.
        bool IsAddition{ false };
    };

    // P6 of the theater (Diseno/27): the poses of the ghosts the recipe draws in a frame, given by whoever plays the recorded runs (the Viewer) to the render thread.
    // Most ghosts a frame holds: the cap of the recipe emission (k_MaxClones). A frame with more keeps the first ones.
    inline constexpr std::size_t k_MaxGhosts{ 256 };

    // One object of a ghost: the tag of its definition (the first u32 of its datum, the same in the poses and in the recipe), its node matrices in world space and
    // its team as recorded (a carried flag has the team of the flag, not the one of the player).
    struct GhostObject
    {
        std::uint32_t DefinitionTag{ 0 };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Nodes{};
        std::uint8_t Team{ k_NoTeam };
    };

    // One ghost: the objects of one run at the instant of the frame (its biped, its weapons and armor ability, the object it rides) and the team of its player
    // (the values of Common::Team::Type::Team), which decides its color.
    struct GhostPose
    {
        std::vector<GhostObject> Objects{};
        std::uint8_t Team{ k_NoTeam };
    };

    // P6, team color (measured with Tools/color_diff.py on a red and a blue bot, 2026-12-11): the pixel shaders of a spartan read the team color as a float3 in
    // cb0 at +0x00 (primary) and +0x10 (secondary), each channel a byte over 255. Only the teams that were measured are in the table: a ghost of any other team keeps
    // the color of the target.
    struct TeamColor
    {
        std::uint8_t Team{ k_NoTeam };
        std::array<float, 3> Rgb{};
    };

    inline constexpr std::array<TeamColor, 2> k_TeamColors{
        TeamColor{ .Team = 0, .Rgb = { 172.0f / 255.0f, 6.0f / 255.0f, 6.0f / 255.0f } },
        TeamColor{ .Team = 1, .Rgb = { 10.0f / 255.0f, 45.0f / 255.0f, 153.0f / 255.0f } } };

    // The offsets in the pixel cb0 that may hold the team color (a bit of RecipeDraw::TeamSlots each), the pixel slot it is in, the largest cb0 the emitter
    // recolors and how far a float of the shadow may be from the table to count as that color.
    inline constexpr std::array<std::size_t, 2> k_TeamColorOffsets{ 0x00, 0x10 };
    inline constexpr UINT k_TeamColorSlot{ 0 };
    inline constexpr std::size_t k_MaxTeamConstantBytes{ 256 };
    inline constexpr float k_TeamColorTolerance{ 0.0005f };

    // What the bytes of a pixel cb0 say about the team color: the offsets that hold one of the table (bits of k_TeamColorOffsets) and the team of the first.
    struct TeamColorMatch
    {
        std::uint8_t Slots{ 0 };
        std::uint8_t Team{ k_NoTeam };
    };

    // The ghosts of one frame. Version goes up at each one the player publishes, so the render thread copies a frame only once.
    struct GhostFrame
    {
        std::uint64_t Version{ 0 };
        std::vector<GhostPose> Ghosts{};
    };

    // P6 (Diseno/27): an object of the set the recipe was made from, kept with the recipe so the ghosts of the theater are drawn without the target: its handle (the
    // ObjectHandle of its draws), the tag of its definition (how a ghost object is matched to it) and a copy of its model (the inverses and the palette lists).
    struct RecipeOwner
    {
        std::uint32_t Handle{ k_NoHandle };
        std::uint32_t DefinitionTag{ 0 };
        ModeLayout Mode{};
    };

    // P6: the skins of every ghost of a frame for every owner of the recipe, computed once per frame. Cell ghost * Owners + owner, empty when the ghost has no object
    // of that definition or its nodes are not the ones of the model.
    struct GhostSkinTable
    {
        std::size_t Ghosts{ 0 };
        std::size_t Owners{ 0 };
        std::vector<std::vector<SkinMatrix>> Cells{};

        // The team of the object of each cell (k_NoTeam for an empty one), the color its draws take.
        std::vector<std::uint8_t> Teams{};
    };

    // What AddToRecipe did with an object captured apart: the draws and the owners (classes of object) it added, the owners it left out because the recipe already
    // had their class, and whether it refused the whole object because its shapes do not fit in k_RecipeMaxBookShapes.
    struct RecipeAddition
    {
        std::size_t Draws{ 0 };
        std::size_t Owners{ 0 };
        std::size_t KnownOwners{ 0 };
        bool IsFull{ false };
    };

    // P8: a plain Draw of a capture as the recipe saw it: left out and why, or kept in a shape (attached to node 0 of the target, the vertex buffers copied at
    // the capture because the game writes them every frame, and the slots of the shape that stay live and so are not its own).
    struct PlainDrawNote
    {
        std::int32_t Pass{ k_NoPassMark };
        std::uint32_t Count{ 0 };
        std::uint32_t Start{ 0 };
        RecipeExclusion Exclusion{ RecipeExclusion::None };
        std::int32_t Shape{ -1 };
        bool IsAttached{ false };
        float Distance{ 0.0f };
        std::uint32_t StreamedVertexSlots{ 0 };
        std::uint32_t LiveVertexBuffers{ 0 };
        bool IsLayoutLive{ false };
        bool IsVertexShaderLive{ false };
        bool IsPixelShaderLive{ false };
        bool IsWorldPlaced{ false };
    };

    struct Recipe
    {
        std::uint32_t Target{ k_NoHandle };

        // P6: the objects of the set when the recipe was made, with their models.
        std::vector<RecipeOwner> Owners{};
        std::vector<RecipeShapeData> Shapes{};
        std::array<std::uint32_t, k_RecipeExclusionCount> Excluded{};
        std::vector<ExcludedShape> OutOfShape{};
        std::uint64_t CopyBytes{ 0 };

        // P8: what became of each plain Draw of the capture (the flag cloth), for the log. Not carried by AddToRecipe.
        std::vector<PlainDrawNote> PlainDraws{};
    };

    // What the hooks of the render targets and viewports saw bound (render thread only), and the epoch that goes up at each change.
    struct BoundTargets
    {
        std::array<std::uint64_t, k_TargetSlots> Targets{};
        std::uint64_t Depth{ 0 };
        ViewportBinding Viewport{};
        std::uint32_t ViewportCount{ 0 };
        std::uint64_t Epoch{ 0 };
    };

    // What DecideEmission says about a draw.
    enum class EmitDecision : std::uint8_t
    {
        NoRecipe,
        SameEpoch,
        NotRecipeShape,
        AlreadyEmitted,
        Emit
    };

    // The first draw of an epoch: whether to emit and which shape. Shape is the index in the recipe.
    struct EmitChoice
    {
        EmitDecision Decision{ EmitDecision::NoRecipe };
        std::size_t Shape{ 0 };
    };

    // One draw of the recipe that uses a vertex shader, for the dump of the shaders (IN.1 B): where it is, what kind of draw, the bytes of its palette (cb12)
    // and the range bound at the slot if there was one (0 when the whole buffer), and the input layout it binds (a pointer: its elements are not known).
    struct ShaderDumpDraw
    {
        std::uint32_t Shape{ 0 };
        std::uint32_t Draw{ 0 };
        DrawKind Kind{ DrawKind::DrawIndexed };
        std::uint32_t Count{ 0 };
        std::uint32_t InstanceCount{ 0 };
        std::uint32_t PaletteBytes{ 0 };
        std::uint32_t BoundFirst{ 0 };
        std::uint32_t BoundCount{ 0 };
        std::uint64_t Layout{ 0 };
    };

    // The text a shader compiler gives about a bytecode: the reflection (constant buffers, input signature) and the disassembly.
    struct ShaderText
    {
        std::string Reflection{};
        std::string Disassembly{};
    };

    // One vertex shader of the recipe in the dump: the bytecode facts (size, hash, container, checksums), the text of the compiler and the draws that use it.
    struct ShaderDumpEntry
    {
        std::uint64_t Shader{ 0 };
        bool HasBytecode{ false };
        std::uint64_t Size{ 0 };
        std::uint64_t Hash{ 0 };
        Common::Dxbc::Type::DxbcError Error{ Common::Dxbc::Type::DxbcError::None };
        std::vector<Common::Dxbc::Type::DxbcChunk> Chunks{};
        std::optional<Common::Dxbc::Type::DxbcChecksum> Stored{};
        std::optional<Common::Dxbc::Type::DxbcChecksum> Computed{};
        ShaderText Text{};
        std::vector<ShaderDumpDraw> Draws{};
    };

    struct ShaderDump
    {
        ShaderBytecodeCounts Counts{};
        bool IsCompilerLoaded{ false };
        std::string Note{};
        std::uint32_t Draws{ 0 };
        std::vector<ShaderDumpEntry> Entries{};
    };

    // Where the ghosts of the recipe go (IN.1): Line puts ghost i at i times the offset, Grid on a square grid of ceil(sqrt(N)) columns.
    enum class GhostPlacement : std::uint8_t
    {
        Line,
        Grid
    };

    // Frames of GPU timing queries in flight at once, and the emissions of a frame that can be timed (one per shape of the recipe).
    inline constexpr std::size_t k_GpuRingFrames{ 8 };
    inline constexpr std::size_t k_GpuMaxEmissions{ k_RecipeMaxShapes };

    // What a slot of the GPU timing ring is doing (IN.1).
    enum class GpuSlotState : std::uint8_t
    {
        Free,
        Open,
        Pending
    };

    // The raw answers of the queries of one frame: the ticks of the start and the end (the two Presents) and of each emission of the recipe.
    struct GpuFrameStamps
    {
        std::uint64_t Frequency{ 0 };
        bool IsDisjoint{ false };
        std::uint64_t FrameBegin{ 0 };
        std::uint64_t FrameEnd{ 0 };
        std::vector<std::pair<std::uint64_t, std::uint64_t>> Emissions{};
    };

    // What a frame of GPU timing gave: milliseconds of the whole frame (between the two Presents) and of the emissions of the recipe added up.
    struct GpuFrameTime
    {
        float FrameMs{ 0.0f };
        float RecipeMs{ 0.0f };
    };

    // Why a frame of GPU timing was used or discarded.
    enum class GpuFrameKind : std::uint8_t
    {
        Used,
        Disjoint,
        NoAnswer
    };

    struct GpuFrameOutcome
    {
        GpuFrameKind Kind{ GpuFrameKind::NoAnswer };
        GpuFrameTime Time{};
    };

    // Frames of GPU timing used and discarded since the timing started.
    struct GpuTimingCounts
    {
        std::uint32_t Used{ 0 };
        std::uint32_t Disjoint{ 0 };
        std::uint32_t NoAnswer{ 0 };
    };

    // What the panel shows of the GPU timing: the average of the last k_CloneWindowFrames used frames, their maximum and the frames discarded.
    struct GpuTimingStatus
    {
        bool IsAvailable{ true };
        std::uint32_t Samples{ 0 };
        float RecipeMs{ 0.0f };
        float RecipeMsMax{ 0.0f };
        float FrameMs{ 0.0f };
        float FrameMsMax{ 0.0f };
        float RecipeMsPerGhost{ 0.0f };
        GpuTimingCounts Counts{};
    };

    // Counters of one frame of the emission, and the average the panel shows.
    // IN.1 C: why a draw of the recipe is drawn with a call per ghost (the old path) and not with one instanced call per batch of ghosts. None is the draw that is
    // instanced (or every draw while the instancing is off, which is not a fallback).
    enum class InstanceFallback : std::uint8_t
    {
        None,
        NoBytecode,
        PatchRefused,
        DeviceRefused,
        SwitchedOff,
        NotPlain,
        BadPalette,
        NoBuffer,
        VsLive
    };

    inline constexpr std::size_t k_InstanceFallbackCount{ 9 };

    // What the cache of variants says about one vertex shader at one step: the variant to bind (null when there is none) and why not.
    struct InstanceVariant
    {
        ID3D11VertexShader* Shader{ nullptr };
        InstanceFallback Reason{ InstanceFallback::None };

        // Set only by the call that made the entry: the caller logs the refusals once.
        bool IsNew{ false };
        std::string Detail{};
    };

    // P8 (flag cloth): what WorldClothShaders gives for a vertex shader of the game: ours when it can take its place, else null, why, and whether this call made
    // the entry (the caller logs once).
    struct WorldClothShader
    {
        ID3D11VertexShader* Shader{ nullptr };
        bool IsNew{ false };
        std::string Detail{};
    };

    // The palette of the instances is read by the patched shaders at the slot 12 with up to 4096 float4 (the most a constant buffer holds): 65536 bytes.
    inline constexpr std::uint32_t k_InstanceConstants{ 4096 };
    inline constexpr std::uint32_t k_InstanceBufferBytes{ 65536 };

    struct RecipeFrameCounts
    {
        std::uint32_t Emissions{ 0 };
        std::uint32_t Draws{ 0 };
        std::uint32_t SkippedDraws{ 0 };
        std::uint32_t NoSet{ 0 };
        std::uint32_t Ghosts{ 0 };
        std::uint32_t SrvHazards{ 0 };

        // IN.1 C: draw calls made (an instanced batch is one), the batches, the ghost draws that went by instancing and by the old path, and the draws that fell back
        // to the old path by reason (the instancing was on).
        std::uint32_t DrawCalls{ 0 };
        std::uint32_t InstancedBatches{ 0 };
        std::uint32_t InstancedGhostDraws{ 0 };
        std::uint32_t OldPathGhostDraws{ 0 };
        std::array<std::uint32_t, k_InstanceFallbackCount> Fallbacks{};
        double Microseconds{ 0.0 };

        // P6: the ghosts of the theater in the frame (0 when the copies of the recipe are drawn) and the ghost draws left out because the ghost has no object of the
        // definition of the draw.
        std::uint32_t TheaterGhosts{ 0 };
        std::uint32_t TheaterMissing{ 0 };

        // P6: the ghost draws that went with the color of their own team (a copy of the pixel cb0 with the color changed).
        std::uint32_t TeamColored{ 0 };
    };

    // One draw of a shape of the recipe, for the panel: what it is (the shaders and blend state it keeps, 0 when the slot is live) and whether it is emitted.
    struct RecipeDrawStatus
    {
        std::uint64_t VertexShader{ 0 };
        std::uint64_t PixelShader{ 0 };
        std::uint64_t Blend{ 0 };
        std::uint32_t Count{ 0 };
        bool IsEnabled{ true };
        bool HasBytecode{ false };
        bool IsOldPath{ false };
    };

    // What the panel turned off: whole shapes and single draws (shape number in the high half of the key). Not saved.
    struct RecipeSwitches
    {
        std::set<std::uint32_t> ShapesOff{};
        std::set<std::uint64_t> DrawsOff{};

        // IN.1 C: the draws the panel sends to the old path (a call per ghost) even with the instancing on.
        std::set<std::uint64_t> OldPath{};
    };

    inline constexpr auto MakeDrawSwitchKey(std::uint32_t shape, std::uint32_t draw) -> std::uint64_t
    {
        return (static_cast<std::uint64_t>(shape) << 32) | draw;
    }

    struct RecipeShapeStatus
    {
        std::int32_t Pass{ k_NoPassMark };
        bool IsEnabled{ true };
        std::vector<RecipeDrawStatus> List{};
        std::uint32_t TargetFormat{ 0 };
        std::uint32_t DepthFormat{ 0 };
        std::uint32_t Width{ 0 };
        std::uint32_t Height{ 0 };
        std::uint32_t Draws{ 0 };
        std::uint32_t LiveSlots{ 0 };
        std::uint32_t CopiedSlots{ 0 };
        std::uint32_t Emissions{ 0 };
    };

    enum class RecipeState : std::uint8_t
    {
        Off,
        NoRecipe,
        Emitting,
        Capturing,
        Failed
    };

    struct DrawRecipeStatus
    {
        RecipeState State{ RecipeState::Off };
        bool HasRecipe{ false };
        std::uint32_t Draws{ 0 };
        std::uint64_t CopyBytes{ 0 };
        std::vector<RecipeShapeStatus> Shapes{};
        std::array<std::uint32_t, k_RecipeExclusionCount> Excluded{};
        std::uint32_t OutOfShapeDraws{ 0 };
        float EmissionsPerFrame{ 0.0f };
        float DrawsPerFrame{ 0.0f };
        float SkippedPerFrame{ 0.0f };
        float NoSetPerFrame{ 0.0f };
        float SrvHazardsPerFrame{ 0.0f };

        // The hooks that follow the targets and are not installed (bits of k_RecipeHook*), with which the emission refuses to run.
        std::uint32_t MissingHooks{ 0 };
        float MicrosecondsPerFrame{ 0.0f };
        float MicrosecondsPerDraw{ 0.0f };
        float GhostsPerFrame{ 0.0f };
        float MicrosecondsPerGhost{ 0.0f };
        GpuTimingStatus Gpu{};
        bool IsTargetHidden{ false };

        // IN.1 B: the bytecode of the vertex shaders the game created, how many draws of the recipe have theirs, and the file of the last dump of the shaders.
        ShaderBytecodeCounts Shaders{};
        std::uint32_t DrawsWithBytecode{ 0 };
        std::string ShaderDumpPath{};

        // IN.1 C: whether the instancing is on, per frame (average of the window) the draw calls, the instanced batches, the ghost draws by each path and the draws
        // that fell back by reason, and the variants of the vertex shaders the cache holds (made, refused).
        bool IsInstanced{ false };
        float DrawCallsPerFrame{ 0.0f };
        float InstancedBatchesPerFrame{ 0.0f };
        float InstancedGhostDrawsPerFrame{ 0.0f };
        float OldPathGhostDrawsPerFrame{ 0.0f };
        std::array<float, k_InstanceFallbackCount> FallbacksPerFrame{};
        std::uint32_t VariantsMade{ 0 };
        std::uint32_t VariantsRefused{ 0 };

        // P6: whether the ghosts are the ones of the theater, per frame its ghosts and its ghost draws left out (no object of that definition), and the owners of the
        // recipe and how many of them have no definition tag (a ghost cannot be matched to them).
        bool IsTheater{ false };
        float TheaterGhostsPerFrame{ 0.0f };
        float TheaterMissingPerFrame{ 0.0f };
        std::uint32_t Owners{ 0 };
        std::uint32_t OwnersWithoutTag{ 0 };

        // The classes of object the recipe draws: the definition tags of its owners, without 0 and without repeats, in the order of the owners. The theater compares
        // them with the classes of its runs to know which ones to capture.
        std::vector<std::uint32_t> OwnerTags{};

        // P6: the draws of the recipe whose pixel cb0 holds the team color, and per frame the ghost draws recolored for their team.
        std::uint32_t TeamColorDraws{ 0 };
        float TeamColoredPerFrame{ 0.0f };

        // A line the panel shows under the state (why a recipe was refused), or empty.
        std::string Note{};
    };

    // TEMPORAL RE-H1: the render entry table and the palette cache of the engine (A24 sec. 3, 5 and 7), read every pass of objects and fed by the entry
    // injection test: copies of a render entry of the game, kept in Artemis memory, drawn by the model render of the engine 0x298EC0 at the end of the passes
    // of objects. It all goes when RE-H closes. RVAs of haloreach.dll, read from the decomp.

    // The table of render entries the engine fills per view and its two u16 counters (capacity, then used).
    inline constexpr std::uint32_t k_RenderEntryTableRva{ 0x29207F0 };
    inline constexpr std::uint32_t k_RenderEntryCapacityRva{ 0x29207E8 };
    inline constexpr std::uint32_t k_RenderEntryUsedRva{ 0x29207EA };
    inline constexpr std::uint32_t k_RenderEntryStride{ 0xA8 };

    // The u16 capacity and used count of the visible lists (16 bytes each: pass mask, first entry, entry count) the passes walk.
    inline constexpr std::uint32_t k_VisibleListCapacityRva{ 0x291C7C8 };
    inline constexpr std::uint32_t k_VisibleListUsedRva{ 0x291C7CA };

    // The int32 depth of the stack of marks of the entry table. 0x14ED10 pushes the used counts of the entry table, the visible lists and other tables
    // before a batch drawn apart (0x227538, objects of a separate list), and 0x14EF38 pops them after it: inside a batch an index is another object, so the
    // copies are only drawn at the outer depth.
    inline constexpr std::uint32_t k_RenderEntryMarkDepthRva{ 0x29207DC };

    // The fields of a render entry the test reads or writes.
    inline constexpr std::uint32_t k_EntryRegionCountOffset{ 0x00 };
    inline constexpr std::uint32_t k_EntryModelOffset{ 0x04 };
    inline constexpr std::uint32_t k_EntryDrawFlagsOffset{ 0x54 };
    inline constexpr std::uint32_t k_EntryVisibleOffset{ 0x89 };
    inline constexpr std::uint32_t k_EntryPaletteOffset{ 0x90 };
    inline constexpr std::uint32_t k_EntrySecondPaletteOffset{ 0x94 };
    inline constexpr std::uint32_t k_EntryRenderStateOffset{ 0x98 };

    // The mesh of each region the model render draws (a byte per region, k_NoMesh for a region left out), the pointer 0x24A810 sets to the last 16 bytes of the
    // region block of the object (+0x17C of its datum: a mask of four u32 0x1CC318 writes), and the center of the object 0x2993E8 reads for its light.
    inline constexpr std::uint32_t k_EntryRegionMeshesOffset{ 0x0E };
    inline constexpr std::uint8_t k_NoMesh{ 0xFF };
    inline constexpr std::uint32_t k_EntryRegionMaskOffset{ 0x40 };
    inline constexpr std::size_t k_RegionMaskBytes{ 0x10 };
    inline constexpr std::uint32_t k_EntryCenterOffset{ 0x6C };

    // The render state of +0x98 points 0x120 into a block of 0x270 of a pool of the engine (0x264768). The model render reads it up to +0x104 (the probes of
    // light at +0xF0 to +0x100, the scale at +0xE8): a template keeps the rest of the block from the pointer on.
    inline constexpr std::size_t k_RenderStateCopyBytes{ 0x270 - 0x120 };

    // The palette cache: a buffer the engine empties every frame (offset 0, a new frame number) and a reservation gives (frame << 18 | offset) of. The int32
    // offset in use, the frame number and the highest offset ever used are three globals.
    inline constexpr std::uint32_t k_PaletteCacheRva{ 0xC51C40 };
    inline constexpr std::uint32_t k_PaletteOffsetRva{ 0x4E3888C };
    inline constexpr std::uint32_t k_PaletteFrameRva{ 0x4E38884 };
    inline constexpr std::uint32_t k_PalettePeakRva{ 0x4E38880 };
    inline constexpr std::uint32_t k_PaletteIndexMask{ 0x3FFFF };

    // The bytes a reservation may reach, without and with priority.
    inline constexpr std::uint32_t k_PaletteLimit{ 0x30C00 };
    inline constexpr std::uint32_t k_PalettePriorityLimit{ 0x35C00 };

    // A palette: a u16 at +0 (the matrix count only for a model of one region: a biped of 15 regions has 1 there), the matrices of each region (s16
    // first, u16 count, the region index of the entry) from +8, at most k_MaxPaletteRegions, the matrices from +0x48 (0x29A0E4 uploads the ones of the
    // region it draws). A matrix is a float3x4 by rows: the translation is the fourth float of each row.
    inline constexpr std::uint32_t k_PaletteCountOffset{ 0x00 };
    inline constexpr std::uint32_t k_PaletteRegionsOffset{ 0x08 };
    inline constexpr std::uint32_t k_PaletteRegionBytes{ 0x04 };
    inline constexpr std::int32_t k_MaxPaletteRegions{ 16 };
    inline constexpr std::uint32_t k_PaletteMatricesOffset{ 0x48 };
    inline constexpr std::uint32_t k_PaletteMatrixBytes{ 0x30 };
    inline constexpr std::array<std::size_t, 3> k_PaletteTranslationFloats{ 3, 7, 11 };

    // The two floats the pass list sets from the render state of each entry (+0xE8, +0xEC) before it draws it and puts back to 1 after.
    inline constexpr std::uint32_t k_ObjectScaleRva{ 0xB43B10 };

    // The probe of the fake object (Diseno A24). 0x24A588 builds the render entry of one object (handle, distance -1.0f so it measures it from the sphere, flag 0,
    // entry, extra byte), reading the object through three slots of the thread context: the headers of the objects (+0x10), the pool of render states (+0x218) and
    // the map from an object to its render state (+0x678). The probe points the three at tables of its own for one call, with one object at index 0x800: the pose
    // history takes only indices under 0x800, so the fake object reads its nodes from its datum and collides with no object of the game.
    inline constexpr std::uint32_t k_PrepareEntryRva{ 0x24A588 };
    inline constexpr std::uintptr_t k_ThreadContextRenderPoolOffset{ 0x218 };
    inline constexpr std::uintptr_t k_ThreadContextPoolMapOffset{ 0x678 };
    inline constexpr std::uintptr_t k_ThreadContextQueueFlagOffset{ 0x6F0 + 0x8 };
    inline constexpr std::uint32_t k_FakeObjectIndex{ 1u << 11 };
    inline constexpr std::uint32_t k_FakeObjectSalt{ 0x7A11 };
    // One fake object for each object of each ghost, at indices 0x800 and up.
    inline constexpr std::uint32_t k_MaxFakeObjects{ 256 };
    inline constexpr std::uint32_t k_FakeObjectCount{ k_FakeObjectIndex + k_MaxFakeObjects };
    inline constexpr std::uint32_t k_FakePoolCapacity{ k_MaxFakeObjects };
    // The types of object that are units (biped, vehicle, giant): only their datum has the fields of a unit.
    // The change colors of a datum are three floats each: an entry with the color of a measured team is the team color of the copied object.
    inline constexpr std::size_t k_ChangeColorBytes{ 3 * sizeof(float) };
    inline constexpr float k_ChangeColorTolerance{ 2.0f / 255.0f };
    inline constexpr std::uint32_t k_UnitKindMask{ 1u << 0 | 1u << 1 | 1u << 12 };
    inline constexpr std::size_t k_DataArrayHeaderBytes{ 0x60 };
    inline constexpr std::size_t k_DataArrayUsedBitsOffset{ 0x58 };
    inline constexpr std::size_t k_DataArrayNextIndexOffset{ 0x40 };
    inline constexpr std::size_t k_FakeDatumBytes{ 0x4000 };
    inline constexpr std::size_t k_ObjectHeaderBytes{ 0x18 };
    struct ObjectHeader
    {
        std::array<std::uint8_t, k_ObjectHeaderBytes> Bytes{};
    };

    // A copy of the datum of an object of one render model kept on disk, so the ghosts of that model are drawn as objects of the engine with no object of that
    // model in the game: the render model (its tag and the counts of its layout, which a copy taken on another map does not match), the header and the datum.
    // The handles of live objects in the datum are -1 (they belong to the match it was taken in).
    struct SavedDatum
    {
        std::uint32_t ModeTag{ 0 };
        std::uint32_t NodeCount{ 0 };
        std::uint32_t MeshCount{ 0 };
        ObjectHeader Header{};
        std::vector<std::uint8_t> Datum{};
    };

    // The file of the saved datums in the folder of Artemis: its name, its first four bytes ("AGDT") and the version of its layout. After the magic, the
    // version and the count (u32 each), each datum: the mode tag, the node count, the mesh count (u32 each), the header, the size of the datum (u32), the datum.
    inline constexpr std::string_view k_SavedDatumFile{ "GhostObjectDatums.bin" };
    inline constexpr std::uint32_t k_SavedDatumMagic{ 0x54444741 };
    inline constexpr std::uint32_t k_SavedDatumVersion{ 1 };

    // Where the datum of a ghost object comes from: the template of its model (taken in this match) or the saved datum of its mode, none when neither.
    struct DatumSource
    {
        const std::vector<std::uint8_t>* Datum{ nullptr };
        const ObjectHeader* Header{ nullptr };
        bool IsSaved{ false };
    };
    inline constexpr std::size_t k_EntryObjectHandleOffset{ 0xA0 };
    using PrepareEntryFunction = auto(__fastcall*)(std::uint32_t handle, std::uint32_t distanceBits, std::uint8_t flag, void* entry, std::uint8_t* extra) -> std::uint8_t;
    inline constexpr std::uint32_t k_RenderStateScaleOffset{ 0xE8 };

    // The passes of objects (the first argument of the pass list 0x29A600): depth only, albedo, opaque color and shadow.
    inline constexpr std::uint32_t k_DepthPass{ 0xB };
    inline constexpr std::uint32_t k_AlbedoPass{ 0 };
    inline constexpr std::uint32_t k_ColorPass{ 2 };
    inline constexpr std::uint32_t k_ShadowPass{ 3 };

    // The options the pass list 0x29A960 builds for the model render, for an entry with no fade. Switches[3] must not be 0 or no part is drawn.
    struct ModelDrawOptions
    {
        std::array<std::uint8_t, 4> Switches{};
        std::uint32_t Mode{ 0 };
        std::uint32_t Reserved{ 0 };
        float Fade{ 0.0f };
    };

    static_assert(sizeof(ModelDrawOptions) == 0x10);

    // The model render of the engine: draws the parts of one entry that belong to the pass. With defer 0 the transparent parts are left out.
    using RenderModelFunction = auto(__fastcall*)(void* entry, const ModelDrawOptions* options, std::uint8_t defer, std::uint32_t flags, std::int32_t pass,
        std::uint32_t extra) -> void;

    // The reservation of the palette cache 0x25093C rounds the bytes up to k_PaletteAlignment and gives (frame << k_PaletteFrameShift | offset).
    inline constexpr std::uint32_t k_PaletteAlignment{ 4 };
    inline constexpr std::uint32_t k_PaletteFrameShift{ 18 };

    // The most matrices a palette the test copies may have, and the most candidates the panel lists.
    inline constexpr std::uint32_t k_MaxPaletteMatrices{ 255 };
    inline constexpr std::size_t k_MaxEntryCandidates{ 8 };

    // The bytes of the palette cache the injection leaves free for the reservations the engine makes after it in the frame.
    inline constexpr std::uint32_t k_PaletteHeadroom{ 0x8000 };

    // The bytes logged at the RVA of each function of the test, to pin its prologue later.
    inline constexpr std::size_t k_LoggedPrologueBytes{ 32 };

    // The most copies the test draws.
    inline constexpr std::uint32_t k_MaxInjectedEntries{ 4096 };

    // The most entries of one group (an object and the ones around it: a spartan, its weapons, its armor ability) and the radius a new test groups them in,
    // in world units (0 copies the source alone).
    inline constexpr std::size_t k_MaxGroupMembers{ 16 };
    inline constexpr float k_DefaultGroupRadius{ 1.0f };

    // A copy of a render entry in Artemis memory, the member of the group it copies, and where it is drawn, relative to its source.
    struct alignas(16) InjectedEntry
    {
        std::array<std::uint8_t, k_RenderEntryStride> Bytes{};
        Vec3 Offset{};
        std::uint16_t Member{ 0 };
    };

    // One entry of the group the copies are made of: its index and palette index in the table (to see that it is still the same object), its render state,
    // its bytes and the bytes of its palette as they were copied (the copies are laid out again from them while the source is out of view), the place of its
    // first matrix, and the slot of the cache its copies share in the shared mode.
    struct GroupMember
    {
        std::uint16_t Index{ 0 };
        std::uint32_t Palette{ 0 };
        std::uintptr_t RenderState{ 0 };
        std::array<std::uint8_t, k_RenderEntryStride> EntryBytes{};
        std::vector<std::uint8_t> PaletteBytes{};
        Vec3 Position{};
        std::uint32_t SharedSlot{ 0 };
    };

    // The radius in world units of the sphere around the first matrix of the source a copy is culled with, added to the group radius (a spartan and what it
    // carries fit in it).
    inline constexpr float k_CopyCullRadius{ 1.0f };

    // How the copies get their palette: each its own reservation, or one reservation rewritten before each copy is drawn.
    enum class InjectionSlot : std::uint8_t
    {
        Own,
        Shared
    };

    // The passes the copies are drawn in, as bits.
    enum class InjectionPass : std::uint8_t
    {
        Depth = 1,
        Albedo = 2,
        Color = 4,
        Shadow = 8
    };

    // The passes of a new test: depth, albedo and color (the three the engine draws an opaque object in before the light).
    inline constexpr std::uint8_t k_DefaultInjectionPasses{ static_cast<std::uint8_t>(InjectionPass::Depth) | static_cast<std::uint8_t>(InjectionPass::Albedo)
        | static_cast<std::uint8_t>(InjectionPass::Color) };

    // What the injection draws: copies of a group of visible entries of the game, or the ghosts of the theater (the recorded poses of the runs, GhostFrameStore).
    enum class InjectionSource : std::uint8_t
    {
        Copies,
        Theater
    };

    // The most models the theater keeps a template of, and the most the panel lists of the models a ghost needs that have none yet.
    inline constexpr std::size_t k_MaxEntryTemplates{ 64 };
    inline constexpr std::size_t k_MaxListedModels{ 8 };

    // The radius in world units of the sphere around the root of a ghost object it is culled with.
    inline constexpr float k_GhostCullRadius{ 2.0f };

    // The render entry of one model taken once from an entry of the game, which every ghost object of that model is drawn with: its bytes, its palette (the
    // header of the regions and the matrices), a copy of its render state and of its region mask, the place of its center and of its first matrix. The entry
    // of a ghost points into the copies, so a template never moves once made (the service keeps them by pointer).
    struct alignas(16) EntryTemplate
    {
        std::uint16_t Model{ 0 };
        std::array<std::uint8_t, k_RenderEntryStride> EntryBytes{};
        std::vector<std::uint8_t> PaletteBytes{};
        std::array<std::uint8_t, k_RenderStateCopyBytes> RenderState{};
        bool HasRenderState{ false };
        std::array<std::uint8_t, k_RegionMaskBytes> RegionMask{};
        bool HasRegionMask{ false };
        Vec3 Center{};
        Vec3 Root{};

        // The probe of the fake object (Diseno A24): the datum of the object the template was taken from and its header in the table of objects, or empty.
        std::vector<std::uint8_t> Datum{};
        ObjectHeader DatumHeader{};
    };

    // Why the model of a definition of the theater cannot be drawn.
    enum class TheaterModelState : std::uint8_t
    {
        // The definition, its model (hlmt) or its render model (mode) did not resolve, or the mode did not read.
        Unresolved,
        // The mode read, no entry of the game showed it yet.
        NoTemplate,
        // The template does not fit the mode (a mesh or node out of range, matrices past the palette, two nodes for one matrix), or the recorded nodes are not
        // the nodes of the mode.
        BadLayout,
        Ready
    };

    // What the theater knows of one definition of a ghost object: the tag of its render model, the layout of that model, its template and the node each matrix of
    // the palette of the template takes (-1 for a matrix that keeps the one of the template, moved with the object).
    struct TheaterModel
    {
        std::uint32_t ModeTag{ 0 };
        ModeLayout Mode{};
        const EntryTemplate* Template{ nullptr };
        std::vector<std::int16_t> SlotNodes{};
        TheaterModelState State{ TheaterModelState::Unresolved };
    };

    // One ghost object of the frame ready to draw: its template, where its palette is in the bytes of the frame, its center and its root.
    struct GhostDraw
    {
        const EntryTemplate* Template{ nullptr };
        std::size_t PaletteOffset{ 0 };
        Vec3 Center{};
        Vec3 Root{};
    };

    // What the last build of the ghost objects counted, for the panel: the ghosts and their objects, the objects left out (no render model, no template, a
    // template or nodes that do not fit), the models still without a template (at most k_MaxListedModels) and the bytes of palette reserved in the frame.
    struct TheaterCounts
    {
        std::uint32_t Ghosts{ 0 };
        std::uint32_t Objects{ 0 };
        std::uint32_t Unresolved{ 0 };
        std::uint32_t WithoutTemplate{ 0 };
        std::uint32_t BadLayout{ 0 };
        std::vector<std::uint16_t> Missing{};
        std::uint32_t PaletteBytes{ 0 };
    };

    // The counters of the two tables at one call of the pass list.
    struct EntryTableReading
    {
        std::uint16_t EntriesUsed{ 0 };
        std::uint16_t EntriesCapacity{ 0 };
        std::uint16_t ListsUsed{ 0 };
        std::uint16_t ListsCapacity{ 0 };
        std::int32_t PaletteOffset{ 0 };
        std::int32_t PalettePeak{ 0 };
        std::uint32_t PaletteFrame{ 0 };
    };

    // A visible entry of the table with a palette, a source the copies can be made of.
    struct EntryCandidate
    {
        std::uint16_t Index{ 0 };
        std::uint16_t Model{ 0 };
        std::int32_t Regions{ 0 };
        std::uint16_t Matrices{ 0 };
        bool HasSecondPalette{ false };
        Vec3 Position{};
    };

    // What the panel shows of the test, published once per frame of the engine.
    struct EntryInjectionStatus
    {
        // Whether the pass list is hooked and the two functions the injection calls are found.
        bool IsHooked{ false };
        bool AreFunctionsFound{ false };

        // The highest counters of the last frame, and the highest since the last reset.
        EntryTableReading Frame{};
        std::uint16_t PeakEntriesUsed{ 0 };
        std::uint16_t PeakListsUsed{ 0 };
        std::int32_t PeakPaletteOffset{ 0 };

        // The visible entries of the last color pass and the ones with the most matrices.
        std::uint16_t VisibleEntries{ 0 };
        std::vector<EntryCandidate> Candidates{};

        // The last frame of the injection: its source, the copies with a palette, the reservations refused, the calls of the model render, the bytes of the
        // palette cache the copies reserved (also counted in the offset above) and the time of the calls.
        std::int32_t SourceIndex{ -1 };
        std::uint16_t SourceMatrices{ 0 };
        std::uint32_t GroupMembers{ 0 };
        std::uint32_t Copies{ 0 };
        std::uint32_t SlotFailures{ 0 };
        std::uint32_t ModelCalls{ 0 };
        std::uint32_t PaletteBytes{ 0 };
        float Microseconds{ 0.0f };

        // Whether the last call drew the copies of the last source while it was out of view, and the copies it left out because they were out of the view.
        bool IsHolding{ false };
        std::uint32_t CulledCopies{ 0 };

        // The calls of the last frame that would have drawn the copies but were inside a batch drawn apart (skipped), and the outer depth of the marks.
        std::uint32_t BatchCalls{ 0 };
        std::int32_t OuterMarkDepth{ 0 };

        // The theater: the templates kept and their models, the ghosts and ghost objects of the frame and the ones drawn, the objects left out (no model, no
        // template, a template that does not fit) and the models still without a template.
        bool IsTheater{ false };
        std::uint32_t Templates{ 0 };
        std::uint32_t TheaterGhosts{ 0 };
        std::uint32_t TheaterObjects{ 0 };
        std::uint32_t TheaterObjectsDrawn{ 0 };
        std::uint32_t UnresolvedObjects{ 0 };
        std::uint32_t ObjectsWithoutTemplate{ 0 };
        std::uint32_t BadLayoutObjects{ 0 };
        std::vector<std::uint16_t> MissingModels{};

        // A line the panel shows under the counters (why the injection draws nothing), or empty.
        std::string Note{};

        // What the probe of the fake object did in its last frame, or empty while it is off.
        std::string FakeObjectNote{};
    };
}
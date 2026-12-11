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
    // ---- TEMPORAL RE-G2b (D423): the clone of one object by draws that are issued again with the skinning palette moved ----

    // The methods of ID3D11DeviceContext that the clone also hooks: the writes of a constant buffer that can hold a palette.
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

    // Palette buffers that are known at once, clones of a draw, draws emitted by the clone in a frame.
    inline constexpr std::size_t k_MaxPaletteBuffers{ 64 };
    inline constexpr std::uint32_t k_MaxClones{ 256 };
    inline constexpr std::uint32_t k_MaxCloneDraws{ 32768 };

    // A palette whose first matrix is this close (wu) to the reference of the target belongs to the target.
    inline constexpr float k_TargetRadius{ 1.5f };

    // RE-G2c: a palette entry matches the skin of a node when its translation is within a tolerance (wu) and each element of its rotation times its scale within
    // another. RE-G2c.2: with the interpolation slot of the object the entry is measured against the segment the skin moves along between the two frames
    // of the slot (the render draws the pose interpolated between them), with k_MatchTranslation and k_MatchRotation. Without a slot it is measured against the
    // skin of the mirror, which is one tick old, with the wider k_MirrorMatchTranslation and k_MirrorMatchRotation. A list of c matrices only matches a palette of
    // ByteWidth bytes when c * k_PaletteStride is more than ByteWidth / k_CoverageDivisor. The panel tells apart k_MatchBins sizes of palette, shows at most
    // k_ListSummaryMax lists, and the model is read again every k_ModeRetryFrames frames while it does not read.
    inline constexpr float k_MatchTranslation{ 0.03f };
    inline constexpr float k_MatchRotation{ 0.03f };
    inline constexpr float k_MirrorMatchTranslation{ 0.30f };
    inline constexpr float k_MirrorMatchRotation{ 0.08f };
    inline constexpr std::size_t k_CoverageDivisor{ 2 };
    inline constexpr std::size_t k_MatchBins{ 8 };
    inline constexpr std::size_t k_ListSummaryMax{ 16 };
    inline constexpr std::uint32_t k_ModeRetryFrames{ 60 };

    // Frames the panel averages, and the passes a frame tells apart.
    inline constexpr std::size_t k_CloneWindowFrames{ 60 };
    inline constexpr std::size_t k_PassTallies{ 16 };

    // Reads the translation of the first node of an object in the mirror of the object table that the render reads.
    using ReadReferenceFunction = std::function<Engine::Base::Puppet::Type::NodeTranslations(std::uint32_t handle)>;

    // The originals the clone calls: its own draws and the map of its buffer never go through the hooks.
    struct CloneCalls
    {
        MapFunction Map{ nullptr };
        UnmapFunction Unmap{ nullptr };
        DrawIndexedFunction DrawIndexed{ nullptr };
        DrawIndexedInstancedFunction DrawIndexedInstanced{ nullptr };
    };

    // Where the last write of a palette buffer left it: unknown (a write the shadow cannot follow), far from the target, or near it.
    enum class PaletteMark : std::uint8_t
    {
        None,
        Unknown,
        Far,
        Near,

        // RE-G2c: written near the target, but its entries are not the skins of any palette list of the model (a vehicle, a block, another biped).
        Unmatched
    };

    // What a draw does with the palette bound to it.
    enum class PaletteDraw : std::uint8_t
    {
        None,
        Clone,
        StaleNear
    };

    // What a write of a known buffer means for its shadow.
    enum class WriteKind : std::uint8_t
    {
        Ignore,
        Track,
        Unknown
    };

    // The state of the clone. Off, SourceLost and Failed are the ones with the clone turned off (the last two say why).
    enum class CloneState : std::uint8_t
    {
        Off,
        NoSource,
        NoReading,
        Paused,
        Running,
        SourceLost,
        Failed
    };

    // What decides the state of the clone at a frame boundary.
    struct CloneInput
    {
        bool IsEnabled{ false };
        bool HasSource{ false };
        bool HadSource{ false };
        bool IsRead{ false };
        bool IsCaptureRunning{ false };

        // The state shown while the clone is off: Off, or SourceLost / Failed after it turned itself off.
        CloneState OffReason{ CloneState::Off };
    };

    struct CloneDecision
    {
        CloneState State{ CloneState::Off };
        bool IsTurnedOff{ false };
    };

    // The copy of the palette a buffer was last written with, and what is known of that write. The buffer is only an identity (never dereferenced without a
    // check, no reference held).
    struct PaletteShadow
    {
        ID3D11Buffer* Buffer{ nullptr };
        std::uint32_t ByteWidth{ 0 };
        std::vector<std::byte> Bytes{};
        PaletteMark Mark{ PaletteMark::None };

        // The draw counter when the buffer was written: the write is fresh for the next draw only.
        std::uint64_t WriteSerial{ 0 };

        // The pointer Map gave, until Unmap. Null when there is none.
        void* Mapped{ nullptr };

        // RE-G2c: the palette list the last near write matched (an index into ModeLayout::Lists, -1 when there is none) and how many matrices it has.
        std::int32_t List{ -1 };
        std::uint32_t ListCount{ 0 };

        // RE-G2c.2: the object of the set (the target is 0, then its children) whose list that is, -1 when there is none.
        std::int32_t Object{ -1 };
    };

    struct PaletteShadows : std::vector<PaletteShadow>
    {
        using vector::vector;
    };

    // Times a palette of Count matrices matched in a frame.
    struct MatchTally
    {
        std::uint32_t Count{ 0 };
        std::uint32_t Times{ 0 };
    };

    // The draws of the target that were cloned in one pass of a frame.
    struct PassTally
    {
        std::int32_t Mark{ k_NoPassMark };
        std::uint32_t Count{ 0 };
    };

    // TEMPORAL RE-G2c (D424): the palette of the target from matrices of our own. A skin is the float3x4 the engine writes in cb12 for a node, by rows (A23 sec. 6).
    struct SkinMatrix
    {
        std::array<float, 12> Values{};
    };

    // Where the fields the clone needs are in the model (mode) tag in memory. They are the offsets of the tag of the map (Blam.Map, which the engine cannot import).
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

    // Where the clone takes the palette it writes in cb12: the one the engine wrote (translated), or the skins of the mirror of the target.
    enum class PaletteSource : std::uint8_t
    {
        Engine,
        Mirror
    };

    // RE-G2c.3: when the clone reads the set of the target (mirror, slot, children, skins). Present is the frame boundary (RE-G2c.2): the set is the one of the
    // frame that ends. FirstWrite is the first palette write of the frame that is drawn, with the context of the render thread at that moment.
    enum class TargetReadPoint : std::uint8_t
    {
        Present,
        FirstWrite
    };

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

    // What of the model of the target the clone needs, kept while its tag does not change: the inverse matrices of the nodes and the palette lists.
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

    // The lists of a model for the panel: mesh and matrices (at most k_ListSummaryMax).
    struct ListSummary
    {
        std::int32_t Mesh{ -1 };
        std::uint32_t Count{ 0 };
    };

    struct ModeSummary
    {
        ModeStatus Status{ ModeStatus::NotRead };
        std::uint32_t Tag{ 0 };
        std::uint16_t Flags{ 0 };
        bool HasNodeMaps{ false };
        std::uint32_t NodeCount{ 0 };
        std::uint32_t MirrorNodes{ 0 };
        std::uint32_t MeshCount{ 0 };
        std::vector<ListSummary> Lists{};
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

    // RE-G2c.2: the objects whose palettes the clone follows are the target and its children (weapons, armor ability), at most k_MaxSetObjects, down to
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

    // What the clone knows of one object of the set in the frame: its matrices and slot, its model (owned by the cache of models, which outlives the frame) and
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

    // The model of a tag, kept while the clone is on, and the frames since it last failed to read.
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

    // The node, of the objects of the set, whose skin is the closest to an entry of a palette, and by how much (the same measure the match uses, as a fraction of
    // its tolerance).
    struct NearestSkin
    {
        std::int32_t Object{ -1 };
        std::int32_t Node{ -1 };
        float Error{ 0.0f };
    };

    // A write near the target seen in the frame that is dumped.
    struct DumpWrite
    {
        std::uint64_t Buffer{ 0 };
        std::uint32_t ByteWidth{ 0 };
        std::uint32_t Matrices{ 0 };
        std::int32_t Pass{ k_NoPassMark };
        PaletteMatch Match{};
        std::vector<std::byte> Bytes{};
    };

    // An object of the set as the file of the dump has it: its model, matrices and skins. The slot skins are only kept for the target (object 0).
    struct DumpObject
    {
        std::uint32_t Handle{ k_NoHandle };
        ModeLayout Mode{};
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Matrices{};
        std::vector<SkinMatrix> Skins{};
        bool HasSlot{ false };
        std::vector<SkinMatrix> SlotCurrent{};
        std::vector<SkinMatrix> SlotPrevious{};
    };

    // RE-G2c.3: what one read of the set saw of the context it used: the table of the object mirror, the render state bytes and node 0 of the target.
    struct ReadTrace
    {
        bool IsRead{ false };
        std::uint64_t Table{ 0 };
        std::array<std::uint8_t, 3> State{};
        std::array<float, 3> Node0{};
    };

    // RE-G2c.3: how far the late read of a frame is from the one of Present.
    struct LateMeasure
    {
        float Distance{ 0.0f };
        bool IsTableChanged{ false };
        bool IsStateChanged{ false };
    };

    // Everything the file of RE-G2c has: the objects of the set and the writes of one frame.
    struct PaletteDump
    {
        // RE-G2c.3: the point the set was read at and the two reads (Late only when the first write of the frame read it again).
        TargetReadPoint ReadPoint{ TargetReadPoint::FirstWrite };
        ReadTrace Present{};
        ReadTrace Late{};
        std::vector<DumpObject> Objects{};
        std::vector<DumpWrite> Writes{};
    };

    // What the clone counted in one frame.
    struct CloneFrameCounts
    {
        std::uint32_t WritesNear{ 0 };
        std::uint32_t WritesFar{ 0 };
        std::uint32_t WritesUnknown{ 0 };
        std::uint32_t Cloned{ 0 };
        std::uint32_t Emitted{ 0 };
        std::uint32_t StaleNear{ 0 };
        std::uint32_t NonIndexedNear{ 0 };
        std::uint32_t SkippedByCap{ 0 };
        std::uint32_t KnownBuffers{ 0 };
        double CloneMicroseconds{ 0.0 };
        double PresentMilliseconds{ 0.0 };
        std::array<PassTally, k_PassTallies> Passes{};

        // RE-G2c: writes near the target that matched a palette list, that matched none, and that fell back to the near filter for lack of own data. Draws not
        // cloned for lack of a list (source Mirror). The matched writes by number of matrices, the errors of the matches and the CPU time of the identification.
        std::uint32_t MatchedWrites{ 0 };
        std::uint32_t UnmatchedWrites{ 0 };
        std::uint32_t FallbackWrites{ 0 };
        std::uint32_t NoListDraws{ 0 };

        // RE-G2c.2: the matches measured against the mirror for lack of a slot, the writes with no match that a list left out for covering too little would have
        // matched, and the matches of each object of the set.
        std::uint32_t MatchedWithoutSlot{ 0 };
        std::uint32_t ShortListRejected{ 0 };
        std::array<std::uint32_t, k_MaxSetObjects> ObjectMatched{};
        std::array<MatchTally, k_MatchBins> Matched{};

        // RE-G2c.3: the late read of the frame (the first palette write read the set again): done, failed, the distance of node 0 of the target to the read of
        // Present, and whether the object table or the state bytes were not the same. Table and state are only compared when both reads got them.
        std::uint32_t LateReads{ 0 };
        std::uint32_t LateFailed{ 0 };
        std::uint32_t TableChanged{ 0 };
        std::uint32_t StateChanged{ 0 };
        double LateDistanceSum{ 0.0 };
        float LateDistanceMax{ 0.0f };
        float MaxTranslationError{ 0.0f };
        float MaxRotationError{ 0.0f };
        double SumTranslationError{ 0.0 };
        double SumRotationError{ 0.0 };
        double IdentifyMicroseconds{ 0.0 };
    };

    struct PassAverage
    {
        std::int32_t Mark{ k_NoPassMark };
        float Draws{ 0.0f };
    };

    // How many times per frame (average) a palette of Count matrices matched.
    struct MatchAverage
    {
        std::uint32_t Count{ 0 };
        float Times{ 0.0f };
    };

    // What the panel shows of an object of the set: its handle, model, nodes (and those of its mirror), whether it has a slot and the writes that matched it
    // per frame.
    struct ObjectSummary
    {
        std::uint32_t Handle{ k_NoHandle };
        std::uint32_t Tag{ 0 };
        ModeStatus Status{ ModeStatus::NotRead };
        std::uint32_t NodeCount{ 0 };
        bool HasSlot{ false };
        float Writes{ 0.0f };
    };

    // What the panel shows of the clone: the average of the last frames.
    struct DrawCloneStatus
    {
        CloneState State{ CloneState::Off };
        std::uint32_t KnownBuffers{ 0 };
        float WritesNear{ 0.0f };
        float WritesFar{ 0.0f };
        float WritesUnknown{ 0.0f };
        float Cloned{ 0.0f };
        float Emitted{ 0.0f };
        float StaleNear{ 0.0f };
        float NonIndexedNear{ 0.0f };
        float SkippedByCap{ 0.0f };
        float CloneMicroseconds{ 0.0f };
        float MicrosecondsPerClone{ 0.0f };
        float PresentMilliseconds{ 0.0f };
        std::vector<PassAverage> Passes{};

        // RE-G2c: the model of the target, the writes by identification, the matches by size, the errors and the cost of the identification.
        ModeSummary Mode{};
        float MatchedWrites{ 0.0f };
        float UnmatchedWrites{ 0.0f };
        float FallbackWrites{ 0.0f };
        float NoListDraws{ 0.0f };

        // RE-G2c.2: the counters of the frame boundary of the set, and the objects of the set (the target first) with their matches per frame.
        float MatchedWithoutSlot{ 0.0f };
        float ShortListRejected{ 0.0f };
        std::array<float, k_MaxSetObjects> ObjectWrites{};

        // RE-G2c.3: of the frames of the window, those that read late, those whose late read failed, those whose object table and whose state bytes changed
        // between Present and the late read, and the distance of node 0 (mean over the frames that read late, and maximum).
        std::uint32_t LateFrames{ 0 };
        std::uint32_t LateFailedFrames{ 0 };
        std::uint32_t TableChangedFrames{ 0 };
        std::uint32_t StateChangedFrames{ 0 };
        float LateDistanceMean{ 0.0f };
        float LateDistanceMax{ 0.0f };
        std::vector<ObjectSummary> Objects{};
        std::vector<MatchAverage> Matches{};
        float MaxTranslationError{ 0.0f };
        float MeanTranslationError{ 0.0f };
        float MaxRotationError{ 0.0f };
        float MeanRotationError{ 0.0f };
        float IdentifyMicroseconds{ 0.0f };
        float IdentifyMicrosecondsPerWrite{ 0.0f };
        std::string DumpPath{};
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

    struct Recipe
    {
        std::uint32_t Target{ k_NoHandle };

        // P6: the objects of the set when the recipe was made, with their models.
        std::vector<RecipeOwner> Owners{};
        std::vector<RecipeShapeData> Shapes{};
        std::array<std::uint32_t, k_RecipeExclusionCount> Excluded{};
        std::vector<ExcludedShape> OutOfShape{};
        std::uint64_t CopyBytes{ 0 };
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

        // P6: the ghosts of the theater in the frame (0 when the copies of the clone are drawn) and the ghost draws left out because the ghost has no object of the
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

        // P6: the draws of the recipe whose pixel cb0 holds the team color, and per frame the ghost draws recolored for their team.
        std::uint32_t TeamColorDraws{ 0 };
        float TeamColoredPerFrame{ 0.0f };

        // A line the panel shows under the state (why a recipe was refused), or empty.
        std::string Note{};
    };
}
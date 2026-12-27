module;

#include <d3d11_1.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.Type;

import Common.Engine.Type;
import Common.Math.Type;
import Engine.Base.Memory.Type;
import Blam.Layout.Object.Type;
import Blam.Layout.Pose.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Microsoft::WRL::ComPtr;


    using Common::Engine::Type::k_NoPalette;
}

export namespace Engine::Render::DrawCapture::Type
{
    // TEMPORAL RE-G2a (DA0422): the draw calls the engine emits for one object in a frame, read from the immediate context of the device. Everything here is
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

        // RE-G2d.C: the pass mark of the draw, so the opaque and the transparent draws that go to the same targets are different shapes.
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

    // ---- RE-G2b (DA0423): what is left of the draw clone (removed on 2026-12-12, A23 sec. 12) that the capture uses ----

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

    // Where the fields the palette map needs are in the model (mode) tag in memory. They are the offsets of the tag of the map (Blam.Map, which the engine cannot import).
    // A block is a count (int32) and the dir of its elements (u32) right after it.
    inline constexpr std::size_t k_ModeFlagsOffset{ 0x04 };
    inline constexpr std::size_t k_ModeRegionsOffset{ 0x0C };
    inline constexpr std::size_t k_ModeNodesOffset{ 0x30 };
    inline constexpr std::size_t k_ModeNodeSize{ 0x60 };
    inline constexpr std::size_t k_ModeNodeInverseOffset{ 0x28 };
    // POSE.1: the name (a string id) and the parent (int16, -1 for the root) of a node.
    inline constexpr std::size_t k_ModeNodeNameOffset{ 0x00 };
    inline constexpr std::size_t k_ModeNodeParentOffset{ 0x04 };
    inline constexpr std::size_t k_ModeMeshesOffset{ 0x68 };
    inline constexpr std::size_t k_ModeMeshSize{ 0x5C };
    inline constexpr std::size_t k_ModeMeshRigidNodeOffset{ 0x2E };
    inline constexpr std::size_t k_ModeMeshFlagsOffset{ 0x2C };
    inline constexpr std::size_t k_ModeMeshVertexTypeOffset{ 0x2F };
    // GR9a: the compression info block of the model (position and texcoord bounds), at most k_MaxModeCompressions of k_ModeCompressionSize bytes.
    inline constexpr std::size_t k_ModeCompressionOffset{ 0x74 };
    inline constexpr std::size_t k_ModeCompressionSize{ 0x34 };
    inline constexpr std::size_t k_ModeCompressionPositionOffset{ 4 };
    inline constexpr std::size_t k_ModeCompressionTexcoordOffset{ 0x1C };
    inline constexpr std::size_t k_MaxModeCompressions{ 64 };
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

    // GR9a: the vertex type and the flags of a mesh of the model (what the dump of the vertex format shows).
    struct ModeMeshInfo
    {
        std::uint8_t VertexType{ 0 };
        std::uint16_t Flags{ 0 };
    };

    // GR9a: one entry of the compression info of the model: its flags, the position bounds (min and max of x, y and z) and the texcoord bounds (min and max of x and y).
    struct ModeCompression
    {
        std::uint16_t Flags{ 0 };
        std::array<float, 6> Position{};
        std::array<float, 4> Texcoord{};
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
        // The regions of the model: the engine reads one entry of the datum of an object for each.
        std::uint32_t RegionCount{ 0 };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Inverses{};
        // POSE.1: the parent of each node (-1 for the root) and its name as a string id of the map (its number changes from map to map).
        std::vector<std::int16_t> Parents{};
        std::vector<std::uint32_t> Names{};

        // GR9a: the vertex type and flags of each mesh, and the compression info (read with the model, the palette map does not need them).
        std::vector<ModeMeshInfo> Meshes{};
        std::vector<ModeCompression> Compression{};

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

    // GR6 A: the palette of a ghost object built from its nodes. The palette of an object is a header of k_PaletteMatricesOffset bytes followed by float3x4
    // skin matrices, and the skin matrix of a node is its node matrix composed with the inverse matrix of the node in the render model.
    // The relative tolerance with which a matrix of the palette of the engine is taken to be the skin matrix of a node, and the absolute one under which a rebuilt
    // matrix counts as equal to the one of the engine.
    inline constexpr float k_SkinMatchTolerance{ 1.0e-4f };
    inline constexpr float k_SkinCheckTolerance{ 1.0e-3f };
    // The most objects of one definition that are checked in a window of the timings.
    inline constexpr std::uint32_t k_SkinChecksPerDefinition{ 4 };
    // GR6 B0: the poses (first objects of the groups, each one of another ghost) a matrix that equals several nodes is checked against before the nodes that stay are
    // taken as equal, and the most objects of one definition that arm or refine its layout in one frame.
    inline constexpr std::uint32_t k_SkinAmbiguityChecks{ 16 };
    inline constexpr std::uint32_t k_SkinArmsPerFrame{ 4 };
    // The frames a layout that is not valid for a reason that more poses do not change waits before it is deduced again.
    inline constexpr std::uint32_t k_SkinRetryFrames{ 30 };
    // GR7: the most layouts (one per header of the palette) a definition keeps, and the index that says none.
    inline constexpr std::size_t k_MaxSkinLayouts{ 8 };
    inline constexpr std::size_t k_NoSkinLayout{ (std::numeric_limits<std::size_t>::max)() };

    // What of the palette of a definition does not change from one object to the next: the header as the engine wrote it, the node of each matrix and the inverse
    // matrices of the model. A layout that is not valid keeps the reason, and the definition stays with the engine.
    struct GhostSkinLayout
    {
        bool IsValid{ false };
        std::string Reason{};
        std::uint32_t NodeCount{ 0 };
        // The matrices of the palette, and how many of them matched exactly one node.
        std::uint32_t Matrices{ 0 };
        std::uint32_t Resolved{ 0 };
        // GR6 B0: the nodes still possible for each matrix that equals several in the poses seen (empty for the others, and all empty when none is left), the poses
        // seen while some were, the matrices that more poses told apart (and the first of them), and the matrices of nodes that stayed equal in every pose, whose
        // first node was taken.
        std::vector<std::vector<std::uint8_t>> Pending{};
        std::uint32_t Poses{ 0 };
        std::uint32_t ByPoses{ 0 };
        std::uint32_t PoseMatrix{ 0 };
        std::uint32_t EqualNodes{ 0 };
        std::vector<std::uint8_t> Header{};
        std::vector<std::uint8_t> Nodes{};
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Inverses{};
    };

    // GR7: one layout of a definition with what the theater keeps beside it: the frame before which a layout that is not valid is not deduced again (GR6 B) and
    // the groups of the window that were built from it.
    struct GhostSkinEntry
    {
        GhostSkinLayout Layout{};
        std::uint32_t RetryFrame{ 0 };
        std::uint32_t Groups{ 0 };
    };

    // How a palette rebuilt from the nodes of an object compares with the one of the engine: the matrices that agree and the largest difference of a number of the
    // rotation part (the first three columns) and of the position (the fourth column).
    struct GhostSkinCheck
    {
        std::uint32_t Matrices{ 0 };
        std::uint32_t Matched{ 0 };
        float RotationError{ 0.0f };
        float PositionError{ 0.0f };
    };

    // What the checks of one definition found in a window: the objects checked, the layouts armed again because the palette changed, the fewest matrices that
    // agreed, the largest differences, and whether the layout is valid and why not.
    struct GhostSkinReport
    {
        std::uint32_t Objects{ 0 };
        std::uint32_t Rebuilds{ 0 };
        std::uint32_t Matrices{ 0 };
        std::uint32_t Matched{ 0 };
        float RotationError{ 0.0f };
        float PositionError{ 0.0f };
        bool IsValid{ true };
        std::string Reason{};
        // GR6 B0: what the layout of the definition says of its ambiguous matrices (see GhostSkinLayout).
        std::uint32_t Poses{ 0 };
        std::uint32_t ByPoses{ 0 };
        std::uint32_t PoseMatrix{ 0 };
        std::uint32_t EqualNodes{ 0 };
    };

    // The model of a template is read with these three functions (the game memory behind them is guarded): the address of a tag, the address of a dir and a
    // guarded copy. A missing one leaves the model unread.
    using ResolveTagFunction = std::function<std::uintptr_t(std::uint32_t tag)>;
    using ResolveDataFunction = std::function<std::uintptr_t(std::uint32_t dir)>;
    using ReadMemoryFunction = std::function<bool(std::uintptr_t address, void* destination, std::size_t bytes)>;

    // The text of a string id of the loaded map, empty when it does not resolve.
    using ResolveNameFunction = std::function<std::string(std::uint32_t stringId)>;

    struct TargetSources
    {
        ResolveTagFunction ResolveTag{};
        ResolveDataFunction ResolveData{};
        ReadMemoryFunction Read{};
    };

    // ---- P6 of the theater: the ghosts the engine path draws (the recipe of RE-G2d.B that drew them before was removed on 2026-12-14, A24 sec. 13) ----

    // P6: a team that is not known (a ghost without objects).
    inline constexpr std::uint8_t k_NoTeam{ 0xFF };

    // P6 of the theater (Diseno/27): the poses of the ghosts drawn in a frame, given by whoever plays the recorded runs (the Viewer) to the render thread.
    // Most ghosts a frame holds. A frame with more keeps the first ones. The test of performance of the theater repeats its runs up to this many.
    inline constexpr std::size_t k_MaxGhosts{ 4096 };

    // AN.1: no look, the object takes the template or the saved datum of its model.
    inline constexpr std::uint32_t k_NoLook{ 0 };

    // One object of a ghost: the tag of its definition (the first u32 of its datum), its node matrices in world space and
    // its team as recorded (a carried flag has the team of the flag, not the one of the player).
    struct GhostObject
    {
        std::uint32_t DefinitionTag{ 0 };
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Nodes{};
        std::uint8_t Team{ k_NoTeam };
        // The biped of the run (not a weapon, an ability, a flag or a ride): the theater keeps the bot of its launch visible until the bipeds have a
        // template (DA0436).
        bool IsBiped{ false };
        // What the object is for dropping far parts (GL1): the part of a child of the biped. Unknown means it is never dropped (the biped, the
        // object it rides, the flags), so a child of a recording that has no part (before .gpose version 3) is given EquippedWeapon by whoever fills it.
        Blam::Layout::Pose::Type::PosePart Part{ Blam::Layout::Pose::Type::PosePart::Unknown };
        // AN.1: the look the object is drawn with (an id of GhostLookStore), k_NoLook for the datum of its model as every ghost of the theater.
        std::uint32_t Look{ k_NoLook };
        // AN.3e: the object of the scene of the Animator this is, 0 for any other. Without nodes it is not drawn.
        std::uint32_t Prop{ 0 };
        // BOT3 A2: an object of a film that no player has (a vehicle, a weapon on the ground, a crate, a flag, a grenade, also one stuck to a player). The map has few of each model or none, so its
        // datum is also taken from an object the camera does not see (LooseObject). It is drawn alone, whole and in every frame.
        bool IsLoose{ false };
        // BOT7 3: the change colors and the regions the object had in the film (its armor, its damage), written over the ones of its datum. Null leaves them.
        std::shared_ptr<const Blam::Layout::Pose::Type::PoseBlockAppearance> Appearance{};
    };

    // The bit that keeps the keys of the appearances apart from the ids of the looks (LookKeyOf).
    inline constexpr std::uint32_t k_AppearanceKeyBit{ 1u << 31 };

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

    // The ghosts of one frame. Version goes up at each one the player publishes, so the render thread copies a frame only once.
    struct GhostFrame
    {
        std::uint64_t Version{ 0 };
        std::vector<GhostPose> Ghosts{};
        // The clock of the theater at these poses, in seconds, for the clock of the ghosts that are shown.
        double Seconds{ 0.0 };
        // The ghosts are the ones of films: each object takes the light of the place it is in (BOT7 5). Off in a training, whose hundreds of ghosts would each ask for it.
        bool IsFilm{ false };
    };

    // GR0 R3: the frames of the GhostFrameStore nobody holds any more, kept with their memory to be filled again. Shared with every frame the store gives,
    // so a frame let go after the store can still be given back.
    struct GhostFrameSpares
    {
        std::mutex Mutex{};
        std::vector<GhostFrame> Frames{};
    };

    // RE-H1: the render entry table and the palette cache of the engine (A24 sec. 3, 5 and 7), read every pass of objects, and the ghosts of the theater drawn
    // as objects of the engine: each ghost object has its render entry built by the engine (0x24A588) from a fake table of objects and is drawn by the model
    // render 0x298EC0 at the end of the passes of objects. RVAs of haloreach.dll, read from the decomp.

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


    // The palette cache: a buffer the engine empties every frame (offset 0, a new frame number) and a reservation gives (frame << 18 | offset) of. The int32
    // offset in use, the frame number and the highest offset ever used are three globals.
    inline constexpr std::uint32_t k_PaletteCacheRva{ 0xC51C40 };
    inline constexpr std::uint32_t k_PaletteOffsetRva{ 0x4E3888C };
    inline constexpr std::uint32_t k_PaletteFrameRva{ 0x4E38884 };
    inline constexpr std::uint32_t k_PalettePeakRva{ 0x4E38880 };
    inline constexpr std::uint32_t k_PaletteIndexMask{ 0x3FFFF };

    // The bytes a reservation may reach, without and with priority. 0x24B190 reserves the palette of an object (0x48 + 0x30 per matrix, about 3.9 KB for a
    // spartan) without priority each frame, so about 50 spartans fit with the objects of the game: past that, 0x24A588 refuses the entry.
    inline constexpr std::uint32_t k_PaletteLimit{ 0x30C00 };
    inline constexpr std::uint32_t k_PalettePriorityLimit{ 0x35C00 };

    // The reservation of the palette cache 0x25093C rounds the bytes up to k_PaletteAlignment and gives (frame << k_PaletteFrameShift | offset).
    inline constexpr std::uint32_t k_PaletteAlignment{ 4 };
    inline constexpr std::uint32_t k_PaletteFrameShift{ 18 };

    // The bytes of the palette cache the shared slot of the ghosts leaves free for the reservations the engine makes after it in the frame.
    inline constexpr std::uint32_t k_PaletteHeadroom{ 0x8000 };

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

    // The fake object (Diseno A24). 0x24A588 builds the render entry of one object (handle, distance -1.0f so it measures it from the sphere, flag 0,
    // entry, extra byte), reading the object through three slots of the thread context: the headers of the objects (+0x10), the pool of render states (+0x218) and
    // the map from an object to its render state (+0x678). The ghosts point the three at tables of their own for each call, with their objects at index 0x800 and
    // up: the pose history takes only indices under 0x800, so a fake object reads its nodes from its datum and collides with no object of the game.
    inline constexpr std::uint32_t k_PrepareEntryRva{ 0x24A588 };
    inline constexpr std::uintptr_t k_ThreadContextRenderPoolOffset{ 0x218 };
    inline constexpr std::uintptr_t k_ThreadContextPoolMapOffset{ 0x678 };
    // The base of the region of memory 3 of the engine that the thread holds (a pointer of 8 bytes, 0 while it holds none). It is aligned, so its low byte says nothing.
    inline constexpr std::uintptr_t k_ThreadContextRegionOffset{ 0x6E0 + 3 * 0x8 };
    inline constexpr std::uint32_t k_FakeObjectIndex{ 1u << 11 };
    inline constexpr std::uint32_t k_FakeObjectSalt{ 0x7A11 };
    // One fake object for each object of each ghost, at indices 0x800 and up. The lookups read the index of a handle as an unsigned u16, the fake objects stay
    // under 0x8000 all the same: 30720 objects, about 5000 ghosts of 6 objects.
    inline constexpr std::uint32_t k_MaxFakeObjects{ 0x7800 };
    inline constexpr std::uint32_t k_FakeObjectCount{ k_FakeObjectIndex + k_MaxFakeObjects };
    inline constexpr std::uint32_t k_FakePoolCapacity{ k_MaxFakeObjects };
    static_assert(k_FakeObjectCount <= 0x8000);

    // The object messaging queue of the thread context (+0x590, allocated with 0x410C bytes): an int32 count at +8, then 2048 bits, then 2048 entries of 8 bytes.
    // On a thread that does not hold the region of k_ThreadContextRegionOffset, 0x264A50 adds an entry at each preparation of an object, with no check of the count, and the
    // count goes back to 0 only when the game thread empties the queue (0x47C370). With the region held, as the render loop of the engine does for each frame (0x32EC4), it adds none and
    // copies the change colors to the block at once (see BlockColors). A fake object whose block is not taken yet is prepared only while the count is under
    // k_ObjectMessageBudget, the rest waits for a next frame. A slot of the map from an object to its render state with no block holds -1 (k_NoHandle).
    inline constexpr std::uintptr_t k_ThreadContextObjectMessagesOffset{ 0x590 };
    inline constexpr std::uintptr_t k_ObjectMessageCountOffset{ 0x8 };
    inline constexpr std::int32_t k_ObjectMessageCapacity{ 2048 };
    inline constexpr std::int32_t k_ObjectMessageBudget{ k_ObjectMessageCapacity / 2 };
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

    // What the tag of a definition says of any object of it: its kind, and its bounding sphere in the space of its first node.
    struct ObjectShape
    {
        std::uint16_t Kind{ 0 };
        Vec3 Center{};
        float Radius{ 0.0f };
    };

    // Where they are in the tag: the kind (u16), the radius (float) and the center (3 floats).
    inline constexpr std::size_t k_DefinitionKindOffset{ 0x00 };
    inline constexpr std::size_t k_DefinitionRadiusOffset{ 0x0C };
    inline constexpr std::size_t k_DefinitionCenterOffset{ 0x10 };

    // BOT7 8: the datum made for a loose object of a film the match has none of (MakePlainDatum). It is the one of a crate, the simplest object the engine draws: its kind
    // in the header and in the datum, the flags of the ones of the maps at rest, and a sphere of at least this radius.
    inline constexpr std::uint8_t k_CrateKind{ 10 };
    inline constexpr std::uint32_t k_PlainFlags{ 1u << 7 | 1u << 8 };
    inline constexpr float k_MinPlainRadius{ 0.1f };

    // The bit of the flags of the header of an object with which the engine draws neither it nor what hangs from it (0x4718DC), as it does with the k_HiddenBit of its datum.
    inline constexpr std::uint8_t k_HeaderHiddenBit{ 0x20 };

    // The file of the saved datums in the folder of Artemis: its name, its first four bytes ("AGDT") and the version of its layout. After the magic, the
    // version and the count (u32 each), each datum: the mode tag, the node count, the mesh count (u32 each), the header, the size of the datum (u32), the datum.
    inline constexpr std::string_view k_SavedDatumFile{ "GhostObjectDatums.bin" };
    inline constexpr std::uint32_t k_SavedDatumMagic{ 0x54444741 };
    inline constexpr std::uint32_t k_SavedDatumVersion{ 1 };
    // The most datums of that file. An older version does not read one with more, and writes its own over it.
    inline constexpr std::size_t k_MaxSavedDatums{ 64 };

    // The file of the datums of the loose objects of a film (GhostObject::IsLoose), with the same layout and at most k_MaxEntryTemplates.
    inline constexpr std::string_view k_LooseDatumFile{ "GhostLooseDatums.bin" };

    // AN.1: the look of a player kept with a name: a copy of the datum of its biped, with its armor (the regions), its visor and its change colors.
    struct GhostLook
    {
        std::string Name{};
        SavedDatum Datum{};
    };

    // AN.1: a request of the panel to keep the look of a biped, found by its handle, with a name.
    struct GhostLookRequest
    {
        std::string Name{};
        std::uint32_t Biped{ 0 };
    };

    // The folder of the looks in the folder of Artemis, one file each: its extension, its first four bytes ("AGLK") and the version of its layout. After the magic
    // and the version (u32 each), the CRC-32 of all that follows it (u32), the size of the name (u32), the name in UTF-8 and one saved datum as the file of the saved
    // datums keeps it.
    inline constexpr std::string_view k_LookFolder{ "Animator\\Looks" };
    inline constexpr std::string_view k_LookExtension{ ".look" };
    inline constexpr std::uint32_t k_LookMagic{ 0x4B4C4741 };
    inline constexpr std::uint32_t k_LookVersion{ 1 };
    // The most bytes of the name of a look, and the most looks read.
    inline constexpr std::size_t k_MaxLookNameBytes{ 63 };
    inline constexpr std::size_t k_MaxLooks{ 64 };
    // The most bytes of a file that is read: a datum has at most 64 KB.
    inline constexpr std::uintmax_t k_MaxLookBytes{ 131072 };

    // Where the datum of a ghost object comes from: the look it asks for, the template of its model (taken in this match) or the saved datum of its mode, none
    // when there is none. IsLookMissing says that it asked for a look that is not there or is of another model, so it took the datum of its model.
    struct DatumSource
    {
        const std::vector<std::uint8_t>* Datum{ nullptr };
        const ObjectHeader* Header{ nullptr };
        bool IsSaved{ false };
        bool IsLookMissing{ false };
    };
    inline constexpr std::size_t k_EntryObjectHandleOffset{ 0xA0 };
    using PrepareEntryFunction = auto(__fastcall*)(std::uint32_t handle, float distance, std::uint8_t flag, void* entry, std::uint8_t* extra) -> std::uint8_t;
    inline constexpr std::uint32_t k_RenderStateScaleOffset{ 0xE8 };

    // AN.3e: the handle of the object the materials of a model ask for the value of an object function (an animated parameter with an input name, 0x2626E8), in
    // a block of render state from the pointer of the entry. 0x264018 makes it the current one at each draw, and 0x473664 looks the object up in the real table of
    // the game: a fake one is not there and the game crashes (haloreach+0x4D94FE). With k_NoHandle every reader gives its default and looks nothing up
    // (0x473664, 0x261F20 for the emblem). It is written once, when the block is taken (0x264BFC), and the identity of the block is another field (+0x8 of the block).
    inline constexpr std::uint32_t k_RenderStateMaterialObjectOffset{ 0x00 };

    // The change colors in a block of render state, from the pointer of the entry (which is +0x120 of the block): k_MaxBlockColors colors of 4 bytes (0xFFRRGGBB) and how many
    // of them the object has (u8). The model render reads the four at each draw, whatever the count (0x29A0E4, 0x264018, 0x263FA4, which copies them to globals), and only
    // the draws of the list 0x29A73C, where the ghosts never are, read the count (0x299AB4). A new block has them at 0 (0x256B70). 0x264A50 copies them from the second half of the change colors of the datum when a block
    // is taken, and again each frame only for a definition whose tag allows it (bit 0 of +0x8, Runtime Change Colors Allowed, off in the objects of the ghosts), so a slot
    // that passes to another ghost keeps the colors of the one before.
    inline constexpr std::uint32_t k_RenderStateChangeColorsOffset{ 0x108 };
    inline constexpr std::size_t k_MaxBlockColors{ 4 };
    inline constexpr std::uint32_t k_RenderStateChangeColorCountOffset{ k_RenderStateChangeColorsOffset + k_MaxBlockColors * sizeof(std::uint32_t) };

    // The light of a block of render state (BOT7 5, read from 0x2653FC, which 0x24A6E8 calls once a frame for each prepared object). The engine samples the light at the
    // sphere of the datum when the block is new, and again only for an object that moved from the last sample and has a velocity of 0.01 or more (0x47244C). The datum of a
    // ghost is a copy of an object at rest: its velocity is 0, or the bit of the rest makes it 0. So its block kept the light of the first place it was prepared in, and that depends on the
    // camera: a block is taken when an object is first seen, it passes to another object when the list changes, and equal ghosts are drawn in a group with the light of one of them.
    // The bit of the second flags of a datum (+0xDC) that says its physics is at rest.
    inline constexpr std::uint32_t k_RestingFlag{ 1u << 10 };
    // The velocity a spartan standing still has in the game: over the limit, and so slow that the engine goes to the new light at its fastest. The entry has it too (+0x6C), for the
    // motion blur (0x2870B0), where it is not seen.
    inline constexpr Vec3 k_LightVelocity{ .Z = -0.06f };
    // From the start of a block, two u8: a light was sampled, and it was copied to what is drawn. With both at 0 the engine samples and copies it at once, as in a new block.
    inline constexpr std::uint32_t k_RenderStateSampledOffset{ 0x02 };
    // A slot whose object is farther than this from the one it was last prepared with has another object, or one that was moved: it does not go from one light to the other.
    inline constexpr float k_LightJump{ 3.0f };
    // The blocks made to sample at once in a frame: they skip the time the engine gives to the light in a frame (1 ms), and one object less in the list moves all the ones after it.
    inline constexpr std::uint32_t k_MaxLightResets{ 32 };
    // The most objects of a film that are drawn each with its own light. With more of them (the copies of a measurement) the equal ones are drawn in groups again.
    inline constexpr std::size_t k_MaxOwnLightObjects{ 1024 };

    // The change colors of a block, or the ones a datum gives to its block. The colors past the count are 0 in the ones of a datum and in a new block.
    struct BlockColors
    {
        std::array<std::uint32_t, k_MaxBlockColors> Colors{};
        std::uint8_t Count{ 0 };

        auto operator==(const BlockColors&) const -> bool = default;
    };

    // A kind of ghost object: the one the change colors of a block were taken from, or the one in a slot.
    struct BlockOwner
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint8_t Team{ k_NoTeam };
        std::uint32_t Look{ k_NoLook };
    };

    // An object the engine built in a frame, and whether it took its block of render state then.
    struct PreparedBlock
    {
        std::uint32_t Slot{ 0 };
        bool IsNew{ false };
    };

    // Whether the change colors of the new blocks are where and how BlockColors says, seen in the blocks the engine fills.
    enum class BlockColorFormat : std::uint8_t
    {
        Unknown,
        Confirmed,
        Wrong
    };

    // A block found with change colors that are not the ones of its object: whose they were and whose block it is now, and the team they look like.
    struct BlockColorExample
    {
        std::uint32_t Slot{ 0 };
        BlockOwner Before{};
        BlockOwner Now{};
        std::optional<std::uint8_t> ColorTeam{};
    };
    inline constexpr std::size_t k_MaxBlockColorExamples{ 3 };

    // What the blocks of render state of the ghosts held in a window with the timings logged. SlotsChanged counts each time a slot with a block passed to an object of another
    // definition or team (also after frames with no object), OldBlocks the objects prepared with a block taken before, and Wrong the ones of them whose block had colors of another object
    // (Corrected: the ones written again). The groups are counted as they are drawn, after the correction.
    struct BlockColorReport
    {
        std::uint32_t SlotsChanged{ 0 };
        std::uint32_t DefinitionsChanged{ 0 };
        std::uint32_t TeamsChanged{ 0 };
        std::uint32_t OldBlocks{ 0 };
        std::uint32_t OtherOwners{ 0 };
        std::uint32_t Wrong{ 0 };
        std::uint32_t WrongTeam{ 0 };
        std::uint32_t Corrected{ 0 };
        std::uint32_t Groups{ 0 };
        std::uint32_t WrongGroups{ 0 };
        std::uint32_t WrongGroupObjects{ 0 };
        std::vector<std::uint32_t> WrongPerFrame{};
        std::vector<float> MicrosecondsPerFrame{};
        std::vector<BlockColorExample> Examples{};
    };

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

    // The most matrices a palette of a listed entry may have, and the most entries the panel lists.
    inline constexpr std::uint32_t k_MaxPaletteMatrices{ 255 };
    // The most bytes the palettes of one ghost object take (its palette and its second palette), so the shared slot holds any of them.
    inline constexpr std::uint32_t k_MaxSharedPaletteBytes{ 2 * (k_PaletteMatricesOffset + k_PaletteMatrixBytes * k_MaxPaletteMatrices) };

    // The palettes of a ghost object taken out of the palette cache when the ghosts share one slot of it: the bytes the entry preparation reserved, the offset in
    // the cache they started at, and the palette indices of the entry (+0x90, +0x94) they belong to.
    struct FakePalette
    {
        std::vector<std::uint8_t> Bytes{};
        std::uint32_t Base{ 0 };
        std::uint32_t First{ k_NoPalette };
        std::uint32_t Second{ k_NoPalette };
    };
    inline constexpr std::size_t k_MaxEntryCandidates{ 8 };

    // The bytes logged at the RVA of each function of the engine called, to pin its prologue later.
    inline constexpr std::size_t k_LoggedPrologueBytes{ 32 };

    // The passes the ghosts are drawn in: the two the engine draws an opaque object in before the light. The value is the index of the pass in
    // GhostGpuTimings::Passes.
    enum class InjectionPass : std::uint8_t
    {
        Albedo = 0,
        Color = 1
    };

    // The most models the theater keeps a template of, and the most the panel lists of the models a ghost needs that have none yet.
    // note: The players of a match are a few, the objects of a film any of the palette of Forge.
    inline constexpr std::size_t k_MaxEntryTemplates{ 256 };
    inline constexpr std::size_t k_MaxListedModels{ 8 };

    // The radius in world units of the sphere around the root of a ghost object it is culled with.
    inline constexpr float k_GhostCullRadius{ 2.0f };

    // M11 of the camera of the game at normal zoom, the focal value the distances of the far parts are measured at (GL1, DA0437): the effective distance of an
    // object is its distance times this over the current M11.
    // note: Measured in game by the user (2026-12-15, panel line of the M11): 2.189 at normal zoom, 9.654 with the zoom of a scope.
    inline constexpr float k_FarPartReferenceFocal{ 2.189f };

    // The distance in wu, at normal zoom, past which a ghost object of each part is not drawn (the biped, the object it rides and the flags have none: they
    // are never dropped). The defaults are the ones of DA0437 (tuned in game by the user, 2026-12-15).
    struct FarPartLimits
    {
        // The knife and the children of the children.
        float OtherChild{ 10.0f };
        float ArmorAbility{ 20.0f };
        float UnequippedWeapon{ 40.0f };
        float EquippedWeapon{ 60.0f };
    };

    // The distance in wu, at normal zoom, past which the biped of a ghost makes it far: a far ghost is prepared in one frame of every two (GL2, DA0438).
    inline constexpr float k_HalfRateDistance{ 30.0f };

    // The most the root of a ghost object may move, in wu, between the frame its slot was prepared in and the frame that reuses that preparation (GL2).
    inline constexpr float k_ReuseMaxMove{ 0.5f };

    // What a slot of the fake objects was prepared for (GL2, DA0438): the definition, the team and the root of the object. A far ghost reuses the preparation of its
    // slot only when the object now in the slot has the same key, so a slot that passed to another object does not inherit its entry.
    struct PreparedSlotKey
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint8_t Team{ k_NoTeam };
        Vec3 Root{};
        std::uint32_t Look{ k_NoLook };
    };

    // The key a slot was last prepared with and the frame of that preparation (none until then).
    struct PreparedSlot
    {
        PreparedSlotKey Key{};
        std::optional<std::uint32_t> Frame{};
    };

    // The copy of the datum of an object of one render model, taken once from a visible entry of the game (or, for the loose objects of a film, from the table of
    // objects), which every ghost object of that model is built from: the model of the entry (the index of its mode tag), the datum and its header in the table of objects.
    struct EntryTemplate
    {
        std::uint16_t Model{ 0 };
        std::vector<std::uint8_t> Datum{};
        ObjectHeader DatumHeader{};
    };

    // The frames between two looks at the table of objects for the models of the loose objects of a film (GhostObject::IsLoose). An object gives its datum when two
    // looks in a row find it, so one the game is making or taking away does not.
    inline constexpr std::uint32_t k_LooseLookFrames{ 30 };

    // A live biped the theater wants the template of, whatever the ghosts need: the bot of its launch (BOT7 2). None without a definition.
    struct WantedBiped
    {
        std::uint32_t Handle{ 0xFFFFFFFF };
        std::uint32_t Definition{ 0 };

        friend auto operator==(const WantedBiped&, const WantedBiped&) -> bool = default;
    };

    // An object of the table of the game, by its definition.
    struct LooseObject
    {
        std::uint32_t Definition{ 0 };
        std::uint32_t Handle{ 0 };

        friend auto operator==(const LooseObject&, const LooseObject&) -> bool = default;
    };

    // Why a definition of the theater has no template yet.
    enum class TheaterModelState : std::uint8_t
    {
        // The definition, its model (hlmt) or its render model (mode) did not resolve, or the mode did not read.
        Unresolved,
        // The mode read, no entry of the game showed it yet in this match (its ghosts take the saved datum of the mode, when there is one).
        NoTemplate,
        Ready
    };

    // POSE.1 (the poses of the actors, 2026-12-20): Artemis writes the node matrices of a ghost in world space and the engine only draws them (a ghost
    // has no animation of its own), so a pose is any set of node matrices. The rig finds the joints a pose moves from the skeleton of the render model alone
    // (parents and the rest pose of the inverses), so it needs no names.
    enum class PoseRole : std::uint8_t
    {
        LeftUpperArm,
        LeftForearm,
        LeftHand,
        RightUpperArm,
        RightForearm,
        RightHand,
        Neck,
        Head,
        Count
    };

    inline constexpr std::size_t k_PoseRoleCount{ static_cast<std::size_t>(PoseRole::Count) };
    inline constexpr std::int16_t k_NoPoseNode{ -1 };

    // The node of each role (k_NoPoseNode when not found), the node where both arms meet (the chest) and why the rig is not valid. Valid needs both arms,
    // the neck and the head are optional.
    struct PoseRig
    {
        std::array<std::int16_t, k_PoseRoleCount> Nodes{ k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode, k_NoPoseNode,
            k_NoPoseNode };
        std::int16_t Chest{ k_NoPoseNode };
        bool IsValid{ false };
        std::string Reason{};
    };

    enum class PoseKind : std::uint8_t
    {
        // The rest pose of the model.
        None,
        // Both hands up beside the head pulling the hair up, elbows out, head tilted up (the celebration of Apocalypse Hotel and of football).
        Braids,
        // The 67 meme: both hands in front at the height of the waist, palms up, going up and down in turns (an animation timed by the clock).
        SixSeven
    };

    // The pose of an actor of the Animator. Each pose has its own place for the hands: the hand values are offsets from it, in units of the
    // skeleton (height and forward in forearm lengths, width in half shoulder widths, outward positive).
    struct GhostPoseOptions
    {
        PoseKind Kind{ PoseKind::None };
        float HandHeight{ 0.0f };
        float HandWidth{ 0.0f };
        float HandForward{ 0.0f };
        // Added to the head tilt of the pose, up positive.
        float HeadTiltDegrees{ 0.0f };
        // Turns each palm about its fingers (outward positive on both hands).
        float HandRollDegrees{ 0.0f };
        // Then bends the hand at the wrist toward its palm (negative toward its back), and last tilts it toward the thumb (negative toward the little finger).
        float HandBendDegrees{ 0.0f };
        float HandSideDegrees{ 0.0f };
        // The share of the turn of each arm the clavicle takes, so the shoulders rise with the arms.
        float ClavicleShare{ 0.25f };
        // The animated poses: seconds of one whole cycle and how far the hands go, in forearm lengths.
        float CycleSeconds{ 0.5f };
        float Amplitude{ 0.35f };

        auto operator==(const GhostPoseOptions&) const -> bool = default;
    };

    // What moves an actor (AN.2b): its pose, or a clip with the gestures over it.
    enum class ActorMotion : std::uint8_t
    {
        Pose,
        Clip
    };

    // The last gesture an actor was asked for: the name of its clip. A new Serial is a new request, 0 is none.
    struct GestureRequest
    {
        std::uint64_t Serial{ 0 };
        std::string Clip{};
    };

    // How the gestures go over the clip: the seconds in which they come in and go out, and whether they move only the body from the waist up.
    struct GestureBlend
    {
        float EnterSeconds{ 0.25f };
        float ExitSeconds{ 0.35f };
        bool IsWaistUp{ true };
    };

    // AN.1: one actor of the Animator on the stage: where its feet are, where it looks (degrees about the up axis, 0 toward +x), its team (k_NoTeam keeps the colors
    // of its look), its look (an id of GhostLookStore) and its pose or its clip (a name the player of the clips knows). Id tells it from the others from frame to frame.
    struct ActorPlacement
    {
        std::uint32_t Id{ 0 };
        Vec3 Position{};
        float YawDegrees{ 0.0f };
        std::uint8_t Team{ k_NoTeam };
        std::uint32_t Look{ k_NoLook };
        ActorMotion Motion{ ActorMotion::Pose };
        GhostPoseOptions Pose{};
        std::string Clip{};
        float ClipSpeed{ 1.0f };
        GestureRequest Gesture{};
    };

    // The nodes of the render model of a Spartan, the only model an actor is drawn with.
    // note: Other bipeds have materials that look their object up while they are drawn, and an actor is no object of the match: the monitor of Forge (4 nodes)
    // crashed the game there (2026-12-24, haloreach+0x4D94FE with the handle of the first fake object).
    inline constexpr std::uint32_t k_SpartanNodes{ 82 };

    // The nodes of the render model of an Elite, the other biped a player can have.
    inline constexpr std::uint32_t k_EliteNodes{ 67 };

    // AN.3e: an object of the scene of the Animator: the definition whose render model it is drawn with, and the actor whose time it follows, 0 without one. Id
    // tells it from the others from frame to frame and is never 0.
    struct PropPlacement
    {
        std::uint32_t Id{ 0 };
        std::uint32_t Definition{ 0 };
        std::uint32_t Actor{ 0 };
    };

    // The actors to draw. Definitions are the ones the biped of the local player had in this match, the last one first, for an actor with no look or with one of
    // another map.
    struct ActorFrame
    {
        std::uint64_t Version{ 0 };
        std::vector<std::uint32_t> Definitions{};
        GestureBlend Blend{};
        std::vector<ActorPlacement> Actors{};
        std::vector<PropPlacement> Props{};
    };

    // AN.2b: what the engine path gives to the player of the clips to move an actor on: the match (the definitions and the names are of one), the number of the frame
    // (one more than the last one in which the actors were posed, more when they were not drawn in between), the seconds since that one, the definition of the biped,
    // the skeleton of its render model and where it stands.
    // note: Everything is only good during the call.
    struct ActorClipRequest
    {
        const ActorPlacement& Actor;
        const GestureBlend& Blend;
        std::uint32_t Match{ 0 };
        std::uint64_t Frame{ 0 };
        double Seconds{ 0.0 };
        std::uint32_t Definition{ 0 };
        std::span<const std::uint32_t> Names{};
        std::span<const std::int16_t> Parents{};
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Rest{};
        const ResolveNameFunction& ResolveName;
        Blam::Layout::Object::Type::BoneMatrix::BoneMatrix Root{};
    };

    // Writes the pose of an actor into the nodes of its biped. It gives why it could not, with nothing written, or an empty text. An actor that is not moved by a clip
    // is given too, and nothing is written for it.
    using PlayClipFunction = std::function<std::string(const ActorClipRequest& request, std::span<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> nodes)>;

    // AN.3e: what the engine path gives to whoever knows where a prop is: the actor it follows as it was posed in this frame, with its nodes (null when it follows none or
    // the actor is not drawn), and where the camera is.
    // note: Everything is only good during the call.
    struct PropRequest
    {
        std::uint32_t Prop{ 0 };
        const ActorClipRequest* Actor{ nullptr };
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Nodes{};
        std::optional<Vec3> Camera{};
    };

    // Where the model of a prop stands, nothing when it is not drawn now. Problem says why, and is empty when it is meant to be hidden.
    struct PropPlace
    {
        std::optional<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Place{};
        std::string Problem{};
    };

    using PlacePropFunction = std::function<PropPlace(const PropRequest& request)>;

    // The frames of the game a definition was drawn in as a prop, in this match, and the last of them.
    struct PropTally
    {
        std::uint32_t LastFrame{ 0 };
        std::uint32_t Frames{ 0 };
    };

    // What became of a prop: why it is not drawn (empty when nothing is wrong), and in how many frames of this match its definition was drawn.
    struct PropStatus
    {
        std::uint32_t Id{ 0 };
        std::uint32_t Definition{ 0 };
        std::uint32_t DrawnFrames{ 0 };
        std::string Problem{};
    };

    // What the engine path did with the last frame of actors, for the panel. IsTheaterOn says that they are not drawn because the theater is on.
    struct ActorStatus
    {
        std::uint32_t Placed{ 0 };
        // The actors with no render model to stand with, not drawn.
        std::uint32_t WithoutModel{ 0 };
        // The actors whose look is of another model, drawn with the datum of the model.
        std::uint32_t WithoutLook{ 0 };
        // The actors with a model and no datum of it yet (no look, no template and no saved datum), not drawn.
        std::uint32_t WithoutDatum{ 0 };
        bool IsTheaterOn{ false };
        // The engine faulted with the ghosts, and nothing is drawn until the drawing is turned off and on.
        bool IsFaulted{ false };
        // The skeleton of an actor was written to the log since the actors last changed.
        bool IsSkeletonLogged{ false };
        std::string PoseNote{};
        std::vector<PropStatus> Props{};
    };

    // Whose ghosts the engine path draws.
    enum class GhostSource : std::uint8_t
    {
        None,
        Theater,
        Actors
    };

    // What the engine path knows of one definition of a ghost object: the tag of its render model, the layout of that model and its template.
    struct TheaterModel
    {
        std::uint32_t ModeTag{ 0 };
        ModeLayout Mode{};
        // POSE.1: the rest pose of the nodes in model space (the inverses inverted), and the rig once it was looked for.
        std::vector<Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Rest{};
        std::optional<PoseRig> Rig{};
        // GR7: one layout per header of the palette (the bytes the engine reads: another mesh for a region, as another permutation would give, is another header,
        // and measured 2026-12-17 every definition has one), at most k_MaxSkinLayouts. A valid layout
        // is never replaced, and a header that comes when the list is full is left to the engine (SkinsRefused, the groups of the window).
        std::vector<GhostSkinEntry> Skins{};
        std::uint32_t SkinsRefused{ 0 };
        const EntryTemplate* Template{ nullptr };
        TheaterModelState State{ TheaterModelState::Unresolved };
        // A loose object of a film is of it (GhostObject::IsLoose).
        bool IsLoose{ false };
    };

    // What the last count of the ghost objects found, for the panel: the ghosts and their objects, the objects with no render model or no template in this match,
    // and the models still without a template (at most k_MaxListedModels).
    struct TheaterCounts
    {
        std::uint32_t Ghosts{ 0 };
        std::uint32_t Objects{ 0 };
        std::uint32_t Unresolved{ 0 };
        std::uint32_t WithoutTemplate{ 0 };
        std::uint32_t BipedsWithoutTemplate{ 0 };
        std::uint32_t BipedsWithoutDatum{ 0 };
        std::vector<std::uint16_t> Missing{};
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

    // A visible entry of the table with a palette: a template is taken from one.
    struct EntryCandidate
    {
        std::uint16_t Index{ 0 };
        std::uint16_t Model{ 0 };
        std::int32_t Regions{ 0 };
        std::uint16_t Matrices{ 0 };
        bool HasSecondPalette{ false };
        Vec3 Position{};
    };

    // The seconds the times of the ghosts are averaged over.
    inline constexpr double k_TimingWindowSeconds{ 1.0 };

    // How far the ghosts of one frame are from the camera of the game: the distance of the biped of each ghost (its first object without one), in world units.
    // Count is the ghosts measured, 0 when the camera could not be read (GR0 R0).
    struct GhostDistances
    {
        std::uint32_t Count{ 0 };
        float Nearest{ 0.0f };
        float Median{ 0.0f };
        float Farthest{ 0.0f };
    };

    // The times of the ghosts averaged per frame over one window: the frames it held, the frame, the preparation (the datums of Artemis, then the engine), the
    // calls of the model render and their time, and the ghosts and objects drawn. Milliseconds. The distances are averaged over the DistanceFrames frames
    // whose camera was read.
    struct EntryInjectionTimings
    {
        std::uint32_t Frames{ 0 };
        std::uint32_t DistanceFrames{ 0 };
        float NearestGhost{ 0.0f };
        float MedianGhost{ 0.0f };
        float FarthestGhost{ 0.0f };
        float FrameMilliseconds{ 0.0f };
        float DatumMilliseconds{ 0.0f };
        float EngineMilliseconds{ 0.0f };
        float DrawMilliseconds{ 0.0f };
        float ModelCalls{ 0.0f };
        float Ghosts{ 0.0f };
        float BuiltObjects{ 0.0f };
        float DroppedObjects{ 0.0f };
        float ReusedObjects{ 0.0f };
        float UnseenObjects{ 0.0f };
        // GR6 B: the objects the engine prepared, the palettes built from nodes and the time of that.
        float EngineCalls{ 0.0f };
        float NodePalettes{ 0.0f };
        float NodeMilliseconds{ 0.0f };
        // The CPU of the frame outside the ghosts: the call of the game's Present (the wait for the GPU or the vertical sync) and the work of
        // Artemis at Present before it (Viewer overlay). The rest of the frame is the game itself.
        float PresentMilliseconds{ 0.0f };
        float ArtemisPresentMilliseconds{ 0.0f };
    };

    // What the panel shows of the render entries and the ghosts, published once per frame of the engine.
    struct EntryInjectionStatus
    {
        // Whether the pass list is hooked and the model render is found.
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

        // The last frame of the ghosts: the calls of the model render and their time in every pass, the time the engine took to build their entries, and the
        // objects left out of the last pass because they were out of the view.
        std::uint32_t ModelCalls{ 0 };
        float Microseconds{ 0.0f };
        float PrepareMicroseconds{ 0.0f };
        std::uint32_t CulledObjects{ 0 };

        // The far parts (GL1): the ghost objects of the last frame that were not prepared because of their distance, in all and by part (indexed by the
        // value of PosePart, Unknown is never dropped), and the M11 of the camera of the game that frame, 0 when it could not be read.
        std::uint32_t DroppedObjects{ 0 };
        std::array<std::uint32_t, 5> DroppedParts{};
        float CameraM11{ 0.0f };

        // The far ghost objects of the last frame drawn with the entry and the palette of the frame before instead of being prepared (GL2).
        std::uint32_t ReusedObjects{ 0 };

        // The ghost objects of the last frame out of the view that were not built nor prepared (they are not drawn either).
        std::uint32_t UnseenObjects{ 0 };

        // The draws of the ghosts with a simplified mesh of the own LOD kept, and the ones that could not be simplified (GR0).
        std::uint32_t LodMeshes{ 0 };
        std::uint32_t LodFailures{ 0 };

        // The parts of PrepareMicroseconds: the fake tables and the datums of the objects (Artemis), and the calls of 0x24A588 (the engine). The time since the
        // frame before started.
        float DatumMicroseconds{ 0.0f };
        float EngineMicroseconds{ 0.0f };
        float FrameMicroseconds{ 0.0f };

        // The ghost objects of the frame the engine built, refused, built as not visible (no first palette, not drawn), and left for a next frame because the
        // object messaging queue was near full. The bytes of the shared slot of the palette cache, 0 while the ghosts keep a palette each.
        std::uint32_t BuiltObjects{ 0 };
        std::uint32_t RefusedObjects{ 0 };
        std::uint32_t HiddenObjects{ 0 };
        std::uint32_t WaitingObjects{ 0 };
        std::uint32_t SharedPaletteBytes{ 0 };

        // GR6 B: the objects the engine was asked to prepare (calls of 0x24A588), the palettes of the other objects of the instanced groups built from their nodes and
        // the microseconds of building them.
        std::uint32_t EngineCalls{ 0 };
        std::uint32_t NodePalettes{ 0 };
        float NodeMicroseconds{ 0.0f };

        // The times averaged over the last window of k_TimingWindowSeconds.
        EntryInjectionTimings Averages{};

        // How far the ghosts prepared in the last frame were from the camera (GR0 R0).
        GhostDistances Distances{};


        // The calls of the last frame that would have drawn the ghosts but were inside a batch drawn apart (skipped), and the outer depth of the marks.
        std::uint32_t BatchCalls{ 0 };
        std::int32_t OuterMarkDepth{ 0 };

        // The theater: the templates kept, the ghosts and ghost objects of the frame and the most drawn in one pass, the objects with no render model or no
        // template in this match, and the models still without a template.
        std::uint32_t Templates{ 0 };
        std::uint32_t TheaterGhosts{ 0 };
        std::uint32_t TheaterObjects{ 0 };
        std::uint32_t TheaterObjectsDrawn{ 0 };
        std::uint32_t UnresolvedObjects{ 0 };
        std::uint32_t ObjectsWithoutTemplate{ 0 };
        // The ones of them that are bipeds (GhostObject::IsBiped): the bot of a launch stays visible while there is one (DA0436).
        std::uint32_t BipedsWithoutTemplate{ 0 };
        // The ones of these with no saved datum either: nothing is drawn of them.
        std::uint32_t BipedsWithoutDatum{ 0 };
        // The biped asked for (EntryInjectionStore::SetWantedBiped) at that frame, and whether its model has a template.
        WantedBiped Wanted{};
        bool IsWantedReady{ false };
        std::vector<std::uint16_t> MissingModels{};

        // A line the panel shows under the counters (why no ghost is drawn), or empty.
        std::string Note{};

        // What the engine built of the ghost objects in the last frame, or empty while the ghosts are not drawn.
        std::string FakeObjectNote{};
    };

    // The GPU meter of the ghosts (GR0 R0, DA0440): the frames whose queries wait for their answer, and the most draws of the ghosts timed in one frame (a pass
    // can be drawn more than once in a frame).
    inline constexpr std::size_t k_GhostGpuRingFrames{ 8 };
    inline constexpr std::size_t k_GhostGpuMaxSpans{ 16 };

    // The passes the GPU meter tells apart, indexed by the value of InjectionPass: albedo, color.
    inline constexpr std::size_t k_GhostGpuPasses{ 2 };

    // What the GPU did for the ghosts in one pass of a frame: the time between the timestamps around their draws (approximate, the GPU overlaps work) and the
    // counts of the pipeline statistics query around them (vertices and triangles read by the input assembler, runs of the vertex and pixel shaders).
    struct GhostPassGpu
    {
        float Milliseconds{ 0.0f };
        double Vertices{ 0.0 };
        double Primitives{ 0.0 };
        double VertexShaderRuns{ 0.0 };
        double PixelShaderRuns{ 0.0 };
    };

    // The GPU of the ghosts averaged per frame over the frames answered in one window: the frames used, the ones discarded (disjoint clock, or no answer
    // before their slot was needed again), the time between two frame starts of the engine (idle time under vsync included) and each pass.
    struct GhostGpuTimings
    {
        std::uint32_t Frames{ 0 };
        std::uint32_t Discarded{ 0 };
        float FrameMilliseconds{ 0.0f };
        std::array<GhostPassGpu, k_GhostGpuPasses> Passes{};
        // GR9b F: the preparation of the instanced ghosts on the GPU (inside the first pass): the copy of the palettes to video memory (about 0 when they are not copied),
        // and the rows (from the end of the build of the palettes when it ran, else from the end of the copy, to the rows in the constant buffers), averaged over the
        // frames, and the frames that had them.
        float PaletteCopyMilliseconds{ 0.0f };
        float RowsMilliseconds{ 0.0f };
        std::uint32_t PrepareFrames{ 0 };
        // GR9b G: the build of the palettes from the nodes (from the end of the copy to the end of its dispatch, 0 in a frame without it), averaged like the copy, and the
        // frames that had it. The rows start at its end then.
        float SkinMilliseconds{ 0.0f };
        std::uint32_t SkinFrames{ 0 };
    };

    // The queries of one draw of the ghosts in a pass, for GhostGpuMeter: two timestamps and the pipeline statistics, and the index of the pass in
    // GhostGpuTimings::Passes.
    struct GhostGpuSpan
    {
        ComPtr<ID3D11Query> Begin{};
        ComPtr<ID3D11Query> End{};
        ComPtr<ID3D11Query> Statistics{};
        std::size_t Pass{ 0 };
    };

    // The queries of one frame of the ring of GhostGpuMeter. IsPending is true from the end of the frame until its answers are read.
    struct GhostGpuSlot
    {
        ComPtr<ID3D11Query> Disjoint{};
        ComPtr<ID3D11Query> Begin{};
        ComPtr<ID3D11Query> End{};
        std::array<GhostGpuSpan, k_GhostGpuMaxSpans> Spans{};
        std::uint32_t SpanCount{ 0 };
        bool IsPending{ false };
        // GR9b F: the timestamps before and after the copy of the palettes, and the one after the rows.
        ComPtr<ID3D11Query> PrepareBegin{};
        ComPtr<ID3D11Query> PaletteCopied{};
        ComPtr<ID3D11Query> RowsBuilt{};
        bool HasPrepareBegin{ false };
        bool HasPaletteCopied{ false };
        bool HasRows{ false };
        // GR9b G: the timestamp after the build of the palettes from the nodes.
        ComPtr<ID3D11Query> Skinned{};
        bool HasSkinned{ false };
    };

    // The simplified meshes of the ghosts (GR0, own LOD): the levels past the mesh of the engine (level 0), and the most error each one lets meshoptimizer take,
    // as a share of the size of the part. A level has as few triangles as that error allows, so a part keeps its shape and the flat ones lose the most. Each
    // level doubles the error of the one before, so a ghost twice as far takes the next level with the same error on screen. Every level may move the borders
    // of the part, collapse across the seams of normals and texture coordinates and drop small loose pieces (measured on 2026-12-17: with the borders and
    // seams kept, levels 1 and 2 had 48 % and 39 % of the triangles of the engine, and level 3 without them 7.5 %, with no seam seen in game at 1 pixel).
    inline constexpr std::size_t k_GhostLodLevels{ 6 };
    inline constexpr std::array<float, k_GhostLodLevels> k_GhostLodErrors{ 0.005f, 0.01f, 0.02f, 0.04f, 0.08f, 0.16f };

    // The size in wu the error of a level is taken over (meshoptimizer measures it over the bounds of the vertices of the part, about one wu for a spartan).
    inline constexpr float k_GhostLodReferenceSize{ 1.0f };

    // Pixels per unit of the tangent of the view at normal zoom, half the height of a 1080 image times the M11 of the game camera: an error of e wu at d wu
    // covers about e times this over d pixels.
    inline constexpr float k_GhostLodReferenceFocalPixels{ k_FarPartReferenceFocal * 540.0f };

    // The most error on screen the slider of the own LOD lets a level take, in pixels.
    inline constexpr float k_GhostLodMaxPixels{ 8.0f };

    // The most draws of the ghosts with a simplified mesh kept at once. Past it a new draw keeps the mesh of the engine.
    inline constexpr std::size_t k_GhostLodMaxMeshes{ 1024 };

    // The most bytes of the vertices of one draw read back to simplify it.
    inline constexpr std::size_t k_GhostLodMaxVertexBytes{ 8u << 20 };

    // The most error on screen a level may have, in pixels at 1080 high and normal zoom: a ghost object takes the farthest level whose error is under it at its
    // distance (the distance of each level is GhostLod::GetLevelDistance). 2 pixels by default (measured on 2026-12-18 as the best trade of time and look, 3 and 4
    // looked bad), where the levels start at about 3, 6, 12, 24, 47 and 95 wu, with 1 pixel at twice those. 0 keeps the mesh of the engine.
    struct GhostLodLimits
    {
        float MaxPixels{ 2.0f };
    };

    // What one draw of the engine became: its triangles and the ones of each level with the error meshoptimizer took (a share of the size of the part), or why
    // it could not be simplified. Note is empty when it was. Scale is the size of the part in the units of its vertices (meshopt_simplifyScale).
    struct GhostLodMeshNote
    {
        std::uint32_t Triangles{ 0 };
        std::uint32_t Vertices{ 0 };
        float Scale{ 0.0f };
        std::array<std::uint32_t, k_GhostLodLevels> LevelTriangles{};
        std::array<float, k_GhostLodLevels> LevelErrors{};
        float Milliseconds{ 0.0f };
        std::string Note{};
    };

    // The draws of the ghosts asked at each level (0 = the mesh of the engine) and the ones drawn with a simplified mesh, since the last read.
    struct GhostLodCounts
    {
        std::array<std::uint64_t, k_GhostLodLevels + 1> Asked{};
        std::array<std::uint64_t, k_GhostLodLevels + 1> Swapped{};
        // The instanced draws drawn with a simplified mesh at each level.
        std::array<std::uint64_t, k_GhostLodLevels + 1> Instanced{};
        std::uint32_t Meshes{ 0 };
        std::uint32_t Failures{ 0 };
    };

    // The key of one draw of the engine: its index buffer, the part of it the draw reads and its first vertex (the index buffer of a part of a model names its
    // vertex buffer). The buffer is only compared.
    struct GhostLodKey
    {
        std::uintptr_t IndexBuffer{ 0 };
        std::uint32_t IndexOffset{ 0 };
        std::uint32_t Start{ 0 };
        std::uint32_t Count{ 0 };
        std::int32_t BaseVertex{ 0 };

        auto operator==(const GhostLodKey&) const -> bool = default;
    };

    struct GhostLodKeyHash
    {
        auto operator()(const GhostLodKey& key) const noexcept -> std::size_t
        {
            std::size_t hash{ std::hash<std::uintptr_t>{}(key.IndexBuffer) };
            for (const std::uint64_t value : { static_cast<std::uint64_t>(key.IndexOffset), static_cast<std::uint64_t>(key.Start), static_cast<std::uint64_t>(key.Count),
                static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.BaseVertex)) })
            {
                hash ^= std::hash<std::uint64_t>{}(value) + 0x9E3779B97F4A7C15ull + (hash << 6) + (hash >> 2);
            }

            return hash;
        }
    };

    // One draw of the engine at a level of the own LOD: the index buffer of the level (a triangle list, held by GhostLod) and its index count. Count 0 means the
    // level draws nothing.
    struct GhostLodDraw
    {
        ID3D11Buffer* Indices{ nullptr };
        UINT Count{ 0 };
    };

    // The simplified meshes of one draw: an index buffer per level (a triangle list over the vertices of the engine) with its index count, and the buffers of
    // the engine it was made from, held so their addresses are not reused while the key names them. No buffer when it could not be simplified.
    struct GhostLodMesh
    {
        std::array<ComPtr<ID3D11Buffer>, k_GhostLodLevels> Levels{};
        std::array<std::uint32_t, k_GhostLodLevels> Counts{};
        ComPtr<ID3D11Buffer> SourceIndices{};
        ComPtr<ID3D11Buffer> SourceVertices{};
        // The triangles of the mesh of the engine and its size in the units of its vertices (GhostLodMeshNote).
        std::uint32_t Triangles{ 0 };
        float Scale{ 0.0f };
    };

    // What GhostLod knows of one draw of the engine whose mesh it made: its triangles and its size in the units of its vertices.
    struct GhostLodPartInfo
    {
        std::uint32_t Triangles{ 0 };
        float Scale{ 0.0f };
    };

    // ---- R2a (GR0): the instanced ghosts ----

    // CreateVertexShader of ID3D11Device, hooked to keep the bytecode of the shaders of the game, and its index in the vtable of the device.
    using CreateVertexShaderFunction = auto(__stdcall*)(ID3D11Device* device, const void* shaderBytecode, SIZE_T bytecodeLength, ID3D11ClassLinkage* classLinkage,
        ID3D11VertexShader** vertexShader) -> HRESULT;
    inline constexpr std::size_t k_CreateVertexShaderSlot{ 12 };

    // GR9a: CreateInputLayout of ID3D11Device, hooked to keep the elements of the input layouts of the game (an ID3D11InputLayout cannot be read back), and its
    // index in the vtable of the device. The layouts are made when the map loads. The store keeps at most k_MaxInputLayouts of at most k_MaxLayoutElements.
    using CreateInputLayoutFunction = auto(__stdcall*)(ID3D11Device* device, const D3D11_INPUT_ELEMENT_DESC* elements, UINT elementCount, const void* shaderBytecode,
        SIZE_T bytecodeLength, ID3D11InputLayout** layout) -> HRESULT;
    inline constexpr std::size_t k_CreateInputLayoutSlot{ 11 };
    inline constexpr std::size_t k_MaxInputLayouts{ 4096 };
    inline constexpr std::size_t k_MaxLayoutElements{ 32 };

    // GR9a: the dump of the vertex format of the instanced ghosts: the parts written (distinct by definition, geometry, vertex shader and pass), the vertices read of
    // each vertex buffer, the vertex buffer slots and the vertex shader constant buffer slots looked at, and the most bytes read of one constant buffer.
    inline constexpr std::string_view k_CapturesFolder{ "Captures" };
    inline constexpr std::string_view k_VertexDumpPrefix{ "GR9a_" };
    inline constexpr std::size_t k_MaxVertexDumpParts{ 64 };
    inline constexpr std::uint32_t k_VertexDumpVertices{ 3 };
    inline constexpr std::uint32_t k_VertexDumpBufferSlots{ 4 };
    inline constexpr std::uint32_t k_VertexDumpConstantSlots{ 14 };
    inline constexpr std::uint32_t k_VertexDumpConstantBytes{ 1024 };

    // One element of an input layout as the game described it (the semantic name is a copy).
    struct InputElement
    {
        std::string Semantic{};
        std::uint32_t Index{ 0 };
        std::uint32_t Format{ 0 };
        std::uint32_t Slot{ 0 };
        std::uint32_t Offset{ 0 };
        bool IsPerInstance{ false };
        std::uint32_t StepRate{ 0 };
        auto operator==(const InputElement&) const -> bool = default;
    };

    // The first vertices of a part read from one vertex buffer: its binding and the bytes of the vertices of the first indices of the range, one after the other
    // (empty when they could not be read).
    struct GhostVertexBuffer
    {
        std::uint32_t Slot{ 0 };
        std::uint32_t Stride{ 0 };
        std::uint32_t Offset{ 0 };
        std::uint32_t ByteWidth{ 0 };
        std::vector<std::uint8_t> Vertices{};
    };

    // The bytes of the range a vertex shader constant buffer slot has bound.
    struct GhostVertexConstants
    {
        std::uint32_t Slot{ 0 };
        std::uint32_t ByteWidth{ 0 };
        std::uint32_t FirstFloat4{ 0 };
        std::uint32_t Float4s{ 0 };
        std::vector<std::uint8_t> Bytes{};
    };

    // What the dump of the vertex format keeps of one instanced draw of a ghost: the state of the engine's draw, read when the draw is done.
    struct GhostVertexPart
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint32_t StartIndex{ 0 };
        std::uint32_t IndexCount{ 0 };
        std::int32_t BaseVertex{ 0 };
        std::uintptr_t VertexShader{ 0 };
        std::uint8_t Pass{ 0 };
        std::uint64_t Objects{ 0 };
        std::uint32_t Topology{ 0 };
        std::uint32_t IndexFormat{ 0 };
        std::uintptr_t Layout{ 0 };
        // False when the layout was made before the hook (or over the cap): the elements are unknown then.
        bool HasLayout{ false };
        std::vector<InputElement> Elements{};
        // The bytecode of the vertex shader, empty when it was not kept.
        std::vector<std::byte> Bytecode{};
        // The first indices of the range, with the base vertex added.
        std::vector<std::uint32_t> Indices{};
        std::vector<GhostVertexBuffer> Buffers{};
        std::vector<GhostVertexConstants> Constants{};
    };

    // The constant buffer of the skinning palette of the vertex shaders of the game (cbuffer SkinningVS, float4 Nodes[210]) and the bytes of one of its matrices
    // (float3x4, the translation in the fourth column).
    inline constexpr std::uint32_t k_PaletteSlot{ 12 };
    inline constexpr std::uint32_t k_Float4Bytes{ 16 };
    inline constexpr std::uint32_t k_PaletteRowBytes{ 48 };
    inline constexpr std::uint32_t k_PaletteRowFloat4s{ 3 };

    // A patched shader reads the palette as CB[4096]: a batch holds floor(4096 / step) instances. The palettes of the batches go into one ring buffer of
    // k_InstanceRingBytes, bound by a window of 4096 float4 (VSSetConstantBuffers1), so a batch is no Map with discard of its own.
    inline constexpr std::uint32_t k_InstancePaletteFloat4s{ 4096 };
    inline constexpr std::uint32_t k_InstanceRingBytes{ 16u * 1024u * 1024u };
    inline constexpr std::uint32_t k_ConstantAlignmentFloat4s{ 16 };

    // GR5 B1b: the rows of every instanced draw of a frame are built by one dispatch into one buffer and copied into constant buffers of this many float4 (a chunk,
    // a window of 4096 float4 never passes the end of one), at most this many chunks.
    inline constexpr std::uint32_t k_FrameChunkFloat4s{ 2u * 1024u * 1024u };
    inline constexpr std::uint32_t k_MaxFrameChunks{ 8 };

    // The size in wu of the cells of the groups of instanced ghosts by default (0 = the whole map is one cell: measured with 4096 ghosts, 1/4 of the groups
    // and the same GPU time, with less CPU time to draw and prepare them), and the largest one.
    inline constexpr float k_InstanceCellSize{ 0.0f };
    inline constexpr float k_MaxInstanceCellSize{ 1000.0f };

    // The shaders of the game kept at most, in bytes of bytecode.
    inline constexpr std::uint64_t k_ShaderBytecodeMaxBytes{ 64u * 1024u * 1024u };

    // The palette writes of one draw kept while a group is open (Map with discard, then Unmap).
    inline constexpr std::size_t k_MaxCapturedPalettes{ 32 };

    // How a group of ghost objects is drawn: one by one by the engine, the first one by the engine while its draws are checked (the first frame of a definition),
    // or the first one by the engine with each of its draws made one instanced draw of the whole group.
    enum class InstanceMode : std::uint8_t
    {
        None,
        Probe,
        Instance
    };

    // What is known of a definition: not tried yet, its draws can be instanced, or they cannot (InstanceFallback says why).
    enum class InstanceTagState : std::uint8_t
    {
        Unknown,
        Works,
        Fails
    };

    // Why a draw of the first object of a group was drawn alone (the others of the group miss that draw in that frame) or why a definition fails its check.
    enum class InstanceFallback : std::uint8_t
    {
        None,
        NoPaletteBinding,
        NoPaletteBytes,
        NoRowMatch,
        NoBytecode,
        PatchRefused,
        DeviceRefused,
        NoRingBuffer,
        TooLarge,
        NoGpuBuild,
        NoFrameJob,
        Count
    };

    // The table index of an object that has no entry in the palette table of the frame.
    inline constexpr std::uint32_t k_NoTableIndex{ (std::numeric_limits<std::uint32_t>::max)() };

    // One object of an open group: its palette (the bytes the engine wrote for it in the cache, header included), its root, its team, its slot and its entry in the
    // palette table of the frame (GR5, only the objects with no palette have an empty one).
    struct InstanceMember
    {
        const std::vector<std::uint8_t>* Palette{ nullptr };
        Vec3 Root{};
        std::uint8_t Team{ k_NoTeam };
        std::uint32_t Slot{ 0 };
        std::uint32_t TableIndex{ k_NoTableIndex };
    };

    // Where the rows of the palette constant buffer of a draw are in the palette of its object: the byte offset of each row (k_NoPaletteRow when it is
    // nowhere, such a row is taken from the first object as it is), the offset of the first row and how many rows were found.
    struct PaletteRowMatch
    {
        std::vector<std::uint32_t> Offsets{};
        std::uint32_t Offset{ 0 };
        std::uint32_t Rows{ 0 };
    };

    // The offset of a row of the palette constants that is not in the palette of its object.
    inline constexpr std::uint32_t k_NoPaletteRow{ (std::numeric_limits<std::uint32_t>::max)() };

    // GR5 (R3 on the CPU, step B1): the palettes of the objects that go in instanced groups are uploaded once per frame in one buffer of the GPU, one after the
    // other (each one at a multiple of 16 bytes), and the rows of the constant buffer of each draw are built there by a compute shader.
    // The place of the palette of an object in that buffer (Bytes 0: the object has none there, its rows are the fixed ones).
    struct GhostPaletteEntry
    {
        std::uint32_t Offset{ 0 };
        std::uint32_t Bytes{ 0 };
    };

    // GR9b G: the palettes of the members of the groups built from nodes are built on the GPU, so only their nodes are uploaded. What a member needs for it: the layout
    // of its definition (none: the member is not built on the GPU), the slot of the first object of its group (the palette of the member is that one outside the header
    // and the matrices of the layout), where the header of the layout is in that palette and the nodes of the member.
    struct GhostSkinSource
    {
        const GhostSkinLayout* Layout{ nullptr };
        std::uint32_t Lead{ 0 };
        std::uint32_t HeaderOffset{ 0 };
        std::span<const Blam::Layout::Object::Type::BoneMatrix::BoneMatrix> Nodes{};
    };

    // The size in bytes of a node matrix and of a job of the build of the palettes in the buffers of the GPU.
    inline constexpr std::uint32_t k_SkinNodeBytes{ 52 };
    inline constexpr std::uint32_t k_SkinJobBytes{ 48 };

    // GR9b G2: the nodes of the members go to the GPU packed, 32 bytes each instead of 52 (PackSkinNode): the scale and the position as they are, the forward and left
    // axes of the rotation as signed 16 bit numbers (k_SkinAxisUnit is one), the up axis made again on the GPU as forward x left. The threads of a group of the dispatch.
    inline constexpr std::uint32_t k_SkinPackedNodeBytes{ 32 };
    inline constexpr float k_SkinAxisUnit{ 32767.0f };
    inline constexpr std::uint32_t k_SkinGroupThreads{ 128 };

    // One job of the dispatch that builds the palettes from nodes (48 bytes, the order the shader reads): the palette of one member, Bytes long, one thread per float4 of it
    // from ThreadStart, written at Destination of the buffer of the palettes. Every offset is in the source. The bytes are those of the palette of the first object (at Lead)
    // except the header of the layout (at LayoutHeader, from HeaderStart of the palette) and the Matrices after it, each one composed (ComposeSkin) from the node of the
    // member (Nodes, k_SkinNodeBytes each) and the inverse of the layout (LayoutInverses) of its node (LayoutNodes, 4 bytes per matrix).
    // GR9b G2: only the nodes the matrices of the layout use go to the GPU, NodeCount of them, packed (k_SkinPackedNodeBytes each), and LayoutNodes and LayoutInverses
    // count them in that order (the place of a node among the used ones, not its number in the model).
    struct GhostSkinJob
    {
        std::uint32_t ThreadStart{ 0 };
        std::uint32_t Destination{ 0 };
        std::uint32_t Bytes{ 0 };
        std::uint32_t Lead{ 0 };
        std::uint32_t Nodes{ 0 };
        std::uint32_t HeaderStart{ 0 };
        std::uint32_t Matrices{ 0 };
        std::uint32_t LayoutHeader{ 0 };
        std::uint32_t LayoutNodes{ 0 };
        std::uint32_t LayoutInverses{ 0 };
        std::uint32_t NodeCount{ 0 };
        std::uint32_t Padding{ 0 };
    };

    // Where the data of a layout is in the source: its header (k_PaletteMatricesOffset bytes), the node of each matrix (4 bytes each) and its inverses (k_SkinNodeBytes each).
    // GR9b G2: Used has the nodes the matrices use, in the order of their first matrix (the inverses are those, in that order), MatrixNodes the place in Used of the
    // node of each matrix.
    struct GhostSkinLayoutPlace
    {
        const GhostSkinLayout* Layout{ nullptr };
        std::uint32_t Header{ 0 };
        std::uint32_t Nodes{ 0 };
        std::uint32_t Inverses{ 0 };
        std::vector<std::uint8_t> Used{};
        std::vector<std::uint32_t> MatrixNodes{};
    };

    // A palette copied as it is into the source with no entry of its own: its slot and where it goes.
    struct GhostRawPalette
    {
        std::uint32_t Slot{ 0 };
        std::uint32_t Offset{ 0 };
    };

    // The constants of the dispatch that builds the palettes (32 bytes, the order of its cbuffer): the jobs, the threads, the groups along x of the grid, where the jobs
    // are in the source and where the job of the first thread of each group is (GR9b G2, one word per group).
    struct GhostSkinConstants
    {
        std::uint32_t Jobs{ 0 };
        std::uint32_t Threads{ 0 };
        std::uint32_t GroupsX{ 0 };
        std::uint32_t JobsOffset{ 0 };
        std::uint32_t GroupsOffset{ 0 };
        std::uint32_t Padding0{ 0 };
        std::uint32_t Padding1{ 0 };
        std::uint32_t Padding2{ 0 };
    };

    // The table of the objects of the instanced groups in the order of the groups (GhostPlanGroup::TableStart is where a group starts) and where the palette of each one
    // goes in the buffer of palettes (B1c: only the offsets are made here, the palettes are copied straight into the mapped buffer). Slots has the slot of the palette of
    // each entry (the same order), TotalBytes is the size of the buffer used.
    struct GhostPaletteUpload
    {
        std::vector<GhostPaletteEntry> Entries{};
        std::vector<std::uint32_t> Slots{};
        std::uint32_t TotalBytes{ 0 };
        std::uint32_t Objects{ 0 };
        // GR9b G: with palettes built on the GPU, the buffer the CPU writes (the source) is not the one the rows read. The palettes copied as they are come first in
        // both, at the same offsets (RawBytes, ExtraLeads are the first objects whose palette no entry uploads), then the source has the jobs of the dispatch that
        // builds the others (from SkinJobsOffset), the layouts and the nodes of the members (SourceBytes in all). The palettes built on the GPU come after RawBytes in
        // the buffer the rows read, one job each (SkinSlots has the slot of each), SkinThreads float4 in all. Without them RawBytes and SourceBytes are TotalBytes.
        std::vector<GhostRawPalette> ExtraLeads{};
        std::vector<GhostSkinLayoutPlace> SkinLayouts{};
        std::vector<GhostSkinJob> SkinJobs{};
        std::vector<std::uint32_t> SkinSlots{};
        // GR9b G2: the job of the first thread of each group of k_SkinGroupThreads threads of the dispatch, in the source from SkinGroupsOffset (after the nodes).
        std::vector<std::uint32_t> SkinGroupJobs{};
        std::uint32_t SkinGroupsOffset{ 0 };
        std::uint32_t RawBytes{ 0 };
        std::uint32_t SkinJobsOffset{ 0 };
        std::uint32_t SourceBytes{ 0 };
        std::uint32_t SkinThreads{ 0 };
    };

    // The constants of the dispatch of a frame (16 bytes, the same order as the cbuffer of the compute shader): the jobs, the threads (one per float4 built) and the
    // groups along x of the grid (the shader numbers its threads by group row by row).
    struct GhostFrameConstants
    {
        std::uint32_t Jobs{ 0 };
        std::uint32_t Threads{ 0 };
        std::uint32_t GroupsX{ 0 };
        std::uint32_t Padding{ 0 };
    };

    // One job of the dispatch of a frame: the rows of Members objects of one batch of one draw (32 bytes, the order the shader reads the table of jobs). Its threads
    // are ThreadStart onward, one per float4, and it writes from OutFloat4 of the output buffer. The map of the draw is at MapOffset of the buffer of maps (the offset of
    // each row, then the constants of the first object from FixedOffset on, counted from MapOffset).
    struct GhostRowJob
    {
        std::uint32_t ThreadStart{ 0 };
        std::uint32_t OutFloat4{ 0 };
        std::uint32_t Members{ 0 };
        std::uint32_t Rows{ 0 };
        std::uint32_t Step{ 0 };
        std::uint32_t FirstTable{ 0 };
        std::uint32_t MapOffset{ 0 };
        std::uint32_t FixedOffset{ 0 };
    };

    // A draw of a definition known from earlier frames: where its map is in the buffer of maps and its sizes.
    struct GhostJobSource
    {
        std::uint32_t MapOffset{ 0 };
        std::uint32_t Rows{ 0 };
        std::uint32_t Step{ 0 };
        std::uint32_t FixedOffset{ 0 };
    };

    // Where the rows of a job are once copied: the chunk and the float4 inside it where the window of its batch starts.
    struct GhostJobPlace
    {
        std::uint32_t Chunk{ 0 };
        std::uint32_t First{ 0 };
    };

    // The jobs of a frame. Places are found by the first table index of the batch and the offset of the map (so draws with the same map share a job), ChunkFloat4s
    // is how many float4 of each chunk are used, Threads the threads of the dispatch, Dropped the jobs that did not fit in the chunks.
    struct GhostJobList
    {
        std::vector<GhostRowJob> Jobs{};
        std::unordered_map<std::uint64_t, GhostJobPlace> Places{};
        std::vector<std::uint32_t> ChunkFloat4s{};
        std::uint32_t Threads{ 0 };
        std::uint32_t Dropped{ 0 };
    };

    // Whether the compute path to build the rows works: not tried yet, working, or failed (the rows are built on the CPU as before).
    enum class GhostGpuState : std::uint8_t
    {
        Unknown,
        Ready,
        Failed
    };

    // What the map of a draw is cached by (B1c): the definition, the geometry of the original draw (start, count and base vertex), how many draws of the same geometry,
    // size and shader this group made before it, the bytes of its constant buffer and the vertex shader. The index of the draw inside the render of the first object is
    // not in it: first objects of one definition can emit other draws or in another order.
    struct GhostMapKey
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint32_t StartIndex{ 0 };
        std::uint32_t IndexCount{ 0 };
        std::int32_t BaseVertex{ 0 };
        std::uint32_t Occurrence{ 0 };
        std::uint32_t Bytes{ 0 };
        std::uintptr_t Shader{ 0 };

        auto operator<=>(const GhostMapKey&) const = default;
    };

    // Why a cached map was not used for a draw: no map of its key, another size, a found row that is not where the map says in the palette of this first object, a row
    // that was in no palette and changed, or the bytes after the rows changed.
    enum class GhostMapMiss : std::uint8_t
    {
        None,
        NewKey,
        Size,
        FoundRowMoved,
        FixedRowChanged,
        TailChanged,
        Count
    };

    // The result of checking a map against the constants of a first object: why it does not hold and, for a changed row that was in no palette, whether the row of the
    // map and the one now were all zeros.
    struct GhostMapCheck
    {
        GhostMapMiss Miss{ GhostMapMiss::None };
        bool WasZero{ false };
        bool IsZero{ false };
    };

    // The map of one draw: where each row is in the palette of an object, the constants of the first object it was made from (to check it), the rows a draw checks
    // (Samples: the first, middle and last of the found rows and of the others, the full check is made once every few frames), where its data is in the buffer of maps (the
    // same offset for the same data), its rows, its step, where the constants start in it, the last frame a draw used it, the last frame it was checked in full and the
    // index of the draw it was made for (only to count).
    struct GhostMapEntry
    {
        PaletteRowMatch Match{};
        std::vector<std::uint8_t> Constants{};
        std::vector<std::uint32_t> Samples{};
        std::uint32_t DrawIndex{ 0 };
        std::uint32_t LastFullFrame{ 0 };
        std::uint32_t Offset{ 0 };
        std::uint32_t Rows{ 0 };
        std::uint32_t Step{ 0 };
        std::uint32_t FixedOffset{ 0 };
        std::uint32_t LastFrame{ 0 };
    };

    // The variant of a vertex shader that reads its palette by instance, or why there is none.
    struct InstanceVariant
    {
        ID3D11VertexShader* Shader{ nullptr };
        InstanceFallback Reason{ InstanceFallback::None };
        bool IsNew{ false };
        std::string Detail{};
    };

    // A palette write kept while a group is open: the buffer, the memory of its Map (until the Unmap) and the bytes copied at the Unmap.
    struct InstanceCapture
    {
        ID3D11Resource* Resource{ nullptr };
        void* Data{ nullptr };
        std::uint32_t Size{ 0 };
        std::vector<std::uint8_t> Bytes{};
    };

    // A variant made (or refused) for a shader of the game, a version of its bytecode and a step.
    struct InstanceVariantEntry
    {
        ComPtr<ID3D11VertexShader> Shader{};
        InstanceFallback Reason{ InstanceFallback::None };
    };

    // The cell of a group: the root of the object divided by the size of the cell, rounded down (a size of 0 puts every object in one cell).
    struct InstanceCell
    {
        std::int32_t X{ 0 };
        std::int32_t Y{ 0 };
        std::int32_t Z{ 0 };

        auto operator==(const InstanceCell&) const -> bool = default;
    };

    // The key of a group: objects of one definition, one team, one cell, one level of the own LOD and one look are drawn as one.
    struct InstanceGroupKey
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint8_t Team{ k_NoTeam };
        InstanceCell Cell{};
        std::uint8_t Level{ 0 };
        std::uint32_t Look{ k_NoLook };

        auto operator==(const InstanceGroupKey&) const -> bool = default;
    };

    struct InstanceGroupKeyHash
    {
        auto operator()(const InstanceGroupKey& key) const noexcept -> std::size_t
        {
            std::uint64_t hash{ 1469598103934665603ull };
            const auto mix = [&hash](std::uint64_t value)
            {
                hash ^= value;
                hash *= 1099511628211ull;
            };
            mix(key.DefinitionTag);
            mix(key.Team);
            mix(static_cast<std::uint32_t>(key.Cell.X));
            mix(static_cast<std::uint32_t>(key.Cell.Y));
            mix(static_cast<std::uint32_t>(key.Cell.Z));
            mix(key.Level);
            mix(key.Look);
            return static_cast<std::size_t>(hash);
        }
    };

    // What the engine objects of one frame were decided as, once for the frame (GR3 B0): the first pass of the frame that draws ghosts decides which objects are
    // seen, their level of the own LOD, their groups and the order of the groups, and every pass of the frame (albedo, color) draws that list.
    struct GhostPlanSlot
    {
        std::uint32_t Slot{ 0 };
        bool IsVisible{ false };
        bool HasPalette{ false };
        InstanceGroupKey Key{};
    };

    // How a group of the list is drawn: its objects one by one, its first object checked (Probe) and the rest one by one, or all as one.
    enum class GhostGroupAction : std::uint8_t
    {
        Alone,
        Probe,
        Instance
    };

    struct GhostPlanGroup
    {
        InstanceGroupKey Key{};
        GhostGroupAction Action{ GhostGroupAction::Alone };
        std::vector<std::uint32_t> Slots{};
        // Where the objects of the group start in the palette table of the frame (only a group of Instance has them).
        std::uint32_t TableStart{ 0 };
        // GR6 B: only the first object of the group is prepared by the engine, the palettes of the others are built from their nodes (they have no datum nor entry).
        bool IsFromNodes{ false };
    };

    // What the list of a frame decided before the preparation would change with the camera read after it, summed over the frames compared in a window: the objects
    // compared and the ones whose being seen, level or group would change.
    struct GhostPlanDifference
    {
        std::uint32_t Frames{ 0 };
        std::uint32_t Objects{ 0 };
        std::uint32_t Visible{ 0 };
        std::uint32_t Level{ 0 };
        std::uint32_t Group{ 0 };
    };

    // GR6 B fix: what became of the objects of one definition in the preparation of the frames of a window, to tell why an object is not drawn: what the engine
    // did with the ones it prepared, the objects built from nodes, and the groups of that definition that were left to the engine (and why).
    struct GhostPrepareReport
    {
        std::uint32_t Prepared{ 0 };
        std::uint32_t Built{ 0 };
        std::uint32_t Hidden{ 0 };
        std::uint32_t Refused{ 0 };
        std::uint32_t Waiting{ 0 };
        std::uint32_t NodePalettes{ 0 };
        std::uint32_t NodeGroups{ 0 };
        std::uint32_t NoLayout{ 0 };
        std::uint32_t NoEntry{ 0 };
        std::uint32_t SecondPalette{ 0 };
        std::uint32_t NoFit{ 0 };
        std::uint32_t DemotedObjects{ 0 };
        std::uint32_t LeadsChanged{ 0 };
        std::uint32_t HiddenGroups{ 0 };
        std::uint32_t HiddenObjects{ 0 };
    };

    // What became of an object after the preparation of its frame: it has an entry the engine built, it has a palette, or its palette was built from its nodes (it
    // is drawn with the first object of its group and has no entry).
    struct GhostSlotState
    {
        bool HasEntry{ false };
        bool HasPalette{ false };
        bool IsFromNodes{ false };
    };

    struct GhostFramePlan
    {
        std::uint32_t Frame{ 0 };
        bool IsBuilt{ false };
        // The palettes of the frame went to the GPU (GhostInstancing::PrepareFrame).
        bool IsUploaded{ false };
        bool IsInstancing{ false };
        bool IsUsingLod{ false };
        float CellSize{ 0.0f };
        GhostLodLimits LodLimits{};
        std::uint32_t Culled{ 0 };
        // Every object with an entry, as it was decided. Then the visible ones in order, the level of each slot, the objects with no palette and the groups in the order of their first object.
        std::vector<GhostPlanSlot> Slots{};
        std::vector<std::uint32_t> Visible{};
        std::vector<std::uint8_t> Levels{};
        std::vector<std::uint32_t> Singles{};
        std::vector<GhostPlanGroup> Groups{};
    };

    // GR8, the parts of the ghosts drawn instanced in a window (a diagnosis for 'Log timings'). A part is one draw of the engine of a definition in a pass: the
    // pass is the InjectionPass (0 albedo, 1 color) or k_GhostPartOtherPass.
    inline constexpr std::uint8_t k_GhostPartOtherPass{ 2 };
    // The most parts a window keeps (the draws of the rest are only counted) and the ones the log lists.
    inline constexpr std::size_t k_MaxGhostParts{ 1024 };
    inline constexpr std::size_t k_TopGhostParts{ 40 };
    // The most different materials kept for one definition and pass.
    inline constexpr std::size_t k_MaxGhostMaterials{ 256 };

    struct GhostPartKey
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint32_t StartIndex{ 0 };
        std::uint32_t IndexCount{ 0 };
        std::int32_t BaseVertex{ 0 };
        std::uintptr_t VertexShader{ 0 };
        std::uintptr_t PixelShader{ 0 };
        std::uint8_t Pass{ 0 };

        auto operator==(const GhostPartKey&) const -> bool = default;
    };

    struct GhostPartKeyHash
    {
        auto operator()(const GhostPartKey& key) const noexcept -> std::size_t
        {
            std::size_t hash{ std::hash<std::uintptr_t>{}(key.VertexShader) };
            for (const std::uint64_t value : { static_cast<std::uint64_t>(key.DefinitionTag), static_cast<std::uint64_t>(key.StartIndex), static_cast<std::uint64_t>(key.IndexCount),
                static_cast<std::uint64_t>(static_cast<std::uint32_t>(key.BaseVertex)), static_cast<std::uint64_t>(key.PixelShader), static_cast<std::uint64_t>(key.Pass) })
            {
                hash ^= std::hash<std::uint64_t>{}(value) + 0x9E3779B97F4A7C15ull + (hash << 6) + (hash >> 2);
            }

            return hash;
        }
    };

    // One instanced draw of a part: the objects it drew, the triangles of each, the level of the own LOD (0 = the mesh of the engine), the rows of palette the
    // draw reads and the size of the part in wu (0 = unknown).
    struct GhostPartDraw
    {
        std::uint64_t Objects{ 0 };
        std::uint32_t Triangles{ 0 };
        std::uint8_t Level{ 0 };
        std::uint32_t Rows{ 0 };
        float Scale{ 0.0f };
    };

    // What a part drew in the window. Material is the order of appearance of its material among the ones of its definition and pass.
    struct GhostPart
    {
        GhostPartKey Key{};
        std::uint32_t Material{ 0 };
        std::uint64_t Draws{ 0 };
        std::uint64_t Objects{ 0 };
        std::uint64_t Triangles{ 0 };
        std::array<std::uint64_t, k_GhostLodLevels + 1> LevelObjects{};
        std::uint32_t Rows{ 0 };
        float Scale{ 0.0f };
    };

    // The parts of a window. Materials holds, for each (definition, pass), the hashes of the materials seen in order. Dropped counts what did not fit.
    struct GhostPartTable
    {
        std::unordered_map<GhostPartKey, GhostPart, GhostPartKeyHash> Parts{};
        std::map<std::pair<std::uint32_t, std::uint8_t>, std::vector<std::uint64_t>> Materials{};
        std::uint64_t DroppedDraws{ 0 };
        std::uint64_t DroppedObjects{ 0 };
    };

    // TV.8: a piece (the geometry of a draw) of an instanced group in a frame, by the place of its first object in the table of the palettes.
    struct GhostSourceKey
    {
        std::uint32_t DefinitionTag{ 0 };
        std::uint32_t FirstTable{ 0 };
        std::uint32_t StartIndex{ 0 };
        std::uint32_t IndexCount{ 0 };
        std::int32_t BaseVertex{ 0 };

        auto operator<=>(const GhostSourceKey&) const = default;
    };

    // Where the palettes of a piece came from in each pass (albedo, color, any other): k_SourceGpu when its rows were built on the GPU from the palettes of the frame,
    // k_SourceCpu when they were built on the CPU, both when its draws in the pass did not all take the same one.
    inline constexpr std::uint8_t k_SourceGpu{ 1 };
    inline constexpr std::uint8_t k_SourceCpu{ 2 };
    inline constexpr std::size_t k_SourcePasses{ k_GhostPartOtherPass + 1 };

    struct GhostSourceUse
    {
        std::array<std::uint8_t, k_SourcePasses> Passes{};
        std::uint32_t Objects{ 0 };
        std::uint32_t Rows{ 0 };
    };

    // The pieces drawn in the open frame whose group has palettes built on the GPU from the nodes (Skinned: their places in the table, in order). Only those can differ
    // from the ones the CPU builds, the rest are the same bytes in both.
    struct GhostSourceFrame
    {
        std::vector<std::uint32_t> Skinned{};
        std::map<GhostSourceKey, GhostSourceUse> Pieces{};
    };

    // A geometry (FirstTable is 0) that took its palettes from both places in a frame, and the places of each pass.
    struct GhostMixedKind
    {
        GhostSourceKey Geometry{};
        std::array<std::uint8_t, k_SourcePasses> Passes{};

        auto operator<=>(const GhostMixedKind&) const = default;
    };

    // How many times a kind was seen in a window, with how many objects, and the rows of palette its draws read.
    struct GhostMixedPiece
    {
        std::uint64_t Times{ 0 };
        std::uint64_t Objects{ 0 };
        std::uint32_t Rows{ 0 };
    };

    // The sources of a window: the frames with pieces to check, the pieces (one per group and geometry in each frame), the ones of both sources with their objects and the
    // frames that had one. Mixed keeps at most k_MaxMixedPieces kinds, the rest only counted.
    inline constexpr std::size_t k_MaxMixedPieces{ 256 };
    inline constexpr std::size_t k_TopMixedPieces{ 12 };
    struct GhostSourceReport
    {
        std::uint64_t Frames{ 0 };
        std::uint64_t Pieces{ 0 };
        std::uint64_t MixedPieces{ 0 };
        std::uint64_t MixedObjects{ 0 };
        std::uint64_t MixedFrames{ 0 };
        std::uint64_t Dropped{ 0 };
        std::map<GhostMixedKind, GhostMixedPiece> Mixed{};
    };

    // The instanced ghosts since the last read: the groups opened, their objects, the draws of the first objects made instanced and alone (by reason), the
    // instanced draws and the objects they drew, the rows of palette copied from the first object, the palettes uploaded and the rows built on the GPU, the
    // definitions checked and the shaders kept.
    struct GhostInstanceCounts
    {
        std::uint64_t Groups{ 0 };
        // The groups drawn as one at each level of the own LOD (0 = the mesh of the engine), which add up to Groups.
        std::array<std::uint64_t, k_GhostLodLevels + 1> GroupsByLevel{};
        std::uint64_t GroupObjects{ 0 };
        std::uint64_t SingleObjects{ 0 };
        std::uint64_t TemplateDraws{ 0 };
        std::uint64_t InstancedDraws{ 0 };
        std::uint64_t Batches{ 0 };
        std::uint64_t InstancesDrawn{ 0 };
        std::uint64_t LeadRows{ 0 };
        // GR5: the palettes uploaded once per frame (bytes, objects, frames, CPU time), the rows built on the GPU, the dispatches and the map cache. B1b: the jobs
        // of the frames, their float4, the jobs left out, the CPU time to list and launch them, the draws served by the list, the maps uploaded and the cache resets.
        std::uint64_t UploadedBytes{ 0 };
        std::uint64_t UploadedObjects{ 0 };
        std::uint64_t UploadFrames{ 0 };
        double UploadMilliseconds{ 0.0 };
        std::uint64_t RowsBuilt{ 0 };
        std::uint64_t Dispatches{ 0 };
        std::uint64_t FrameJobs{ 0 };
        std::uint64_t FrameFloat4s{ 0 };
        std::uint64_t JobsDropped{ 0 };
        double JobMilliseconds{ 0.0 };
        std::uint64_t ServedDraws{ 0 };
        std::uint64_t MapUploads{ 0 };
        std::uint64_t MapResets{ 0 };
        std::uint64_t MapHits{ 0 };
        std::uint64_t MapMisses{ 0 };
        // B1c: the misses of the map cache by reason (GhostMapMiss), the changed rows that were in no palette (zeros to data, data to zeros, data to other data), the
        // full checks and the ones that failed after the samples passed, the parts of the upload of the palettes (offsets, copy, Map and Unmap) in ms, the draws of the
        // first objects seen (by index inside its render, and by geometry) and the indexes with more than one geometry, and the maps kept (by key, different data, by
        // definition and draw index with the most different data and the indexes with more than one).
        std::array<std::uint64_t, static_cast<std::size_t>(GhostMapMiss::Count)> MapMissReasons{};
        std::array<std::uint64_t, 3> FixedChanges{};
        std::uint64_t MapFullChecks{ 0 };
        std::uint64_t MapSamplesMissed{ 0 };
        double UploadOffsetMilliseconds{ 0.0 };
        double UploadCopyMilliseconds{ 0.0 };
        double UploadMapMilliseconds{ 0.0 };
        std::uint64_t DrawIndexSlots{ 0 };
        std::uint64_t DrawGeometries{ 0 };
        std::uint64_t DrawIndexesWithSeveralGeometries{ 0 };
        std::uint32_t MapEntries{ 0 };
        std::uint32_t MapDataKinds{ 0 };
        std::uint32_t MapIndexSlots{ 0 };
        std::uint32_t MapMostPerIndex{ 0 };
        std::uint32_t MapIndexesWithSeveral{ 0 };
        std::array<std::uint64_t, static_cast<std::size_t>(InstanceFallback::Count)> Fallbacks{};
        std::uint32_t TagsWorking{ 0 };
        std::uint32_t TagsFailing{ 0 };
        std::uint32_t Variants{ 0 };
        std::uint32_t VariantsRefused{ 0 };
        std::uint32_t ShadersKept{ 0 };
        std::uint32_t ShadersDropped{ 0 };
        bool IsShaderHooked{ false };
    };
}
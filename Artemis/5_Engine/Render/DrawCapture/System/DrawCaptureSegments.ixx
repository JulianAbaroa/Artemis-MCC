export module Engine.Render.DrawCapture.System:Segments;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // Splits the draws of a frame into segments: draws in a row with the same key (pointers of the render target views 0 to 7, of the depth stencil view and the
    // whole first viewport). Gives every draw the index of its segment (RE-G2d.A).
    // return: The segments in order. A draw of the difference counts in the TargetDraws of its segment.
    auto AssignSegments(std::vector<Engine::Render::DrawCapture::Type::DrawRecord>& draws) -> std::vector<Engine::Render::DrawCapture::Type::DrawSegment>;

    // return: Every slot that is classified, in a fixed order: constant buffers, shader resources and samplers of the vertex and then the pixel stage, vertex
    // buffers 0 to 3, the index buffer, the five shaders, the input layout and the three state objects.
    auto ListSlots() -> const std::vector<Engine::Render::DrawCapture::Type::SlotId>&;

    // return: What the draw has bound in the slot.
    auto ReadSlotValue(const Engine::Render::DrawCapture::Type::DrawRecord& draw, const Engine::Render::DrawCapture::Type::SlotId& slot)
        -> Engine::Render::DrawCapture::Type::SlotValue;

    // return: The slot as text for the file, such as "vs cb12", "ps srv3", "vb1", "ib" or "rasterizer".
    auto DescribeSlot(const Engine::Render::DrawCapture::Type::SlotId& slot) -> std::string;

    // return: GLOBAL, OBJECT, DRAW or ABSENT.
    auto DescribeSlotClass(Engine::Render::DrawCapture::Type::SlotClassKind kind) -> std::string_view;

    // Classifies every slot some draw of the segment binds. Global: all the draws of the segment that bind it bind the same value (pointer, and hash for a constant
    // buffer). Object: the draws of the target (the difference) bind the same value and another draw of the segment does not. Draw: it changes between the draws
    // of the target. Absent: the target does not bind it. A value with a partial write is compared by its pointer and the class is marked uncertain.
    // param draws: The draws of the frame, the segment is the range it names.
    auto ClassifySegment(std::span<const Engine::Render::DrawCapture::Type::DrawRecord> draws, const Engine::Render::DrawCapture::Type::DrawSegment& segment)
        -> Engine::Render::DrawCapture::Type::SegmentClasses;

    // Pairs each segment of frame C that has draws of the target with the segment of frame B of the same shape (formats and sizes of the targets and depth
    // stencil, and viewport) that has the same order among the segments of that shape.
    // return: One pair for each such segment of C, in order.
    auto PairSegments(const std::vector<Engine::Render::DrawCapture::Type::DrawSegment>& frameC,
        const std::vector<Engine::Render::DrawCapture::Type::DrawSegment>& frameB) -> std::vector<Engine::Render::DrawCapture::Type::SegmentPair>;

    // Makes the segments of the three frames of the capture, classifies the segments of C that have draws of the target and pairs them with those of B.
    // note: Sets the Segment of every draw record of the result.
    auto AnalyzeCapture(Engine::Render::DrawCapture::Type::DrawCaptureResult& result) -> void;
}
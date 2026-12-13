export module Engine.Render.DrawCapture.System:Decision;

import Engine.Render.DrawCapture.Type;
import std;

export namespace Engine::Render::DrawCapture::System
{
    // return: The mark of a pass of the game: its kind in the high half and its number (the pass argument of the depth pass, 0 for the others) in the low
    // half. The mark of no pass is k_NoPassMark.
    auto EncodePassMark(Engine::Render::DrawCapture::Type::PassKind kind, std::int32_t number) -> std::int32_t;

    // return: The kind of pass of the mark (None for k_NoPassMark).
    auto DecodePassKind(std::int32_t mark) -> Engine::Render::DrawCapture::Type::PassKind;

    // return: The mark as text for the file, such as "depth 0xb", "opaque", "transparent" or "none".
    auto DescribePassMark(std::int32_t mark) -> std::string;

    // return: How many draws of the frame have each signature.
    auto CountSignatures(const std::vector<Engine::Render::DrawCapture::Type::DrawBrief>& frame) -> Engine::Render::DrawCapture::Type::SignatureCounts;

    // Takes one draw with this signature out of the counts.
    // return: True if there was one, so the draw is matched. False if there was none: the draw is not in the frame the counts come from.
    auto ConsumeSignature(Engine::Render::DrawCapture::Type::SignatureCounts& counts, const Engine::Render::DrawCapture::Type::DrawSignature& signature) -> bool;

    // return: The positions in frame a of the draws that frame b does not have, counting repeats: with n draws of a signature in a and m in b, the last n - m
    // of them are in the difference. Frame order.
    auto FindDifference(const std::vector<Engine::Render::DrawCapture::Type::DrawBrief>& a, const std::vector<Engine::Render::DrawCapture::Type::DrawBrief>& b)
        -> std::vector<std::size_t>;

    // return: Whether a capture is in progress: it started and is not Done or Failed.
    auto IsCaptureRunning(Engine::Render::DrawCapture::Type::DrawCaptureState state) -> bool;

    // return: Whether a draw of the difference is staged: only inside a pass of the game (pass is not k_NoPassMark) and while the capture has staged fewer than
    // k_MaxStagedDraws draws and k_MaxStagedBytes bytes.
    auto DecideStaging(std::int32_t pass, std::uint32_t stagedDraws, std::uint64_t stagedBytes) -> Engine::Render::DrawCapture::Type::StageDecision;

    // return: Whether a frame that already holds this many draws keeps one more.
    auto CanKeepDraw(std::size_t kept) -> bool;

    // return: The mode of the draw hooks in each state of the capture: only the frames A and B are signed, only the frame C is read in full.
    auto ChooseCaptureMode(Engine::Render::DrawCapture::Type::DrawCaptureState state) -> Engine::Render::DrawCapture::Type::DrawCaptureMode;

    // Moves the capture one frame boundary on. Idle, Done and Failed start a capture when it is requested (refused with HideUnavailable when the engine
    // function is missing). A capture in progress goes FrameA, Hiding (hide asked, waits for the game thread to apply it and k_SettleFrames boundaries),
    // FrameB, Showing (show asked, same wait), FrameC, Done. A cancel, the fault of the engine function, a lost target or a wait of k_ApplyTimeoutFrames boundaries ends it in Failed.
    // return: The next progress, and what to ask of the object: Hide at the end of frame A, Show at the end of frame B and in every failure after the hide
    // was asked (so the object is always shown again).
    auto AdvanceDrawCapture(const Engine::Render::DrawCapture::Type::DrawCaptureProgress& progress, const Engine::Render::DrawCapture::Type::DrawCaptureInput& input)
        -> Engine::Render::DrawCapture::Type::DrawCaptureStep;

    // return: The numbers of the capture: draws of each frame, the differences and the draws of each frame by pass.
    auto SummarizeCapture(const Engine::Render::DrawCapture::Type::DrawCaptureResult& result) -> Engine::Render::DrawCapture::Type::DrawCaptureSummary;

    auto DescribeCaptureState(Engine::Render::DrawCapture::Type::DrawCaptureState state) -> std::string_view;
    auto DescribeCaptureFailure(Engine::Render::DrawCapture::Type::DrawCaptureFailure failure) -> std::string_view;
}
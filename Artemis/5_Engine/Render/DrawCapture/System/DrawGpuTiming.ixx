module;

#include <d3d11.h>
#include <wrl/client.h>

export module Engine.Render.DrawCapture.System:GpuTiming;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_GpuMaxEmissions;
    using Engine::Render::DrawCapture::Type::k_GpuRingFrames;
}

export namespace Engine::Render::DrawCapture::System
{
    // TEMPORAL IN.1 (D427): turns the answers of the timestamp queries of a frame into milliseconds, or says why the frame is discarded.
    // param stamps: The answers, or nothing when the queries gave none.
    // return: Disjoint when the clock was disjoint (or its frequency is 0, or the end of the frame is before its start), NoAnswer when there are no stamps, else
    // Used with the frame (between the two Presents) and the emissions of the recipe added up, in milliseconds. An emission whose end is before its start is ignored.
    auto ResolveGpuFrame(const std::optional<Engine::Render::DrawCapture::Type::GpuFrameStamps>& stamps) -> Engine::Render::DrawCapture::Type::GpuFrameOutcome;

    // The last k_CloneWindowFrames used frames of GPU timing and the counts of the ones discarded. Pure.
    class GpuTimingWindow
    {
    private:
        using GpuFrameOutcome = Engine::Render::DrawCapture::Type::GpuFrameOutcome;
        using GpuFrameTime = Engine::Render::DrawCapture::Type::GpuFrameTime;
        using GpuTimingCounts = Engine::Render::DrawCapture::Type::GpuTimingCounts;
        using GpuTimingStatus = Engine::Render::DrawCapture::Type::GpuTimingStatus;

    public:
        // Adds an outcome: a used frame enters the window, a discarded one is only counted.
        auto Add(const GpuFrameOutcome& outcome) -> void;

        // Counts frames that never got an answer (the ring wrapped over them).
        auto AddNoAnswer(std::uint32_t frames) -> void;

        // return: The averages and the maximum of the window, the frames discarded, and the recipe milliseconds per ghost (0 with no ghosts).
        auto Summarize(float ghosts) const -> GpuTimingStatus;

        auto Clear() -> void;

    private:
        std::vector<GpuFrameTime> m_Frames{};
        std::size_t m_Next{ 0 };
        GpuTimingCounts m_Counts{};
    };

    // The slots of the timing queries of the frames in flight. Pure: it only says which slot a frame uses and which are waiting for their answer.
    class GpuRing
    {
    private:
        using GpuSlotState = Engine::Render::DrawCapture::Type::GpuSlotState;

    public:
        // Opens the next slot for a new frame. A slot still waiting for its answer is overwritten and counted as dropped.
        // return: The slot.
        auto Open() -> std::size_t;

        // The frame of the slot has ended and its answer is awaited.
        auto Close(std::size_t slot) -> void;

        // The answer of the slot was taken (or given up): the slot is free.
        auto Release(std::size_t slot) -> void;

        // return: The slots that wait for their answer, the oldest frame first.
        auto GetPending() const -> std::vector<std::size_t>;

        // return: The frames overwritten before they were answered since the last call, and forgets them.
        auto TakeDropped() -> std::uint32_t;

        auto Clear() -> void;

    private:
        std::array<GpuSlotState, k_GpuRingFrames> m_States{};
        std::array<std::uint64_t, k_GpuRingFrames> m_Serials{};
        std::size_t m_Next{ 0 };
        std::uint64_t m_Serial{ 0 };
        std::uint32_t m_Dropped{ 0 };
    };

    // GPU time of the emission of the recipe and of the whole frame, with D3D11 timestamp queries (TEMPORAL IN.1, D427). By frame: a disjoint query and a
    // timestamp at each Present (the start and the end of the frame, so the frame is the distance between two Presents) and a pair of timestamps around each
    // emission of the recipe. A ring of k_GpuRingFrames frames waits for the answers: GetData never flushes and never waits, a frame with no answer when its slot
    // is needed again is discarded and counted, and so is a disjoint one.
    // note: Render thread only (the one of Present), immediate context. The queries are made and used there, with the methods of the context that nobody hooks.
    // Release must run before the device goes. The GPU overlaps work, so the times are approximate, and a frame limited by vsync includes the idle time.
    class GpuTimer
    {
    private:
        template <typename T>
        using ComPtr = Microsoft::WRL::ComPtr<T>;

        using GpuTimingStatus = Engine::Render::DrawCapture::Type::GpuTimingStatus;

    public:
        GpuTimer() = default;
        ~GpuTimer() = default;

        GpuTimer(const GpuTimer&) = delete;
        auto operator=(const GpuTimer&) -> GpuTimer& = delete;

        // The frame boundary, at each Present: closes the open frame, takes the answers that arrived and, when wanted, opens the next frame. Costs nothing when
        // nothing is wanted and nothing is waiting.
        // param isWanted: Whether the emission runs, so the next frame is timed.
        auto OnFrameBoundary(ID3D11Device* device, ID3D11DeviceContext* context, bool isWanted) -> void;

        // The timestamp before and after one emission of the recipe. Without an open frame (or past k_GpuMaxEmissions in a frame) they do nothing.
        auto BeginEmission(ID3D11DeviceContext* context) -> void;
        auto EndEmission(ID3D11DeviceContext* context) -> void;

        // Lets go of the queries and forgets the frames and the window. For a change of context or device, a resize, a map change and the render shutdown.
        auto Release() -> void;

        // return: What the panel shows. ghosts is the number of ghosts per frame, for the milliseconds per ghost.
        auto GetStatus(float ghosts) const -> GpuTimingStatus;

    private:
        // The queries of one frame of the ring.
        struct Slot
        {
            ComPtr<ID3D11Query> Disjoint{};
            ComPtr<ID3D11Query> Begin{};
            ComPtr<ID3D11Query> End{};
            std::array<ComPtr<ID3D11Query>, 2 * k_GpuMaxEmissions> Emissions{};
            std::uint32_t EmissionCount{ 0 };
        };

        static constexpr std::size_t k_NoSlot{ (std::numeric_limits<std::size_t>::max)() };

        std::array<Slot, k_GpuRingFrames> m_Slots{};
        GpuRing m_Ring{};
        GpuTimingWindow m_Window{};
        bool m_IsCreated{ false };
        bool m_IsUnavailable{ false };
        std::size_t m_Open{ k_NoSlot };
        bool m_IsInEmission{ false };
        std::uint32_t m_IdleFrames{ 0 };

        // return: Whether the queries exist (they are made once, at the first frame that is wanted).
        auto Create(ID3D11Device* device) -> bool;

        // Takes the answers of the frames that wait for one.
        auto Collect(ID3D11DeviceContext* context) -> void;
    };
}
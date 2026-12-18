module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:GhostGpuMeter;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostGpuSlot;

    using Engine::Render::DrawCapture::Type::k_GhostGpuRingFrames;
}

export namespace Engine::Render::DrawCapture::System
{
    // What the GPU does for the ghosts (GR0 R0, D440), with D3D11 queries: per frame a disjoint query and a timestamp at each frame start of the engine (the
    // frame is the distance between two starts), and around each draw of the ghosts in a pass a pair of timestamps and a pipeline statistics query (vertices,
    // triangles, shader runs). A ring of k_GhostGpuRingFrames frames waits for the answers: GetData never flushes and never waits, a frame still unanswered when
    // its slot is needed again is discarded and counted, and so is a disjoint one. The answered frames are added up until TakeTimings.
    // note: Render thread only, immediate context of the game. The queries are made the first time a frame is wanted, and let go by Release (device change,
    // Stop). Nothing is created or called while nothing is wanted and nothing waits.
    class GhostGpuMeter
    {
    private:
        using GhostGpuTimings = Engine::Render::DrawCapture::Type::GhostGpuTimings;
        using InjectionPass = Engine::Render::DrawCapture::Type::InjectionPass;

    public:
        GhostGpuMeter() = default;
        ~GhostGpuMeter() = default;

        GhostGpuMeter(const GhostGpuMeter&) = delete;
        auto operator=(const GhostGpuMeter&) -> GhostGpuMeter& = delete;

        // The frame boundary, at the start of each frame of the engine: closes the open frame, takes the answers that arrived and, when wanted, opens the next.
        // A device other than the one of the queries lets them go first.
        // param isWanted: Whether the next frame is measured.
        auto OnFrame(ID3D11Device* device, ID3D11DeviceContext* context, bool isWanted) -> void;

        // The queries before and after one draw of the ghosts in a pass. Without an open frame, past k_GhostGpuMaxSpans in a frame or nested, they do nothing.
        auto BeginPass(ID3D11DeviceContext* context, InjectionPass pass) -> void;
        auto EndPass(ID3D11DeviceContext* context) -> void;

        // GR9b D: the timestamps around the dispatches of the culling of the parts, once per frame (the next ones of the same frame do nothing). They only use the
        // timestamp queries, so they may be inside an open pass (the time is then also in the pass).
        // param isTested: Whether the timestamp of GetCullTestedStamp was ended (the culling ran).
        auto BeginCull(ID3D11DeviceContext* context) -> void;
        auto EndCull(ID3D11DeviceContext* context, bool isTested) -> void;

        // return: The timestamp to end between the dispatch of the test and the one of the numbering, inside BeginCull and EndCull, null outside of them.
        auto GetCullTestedStamp() const -> ID3D11Query*;

        // GR9b F: the timestamps of the preparation of the instanced ghosts on the GPU, once per frame each and in this order: before the copy of the palettes, after it,
        // and after the rows (the culling, when it runs, is between the second and the third). Each one does nothing without an open frame or once it was ended.
        auto MarkPrepareBegin(ID3D11DeviceContext* context) -> void;
        auto MarkPaletteCopied(ID3D11DeviceContext* context) -> void;
        auto MarkRowsBuilt(ID3D11DeviceContext* context) -> void;

        // GR9b G: the timestamp after the build of the palettes from the nodes, between the copy and the rows (only in a frame that builds them).
        auto MarkSkinned(ID3D11DeviceContext* context) -> void;

        // return: The frames answered since the last call averaged per frame, and the frames discarded. Forgets them.
        auto TakeTimings() -> GhostGpuTimings;

        // Lets go of the queries and forgets the frames.
        auto Release() -> void;

        // return: The index of the pass in GhostGpuTimings::Passes (the value of the pass).
        static auto ToPassIndex(InjectionPass pass) -> std::size_t;

        // return: The milliseconds between two timestamps of a clock of the frequency, 0 when the frequency is 0 or the end is before the start.
        static auto ToMilliseconds(std::uint64_t begin, std::uint64_t end, std::uint64_t frequency) -> float;

        // return: The sums of the used frames divided by their count (the counts of frames stay), all zero with no frame used.
        static auto AverageTimings(const GhostGpuTimings& sum) -> GhostGpuTimings;

    private:
        static constexpr std::size_t k_NoSlot{ (std::numeric_limits<std::size_t>::max)() };

        std::array<GhostGpuSlot, k_GhostGpuRingFrames> m_Slots{};
        // The device the queries were made on (identity only, never called through).
        ID3D11Device* m_Device{ nullptr };
        bool m_IsCreated{ false };
        bool m_IsUnavailable{ false };
        std::size_t m_Open{ k_NoSlot };
        std::size_t m_Next{ 0 };
        bool m_IsInPass{ false };
        bool m_IsInCull{ false };
        GhostGpuTimings m_Sum{};

        // return: Whether the queries exist (made now if needed). A failure leaves the meter unavailable until Release.
        auto Create(ID3D11Device* device) -> bool;

        // Takes the answers of the pending frames, the oldest first, and stops at the first one not answered yet.
        auto Collect(ID3D11DeviceContext* context) -> void;
    };
}
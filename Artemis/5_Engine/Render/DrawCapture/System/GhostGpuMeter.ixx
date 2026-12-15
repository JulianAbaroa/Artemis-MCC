module;

#include <d3d11.h>

export module Engine.Render.DrawCapture.System:GhostGpuMeter;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostGpuSlot;
    using Engine::Render::DrawCapture::Type::LodSampleSlot;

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
        using GhostSampleKind = Engine::Render::DrawCapture::Type::GhostSampleKind;
        using LodSampleBin = Engine::Render::DrawCapture::Type::LodSampleBin;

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

        // return: The frames answered since the last call averaged per frame, and the frames discarded. Forgets them.
        auto TakeTimings() -> GhostGpuTimings;

        // Asks for the sample of the LOD in the next measured frame (nothing while one is already asked or waits for the GPU): the triangles of each object
        // drawn between BeginObject and EndObject in that frame, up to k_LodSampleObjects.
        auto RequestObjectSample() -> void;

        // return: Whether the open frame samples the objects.
        auto IsSamplingObjects() const -> bool;

        // The query around the draw of one object of the sampled frame. Without a sample, past k_LodSampleObjects or nested, they do nothing.
        // param distance: The distance of the object to the camera of the game, wu.
        auto BeginObject(ID3D11DeviceContext* context) -> void;
        auto EndObject(ID3D11DeviceContext* context, GhostSampleKind kind, float distance) -> void;

        // return: The objects sampled since the last call, by kind and number of triangles (the most first in each kind). Forgets them.
        auto TakeObjectSamples() -> std::vector<LodSampleBin>;

        // Adds one object to the bins: to the one of its kind and triangles (its count and its distances), or as a new one while there are fewer than
        // k_LodSampleBins.
        // return: Whether it was kept.
        static auto AddLodSample(std::vector<LodSampleBin>& bins, GhostSampleKind kind, std::uint64_t triangles, float distance) -> bool;

        // Lets go of the queries and forgets the frames.
        auto Release() -> void;

        // return: The index of the pass in GhostGpuTimings::Passes (the bit of the pass).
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
        GhostGpuTimings m_Sum{};
        LodSampleSlot m_Sample{};
        bool m_IsInObject{ false };
        std::vector<LodSampleBin> m_SampleBins{};

        // Takes the answers of the sampled frame when all of them arrived.
        auto CollectSample(ID3D11DeviceContext* context) -> void;


        // return: Whether the queries exist (made now if needed). A failure leaves the meter unavailable until Release.
        auto Create(ID3D11Device* device) -> bool;

        // Takes the answers of the pending frames, the oldest first, and stops at the first one not answered yet.
        auto Collect(ID3D11DeviceContext* context) -> void;
    };
}
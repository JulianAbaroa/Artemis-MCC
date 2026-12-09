export module Engine.Render.DrawCapture.State:Clone;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
    using Engine::Render::DrawCapture::Type::PaletteSource;
    using Engine::Render::DrawCapture::Type::TargetReadPoint;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the clone shares between the panel, the draw hooks and the render thread (TEMPORAL RE-G2b, D423): the request (on, number of clones, offset
    // between them) and the status the panel shows.
    // note: The request is atomics, read by the draw hooks without a lock. The status has a mutex. Nothing here is saved in the settings.
    class DrawCloneStore
    {
    public:
        DrawCloneStore() = default;
        ~DrawCloneStore() = default;

        DrawCloneStore(const DrawCloneStore&) = delete;
        auto operator=(const DrawCloneStore&) -> DrawCloneStore& = delete;

        // Turns the clone on or off. The render thread turns it off by itself (map change, stop, source gone, failure).
        auto SetEnabled(bool isEnabled) -> void;
        auto IsEnabled() const -> bool;

        // Clones of each draw, kept between 1 and k_MaxClones.
        auto SetCount(std::uint32_t count) -> void;
        auto GetCount() const -> std::uint32_t;

        // Offset between a clone and the next, in world units: clone i is moved by i times it.
        auto SetOffset(const Vec3& offset) -> void;
        auto GetOffset() const -> Vec3;

        // RE-G2c (D424): whether a palette written near the target is the target's only when its entries match the skins of a palette list of its model (on by
        // default), or as in RE-G2b by its position alone.
        auto SetMatchByContent(bool isMatching) -> void;
        auto IsMatchByContent() const -> bool;

        // RE-G2c: where the clone takes the palette it writes: the engine's (default) or the skins of the mirror of the target.
        auto SetPaletteSource(PaletteSource source) -> void;
        auto GetPaletteSource() const -> PaletteSource;

        // RE-G2c.3: where the clone reads the set of the target: at the Present of the frame before, or late, at the first palette write of the frame (default).
        auto SetReadPoint(TargetReadPoint point) -> void;
        auto GetReadPoint() const -> TargetReadPoint;

        // RE-G2c: asks for the dump of one frame of palette writes. The render thread takes the request at its next Present.
        auto RequestDump() -> void;
        auto TakeDumpRequest() -> bool;

        auto PublishStatus(const DrawCloneStatus& status) -> void;
        auto GetStatus() const -> DrawCloneStatus;

    private:
        std::atomic<bool> m_IsEnabled{ false };
        std::atomic<std::uint32_t> m_Count{ 1 };
        std::atomic<float> m_OffsetX{ 1.0f };
        std::atomic<float> m_OffsetY{ 0.0f };
        std::atomic<float> m_OffsetZ{ 0.0f };
        std::atomic<bool> m_IsMatchByContent{ true };
        std::atomic<PaletteSource> m_PaletteSource{ PaletteSource::Engine };
        std::atomic<TargetReadPoint> m_ReadPoint{ TargetReadPoint::FirstWrite };
        std::atomic<bool> m_IsDumpRequested{ false };

        mutable std::mutex m_Mutex{};
        DrawCloneStatus m_Status{};
    };
}
export module Engine.Render.DrawCapture.State:Clone;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::DrawCloneStatus;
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

        auto PublishStatus(const DrawCloneStatus& status) -> void;
        auto GetStatus() const -> DrawCloneStatus;

    private:
        std::atomic<bool> m_IsEnabled{ false };
        std::atomic<std::uint32_t> m_Count{ 1 };
        std::atomic<float> m_OffsetX{ 1.0f };
        std::atomic<float> m_OffsetY{ 0.0f };
        std::atomic<float> m_OffsetZ{ 0.0f };

        mutable std::mutex m_Mutex{};
        DrawCloneStatus m_Status{};
    };
}
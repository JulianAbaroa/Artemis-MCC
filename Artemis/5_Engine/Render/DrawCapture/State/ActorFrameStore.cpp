module Engine.Render.DrawCapture.State;
import :Actor;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ActorFrame;
    using Engine::Render::DrawCapture::Type::ActorStatus;

    using Engine::Render::DrawCapture::Type::k_MaxGhosts;
}

namespace Engine::Render::DrawCapture::State
{
    auto ActorFrameStore::Publish(ActorFrame frame) -> void
    {
        if (frame.Actors.size() > k_MaxGhosts) frame.Actors.resize(k_MaxGhosts);

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        frame.Version = m_NextVersion++;
        const bool isPopulated{ !frame.Actors.empty() || !frame.Props.empty() };
        m_IsPopulated.store(isPopulated);
        if (!isPopulated)
        {
            m_Status = ActorStatus{};
            m_IsSkeletonLogRequested.store(false);
        }
        m_Frame = std::make_shared<const ActorFrame>(std::move(frame));
    }

    auto ActorFrameStore::ShareIfNewer(std::uint64_t seen) const -> std::shared_ptr<const ActorFrame>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!m_Frame || m_Frame->Version == seen) return nullptr;

        return m_Frame;
    }

    auto ActorFrameStore::HasActors() const -> bool
    {
        return m_IsPopulated.load();
    }

    auto ActorFrameStore::RequestSkeletonLog() -> void
    {
        m_IsSkeletonLogRequested.store(true);
    }

    auto ActorFrameStore::TakeSkeletonLogRequest() -> bool
    {
        return m_IsSkeletonLogRequested.exchange(false);
    }

    auto ActorFrameStore::SetStatus(ActorStatus status) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Status = std::move(status);
    }

    auto ActorFrameStore::GetStatus() const -> ActorStatus
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Status;
    }
}
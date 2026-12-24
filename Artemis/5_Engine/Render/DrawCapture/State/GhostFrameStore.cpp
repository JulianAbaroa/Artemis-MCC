module Engine.Render.DrawCapture.State;
import :Ghost;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::GhostFrame;

    using Engine::Render::DrawCapture::Type::k_MaxGhosts;

    // The most spares kept. A frame is held by the store, by the reader and by the objects it drew, one is filled and two wait to be shown (the theater makes them
    // ahead): when those are let go together, four spares keep their memory.
    constexpr std::size_t k_MaxSpares{ 4 };
}

namespace Engine::Render::DrawCapture::State
{
    auto GhostFrameStore::TakeSpare() -> GhostFrame
    {
        const std::lock_guard<std::mutex> lock{ m_Spares->Mutex };
        if (m_Spares->Frames.empty()) return GhostFrame{};

        GhostFrame spare{ std::move(m_Spares->Frames.back()) };
        m_Spares->Frames.pop_back();
        return spare;
    }

    auto GhostFrameStore::Publish(GhostFrame frame) -> void
    {
        if (frame.Ghosts.size() > k_MaxGhosts) frame.Ghosts.resize(k_MaxGhosts);

        std::shared_ptr<const GhostFrame> old{};
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            frame.Version = m_NextVersion++;
            old = std::exchange(m_Frame, this->Share(std::move(frame)));
        }

        // The old frame is let go out of the lock: when nobody else holds it, it goes back to the spares here.
        old.reset();
    }

    auto GhostFrameStore::ShareIfNewer(std::uint64_t seen) const -> std::shared_ptr<const GhostFrame>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!m_Frame || m_Frame->Version == seen) return nullptr;

        return m_Frame;
    }

    auto GhostFrameStore::CopyIfNewer(std::uint64_t seen, GhostFrame& output) const -> bool
    {
        const std::shared_ptr<const GhostFrame> frame{ this->ShareIfNewer(seen) };
        if (!frame) return false;

        output = *frame;
        return true;
    }

    auto GhostFrameStore::Clear() -> void
    {
        std::shared_ptr<const GhostFrame> old{};
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            old = std::exchange(m_Frame, this->Share(GhostFrame{ .Version = m_NextVersion++ }));
        }

        old.reset();
    }

    auto GhostFrameStore::SetTheaterLoaded(bool isTheaterLoaded) -> void
    {
        m_IsTheaterLoaded.store(isTheaterLoaded);
    }

    auto GhostFrameStore::IsTheaterLoaded() const -> bool
    {
        return m_IsTheaterLoaded.load();
    }

    auto GhostFrameStore::CountSpares() const -> std::size_t
    {
        const std::lock_guard<std::mutex> lock{ m_Spares->Mutex };
        return m_Spares->Frames.size();
    }

    auto GhostFrameStore::Share(GhostFrame frame) -> std::shared_ptr<const GhostFrame>
    {
        // The last holder gives the frame back to the spares (its vectors keep their memory), or frees it when there are enough.
        auto giveBack{ [spares = m_Spares](GhostFrame* given) -> void
        {
            std::unique_ptr<GhostFrame> owned{ given };
            {
                const std::lock_guard<std::mutex> lock{ spares->Mutex };
                if (spares->Frames.size() < k_MaxSpares)
                {
                    spares->Frames.push_back(std::move(*owned));
                    return;
                }
            }
        } };

        return std::shared_ptr<GhostFrame>{ new GhostFrame{ std::move(frame) }, std::move(giveBack) };
    }
}
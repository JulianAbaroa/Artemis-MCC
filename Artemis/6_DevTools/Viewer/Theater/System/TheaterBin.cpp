module DevTools.Viewer.Theater.System;
import :Bin;
import :Pool;

import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.System;
import std;

namespace DevTools::Viewer::Theater::System
{
    TheaterBin::TheaterBin() : m_Thread([this](std::stop_token stop) { this->Empty(stop); }) {}

    auto TheaterBin::Hold(const std::shared_ptr<TheaterBin>& bin, PoseBlock&& poses) -> std::shared_ptr<const PoseBlock>
    {
        std::unique_ptr<Held> held{ std::make_unique<Held>() };
        held->Poses = std::move(poses);
        held->Bytes = Blam::Runtime::Theater::System::BlockBytes(held->Poses);
        bin->m_Bytes.fetch_add(held->Bytes, std::memory_order_relaxed);

        // When the count of the shares cannot be made, the block goes to the bin all the same.
        const std::shared_ptr<Held> shared{ held.release(), [bin](Held* last) { bin->Drop(last); } };
        return std::shared_ptr<const PoseBlock>{ shared, &shared->Poses };
    }

    auto TheaterBin::Bytes() const -> std::uint64_t
    {
        return m_Bytes.load(std::memory_order_relaxed);
    }

    auto TheaterBin::WaitForRoom(std::stop_token stop, std::uint64_t bytes, std::uint64_t budget) -> void
    {
        if (budget == 0 || this->Bytes() + bytes <= budget) return;

        std::unique_lock<std::mutex> lock{ m_Mutex };
        m_Freed.wait(lock, stop, [&]() { return m_Waiting == 0 || this->Bytes() + bytes <= budget; });
    }

    auto TheaterBin::Drop(Held* held) noexcept -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            held->Next = m_First;
            m_First = held;
            ++m_Waiting;
        }
        m_Wake.notify_one();
    }

    auto TheaterBin::Empty(std::stop_token stop) -> void
    {
        PrepareThread(false);
        while (true)
        {
            Held* next{ nullptr };
            {
                std::unique_lock<std::mutex> lock{ m_Mutex };
                m_Wake.wait(lock, stop, [this]() { return m_First != nullptr; });
                if (m_First == nullptr) return;

                next = std::exchange(m_First, nullptr);
            }

            while (next != nullptr)
            {
                const std::unique_ptr<Held> held{ std::exchange(next, next->Next) };
                const std::uint64_t bytes{ held->Bytes };
                held->Poses = PoseBlock{};
                m_Bytes.fetch_sub(bytes, std::memory_order_relaxed);
                {
                    const std::lock_guard<std::mutex> lock{ m_Mutex };
                    --m_Waiting;
                }
                m_Freed.notify_all();
            }
        }
    }
}
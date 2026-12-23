module DevTools.Viewer.Theater.System;
import :Bin;
import :Pool;

import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.System;
import std;

namespace DevTools::Viewer::Theater::System
{
    TheaterBin::TheaterBin() : m_Thread([state = m_State](std::stop_token stop) { Empty(*state, stop); }) {}

    auto TheaterBin::Hold(PoseBlock&& poses) -> std::shared_ptr<const PoseBlock>
    {
        std::unique_ptr<Held> held{ std::make_unique<Held>() };
        held->Poses = std::move(poses);
        held->Bytes = Blam::Runtime::Theater::System::BlockBytes(held->Poses);
        m_State->Bytes.fetch_add(held->Bytes, std::memory_order_relaxed);

        // When the count of the shares cannot be made, the block goes to the bin all the same.
        const std::shared_ptr<Held> shared{ held.release(), [state = m_State](Held* last) { Drop(*state, last); } };
        return std::shared_ptr<const PoseBlock>{ shared, &shared->Poses };
    }

    auto TheaterBin::Leave(std::vector<std::shared_ptr<const void>> shares) -> void
    {
        if (shares.empty()) return;

        {
            const std::lock_guard<std::mutex> lock{ m_State->Mutex };
            const std::size_t count{ shares.size() };
            if (m_State->Shares.empty()) m_State->Shares.swap(shares);
            else m_State->Shares.insert(m_State->Shares.end(), std::make_move_iterator(shares.begin()), std::make_move_iterator(shares.end()));
            m_State->Waiting += count;
        }
        m_State->Wake.notify_one();
    }

    auto TheaterBin::Bytes() const -> std::uint64_t
    {
        return m_State->Bytes.load(std::memory_order_relaxed);
    }

    auto TheaterBin::WaitForRoom(std::stop_token stop, std::uint64_t bytes, std::uint64_t budget) -> void
    {
        if (budget == 0 || this->Bytes() + bytes <= budget) return;

        std::unique_lock<std::mutex> lock{ m_State->Mutex };
        m_State->Freed.wait(lock, stop, [&]() { return m_State->Waiting == 0 || this->Bytes() + bytes <= budget; });
    }

    auto TheaterBin::Drop(State& state, Held* held) noexcept -> void
    {
        bool isOpen{ false };
        {
            const std::lock_guard<std::mutex> lock{ state.Mutex };
            isOpen = state.IsOpen;
            if (isOpen)
            {
                held->Next = state.First;
                state.First = held;
                ++state.Waiting;
            }
        }

        if (isOpen) state.Wake.notify_one();
        else Free(state, held);
    }

    auto TheaterBin::Free(State& state, Held* held) -> void
    {
        const std::uint64_t bytes{ held->Bytes };
        delete held;
        state.Bytes.fetch_sub(bytes, std::memory_order_relaxed);
    }

    auto TheaterBin::Empty(State& state, std::stop_token stop) -> void
    {
        PrepareThread(false);
        const auto count{ [&state](std::size_t freed)
            {
                {
                    const std::lock_guard<std::mutex> lock{ state.Mutex };
                    state.Waiting -= freed;
                }
                state.Freed.notify_all();
            } };
        while (true)
        {
            Held* next{ nullptr };
            std::vector<std::shared_ptr<const void>> shares{};
            {
                std::unique_lock<std::mutex> lock{ state.Mutex };
                state.Wake.wait(lock, stop, [&state]() { return state.First != nullptr || !state.Shares.empty(); });
                if (state.First == nullptr && state.Shares.empty())
                {
                    state.IsOpen = false;
                    return;
                }

                next = std::exchange(state.First, nullptr);
                shares.swap(state.Shares);
            }

            while (next != nullptr)
            {
                Free(state, std::exchange(next, next->Next));
                count(1);
            }

            // A block whose last share goes here comes back to the list, before these stop counting as waiting.
            const std::size_t left{ shares.size() };
            shares.clear();
            if (left != 0) count(left);
        }
    }
}
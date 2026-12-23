module DevTools.Viewer.Theater.System;
import :Bin;
import :Pool;

import Blam.Layout.Pose.Type;
import Blam.Runtime.Theater.System;
import DevTools.Viewer.Theater.Type;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PoseBlock;
    using DevTools::Viewer::Theater::System::PrepareThread;
    using DevTools::Viewer::Theater::Type::BinState;
    using DevTools::Viewer::Theater::Type::HeldPoses;

    // Frees a block and takes its bytes from the count.
    auto Free(BinState& state, HeldPoses* held) -> void
    {
        const std::uint64_t bytes{ held->Bytes };
        delete held;
        state.Bytes.fetch_sub(bytes, std::memory_order_relaxed);
    }

    // Takes from what waits, and wakes up who waits for room.
    auto Count(BinState& state, std::size_t freed) -> void
    {
        {
            const std::lock_guard<std::mutex> lock{ state.Mutex };
            state.Waiting -= freed;
        }
        state.Freed.notify_all();
    }

    // Leaves a block to be freed. It never fails.
    auto Drop(BinState& state, HeldPoses* held) noexcept -> void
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

    // The loop of the thread: frees what is left in the bin. Asked to stop, it frees what waits first.
    auto Empty(BinState& state, std::stop_token stop) -> void
    {
        PrepareThread(false);
        while (true)
        {
            HeldPoses* next{ nullptr };
            std::vector<std::shared_ptr<const void>> shares{};
            std::uint64_t shareBytes{ 0 };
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
                shareBytes = std::exchange(state.ShareBytes, 0);
            }

            while (next != nullptr)
            {
                Free(state, std::exchange(next, next->Next));
                Count(state, 1);
            }

            // A block whose last share goes here comes back to the list, before these stop counting as waiting.
            const std::size_t left{ shares.size() };
            shares.clear();
            state.Bytes.fetch_sub(shareBytes, std::memory_order_relaxed);
            if (left != 0) Count(state, left);
        }
    }
}

namespace DevTools::Viewer::Theater::System
{
    auto TheaterBin::Start() -> void
    {
        if (m_Thread.joinable()) return;

        m_Thread = std::jthread{ [state = m_State](std::stop_token stop) { Empty(*state, stop); } };
        const std::lock_guard<std::mutex> lock{ m_State->Mutex };
        m_State->IsOpen = true;
    }

    auto TheaterBin::Hold(PoseBlock&& poses) -> std::shared_ptr<const PoseBlock>
    {
        std::unique_ptr<HeldPoses> held{ std::make_unique<HeldPoses>() };
        held->Poses = std::move(poses);
        held->Bytes = Blam::Runtime::Theater::System::BlockBytes(held->Poses);
        m_State->Bytes.fetch_add(held->Bytes, std::memory_order_relaxed);

        // When the count of the shares cannot be made, the block goes to the bin all the same.
        const std::shared_ptr<HeldPoses> shared{ held.release(), [state = m_State](HeldPoses* last) { Drop(*state, last); } };
        return std::shared_ptr<const PoseBlock>{ shared, &shared->Poses };
    }

    auto TheaterBin::Leave(std::vector<std::shared_ptr<const void>> shares, std::uint64_t bytes) -> void
    {
        if (shares.empty()) return;

        {
            const std::lock_guard<std::mutex> lock{ m_State->Mutex };
            // They go with the list, at the end of the call.
            if (!m_State->IsOpen) return;

            const std::size_t count{ shares.size() };
            if (m_State->Shares.empty()) m_State->Shares.swap(shares);
            else m_State->Shares.insert(m_State->Shares.end(), std::make_move_iterator(shares.begin()), std::make_move_iterator(shares.end()));
            m_State->Waiting += count;
            m_State->ShareBytes += bytes;
            m_State->Bytes.fetch_add(bytes, std::memory_order_relaxed);
        }
        m_State->Wake.notify_one();
    }

    auto TheaterBin::Expect() -> std::shared_ptr<const void>
    {
        {
            const std::lock_guard<std::mutex> lock{ m_State->Mutex };
            ++m_State->Waiting;
        }
        // When the count of the shares cannot be made, the function is called all the same.
        return std::shared_ptr<const void>{ static_cast<const void*>(nullptr), [state = m_State](const void*) { Count(*state, 1); } };
    }

    auto TheaterBin::IsBusy() const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_State->Mutex };
        return m_State->Waiting != 0;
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
}
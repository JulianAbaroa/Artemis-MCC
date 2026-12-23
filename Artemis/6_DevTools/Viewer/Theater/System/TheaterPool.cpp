module;

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

module DevTools.Viewer.Theater.System;
import :Pool;

import std;

namespace
{
    // With fewer processors than these the threads of the theater, which may work without a rest with many ghosts, would take the game too many of them.
    constexpr unsigned k_ProcessorsForUrgent{ 12 };
}

namespace DevTools::Viewer::Theater::System
{
    auto PrepareThread(bool isUrgent) -> void
    {
        THREAD_POWER_THROTTLING_STATE state{ .Version = THREAD_POWER_THROTTLING_CURRENT_VERSION, .ControlMask = THREAD_POWER_THROTTLING_EXECUTION_SPEED };
        SetThreadInformation(GetCurrentThread(), ThreadPowerThrottling, &state, sizeof(state));
        if (isUrgent && std::thread::hardware_concurrency() >= k_ProcessorsForUrgent) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_ABOVE_NORMAL);
    }

    auto TheaterPool::Run(std::size_t count, std::size_t chunk, const std::function<void(std::size_t first, std::size_t last)>& work) -> void
    {
        if (count == 0) return;

        chunk = (std::max)(chunk, std::size_t{ 1 });
        if (count > chunk && m_Threads > 1)
        {
            try
            {
                m_Helpers.reserve(m_Threads - 1);
                while (m_Helpers.size() < m_Threads - 1) m_Helpers.emplace_back([this](std::stop_token stop) { this->Help(stop); });
            }
            catch (const std::system_error&)
            {
                // A helper cannot start: the pool goes on with the ones there are.
                m_Threads = m_Helpers.size() + 1;
            }
        }

        // One part, or one thread: the caller does it all, and an exception reaches it as it is.
        if (count <= chunk || m_Threads <= 1)
        {
            for (std::size_t first{ 0 }; first < count; first += (std::min)(chunk, count - first))
            {
                work(first, first + (std::min)(chunk, count - first));
            }
            return;
        }

        {
            const std::lock_guard<std::mutex> lock{ m_Mutex };
            m_Work = &work;
            m_Count = count;
            m_Chunk = chunk;
            m_Error = nullptr;
            m_Next.store(0, std::memory_order_relaxed);
            m_IsBroken.store(false, std::memory_order_relaxed);
            ++m_Job;
            m_IsOpen = true;
        }
        m_Wake.notify_all();

        this->Share(work, count, chunk);

        std::exception_ptr error{};
        {
            // Closed before the wait: a helper that wakes late does not enter, so it never touches a work that is gone.
            std::unique_lock<std::mutex> lock{ m_Mutex };
            m_IsOpen = false;
            m_Done.wait(lock, [this]() { return m_Inside == 0; });
            m_Work = nullptr;
            error = std::exchange(m_Error, nullptr);
        }

        if (error) std::rethrow_exception(error);
    }

    auto TheaterPool::Help(std::stop_token stop) -> void
    {
        PrepareThread(true);
        std::uint64_t done{ 0 };
        std::unique_lock<std::mutex> lock{ m_Mutex };
        while (m_Wake.wait(lock, stop, [this, &done]() { return m_IsOpen && m_Job != done; }))
        {
            done = m_Job;
            ++m_Inside;
            const auto* work{ m_Work };
            const std::size_t count{ m_Count };
            const std::size_t chunk{ m_Chunk };

            lock.unlock();
            this->Share(*work, count, chunk);
            lock.lock();

            if (--m_Inside == 0) m_Done.notify_one();
        }
    }

    auto TheaterPool::Share(const std::function<void(std::size_t first, std::size_t last)>& work, std::size_t count, std::size_t chunk) -> void
    {
        const std::size_t parts{ (count / chunk) + (count % chunk != 0 ? 1 : 0) };
        while (!m_IsBroken.load(std::memory_order_relaxed))
        {
            const std::size_t part{ m_Next.fetch_add(1, std::memory_order_relaxed) };
            if (part >= parts) return;

            const std::size_t first{ part * chunk };
            try
            {
                work(first, first + (std::min)(chunk, count - first));
            }
            catch (...)
            {
                const std::lock_guard<std::mutex> lock{ m_Mutex };
                if (!m_Error) m_Error = std::current_exception();
                m_IsBroken.store(true, std::memory_order_relaxed);
            }
        }
    }
}
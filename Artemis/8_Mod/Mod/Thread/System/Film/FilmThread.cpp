module Mod.Thread.System;
import :Film;

import std;

namespace
{
    using std::chrono::milliseconds;

    // Time between two looks at the request.
    constexpr milliseconds k_LookInterval{ 200 };
}

namespace Mod::Thread::System
{
    auto FilmThread::Run() -> void
    {
        auto& lifecycle{ m_Base.m_LifecycleStore };

        m_Service.m_Log.Message("[FilmThread] INFO: Started.");

        std::unique_lock<std::mutex> lock{ lifecycle.GetShutdownMutex() };

        while (lifecycle.IsRunning())
        {
            lock.unlock();

            // A failure of the disk must not take the game down.
            try
            {
                m_Match.m_FilmQueueService.Update(std::chrono::steady_clock::now());
            }
            catch (const std::exception& exception)
            {
                m_Service.m_Log.Message("[FilmThread] ERROR: Failed to serve a film ({}).", exception.what());
            }

            lock.lock();
            lifecycle.GetShutdownCV().wait_for(lock, k_LookInterval, [&] {
                return !lifecycle.IsRunning();
            });
        }

        lock.unlock();
        m_Service.m_Log.Message("[FilmThread] INFO: Stopped.");
    }
}
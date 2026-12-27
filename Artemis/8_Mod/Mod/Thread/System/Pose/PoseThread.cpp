module;

#include <windows.h>

module Mod.Thread.System;
import :Pose;

import Mod.Pose.Type;
import std;

namespace
{
    using Mod::Pose::Type::k_BytesPerGB;
    using std::chrono::milliseconds;

    // Longest wait for a queued sample, so the end of the lifecycle and the settings are seen soon.
    constexpr milliseconds k_PumpTimeout{ 50 };

    // Folder of the files inside the Artemis folder of LOCALAPPDATA.
    constexpr std::string_view k_FolderName{ "Poses" };
}

namespace Mod::Thread::System
{
    auto PoseThread::Run() -> void
    {
        auto& lifecycle{ m_Base.m_LifecycleStore };
        auto& settings{ m_Service.m_SettingsStore };

        m_Service.m_Log.Message("[PoseThread] INFO: Started.");

        const std::string appData{ settings.GetAppDataDirectory() };
        if (appData.empty())
        {
            m_Service.m_Log.Message("[PoseThread] WARNING: There is no AppData folder, the poses are not recorded.");
        }
        else
        {
            m_Recorder.Configure(Mod::Pose::Type::PoseRecorderOptions{ .Directory = std::filesystem::path{ appData } / k_FolderName,
                .Pid = static_cast<std::uint32_t>(::GetCurrentProcessId()),
                .OnFilmFile = [&store = m_Match.m_FilmQueueStore](const std::filesystem::path& file) { store.SetPoses(file); } });
        }

        while (lifecycle.IsRunning())
        {
            m_Recorder.SetKeepBytes(static_cast<std::uint64_t>(settings.GetPoseKeepGB()) * k_BytesPerGB);
            m_Recorder.Pump(k_PumpTimeout);
        }

        m_Recorder.Stop();
        while (m_Recorder.Pump(milliseconds{ 0 })) {}
        m_Recorder.Finish();

        m_Service.m_Log.Message("[PoseThread] INFO: Stopped.");
    }
}
module;

#include <windows.h>

module Mod.Thread.System;
import :Match;

import Mod.Match.Type;
import std;

namespace
{
    using std::chrono::milliseconds;
    using std::chrono::steady_clock;

    // Longest wait for a queued item, so the end of the lifecycle is seen soon.
    constexpr milliseconds k_ItemTimeout{ 50 };

    // Longest wait for the AI thread to end the recording in progress when the lifecycle stops.
    constexpr milliseconds k_EndTimeout{ 1000 };

    // Folder of the files inside the Artemis folder of LOCALAPPDATA.
    constexpr std::string_view k_MatchesFolderName{ "Matches" };
}

namespace Mod::Thread::System
{
    auto MatchThread::Run() -> void
    {
        auto& logs{ m_Service.m_Log };
        auto& lifecycle{ m_Base.m_LifecycleStore };

        logs.Message("[MatchThread] INFO: Started.");

        const std::string appData{ m_Service.m_SettingsStore.GetAppDataDirectory() };
        if (appData.empty())
        {
            logs.Message("[MatchThread] WARNING: There is no AppData folder, the matches are not recorded.");
        }
        else
        {
            m_Recorder.Configure(Mod::Match::Type::MatchRecorderOptions{ .Directory = std::filesystem::path{ appData } / k_MatchesFolderName,
                .Pid = static_cast<std::uint32_t>(::GetCurrentProcessId()),
                .OnSaved = [&store = m_Match.m_FilmQueueStore](const std::filesystem::path& file, bool isComplete, std::string_view reason) {
                    store.AddSavedMatch({ .File = file, .IsComplete = isComplete, .Reason = std::string{ reason } });
                } });
        }

        while (lifecycle.IsRunning())
        {
            m_Recorder.Pump(k_ItemTimeout);
            this->LookForFilmEnd();
        }

        const steady_clock::time_point deadline{ steady_clock::now() + k_EndTimeout };
        while (m_Recorder.IsRecording() && steady_clock::now() < deadline) m_Recorder.Pump(milliseconds{ 10 });
        while (m_Recorder.Pump(milliseconds{ 0 })) {}
        m_Recorder.Finish();

        logs.Message("[MatchThread] INFO: Stopped.");
    }

    auto MatchThread::LookForFilmEnd() -> void
    {
        if (!m_Recorder.IsFilmStill(steady_clock::now())) return;

        const auto film{ m_Match.m_FilmProbeService.ReadCurrentProgress() };
        if (film && Mod::Match::System::IsFilmAtEnd(film->Frame, film->Read, film->Required, film->Scale)) m_Recorder.MarkFilmEnd();
    }
}
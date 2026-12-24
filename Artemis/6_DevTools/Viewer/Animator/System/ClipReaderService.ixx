export module DevTools.Viewer.Animator.System:ClipReader;
import :ClipFolder;

import Common.Log.System;
import Services.Settings.State;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // Reads the clips of the Animator (AN.2b) on its own thread and gives them to ClipPlayerService, again whenever a file changes, so a clip is edited with the game
    // open. The thread starts with the first scene on the stage and looks at the folder only while there is one.
    class ClipReaderService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;

    public:
        ClipReaderService(Log& log, const SettingsStore& settingsStore, const AnimatorStore& store, ClipStore& clipStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_Store(store), m_ClipStore(clipStore) {}
        ~ClipReaderService() = default;

        ClipReaderService(const ClipReaderService&) = delete;
        auto operator=(const ClipReaderService&) -> ClipReaderService& = delete;

        // Starts the thread the first time the scene is on the stage. Thread of Present.
        auto OnFrame() noexcept -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        const AnimatorStore& m_Store;
        ClipStore& m_ClipStore;

        // Of the thread.
        ClipFolder m_Folder{};
        std::mutex m_Mutex{};
        std::condition_variable_any m_Wake{};

        // Last, so it ends before what it uses.
        std::jthread m_Reader{};

        auto Run(std::stop_token stop) noexcept -> void;
        auto ReadFolder() -> void;
    };
}
export module DevTools.Viewer.Director.System:PathReader;

import Common.Log.System;
import Services.Settings.State;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import std;

export namespace DevTools::Viewer::Director::System
{
    // The files of the paths on disk (CAM.1), read again when they change.
    // note: One thread. It reads the disk, so never the render thread.
    class PathFolder
    {
    private:
        using PathLibrary = DevTools::Viewer::Director::Type::PathLibrary;

    public:
        PathFolder() = default;
        ~PathFolder() = default;

        // Looks at the names of the folder and reads the wanted files that changed since the last time. A file that is broken, or gone, keeps the last path that
        // could be read, with the problem. One that nobody wants is forgotten. A name or a file that throws is a problem of that file only.
        // return: Everything there is, or nothing when it is the same as the last time.
        auto Read(const std::filesystem::path& folder, const std::set<std::string>& wanted) -> std::optional<PathLibrary>;

    private:
        // What a file was when it was last read.
        struct FileStamp
        {
            std::filesystem::file_time_type Written{};
            std::uintmax_t Bytes{ 0 };
        };

        PathLibrary m_Library{};
        std::map<std::string, FileStamp, std::less<>> m_Stamps{};
        // Whether there is something nobody got yet, also from a pass that did not end.
        bool m_IsChanged{ true };

        // return: Whether the path or its problem changed.
        auto ReadFile(const std::string& name, const std::filesystem::path& file) -> bool;
    };

    // Reads the paths the shots of the open file use (CAM.1) and works out the ways of the subjects of their rails and chases (CAM.4), on a thread of its own that looks
    // every k_PathReadPause while the Viewer is active. A way is worked out again when the scene, the clips or the model of its actor change.
    // note: Of the Animator it only reads the stores.
    // It answers the questions of PathStore at once, so a take always starts with the files as they are then.
    // note: OnFrame is for the thread of Present: it only starts the thread, the first time the Viewer is active.
    class PathService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using PropStore = DevTools::Viewer::Animator::State::PropStore;
        using MoverLibrary = DevTools::Viewer::Director::Type::MoverLibrary;
        using Shot = DevTools::Viewer::Director::Type::Shot;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using PathStore = DevTools::Viewer::Director::State::PathStore;

    public:
        PathService(Log& log, const SettingsStore& settingsStore, const CameraStore& cameraStore, const DirectorStore& directorStore, PathStore& pathStore,
            const AnimatorStore& animatorStore, const ClipStore& clipStore, const PropStore& propStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_CameraStore(cameraStore), m_DirectorStore(directorStore), m_PathStore(pathStore),
            m_AnimatorStore(animatorStore), m_ClipStore(clipStore), m_PropStore(propStore) {}
        ~PathService() = default;

        PathService(const PathService&) = delete;
        auto operator=(const PathService&) -> PathService& = delete;

        auto OnFrame() noexcept -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        const CameraStore& m_CameraStore;
        const DirectorStore& m_DirectorStore;
        PathStore& m_PathStore;
        const AnimatorStore& m_AnimatorStore;
        const ClipStore& m_ClipStore;
        const PropStore& m_PropStore;

        // Of the thread.
        PathFolder m_Folder{};
        std::map<std::string, std::string> m_LoggedProblems{};
        MoverLibrary m_Movers{};
        // What the ways were worked out from: the scene, the clips and the models.
        std::string m_MoverStamp{};
        bool m_IsFaultLogged{ false };

        // Last, so it ends before what it uses.
        std::jthread m_Reader{};

        auto Run(std::stop_token stop) noexcept -> void;
        auto ReadFolder(std::span<const Shot> shots) -> void;
        auto BakeMovers(std::span<const Shot> shots, std::stop_token stop) -> void;
    };
}
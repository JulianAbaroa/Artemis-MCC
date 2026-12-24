module DevTools.Viewer.Animator.System;
import :ClipReader;
import :ClipFolder;
import :PoseSource;

import Animation.Clip.Type;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Animation::Clip::Type::AnimationClip;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;

    using DevTools::Viewer::Animator::Type::k_AnimatorFolder;
    using DevTools::Viewer::Animator::Type::k_ClipReadPause;
}

namespace DevTools::Viewer::Animator::System
{
    auto ClipReaderService::OnFrame() noexcept -> void
    {
        try
        {
            if (!m_Reader.joinable() && m_Store.IsOnStage()) m_Reader = std::jthread{ [this](std::stop_token stop) { this->Run(stop); } };
        }
        catch (...)
        {
            // note: A thread that did not start is tried again in the next frame.
        }
    }

    auto ClipReaderService::Run(std::stop_token stop) noexcept -> void
    {
        while (!stop.stop_requested())
        {
            try
            {
                this->SaveAsked();
                if (m_Store.IsOnStage()) this->ReadFolder();
            }
            catch (...)
            {
                // note: The clips there are stay, and the folder is looked at again after the pause.
            }

            std::unique_lock<std::mutex> lock{ m_Mutex };
            m_Wake.wait_for(lock, stop, k_ClipReadPause, [&stop]() { return stop.stop_requested(); });
        }
    }

    auto ClipReaderService::SaveAsked() -> void
    {
        const std::optional<AnimationClip> pose{ m_EditStore.TakeSaveRequest() };
        if (!pose) return;

        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        const std::string problem{ storage.empty() ? "there is no Artemis folder in LOCALAPPDATA" : SavePose(std::filesystem::path{ storage } / k_AnimatorFolder, *pose) };
        m_EditStore.SetNote(problem.empty() ? std::format("pose '{}' saved", pose->Name) : std::format("not saved, {}", problem));
        if (problem.empty()) m_Log.Message("[ClipReaderService] INFO: The pose '{}' is saved.", pose->Name);
        else m_Log.Message("[ClipReaderService] ERROR: The pose '{}' is not saved: {}.", pose->Name, problem);
    }

    auto ClipReaderService::ReadFolder() -> void
    {
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty()) return;

        std::optional<ClipLibrary> library{ m_Folder.Read(std::filesystem::path{ storage } / k_AnimatorFolder) };
        if (!library) return;

        if (!library->SkeletonProblem.empty()) m_Log.Message("[ClipReaderService] WARNING: The skeleton of the clips: {}.", library->SkeletonProblem);
        for (const ClipFile& file : library->Files)
        {
            if (!file.Problem.empty()) m_Log.Message("[ClipReaderService] WARNING: The clip '{}' is not taken as it is now: {}.", file.Name, file.Problem);
        }
        m_Log.Message("[ClipReaderService] INFO: {} clips read.", library->Files.size());
        m_ClipStore.Publish(std::move(*library));
    }
}
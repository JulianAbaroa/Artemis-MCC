module DevTools.Viewer.Animator.System;
import :ClipReader;
import :ClipFolder;
import :CorrectionFolder;
import :PoseSource;

import Animation.Clip.Type;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Animation::Clip::Type::AnimationClip;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::CorrectionFile;
    using DevTools::Viewer::Animator::Type::CorrectionWriting;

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
                if (m_Store.IsOnStage())
                {
                    this->ReadFolder();
                    this->ReadCorrections();
                }
                this->SaveCorrections(false);
            }
            catch (...)
            {
                // note: The clips there are stay, and the folder is looked at again after the pause.
            }

            std::unique_lock<std::mutex> lock{ m_Mutex };
            m_Wake.wait_for(lock, stop, k_ClipReadPause, [&stop]() { return stop.stop_requested(); });
        }

        try
        {
            this->SaveCorrections(true);
        }
        catch (...)
        {
            // note: The mod is closing, and the file there was stays whole.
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

    auto ClipReaderService::ReadCorrections() -> void
    {
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        const std::shared_ptr<const ClipLibrary> clips{ m_ClipStore.Share() };
        if (storage.empty() || clips->Version == 0) return;

        std::vector<CorrectionFile> files{ m_CorrectionFolder.Read(std::filesystem::path{ storage } / k_AnimatorFolder, clips->Files) };
        if (files.empty() && m_CorrectionStore.Share()->Version != 0) return;

        for (const CorrectionFile& file : files)
        {
            if (!file.Problem.empty()) m_Log.Message("[ClipReaderService] WARNING: The corrections of '{}' are not used: {}.", file.Clip, file.Problem);
            else m_Log.Message("[ClipReaderService] INFO: The clip '{}' has {} corrections.", file.Clip, file.List ? file.List->Items.size() : 0);
        }
        m_CorrectionStore.Publish(std::move(files));
    }

    auto ClipReaderService::SaveCorrections(bool isAll) -> void
    {
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        for (const CorrectionFile& file : m_CorrectionStore.TakeEdits(isAll))
        {
            CorrectionWriting writing{ .Problem = "there is no Artemis folder in LOCALAPPDATA" };
            if (!storage.empty()) writing = m_CorrectionFolder.Write(std::filesystem::path{ storage } / k_AnimatorFolder, file);

            if (writing.Found)
            {
                m_Log.Message("[ClipReaderService] WARNING: The corrections of '{}' changed on the disk, so they are the ones used and the last edit is lost.", file.Clip);
                m_CorrectionStore.SetNote(std::format("the file of '{}' changed on the disk, so it was read again and the last edit is lost", file.Clip));
                m_CorrectionStore.Publish({ std::move(*writing.Found) });
                continue;
            }

            const std::string note{ writing.Problem.empty() ? std::string{} : std::format("the corrections of '{}' are not saved, {}", file.Clip, writing.Problem) };
            if (m_CorrectionStore.SetNote(note) && !note.empty()) m_Log.Message("[ClipReaderService] ERROR: The corrections of '{}' are not saved: {}.", file.Clip, writing.Problem);
            if (!note.empty()) m_CorrectionStore.Retry(file.Clip);
        }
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
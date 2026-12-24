export module DevTools.Viewer.Animator.System:ClipFolder;

import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // The files of the clips and of their skeleton on disk (AN.2b), read again when they change.
    // note: One thread. It reads the disk, so never the render thread.
    class ClipFolder
    {
    private:
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;

    public:
        ClipFolder() = default;
        ~ClipFolder() = default;

        // Looks at the clips and the poses of the folder of the Animator and reads the files that changed since the last time. A file that is broken keeps the last clip that could be read,
        // with the problem. One that is gone is dropped the second time it is not there, for some editors take it away for a moment while they save.
        // return: Everything there is, or nothing when it is the same as the last time.
        auto Read(const std::filesystem::path& folder) -> std::optional<ClipLibrary>;

    private:
        // What a file was when it was last read.
        struct FileStamp
        {
            std::filesystem::file_time_type Written{};
            std::uintmax_t Bytes{ 0 };
            bool IsGone{ false };
        };

        ClipLibrary m_Library{};
        std::map<std::string, FileStamp, std::less<>> m_Stamps{};
        FileStamp m_SkeletonStamp{};
        bool m_IsRead{ false };

        // return: Whether something of the skeleton changed.
        auto ReadSkeleton(const std::filesystem::path& file) -> bool;

        // return: Whether the clip or its problem changed.
        auto ReadClip(const std::string& name, const std::filesystem::path& file) -> bool;
    };
}
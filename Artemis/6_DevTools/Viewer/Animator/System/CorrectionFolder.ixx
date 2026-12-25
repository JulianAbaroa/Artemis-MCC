export module DevTools.Viewer.Animator.System:CorrectionFolder;

import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // The files of the corrections on disk (AN.5b), read again when they change and written without losing what another program wrote.
    // note: One thread. It reads and writes the disk, so never the render thread.
    class CorrectionFolder
    {
    private:
        using ClipFile = DevTools::Viewer::Animator::Type::ClipFile;
        using CorrectionFile = DevTools::Viewer::Animator::Type::CorrectionFile;
        using CorrectionWriting = DevTools::Viewer::Animator::Type::CorrectionWriting;

    public:
        CorrectionFolder() = default;
        ~CorrectionFolder() = default;

        // Looks for the file of each clip and reads the ones that changed since the last time. One that is gone gives no corrections the second time it is not there,
        // for some editors take it away for a moment while they save.
        // param folder: The folder of the Animator.
        // return: The ones that changed.
        auto Read(const std::filesystem::path& folder, std::span<const ClipFile> clips) -> std::vector<CorrectionFile>;

        // Writes the corrections of a clip, unless its file is not the one that was read or written here the last time.
        // param file: Its List is not null.
        auto Write(const std::filesystem::path& folder, const CorrectionFile& file) -> CorrectionWriting;

    private:
        // What a file was when it was last read or written.
        struct FileStamp
        {
            std::filesystem::file_time_type Written{};
            std::uintmax_t Bytes{ 0 };
            bool IsGone{ false };
        };

        std::map<std::string, FileStamp, std::less<>> m_Stamps{};

        // return: Its stamp, or nothing when it is not there or cannot be looked at, with the error of the second.
        static auto LookAt(const std::filesystem::path& file, std::error_code& error) -> std::optional<FileStamp>;

        // return: Whether a file is as it was the last time.
        auto IsKnown(const std::string& clip, const FileStamp& stamp) const -> bool;

        // return: What a file has or why it cannot be used, or nothing when another program holds it.
        auto ReadOne(const std::string& clip, const std::filesystem::path& file, const FileStamp& stamp) -> std::optional<CorrectionFile>;
    };
}
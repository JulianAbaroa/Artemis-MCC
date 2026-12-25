module DevTools.Viewer.Animator.System;
import :CorrectionFolder;
import :WholeFiles;

import Animation.Correction.Type;
import Animation.Correction.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Animation::Correction::Type::CorrectionList;
    using Animation::Correction::Type::CorrectionReading;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::CorrectionFile;
    using DevTools::Viewer::Animator::Type::CorrectionWriting;

    using Animation::Correction::System::FormatCorrections;
    using Animation::Correction::System::ParseCorrections;
    using DevTools::Viewer::Animator::Type::k_CorrectionExtension;
    using DevTools::Viewer::Animator::Type::k_CorrectionFolder;
    using DevTools::Viewer::Animator::Type::k_MaxCorrectionBytes;
    using DevTools::Viewer::Animator::Type::k_SkeletonName;

    // return: The file of a clip. The one of a saved pose is in a folder of its own, as its name says.
    auto PathOf(const std::filesystem::path& folder, const std::string& clip) -> std::filesystem::path
    {
        std::filesystem::path file{ folder / k_CorrectionFolder / std::u8string{ clip.begin(), clip.end() } };
        file += k_CorrectionExtension;
        return file;
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto CorrectionFolder::Read(const std::filesystem::path& folder, std::span<const ClipFile> clips) -> std::vector<CorrectionFile>
    {
        std::vector<CorrectionFile> changed{};
        for (const ClipFile& clip : clips)
        {
            const std::filesystem::path file{ PathOf(folder, clip.Name) };
            std::error_code error{};
            const std::optional<FileStamp> stamp{ this->LookAt(file, error) };
            if (error) continue;

            const auto known{ m_Stamps.find(clip.Name) };
            if (!stamp)
            {
                if (known == m_Stamps.end() || !std::exchange(known->second.IsGone, true)) continue;

                m_Stamps.erase(known);
                changed.push_back(CorrectionFile{ .Clip = clip.Name });
                continue;
            }

            if (known != m_Stamps.end()) known->second.IsGone = false;
            if (this->IsKnown(clip.Name, *stamp)) continue;
            if (std::optional<CorrectionFile> read{ this->ReadOne(clip.Name, file, *stamp) }) changed.push_back(std::move(*read));
        }
        return changed;
    }

    auto CorrectionFolder::Write(const std::filesystem::path& folder, const CorrectionFile& file) -> CorrectionWriting
    {
        const std::filesystem::path path{ PathOf(folder, file.Clip) };
        std::error_code error{};
        const std::optional<FileStamp> stamp{ this->LookAt(path, error) };
        if (error) return CorrectionWriting{ .Problem = "its file cannot be looked at" };
        if (stamp && !this->IsKnown(file.Clip, *stamp))
        {
            std::optional<CorrectionFile> found{ this->ReadOne(file.Clip, path, *stamp) };
            return found ? CorrectionWriting{ .Found = std::move(found) } : CorrectionWriting{ .Problem = "another program holds its file" };
        }

        const std::string text{ FormatCorrections(*file.List) };
        if (text.size() > k_MaxCorrectionBytes) return CorrectionWriting{ .Problem = std::format("they take {} bytes, more than {}", text.size(), k_MaxCorrectionBytes) };
        if (!WriteWhole(path, text)) return CorrectionWriting{ .Problem = "its file could not be written" };

        if (const std::optional<FileStamp> written{ this->LookAt(path, error) }) m_Stamps.insert_or_assign(file.Clip, *written);
        return CorrectionWriting{};
    }

    auto CorrectionFolder::LookAt(const std::filesystem::path& file, std::error_code& error) -> std::optional<FileStamp>
    {
        FileStamp stamp{ .Written = std::filesystem::last_write_time(file, error) };
        if (!error) stamp.Bytes = std::filesystem::file_size(file, error);
        if (!error) return stamp;

        if (error == std::errc::no_such_file_or_directory) error.clear();
        return std::nullopt;
    }

    auto CorrectionFolder::IsKnown(const std::string& clip, const FileStamp& stamp) const -> bool
    {
        const auto known{ m_Stamps.find(clip) };
        return known != m_Stamps.end() && known->second.Written == stamp.Written && known->second.Bytes == stamp.Bytes;
    }

    auto CorrectionFolder::ReadOne(const std::string& clip, const std::filesystem::path& file, const FileStamp& stamp) -> std::optional<CorrectionFile>
    {
        CorrectionReading reading{};
        if (stamp.Bytes > k_MaxCorrectionBytes) reading.Problem = std::format("it has {} bytes, more than {}", stamp.Bytes, k_MaxCorrectionBytes);
        else
        {
            const std::optional<std::string> text{ ReadWhole(file) };
            if (!text) return std::nullopt;

            reading = ParseCorrections(*text);
        }
        if (reading.List && reading.List->Skeleton != k_SkeletonName)
        {
            reading = CorrectionReading{ .Problem = std::format("it is made for the skeleton '{}' and not for '{}'", reading.List->Skeleton, k_SkeletonName) };
        }

        m_Stamps.insert_or_assign(clip, stamp);
        CorrectionFile read{ .Clip = clip, .Problem = std::move(reading.Problem) };
        if (reading.List) read.List = std::make_shared<const CorrectionList>(std::move(*reading.List));
        return read;
    }
}
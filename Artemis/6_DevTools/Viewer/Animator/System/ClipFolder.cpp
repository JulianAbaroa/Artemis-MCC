module DevTools.Viewer.Animator.System;
import :ClipFolder;

import Engine.Render.DrawCapture.System;
import Animation.Skeleton.Type;
import Animation.Skeleton.System;
import Animation.Clip.Type;
import Animation.Clip.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Animation::Skeleton::Type::SkeletonDefinition;
    using Animation::Skeleton::Type::SkeletonReading;
    using Animation::Clip::Type::AnimationClip;
    using Animation::Clip::Type::ClipReading;
    using DevTools::Viewer::Animator::Type::ClipFile;
    using DevTools::Viewer::Animator::Type::ClipLibrary;

    using Animation::Skeleton::System::ParseSkeleton;
    using Animation::Clip::System::ParseClip;
    using Engine::Render::DrawCapture::System::PathText;
    using DevTools::Viewer::Animator::Type::k_ClipExtension;
    using DevTools::Viewer::Animator::Type::k_ClipFolder;
    using DevTools::Viewer::Animator::Type::k_MaxClipBytes;
    using DevTools::Viewer::Animator::Type::k_MaxClips;
    using DevTools::Viewer::Animator::Type::k_PoseFolder;
    using DevTools::Viewer::Animator::Type::k_SkeletonFolder;
    using DevTools::Viewer::Animator::Type::k_SkeletonName;

    // return: The bytes of a file, or nothing when it cannot be read now (another program holds it).
    auto ReadText(const std::filesystem::path& file) -> std::optional<std::string>
    {
        std::ifstream stream{ file, std::ios::binary };
        if (!stream) return std::nullopt;

        std::string text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
        return stream.bad() ? std::nullopt : std::optional{ std::move(text) };
    }

    // Keeps the problem of a file. return: Whether it is another one.
    auto SetProblem(std::string& kept, std::string problem) -> bool
    {
        return std::exchange(kept, problem) != problem;
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto ClipFolder::Read(const std::filesystem::path& folder) -> std::optional<ClipLibrary>
    {
        bool isChanged{ !m_IsRead };
        m_IsRead = true;
        isChanged |= this->ReadSkeleton(folder / k_SkeletonFolder / std::format("{}.json", k_SkeletonName));

        std::set<std::string, std::less<>> present{};
        bool isWhole{ true };
        const auto readFolder = [&](std::string_view name, std::string_view prefix)
        {
            std::error_code error{};
            for (std::filesystem::directory_iterator entry{ folder / name, error }; !error && entry != std::filesystem::directory_iterator{} && present.size() < k_MaxClips;
                entry.increment(error))
            {
                if (entry->path().extension() != k_ClipExtension) continue;

                const std::string clip{ std::format("{}{}", prefix, PathText(entry->path().stem())) };
                present.insert(clip);
                isChanged |= this->ReadClip(clip, entry->path());
            }
            isWhole &= !error || error == std::errc::no_such_file_or_directory;
        };
        readFolder(k_ClipFolder, "");
        readFolder(k_PoseFolder, std::format("{}\\", k_PoseFolder));

        // note: A folder that could not be looked at whole says nothing of the files that are gone.
        if (isWhole)
        {
            for (auto stamp{ m_Stamps.begin() }; stamp != m_Stamps.end();)
            {
                const bool isHere{ present.contains(stamp->first) };
                if (isHere || !std::exchange(stamp->second.IsGone, true))
                {
                    ++stamp;
                    continue;
                }

                std::erase_if(m_Library.Files, [&stamp](const ClipFile& file) { return file.Name == stamp->first; });
                stamp = m_Stamps.erase(stamp);
                isChanged = true;
            }
        }

        return isChanged ? std::optional{ m_Library } : std::nullopt;
    }

    auto ClipFolder::ReadSkeleton(const std::filesystem::path& file) -> bool
    {
        std::error_code error{};
        const FileStamp stamp{ .Written = std::filesystem::last_write_time(file, error), .Bytes = error ? 0 : std::filesystem::file_size(file, error) };
        if (error) return !m_Library.Skeleton && SetProblem(m_Library.SkeletonProblem, std::format("{} is not there", PathText(file)));
        if (stamp.Written == m_SkeletonStamp.Written && stamp.Bytes == m_SkeletonStamp.Bytes) return false;

        const std::optional<std::string> text{ stamp.Bytes <= k_MaxClipBytes ? ReadText(file) : std::nullopt };
        if (!text) return SetProblem(m_Library.SkeletonProblem, std::format("{} cannot be read", PathText(file)));

        m_SkeletonStamp = stamp;
        SkeletonReading reading{ ParseSkeleton(*text) };
        if (!reading.Definition) return SetProblem(m_Library.SkeletonProblem, std::format("{}: {}", PathText(file.filename()), reading.Problem));

        m_Library.Skeleton = std::make_shared<const SkeletonDefinition>(std::move(*reading.Definition));
        m_Library.SkeletonProblem.clear();
        return true;
    }

    auto ClipFolder::ReadClip(const std::string& name, const std::filesystem::path& file) -> bool
    {
        std::error_code error{};
        const FileStamp stamp{ .Written = std::filesystem::last_write_time(file, error), .Bytes = error ? 0 : std::filesystem::file_size(file, error) };
        if (error) return false;

        const auto known{ m_Stamps.find(name) };
        if (known != m_Stamps.end())
        {
            known->second.IsGone = false;
            if (known->second.Written == stamp.Written && known->second.Bytes == stamp.Bytes) return false;
        }

        ClipReading reading{};
        if (stamp.Bytes > k_MaxClipBytes) reading.Problem = std::format("it has {} bytes, more than {}", stamp.Bytes, k_MaxClipBytes);
        else
        {
            // note: A file that is held is tried again the next time, for its stamp is not kept.
            const std::optional<std::string> text{ ReadText(file) };
            if (!text) return false;

            reading = ParseClip(*text);
        }
        if (reading.Clip && reading.Clip->Skeleton != k_SkeletonName)
        {
            reading = ClipReading{ .Problem = std::format("it is made for the skeleton '{}' and not for '{}'", reading.Clip->Skeleton, k_SkeletonName) };
        }
        m_Stamps.insert_or_assign(name, stamp);

        auto kept{ std::ranges::lower_bound(m_Library.Files, name, {}, &ClipFile::Name) };
        if (kept == m_Library.Files.end() || kept->Name != name) kept = m_Library.Files.insert(kept, ClipFile{ .Name = name });
        if (reading.Clip) kept->Clip = std::make_shared<const AnimationClip>(std::move(*reading.Clip));
        kept->Problem = std::move(reading.Problem);
        return true;
    }
}
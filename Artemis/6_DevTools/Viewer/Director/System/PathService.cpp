module DevTools.Viewer.Director.System;
import :PathReader;
import :Paths;
import :Movers;

import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Director.Type;
import std;

namespace
{
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::ClipLibrary;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropMoment;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Director::Type::CameraPath;
    using DevTools::Viewer::Director::Type::MoverFile;
    using DevTools::Viewer::Director::Type::MoverLibrary;
    using DevTools::Viewer::Director::Type::MoverStage;
    using DevTools::Viewer::Director::Type::PathFile;
    using DevTools::Viewer::Director::Type::PathLibrary;
    using DevTools::Viewer::Director::Type::PathReading;
    using DevTools::Viewer::Director::Type::Shot;
    using DevTools::Viewer::Director::Type::ShotSubject;

    using DevTools::Viewer::Director::Type::k_DirectorFolder;
    using DevTools::Viewer::Director::Type::k_MaxPathBytes;
    using DevTools::Viewer::Director::Type::k_PathExtension;
    using DevTools::Viewer::Director::Type::k_PathFolder;
    using DevTools::Viewer::Director::Type::k_PathReadPause;

    // return: The path of a name in UTF-8.
    auto PathOf(const std::string& name) -> std::filesystem::path
    {
        return std::filesystem::path{ std::u8string{ name.begin(), name.end() } };
    }

    auto NameOf(const std::filesystem::path& file) -> std::string
    {
        const std::u8string name{ file.stem().u8string() };
        return std::string{ name.begin(), name.end() };
    }
}

namespace DevTools::Viewer::Director::System
{
    auto PathFolder::Read(const std::filesystem::path& folder, const std::set<std::string>& wanted) -> std::optional<PathLibrary>
    {
        std::vector<std::string> names{};
        std::error_code error{};
        for (std::filesystem::directory_iterator entry{ folder, error }; !error && entry != std::filesystem::directory_iterator{}; entry.increment(error))
        {
            if (entry->path().extension() != k_PathExtension) continue;

            try
            {
                std::string name{ NameOf(entry->path()) };
                if (IsPathName(name)) names.push_back(std::move(name));
            }
            catch (const std::system_error&)
            {
                // note: A name that has no UTF-8 cannot be written in the file of the shots, so it is not offered.
            }
        }
        std::ranges::sort(names);
        if (names != m_Library.Names)
        {
            m_Library.Names = std::move(names);
            m_IsChanged = true;
        }

        const auto isUnwanted{ [&wanted](const auto& item) { return !wanted.contains(item.first); } };
        if (std::erase_if(m_Library.Files, isUnwanted) != 0) m_IsChanged = true;
        std::erase_if(m_Stamps, isUnwanted);

        for (const std::string& name : wanted)
        {
            try
            {
                std::filesystem::path file{ folder / PathOf(name) };
                file += k_PathExtension;
                if (this->ReadFile(name, file)) m_IsChanged = true;
            }
            catch (const std::exception&)
            {
                // note: The name of a line edited by hand may not be UTF-8, and a file may not fit in memory. The others are read all the same.
                constexpr std::string_view k_Fault{ "its name is not UTF-8 or it does not fit in memory" };
                PathFile& kept{ m_Library.Files[name] };
                if (kept.Problem != k_Fault) m_IsChanged = true;
                kept.Problem = k_Fault;
            }
        }

        return std::exchange(m_IsChanged, false) ? std::optional{ m_Library } : std::nullopt;
    }

    auto PathFolder::ReadFile(const std::string& name, const std::filesystem::path& file) -> bool
    {
        const bool isNew{ !m_Library.Files.contains(name) };
        PathFile& kept{ m_Library.Files[name] };
        const auto say{ [&kept, isNew](std::string problem)
        {
            if (kept.Problem == problem) return isNew;

            kept.Problem = std::move(problem);
            return true;
        } };

        std::error_code error{};
        const std::filesystem::file_time_type written{ std::filesystem::last_write_time(file, error) };
        const std::uintmax_t bytes{ error ? 0 : std::filesystem::file_size(file, error) };
        if (error)
        {
            m_Stamps.erase(name);
            return say("there is no such file in the folder Paths");
        }

        const auto known{ m_Stamps.find(name) };
        if (known != m_Stamps.end() && known->second.Written == written && known->second.Bytes == bytes) return isNew;
        if (bytes > k_MaxPathBytes)
        {
            m_Stamps.insert_or_assign(name, FileStamp{ .Written = written, .Bytes = bytes });
            return say(std::format("it has {} bytes, more than {}", bytes, k_MaxPathBytes));
        }

        // note: A file that is held by who writes it is tried again the next time, for its stamp is not kept.
        std::ifstream stream{ file, std::ios::binary };
        if (!stream) return say("it cannot be opened");

        const std::string text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
        PathReading reading{ ParseCameraPath(text) };
        if (reading.Path) kept.Path = std::make_shared<const CameraPath>(std::move(*reading.Path));
        kept.Problem = std::move(reading.Problem);
        m_Stamps.insert_or_assign(name, FileStamp{ .Written = written, .Bytes = bytes });
        return true;
    }

    auto PathService::OnFrame() noexcept -> void
    {
        try
        {
            if (!m_Reader.joinable() && m_CameraStore.IsActive()) m_Reader = std::jthread{ [this](std::stop_token stop) { this->Run(stop); } };
        }
        catch (...)
        {
            // note: A thread that did not start is tried again in the next frame.
        }
    }

    auto PathService::Run(std::stop_token stop) noexcept -> void
    {
        while (!stop.stop_requested())
        {
            // note: Taken before the look, so a question that comes in the middle of it has its own.
            const std::uint64_t question{ m_PathStore.GetAsked() };
            try
            {
                if (m_CameraStore.IsActive())
                {
                    const std::vector<Shot> shots{ m_DirectorStore.CopyFile().Shots };
                    this->ReadFolder(shots);
                    this->BakeMovers(shots, stop);
                    m_PathStore.Answer(question);
                }
            }
            catch (...)
            {
                // note: The paths there are stay, and the folder is looked at again after the pause.
                if (!std::exchange(m_IsFaultLogged, true)) m_Log.Message("[PathService] ERROR: The folder of the paths could not be looked at, it is tried again.");
            }

            m_PathStore.WaitForQuestion(stop, question, k_PathReadPause);
        }
    }

    auto PathService::ReadFolder(std::span<const Shot> shots) -> void
    {
        std::set<std::string> wanted{};
        for (const Shot& shot : shots)
        {
            if (shot.Path) wanted.insert(shot.Path->File);
        }

        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        if (storage.empty())
        {
            PathLibrary none{};
            for (const std::string& name : wanted) none.Files.emplace(name, PathFile{ .Problem = "there is no Artemis folder in LOCALAPPDATA" });
            m_PathStore.Publish(std::move(none));
            return;
        }

        std::optional<PathLibrary> library{ m_Folder.Read(std::filesystem::path{ storage } / k_DirectorFolder / k_PathFolder, wanted) };
        if (!library) return;

        for (const auto& [name, file] : library->Files)
        {
            if (std::exchange(m_LoggedProblems[name], file.Problem) == file.Problem || file.Problem.empty()) continue;

            m_Log.Message("[PathService] WARNING: The path '{}' is not taken as it is now: {}.", name, file.Problem);
        }
        m_PathStore.Publish(std::move(*library));
    }

    auto PathService::BakeMovers(std::span<const Shot> shots, std::stop_token stop) -> void
    {
        std::map<std::string, const Shot*> wanted{};
        for (const Shot& shot : shots)
        {
            if (const ShotSubject* const subject{ SubjectOf(shot) }) wanted.emplace(MoverKeyOf(*subject, shot.Eye), &shot);
        }

        // note: Without a shot that goes with something there is nothing to look at.
        if (wanted.empty())
        {
            if (!m_Movers.Files.empty()) m_PathStore.PublishMovers(m_Movers = MoverLibrary{});
            m_MoverStamp.clear();
            return;
        }

        const std::uint64_t revision{ m_AnimatorStore.GetRevision() };
        Scene scene{ m_AnimatorStore.IsOnStage() ? m_AnimatorStore.CopyScene() : Scene{} };
        for (Actor& actor : scene.Actors) actor.Name = SanitizeName(actor.Name);
        for (Prop& prop : scene.Props) prop.Name = SanitizeName(prop.Name);
        const std::shared_ptr<const ClipLibrary> clips{ m_ClipStore.Share() };
        std::map<std::uint32_t, PropMoment> moments{};
        for (const Prop& prop : scene.Props)
        {
            if (std::optional<PropMoment> moment{ m_PropStore.GetMoment(prop.Id) }) moments.emplace(prop.Id, std::move(*moment));
        }

        std::string stamp{ std::format("{} {}", revision, clips->Version) };
        for (const auto& [id, moment] : moments) stamp += std::format(" {}:{}", id, static_cast<const void*>(moment.Body.get()));
        const bool isSame{ stamp == m_MoverStamp };
        if (isSame && std::ranges::equal(wanted, m_Movers.Files, {}, [](const auto& item) { return item.first; }, [](const auto& item) { return item.first; })) return;

        MoverLibrary library{};
        for (const Actor& actor : scene.Actors)
        {
            const auto body{ std::ranges::find_if(scene.Props, [&](const Prop& prop) { return prop.Actor == actor.Id && moments.contains(prop.Id) && moments.at(prop.Id).Body; }) };
            if (body != scene.Props.end()) library.Nodes.try_emplace(actor.Name, moments.at(body->Id).Body->Names);
        }

        const MoverStage stage{ .Scene = scene, .Clips = *clips, .MomentOf = [&moments](std::uint32_t prop)
        {
            const auto found{ moments.find(prop) };
            return found != moments.end() ? std::optional<PropMoment>{ found->second } : std::nullopt;
        }, .Stop = stop };
        for (const auto& [key, shot] : wanted)
        {
            const auto kept{ m_Movers.Files.find(key) };
            library.Files.emplace(key, isSame && kept != m_Movers.Files.end() ? kept->second : BakeMover(*SubjectOf(*shot), shot->Eye, stage));
        }

        if (stop.stop_requested()) return;

        m_MoverStamp = std::move(stamp);
        m_Movers = library;
        m_PathStore.PublishMovers(std::move(library));
    }
}
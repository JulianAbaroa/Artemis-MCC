module DevTools.Viewer.Animator.System;
import :Service;
import :Scenes;

import Common.Engine.Type;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.System;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::ActorFrame;
    using Engine::Render::DrawCapture::Type::ActorMotion;
    using Engine::Render::DrawCapture::Type::ActorPlacement;
    using Engine::Render::DrawCapture::Type::PropPlacement;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::Scene;
    using DevTools::Viewer::Animator::Type::SceneReading;

    using Common::Engine::Type::k_NoHandle;
    using Engine::Render::DrawCapture::System::CleanLookName;
    using Engine::Render::DrawCapture::System::NamedFile;
    using Engine::Render::DrawCapture::System::PathText;
    using DevTools::Viewer::Animator::Type::k_MaxSceneBytes;
    using DevTools::Viewer::Animator::Type::k_MaxScenes;
    using DevTools::Viewer::Animator::Type::k_SceneExtension;
    using DevTools::Viewer::Animator::Type::k_SceneFolder;

    // return: The scene of a file, or why it did not read.
    auto ReadScene(const std::filesystem::path& file) -> SceneReading
    {
        std::error_code error{};
        const std::uintmax_t size{ std::filesystem::file_size(file, error) };
        if (error) return SceneReading{ .Problem = "its file is not there" };
        if (size > k_MaxSceneBytes) return SceneReading{ .Problem = "its file is too big" };

        std::ifstream stream{ file, std::ios::binary };
        const std::string text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };
        return DevTools::Viewer::Animator::System::ParseScene(text);
    }
}

namespace DevTools::Viewer::Animator::System
{
    auto AnimatorService::OnFrame() -> void
    {
        if (const std::optional<std::string> name{ m_Store.TakeSaveRequest() }) m_Store.SetNote(this->SaveScene(*name));
        if (const std::optional<std::string> name{ m_Store.TakeLoadRequest() }) m_Store.SetNote(this->LoadScene(*name));
        if (m_Store.TakeListRequest()) m_Store.SetSceneNames(this->ListScenes());

        m_Store.DropOldPlaceRequest(std::chrono::steady_clock::now());

        this->CheckFault();
        this->PublishActors();
    }

    auto AnimatorService::CheckFault() -> void
    {
        const bool isFaulted{ m_ActorStore.GetStatus().IsFaulted };
        if (std::exchange(m_IsFaulted, isFaulted) || !isFaulted || !m_IsShowingProps) return;

        // note: Which one it was is not known, so all of them have to be asked for again.
        m_Store.ForgetTries();
        m_Store.SetNote("the engine failed and the objects were taken away: untick and tick Show the actors, and try them one by one");
        m_Log.Message("[AnimatorService] WARNING: The engine failed with objects on the stage, they are not drawn until they are tried again.");
    }

    auto AnimatorService::PublishActors() -> void
    {
        // note: The revision is read before the scene, so a change between the two is published again and never lost.
        const std::uint64_t revision{ m_Store.GetRevision() };
        std::vector<std::uint32_t> definitions{ m_Store.GetDefinitions() };
        std::uint32_t edited{ m_EditStore.GetActor() };
        if (edited != 0 && !std::ranges::contains(m_Store.CopyScene().Actors, edited, &Actor::Id))
        {
            // note: The actor was deleted or another scene was loaded, so no panel can stop its edit.
            m_EditStore.End();
            edited = 0;
        }
        const Scene scene{ m_Store.IsOnStage() ? m_Store.CopyScene() : Scene{} };

        // note: An actor that does not move is only looked at when it is published, and its model waits for the skeleton of the clips.
        const std::uint64_t clips{ m_ClipStore.Share()->Version };
        std::vector<std::uint32_t> looks{};
        for (const Actor& actor : scene.Actors) looks.push_back(m_LookStore.FindId(actor.Look));
        if (revision == m_PublishedRevision && definitions == m_PublishedDefinitions && looks == m_PublishedLooks && edited == m_PublishedEdit && clips == m_PublishedClips) return;

        // note: Also off the stage, where the time of an actor waits for it.
        std::vector<std::uint32_t> kept{};
        for (const Actor& actor : m_Store.CopyScene().Actors) kept.push_back(actor.Id);
        m_ClockStore.Keep(kept);
        m_ModelStore.Keep(kept);

        ActorFrame frame{ .Definitions = definitions, .Blend = m_Store.GetBlend() };
        for (std::size_t index{ 0 }; index < scene.Actors.size(); ++index)
        {
            const Actor& actor{ scene.Actors[index] };
            if (!actor.IsVisible) continue;

            // note: The player of the clips also holds the pose that is edited, whatever moves the actor. One that is not moved by a clip goes without it.
            frame.Actors.push_back(ActorPlacement{ .Id = actor.Id, .Position = actor.Position, .YawDegrees = actor.YawDegrees, .Team = actor.Team, .Look = looks[index],
                .Motion = actor.Id == edited ? ActorMotion::Clip : actor.Motion, .Pose = actor.Pose, .Clip = actor.Motion == ActorMotion::Clip ? actor.Clip : std::string{}, .ClipSpeed = actor.ClipSpeed, .Gesture = actor.Gesture });
        }

        std::vector<Prop> props{};
        for (const Prop& prop : scene.Props)
        {
            if (!prop.IsVisible || !m_Store.IsTried(prop)) continue;

            frame.Props.push_back(PropPlacement{ .Id = prop.Id, .Definition = prop.Definition != k_NoHandle ? prop.Definition : 0, .Actor = prop.Actor });
            props.push_back(prop);
        }
        m_IsShowingProps = !props.empty();
        m_PropStore.Publish(std::move(props));

        m_ActorStore.Publish(std::move(frame));
        m_PublishedRevision = revision;
        m_PublishedDefinitions = std::move(definitions);
        m_PublishedLooks = std::move(looks);
        m_PublishedEdit = edited;
        m_PublishedClips = clips;
    }

    auto AnimatorService::SaveScene(const std::string& name) -> std::string
    {
        Scene scene{ m_Store.CopyScene() };
        scene.Name = CleanLookName(name);
        if (scene.Name.empty()) return "not saved, the scene needs a name";

        const std::filesystem::path folder{ this->FindFolder() };
        if (folder.empty()) return "not saved, there is no Artemis folder in LOCALAPPDATA";

        const std::filesystem::path file{ folder / NamedFile(scene.Name, k_SceneExtension) };
        std::error_code error{};
        std::filesystem::create_directories(folder, error);

        // note: Written aside and renamed over the file, so a crash never leaves half a file.
        std::filesystem::path temporary{ file };
        temporary += ".tmp";
        std::ofstream stream{ temporary, std::ios::binary | std::ios::trunc };
        stream << FormatScene(scene);
        stream.close();
        if (!error && stream) std::filesystem::rename(temporary, file, error);
        if (error || !stream)
        {
            m_Log.Message("[AnimatorService] ERROR: The scene {} could not be written.", PathText(file));
            return "not saved, its file could not be written";
        }

        m_Store.RequestList();
        m_Log.Message("[AnimatorService] INFO: Scene '{}' saved with {} actors and {} objects in {}.", scene.Name, scene.Actors.size(), scene.Props.size(), PathText(file));
        return std::format("scene '{}' saved with {} actors and {} objects", scene.Name, scene.Actors.size(), scene.Props.size());
    }

    auto AnimatorService::LoadScene(const std::string& name) -> std::string
    {
        const std::filesystem::path folder{ this->FindFolder() };
        if (folder.empty()) return "not loaded, there is no Artemis folder in LOCALAPPDATA";

        SceneReading reading{ ReadScene(folder / NamedFile(name, k_SceneExtension)) };
        if (!reading.Read)
        {
            m_Log.Message("[AnimatorService] WARNING: Scene '{}' is not loaded: {}.", name, reading.Problem);
            return std::format("scene '{}' not loaded, {}", name, reading.Problem);
        }

        const std::size_t count{ reading.Read->Actors.size() };
        const std::size_t props{ reading.Read->Props.size() };
        m_Store.SetScene(std::move(*reading.Read));
        m_Log.Message("[AnimatorService] INFO: Scene '{}' loaded with {} actors and {} objects.", name, count, props);
        return std::format("scene '{}' loaded with {} actors and {} objects", name, count, props);
    }

    auto AnimatorService::ListScenes() const -> std::vector<std::string>
    {
        std::vector<std::string> names{};
        const std::filesystem::path folder{ this->FindFolder() };
        if (folder.empty()) return names;

        std::error_code error{};
        for (std::filesystem::directory_iterator entry{ folder, error }; !error && entry != std::filesystem::directory_iterator{} && names.size() < k_MaxScenes;
            entry.increment(error))
        {
            if (entry->path().extension() != k_SceneExtension) continue;

            const SceneReading reading{ ReadScene(entry->path()) };
            // note: Load finds a file by the name of its scene, so one renamed by hand is not listed.
            if (reading.Read && entry->path().filename() == NamedFile(reading.Read->Name, k_SceneExtension)) names.push_back(reading.Read->Name);
            else m_Log.Message("[AnimatorService] WARNING: The scene {} is not listed: {}.", PathText(entry->path()),
                reading.Read ? std::string{ "its file has not the name of the scene" } : reading.Problem);
        }

        std::ranges::sort(names);
        return names;
    }

    auto AnimatorService::FindFolder() const -> std::filesystem::path
    {
        const std::string storage{ m_SettingsStore.GetAppDataDirectory() };
        return storage.empty() ? std::filesystem::path{} : std::filesystem::path{ storage } / k_SceneFolder;
    }
}
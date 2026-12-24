module DevTools.Viewer.Animator.State;
import :Scene;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import DevTools.Viewer.Animator.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;
    using Engine::Render::DrawCapture::Type::GestureBlend;
    using Engine::Render::DrawCapture::Type::GestureRequest;
    using DevTools::Viewer::Animator::Type::Actor;
    using DevTools::Viewer::Animator::Type::PlaceRequest;
    using DevTools::Viewer::Animator::Type::Scene;

    using DevTools::Viewer::Animator::Type::k_MaxActorPosition;
    using DevTools::Viewer::Animator::Type::k_MaxActors;
    using DevTools::Viewer::Animator::Type::k_MaxClipSpeed;
    using DevTools::Viewer::Animator::Type::k_MaxDefinitions;
    using DevTools::Viewer::Animator::Type::k_MaxPoseNumber;
    using DevTools::Viewer::Animator::Type::k_PlaceRequestSeconds;
}

namespace DevTools::Viewer::Animator::State
{
    auto AnimatorStore::GetRevision() const -> std::uint64_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Revision;
    }

    auto AnimatorStore::CopyScene() const -> Scene
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Scene;
    }

    auto AnimatorStore::SetScene(Scene scene) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (scene.Actors.size() > k_MaxActors) scene.Actors.resize(k_MaxActors);
        for (Actor& actor : scene.Actors) actor.Id = m_NextId++;
        m_Scene = std::move(scene);
        m_IsOnStage = true;
        ++m_Revision;
    }

    auto AnimatorStore::AddActor(Actor actor) -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (m_Scene.Actors.size() >= k_MaxActors) return 0;

        actor.Id = m_NextId++;
        m_Scene.Actors.push_back(std::move(actor));
        m_IsOnStage = true;
        ++m_Revision;
        return m_Scene.Actors.back().Id;
    }

    auto AnimatorStore::IsValidActor(const Actor& actor) -> bool
    {
        const auto isWithin{ [](float value, float limit) { return std::isfinite(value) && std::abs(value) <= limit; } };
        const GhostPoseOptions& pose{ actor.Pose };
        return isWithin(actor.Position.X, k_MaxActorPosition) && isWithin(actor.Position.Y, k_MaxActorPosition) && isWithin(actor.Position.Z, k_MaxActorPosition) &&
            isWithin(actor.ClipSpeed, k_MaxClipSpeed) && actor.ClipSpeed >= 0.0f &&
            std::ranges::all_of(std::array{ actor.YawDegrees, pose.HandHeight, pose.HandWidth, pose.HandForward, pose.HeadTiltDegrees, pose.HandRollDegrees,
                pose.HandBendDegrees, pose.HandSideDegrees, pose.ClavicleShare, pose.CycleSeconds, pose.Amplitude }, [&isWithin](float value) { return isWithin(value, k_MaxPoseNumber); });
    }

    auto AnimatorStore::DropOldPlaceRequest(std::chrono::steady_clock::time_point now) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!m_PlaceRequest || std::chrono::duration<double>(now - m_PlaceRequest->Stamp).count() <= k_PlaceRequestSeconds) return;

        m_PlaceRequest.reset();
        m_Note = "not placed, the match is not running";
    }

    auto AnimatorStore::EditActor(const Actor& actor) -> void
    {
        if (!AnimatorStore::IsValidActor(actor)) return;

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto kept{ std::ranges::find(m_Scene.Actors, actor.Id, &Actor::Id) };
        if (kept == m_Scene.Actors.end()) return;

        const Vec3 position{ kept->Position };
        GestureRequest gesture{ std::move(kept->Gesture) };
        *kept = actor;
        kept->Position = position;
        kept->Gesture = std::move(gesture);
        ++m_Revision;
    }

    auto AnimatorStore::RemoveActor(std::uint32_t id) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::erase_if(m_Scene.Actors, [id](const Actor& actor) { return actor.Id == id; });
        ++m_Revision;
    }

    auto AnimatorStore::MoveActor(std::uint32_t id, const Vec3& position) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto kept{ std::ranges::find(m_Scene.Actors, id, &Actor::Id) };
        if (kept == m_Scene.Actors.end()) return;

        Actor moved{ *kept };
        moved.Position = position;
        if (!AnimatorStore::IsValidActor(moved)) return;

        *kept = std::move(moved);
        ++m_Revision;
    }

    auto AnimatorStore::PlayGesture(std::uint32_t id, std::string clip) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto kept{ std::ranges::find(m_Scene.Actors, id, &Actor::Id) };
        if (kept == m_Scene.Actors.end()) return;

        kept->Gesture = GestureRequest{ .Serial = m_NextGesture++, .Clip = std::move(clip) };
        ++m_Revision;
    }

    auto AnimatorStore::SetBlend(const GestureBlend& blend) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Blend = blend;
        ++m_Revision;
    }

    auto AnimatorStore::GetBlend() const -> GestureBlend
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Blend;
    }

    auto AnimatorStore::SetOnStage(bool isOnStage) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_IsOnStage = isOnStage;
        ++m_Revision;
    }

    auto AnimatorStore::IsOnStage() const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_IsOnStage;
    }

    auto AnimatorStore::SetDefinition(std::uint32_t definition) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (definition == 0 || (!m_Definitions.empty() && m_Definitions.front() == definition)) return;

        std::erase(m_Definitions, definition);
        m_Definitions.insert(m_Definitions.begin(), definition);
        if (m_Definitions.size() > k_MaxDefinitions) m_Definitions.pop_back();
    }

    auto AnimatorStore::GetDefinitions() const -> std::vector<std::uint32_t>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Definitions;
    }

    auto AnimatorStore::RequestPlace(const PlaceRequest& request) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_PlaceRequest = request;
    }

    auto AnimatorStore::TakePlaceRequest() -> std::optional<PlaceRequest>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_PlaceRequest, std::nullopt);
    }

    auto AnimatorStore::SetSceneNames(std::vector<std::string> names) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_SceneNames = std::move(names);
    }

    auto AnimatorStore::GetSceneNames() const -> std::vector<std::string>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_SceneNames;
    }

    auto AnimatorStore::RequestSave(std::string name) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_SaveRequest = std::move(name);
    }

    auto AnimatorStore::TakeSaveRequest() -> std::optional<std::string>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_SaveRequest, std::nullopt);
    }

    auto AnimatorStore::RequestLoad(std::string name) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_LoadRequest = std::move(name);
    }

    auto AnimatorStore::TakeLoadRequest() -> std::optional<std::string>
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_LoadRequest, std::nullopt);
    }

    auto AnimatorStore::RequestList() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_IsListRequested = true;
    }

    auto AnimatorStore::TakeListRequest() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return std::exchange(m_IsListRequested, false);
    }

    auto AnimatorStore::SetNote(std::string note) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Note = std::move(note);
    }

    auto AnimatorStore::GetNote() const -> std::string
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Note;
    }

    auto AnimatorStore::Cleanup() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_IsOnStage = false;
        m_Definitions.clear();
        m_PlaceRequest.reset();
        ++m_Revision;
    }
}
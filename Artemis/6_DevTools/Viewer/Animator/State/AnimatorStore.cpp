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
    using DevTools::Viewer::Animator::Type::Prop;
    using DevTools::Viewer::Animator::Type::PropStretch;
    using DevTools::Viewer::Animator::Type::Scene;

    using DevTools::Viewer::Animator::Type::k_MaxActorPosition;
    using DevTools::Viewer::Animator::Type::k_MaxActors;
    using DevTools::Viewer::Animator::Type::k_MaxClipSpeed;
    using DevTools::Viewer::Animator::Type::k_MaxDefinitions;
    using DevTools::Viewer::Animator::Type::k_MaxFlightNumber;
    using DevTools::Viewer::Animator::Type::k_MaxPoseNumber;
    using DevTools::Viewer::Animator::Type::k_MaxProps;
    using DevTools::Viewer::Animator::Type::k_MaxStretches;
    using DevTools::Viewer::Animator::Type::k_MaxStretchSeconds;
    using DevTools::Viewer::Animator::Type::k_MaxTagName;
    using DevTools::Viewer::Animator::Type::k_PlaceRequestSeconds;

    // return: Whether it is a number, and not farther from 0 than the limit.
    auto IsWithin(float value, float limit) -> bool
    {
        return std::isfinite(value) && std::abs(value) <= limit;
    }

    auto IsWithin(const Vec3& value, float limit) -> bool
    {
        return IsWithin(value.X, limit) && IsWithin(value.Y, limit) && IsWithin(value.Z, limit);
    }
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
        if (scene.Props.size() > k_MaxProps) scene.Props.resize(k_MaxProps);
        std::map<std::uint32_t, std::uint32_t> ids{};
        for (Actor& actor : scene.Actors)
        {
            const std::uint32_t old{ std::exchange(actor.Id, m_NextId++) };
            if (old != 0) ids.emplace(old, actor.Id);
        }
        for (Prop& prop : scene.Props)
        {
            const auto actor{ ids.find(prop.Actor) };
            prop.Actor = actor != ids.end() ? actor->second : 0;
            prop.Id = m_NextId++;
            prop.Definition = 0;
        }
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
        const GhostPoseOptions& pose{ actor.Pose };
        return IsWithin(actor.Position, k_MaxActorPosition) && IsWithin(actor.ClipSpeed, k_MaxClipSpeed) && actor.ClipSpeed >= 0.0f &&
            std::ranges::all_of(std::array{ actor.YawDegrees, pose.HandHeight, pose.HandWidth, pose.HandForward, pose.HeadTiltDegrees, pose.HandRollDegrees,
                pose.HandBendDegrees, pose.HandSideDegrees, pose.ClavicleShare, pose.CycleSeconds, pose.Amplitude }, [](float value) { return IsWithin(value, k_MaxPoseNumber); });
    }

    auto AnimatorStore::DropOldPlaceRequest(std::chrono::steady_clock::time_point now) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (!m_PlaceRequest || std::chrono::duration<double>(now - m_PlaceRequest->Stamp).count() <= k_PlaceRequestSeconds) return;

        m_PlaceRequest.reset();
        m_Note = "not done, the match is not running";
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
        for (Prop& prop : m_Scene.Props)
        {
            if (prop.Actor == id) prop.Actor = 0;
        }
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

    auto AnimatorStore::AddProp(Prop prop) -> std::uint32_t
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        if (m_Scene.Props.size() >= k_MaxProps || !AnimatorStore::IsValidProp(prop)) return 0;

        prop.Id = m_NextId++;
        m_Scene.Props.push_back(std::move(prop));
        m_IsOnStage = true;
        ++m_Revision;
        return m_Scene.Props.back().Id;
    }

    auto AnimatorStore::IsValidProp(const Prop& prop) -> bool
    {
        const auto isValid = [](const PropStretch& stretch)
        {
            return stretch.Start >= 0.0f && IsWithin(stretch.Start, k_MaxStretchSeconds) && stretch.Seconds >= 0.0f && IsWithin(stretch.Seconds, k_MaxStretchSeconds) &&
                IsWithin(stretch.Position, k_MaxActorPosition) && IsWithin(stretch.Turn, k_MaxPoseNumber) && IsWithin(stretch.Arc, k_MaxFlightNumber) &&
                IsWithin(stretch.Spin, k_MaxFlightNumber);
        };
        return IsWithin(prop.Position, k_MaxActorPosition) && IsWithin(prop.Turn, k_MaxPoseNumber) && prop.Tag.size() <= k_MaxTagName &&
            prop.Stretches.size() <= k_MaxStretches && std::ranges::all_of(prop.Stretches, isValid) && std::ranges::is_sorted(prop.Stretches, {}, &PropStretch::Start);
    }

    auto AnimatorStore::EditProp(const Prop& prop) -> void
    {
        if (!AnimatorStore::IsValidProp(prop)) return;

        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto kept{ std::ranges::find(m_Scene.Props, prop.Id, &Prop::Id) };
        if (kept == m_Scene.Props.end()) return;

        const std::uint32_t definition{ kept->Definition };
        *kept = prop;
        kept->Definition = definition;
        ++m_Revision;
    }

    auto AnimatorStore::RemoveProp(std::uint32_t id) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        std::erase_if(m_Scene.Props, [id](const Prop& prop) { return prop.Id == id; });
        ++m_Revision;
    }

    auto AnimatorStore::SetPropDefinition(std::uint32_t id, std::uint32_t definition) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto kept{ std::ranges::find(m_Scene.Props, id, &Prop::Id) };
        if (kept == m_Scene.Props.end()) return;

        kept->Definition = definition;
        ++m_Revision;
    }

    auto AnimatorStore::TryProp(std::uint32_t id) -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        const auto kept{ std::ranges::find(m_Scene.Props, id, &Prop::Id) };
        if (kept == m_Scene.Props.end()) return;

        m_Tried.emplace(kept->Group, kept->Tag);
        ++m_Revision;
    }

    auto AnimatorStore::IsTried(const Prop& prop) const -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        return m_Tried.contains(std::pair{ prop.Group, prop.Tag });
    }

    auto AnimatorStore::ForgetTries() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };
        m_Tried.clear();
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
        // note: The number of a tag is another one in another map.
        for (Prop& prop : m_Scene.Props) prop.Definition = 0;
        ++m_Revision;
    }
}
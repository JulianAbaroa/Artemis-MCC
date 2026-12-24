export module DevTools.Viewer.Animator.State:Scene;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import DevTools.Viewer.Animator.Type;
import std;

export namespace DevTools::Viewer::Animator::State
{
    // The scene of the Animator (AN.1): its actors, whether they are on the stage, and the requests of the panel.
    // note: Everything is behind a mutex. The panel and AnimatorService run on the thread of Present, StageCastService on the AI thread, Cleanup on the
    // lifecycle thread.
    class AnimatorStore
    {
    private:
        using Vec3 = Common::Math::Type::Vec3;
        using GestureBlend = Engine::Render::DrawCapture::Type::GestureBlend;
        using Actor = DevTools::Viewer::Animator::Type::Actor;
        using Prop = DevTools::Viewer::Animator::Type::Prop;
        using PlaceRequest = DevTools::Viewer::Animator::Type::PlaceRequest;
        using Scene = DevTools::Viewer::Animator::Type::Scene;

    public:
        AnimatorStore() = default;
        ~AnimatorStore() = default;

        AnimatorStore(const AnimatorStore&) = delete;
        auto operator=(const AnimatorStore&) -> AnimatorStore& = delete;

        // return: A number that goes up with every change of the actors or of the stage.
        auto GetRevision() const -> std::uint64_t;
        auto CopyScene() const -> Scene;

        // Replaces the scene, its actors and objects with new ids (an object keeps the actor that had the id it names), and puts it on the stage.
        auto SetScene(Scene scene) -> void;

        // Adds an actor with a new id, and puts the scene on the stage.
        // return: Its id, or 0 when there are k_MaxActors.
        auto AddActor(Actor actor) -> std::uint32_t;

        // return: Whether every number of an actor is finite and inside its limits, so it can be drawn and its file reads back.
        static auto IsValidActor(const Actor& actor) -> bool;

        // Replaces the actor with the same id, but not its place (MoveActor), which the AI thread also writes, nor its gesture (PlayGesture). Nothing when it is gone or not valid.
        auto EditActor(const Actor& actor) -> void;
        auto RemoveActor(std::uint32_t id) -> void;

        // Nothing when the actor is gone or the position is not valid.
        auto MoveActor(std::uint32_t id, const Vec3& position) -> void;

        // AN.3e: adds an object with a new id, and puts the scene on the stage.
        // return: Its id, or 0 when there are k_MaxProps.
        auto AddProp(Prop prop) -> std::uint32_t;

        // return: Whether every number of an object is finite and inside its limits, and its stretches are in order.
        static auto IsValidProp(const Prop& prop) -> bool;

        // Replaces the object with the same id, but not its definition (SetPropDefinition). Nothing when it is gone or not valid.
        auto EditProp(const Prop& prop) -> void;
        auto RemoveProp(std::uint32_t id) -> void;

        // Says which definition an object has in this map, k_NoHandle when the map has none.
        auto SetPropDefinition(std::uint32_t id, std::uint32_t definition) -> void;

        // The objects are only drawn once the user asked for theirs in this session, so a scene never draws one by itself that crashed the game the last time.
        auto TryProp(std::uint32_t id) -> void;
        auto IsTried(const Prop& prop) const -> bool;
        auto ForgetTries() -> void;

        // Asks an actor to play a gesture over its clip, once.
        auto PlayGesture(std::uint32_t id, std::string clip) -> void;

        // How the gestures of every actor go over its clip. Of this session, not of the scene.
        auto SetBlend(const GestureBlend& blend) -> void;
        auto GetBlend() const -> GestureBlend;

        // Whether the actors are drawn. A match that ends takes them off the stage, and the scene stays.
        auto SetOnStage(bool isOnStage) -> void;
        auto IsOnStage() const -> bool;

        // The definitions the biped of the local player had in this match, the last one first: in the monitor of Forge the one of the Spartan is the second.
        auto SetDefinition(std::uint32_t definition) -> void;
        auto GetDefinitions() const -> std::vector<std::uint32_t>;

        auto RequestPlace(const PlaceRequest& request) -> void;
        auto TakePlaceRequest() -> std::optional<PlaceRequest>;

        // Drops a request older than k_PlaceRequestSeconds, for no tick took it (no match, or a pause), and says so in the note.
        auto DropOldPlaceRequest(std::chrono::steady_clock::time_point now) -> void;

        // The names of the saved scenes, sorted, and the requests to save the scene with a name, to load one and to read the names again.
        auto SetSceneNames(std::vector<std::string> names) -> void;
        auto GetSceneNames() const -> std::vector<std::string>;
        auto RequestSave(std::string name) -> void;
        auto TakeSaveRequest() -> std::optional<std::string>;
        auto RequestLoad(std::string name) -> void;
        auto TakeLoadRequest() -> std::optional<std::string>;
        auto RequestList() -> void;
        auto TakeListRequest() -> bool;

        // What became of the last request, for the panel.
        auto SetNote(std::string note) -> void;
        auto GetNote() const -> std::string;

        // Takes the actors off the stage and forgets what belongs to the match.
        auto Cleanup() -> void;

    private:
        mutable std::mutex m_Mutex{};
        Scene m_Scene{};
        std::uint64_t m_Revision{ 1 };
        std::uint32_t m_NextId{ 1 };
        std::uint64_t m_NextGesture{ 1 };
        GestureBlend m_Blend{};
        bool m_IsOnStage{ false };
        // The group and the name of each tag that was asked for.
        std::set<std::pair<std::string, std::string>> m_Tried{};
        std::vector<std::uint32_t> m_Definitions{};
        std::optional<PlaceRequest> m_PlaceRequest{};
        std::vector<std::string> m_SceneNames{};
        std::optional<std::string> m_SaveRequest{};
        std::optional<std::string> m_LoadRequest{};
        bool m_IsListRequested{ true };
        std::string m_Note{};
    };
}
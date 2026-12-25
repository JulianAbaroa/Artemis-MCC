export module DevTools.Viewer.Animator.System:Service;

import Common.Log.System;
import Services.Settings.State;
import Engine.Render.DrawCapture.State;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // Gives the actors of the Animator (AN.1) to the engine path, and reads and writes the scenes. It knows nothing of the theater: the two sources of ghosts
    // meet in EntryInjectionService.
    // note: Thread of Present, with the Viewer active or not and the panel open or not.
    class AnimatorService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using ActorFrameStore = Engine::Render::DrawCapture::State::ActorFrameStore;
        using GhostLookStore = Engine::Render::DrawCapture::State::GhostLookStore;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;
        using PropStore = DevTools::Viewer::Animator::State::PropStore;

    public:
        AnimatorService(Log& log, const SettingsStore& settingsStore, AnimatorStore& store, PoseEditStore& editStore, PropStore& propStore, ClockStore& clockStore,
            ActorModelStore& modelStore, const ClipStore& clipStore, const GhostLookStore& lookStore, ActorFrameStore& actorStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_Store(store), m_EditStore(editStore), m_PropStore(propStore), m_ClockStore(clockStore),
            m_ModelStore(modelStore), m_ClipStore(clipStore), m_LookStore(lookStore), m_ActorStore(actorStore) {}
        ~AnimatorService() = default;

        AnimatorService(const AnimatorService&) = delete;
        auto operator=(const AnimatorService&) -> AnimatorService& = delete;

        // Does what the panel asked for and publishes the visible actors and objects when something of them changed: the scene, the stage, a look or the local player.
        auto OnFrame() -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        AnimatorStore& m_Store;
        PoseEditStore& m_EditStore;
        PropStore& m_PropStore;
        ClockStore& m_ClockStore;
        ActorModelStore& m_ModelStore;
        const ClipStore& m_ClipStore;
        const GhostLookStore& m_LookStore;
        ActorFrameStore& m_ActorStore;

        // What the last frame published was made of.
        std::uint64_t m_PublishedRevision{ 0 };
        std::uint64_t m_PublishedClips{ 0 };
        std::vector<std::uint32_t> m_PublishedDefinitions{};
        std::vector<std::uint32_t> m_PublishedLooks{};
        std::uint32_t m_PublishedEdit{ 0 };
        bool m_IsShowingProps{ false };
        bool m_IsFaulted{ false };

        // Takes the objects away when the engine fails with them on the stage.
        auto CheckFault() -> void;

        auto PublishActors() -> void;

        // return: What became of it, for the panel.
        auto SaveScene(const std::string& name) -> std::string;
        auto LoadScene(const std::string& name) -> std::string;
        auto ListScenes() const -> std::vector<std::string>;

        // return: The folder of the scenes, empty when there is no folder of Artemis.
        auto FindFolder() const -> std::filesystem::path;
    };
}
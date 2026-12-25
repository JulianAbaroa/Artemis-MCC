export module DevTools.Workbench.Animator.System;

export import :Correction;
export import :PoseEditor;
export import :Props;
export import :Time;

import Engine.Base.Memory.System;
import Engine.Render.DrawCapture.Type;
import Engine.Render.DrawCapture.State;
import Bridge.Codec.Tick.State;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::k_MaxLookNameBytes;
}

export namespace DevTools::Workbench::Animator::System
{
    // Draws the Animator tab (AN.1): the looks with a name and the button that keeps the one of the local player, the scenes, and the actors with their place, look
    // and pose or clip, with the buttons of the gestures. The objects have a section of their own (PropUIService).
    // note: Render thread. It only writes requests and edits to the stores. It knows nothing of the theater.
    class AnimatorUIService
    {
    private:
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using ActorFrameStore = Engine::Render::DrawCapture::State::ActorFrameStore;
        using GhostLookStore = Engine::Render::DrawCapture::State::GhostLookStore;
        using TickStore = Bridge::Codec::Tick::State::TickStore;
        using Actor = DevTools::Viewer::Animator::Type::Actor;
        using Scene = DevTools::Viewer::Animator::Type::Scene;
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using CorrectionStore = DevTools::Viewer::Animator::State::CorrectionStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;
        using PropStore = DevTools::Viewer::Animator::State::PropStore;

    public:
        AnimatorUIService(GhostLookStore& lookStore, const TickStore& tickStore, AnimatorStore& animatorStore, ActorFrameStore& actorStore,
            const ClipStore& clipStore, PoseEditStore& poseEditStore, PropStore& propStore, ClockStore& clockStore, CorrectionStore& correctionStore,
            const ActorModelStore& modelStore, GameCameraService& gameCameraService);
        ~AnimatorUIService() = default;

        AnimatorUIService(const AnimatorUIService&) = delete;
        auto operator=(const AnimatorUIService&) -> AnimatorUIService& = delete;

        // Draws the content of the Animator tab.
        auto Draw() -> void;

    private:
        GhostLookStore& m_LookStore;
        const TickStore& m_TickStore;
        AnimatorStore& m_AnimatorStore;
        ActorFrameStore& m_ActorStore;
        const ClipStore& m_ClipStore;
        GameCameraService& m_GameCameraService;
        ClockStore& m_ClockStore;
        PoseEditorUIService m_PoseEditorUIService;
        TimeUIService m_TimeUIService;
        CorrectionUIService m_CorrectionUIService;
        PropUIService m_PropUIService;

        std::array<char, k_MaxLookNameBytes + 1> m_LookName{};

        std::array<char, k_MaxLookNameBytes + 1> m_SceneName{};
        std::uint32_t m_SelectedActor{ 0 };

        auto DrawLooks() -> void;
        auto DrawScenes() -> void;
        auto DrawStage(const Scene& scene) -> void;
        auto DrawActors(const Scene& scene) -> void;
        auto DrawActor(Actor actor) -> void;

        // The button that writes the skeleton of an actor to the log, disabled while no actor is drawn.
        auto DrawSkeletonLog(const Scene& scene) -> void;

        // What moves the actor: nothing, a pose or a clip, with the controls of the one it has.
        // return: Whether something changed.
        auto DrawMotion(Actor& actor) -> bool;
        auto DrawPose(Actor& actor) -> bool;
        auto DrawClip(Actor& actor, const ClipLibrary& library) -> bool;

        // The buttons of the gestures and how they go over the clip.
        auto DrawGestures(const Actor& actor, const ClipLibrary& library) -> void;

        // return: Whether an actor is on the screen now.
        auto IsDrawn(const Scene& scene) const -> bool;

        // Asks to put the actor where the camera looks. Nothing without a camera.
        auto RequestPlace(std::uint32_t actor) -> void;
    };
}
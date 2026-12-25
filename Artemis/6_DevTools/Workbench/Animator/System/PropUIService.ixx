export module DevTools.Workbench.Animator.System:Props;
import :Time;

import Engine.Base.Memory.System;
import Engine.Render.DrawCapture.State;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Workbench::Animator::System
{
    // Draws the objects of the scene (AN.3e): the button that copies the one the camera looks at, the one that tries it, where each one is, the actor whose time it
    // follows, and its stretches.
    // note: Render thread. The objects live in AnimatorStore, and where they are now in PropStore.
    class PropUIService
    {
    private:
        using GameCameraService = Engine::Base::Memory::System::GameCameraService;
        using ActorFrameStore = Engine::Render::DrawCapture::State::ActorFrameStore;
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;
        using Prop = DevTools::Viewer::Animator::Type::Prop;
        using PropMoment = DevTools::Viewer::Animator::Type::PropMoment;
        using PropStretch = DevTools::Viewer::Animator::Type::PropStretch;
        using Scene = DevTools::Viewer::Animator::Type::Scene;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using PropStore = DevTools::Viewer::Animator::State::PropStore;

    public:
        PropUIService(AnimatorStore& animatorStore, PropStore& propStore, ClockStore& clockStore, const ActorFrameStore& actorStore, const ClipStore& clipStore,
            GameCameraService& gameCameraService) :
            m_AnimatorStore(animatorStore), m_PropStore(propStore), m_ActorStore(actorStore), m_ClipStore(clipStore), m_GameCameraService(gameCameraService),
            m_TimeUIService(clockStore) {}
        ~PropUIService() = default;

        PropUIService(const PropUIService&) = delete;
        auto operator=(const PropUIService&) -> PropUIService& = delete;

        auto Draw(const Scene& scene) -> void;

    private:
        AnimatorStore& m_AnimatorStore;
        PropStore& m_PropStore;
        const ActorFrameStore& m_ActorStore;
        const ClipStore& m_ClipStore;
        GameCameraService& m_GameCameraService;
        TimeUIService m_TimeUIService;

        std::uint32_t m_SelectedProp{ 0 };
        // The objects there were, to pick a new one when it comes.
        std::size_t m_KnownProps{ 0 };
        // The node an object is grabbed with.
        std::string m_Node{ "b_r_hand" };

        auto DrawProp(const Scene& scene, Prop prop) -> void;

        // Whether it is drawn, or why not, and the button that tries it the first time.
        auto DrawTry(const Prop& prop) -> void;

        // return: Whether something changed, as the ones below.
        auto DrawPlace(Prop& prop) -> bool;
        auto DrawActor(const Scene& scene, const ClipLibrary& library, Prop& prop) -> bool;

        // The time the object follows, and the buttons that start a stretch there.
        auto DrawTime(const Scene& scene, const ClipLibrary& library, const std::optional<PropMoment>& moment, Prop& prop) -> bool;
        auto DrawActions(const PropMoment& moment, Prop& prop) -> bool;
        auto DrawStretches(const std::optional<PropMoment>& moment, Prop& prop) -> bool;

        // return: Whether it changed. isDeleted says that its button to delete it was pressed.
        // param first, last: Between which seconds it can start.
        auto DrawStretch(PropStretch& stretch, float first, float last, bool& isDeleted) -> bool;

        // Asks for a copy of what the camera looks at. Nothing without a camera.
        auto RequestCopy() -> void;
    };
}
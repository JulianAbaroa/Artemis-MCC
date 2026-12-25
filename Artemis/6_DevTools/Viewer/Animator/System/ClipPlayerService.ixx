export module DevTools.Viewer.Animator.System:ClipPlayerService;
import :ClipPlayer;

import Common.Log.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import Animation.Clip.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // Plays the clips of the actors (AN.2b) for the engine path, which calls it through EntryInjectionService::SetClipPlayer. It reads no file: the clips come from
    // ClipStore and their corrections (AN.5b) from CorrectionStore. A model is joined to the skeleton once, and a clip to a model once. It also says where the objects of the scene are (AN.3e), for they go with the
    // actors and their time (AN.5b, the one of ClockStore), through EntryInjectionService::SetPropPlacer.
    // note: Render thread only, inside the hook of the pass list.
    class ClipPlayerService
    {
    private:
        using Log = Common::Log::System::Log;
        using ActorClipRequest = Engine::Render::DrawCapture::Type::ActorClipRequest;
        using BoneMatrix = Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
        using PropPlace = Engine::Render::DrawCapture::Type::PropPlace;
        using PropRequest = Engine::Render::DrawCapture::Type::PropRequest;
        using AnimationClip = Animation::Clip::Type::AnimationClip;
        using ActorPlayer = DevTools::Viewer::Animator::Type::ActorPlayer;
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;
        using ClipMoment = DevTools::Viewer::Animator::Type::ClipMoment;
        using ClipRig = DevTools::Viewer::Animator::Type::ClipRig;
        using CorrectionLibrary = DevTools::Viewer::Animator::Type::CorrectionLibrary;
        using CorrectionsByClip = DevTools::Viewer::Animator::Type::CorrectionsByClip;
        using PoseEdit = DevTools::Viewer::Animator::Type::PoseEdit;
        using ActorModelStore = DevTools::Viewer::Animator::State::ActorModelStore;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using CorrectionStore = DevTools::Viewer::Animator::State::CorrectionStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;
        using PropStore = DevTools::Viewer::Animator::State::PropStore;

    public:
        ClipPlayerService(Log& log, const ClipStore& store, PoseEditStore& editStore, PropStore& propStore, ClockStore& clockStore,
            ActorModelStore& modelStore, const CorrectionStore& correctionStore) :
            m_Log(log), m_Store(store), m_EditStore(editStore), m_PropStore(propStore), m_ClockStore(clockStore), m_ModelStore(modelStore),
            m_CorrectionStore(correctionStore) {}
        ~ClipPlayerService() = default;

        ClipPlayerService(const ClipPlayerService&) = delete;
        auto operator=(const ClipPlayerService&) -> ClipPlayerService& = delete;

        // Moves the clip of an actor on and writes its pose into the nodes of its biped. The actor of PoseEditStore holds the pose that is edited instead.
        // One that has no clip to play is left as it is. The model of both goes to ActorModelStore.
        // return: Why the actor stays as it was, with nothing written, or empty.
        auto Play(const ActorClipRequest& request, std::span<BoneMatrix> nodes) -> std::string;

        // return: Where an object is in this frame, after its actor was moved. It is also kept in PropStore for the panel.
        auto Place(const PropRequest& request) -> PropPlace;

    private:
        Log& m_Log;
        const ClipStore& m_Store;
        PoseEditStore& m_EditStore;
        PropStore& m_PropStore;
        ClockStore& m_ClockStore;
        ActorModelStore& m_ModelStore;
        const CorrectionStore& m_CorrectionStore;

        std::shared_ptr<const ClipLibrary> m_Library{ std::make_shared<const ClipLibrary>() };
        std::shared_ptr<const CorrectionLibrary> m_Corrections{ std::make_shared<const CorrectionLibrary>() };
        std::shared_ptr<const CorrectionsByClip> m_CorrectionsByClip{};
        // The models joined to the skeleton, by definition, of the match with this number.
        std::unordered_map<std::uint32_t, ClipRig> m_Rigs{};
        std::uint32_t m_Match{ 0 };
        std::vector<ActorPlayer> m_Players{};

        // Does what ClockStore has for the time of an actor.
        // return: Whether it is at the second that was asked for, and does not move on in this frame.
        // param clip: The clip of the actor, null when there is none.
        auto MoveTime(ActorPlayer& player, const ActorClipRequest& request, const AnimationClip* clip) -> bool;

        // Writes the pose that is edited. The first time it is the one the actor had, or the rest of one that was not playing a clip.
        // param moment: The second of the clip the actor is at, or nothing when more than a clip moves it.
        auto HoldPose(const PoseEdit& edit, const ClipRig& rig, const ActorClipRequest& request, std::optional<ClipMoment> moment, std::span<BoneMatrix> nodes) -> std::string;

        // return: The model of an actor joined to the skeleton, null when there is no skeleton. Its Body says whether it can play.
        auto RigOf(const ActorClipRequest& request) -> ClipRig*;

        // Takes the last clips and corrections, and forgets the models of another match or skeleton and the actors of another match.
        auto Refresh(std::uint32_t match) -> void;
    };
}
export module DevTools.Viewer.Animator.System:ClipPlayerService;
import :ClipPlayer;

import Common.Log.System;
import Engine.Render.DrawCapture.Type;
import Blam.Layout.Object.Type;
import DevTools.Viewer.Animator.Type;
import DevTools.Viewer.Animator.State;
import std;

export namespace DevTools::Viewer::Animator::System
{
    // Plays the clips of the actors (AN.2b) for the engine path, which calls it through EntryInjectionService::SetClipPlayer. It reads no file: the clips come from
    // ClipStore. A model is joined to the skeleton once, and a clip to a model once.
    // note: Render thread only, inside the hook of the pass list.
    class ClipPlayerService
    {
    private:
        using Log = Common::Log::System::Log;
        using ActorClipRequest = Engine::Render::DrawCapture::Type::ActorClipRequest;
        using BoneMatrix = Blam::Layout::Object::Type::BoneMatrix::BoneMatrix;
        using ActorPlayer = DevTools::Viewer::Animator::Type::ActorPlayer;
        using ClipLibrary = DevTools::Viewer::Animator::Type::ClipLibrary;
        using ClipRig = DevTools::Viewer::Animator::Type::ClipRig;
        using PoseEdit = DevTools::Viewer::Animator::Type::PoseEdit;
        using ClipStore = DevTools::Viewer::Animator::State::ClipStore;
        using PoseEditStore = DevTools::Viewer::Animator::State::PoseEditStore;

    public:
        ClipPlayerService(Log& log, const ClipStore& store, PoseEditStore& editStore) : m_Log(log), m_Store(store), m_EditStore(editStore) {}
        ~ClipPlayerService() = default;

        ClipPlayerService(const ClipPlayerService&) = delete;
        auto operator=(const ClipPlayerService&) -> ClipPlayerService& = delete;

        // Moves the clip of an actor on and writes its pose into the nodes of its biped. The actor of PoseEditStore holds the pose that is edited instead.
        // return: Why the actor stays as it was, with nothing written, or empty.
        auto Play(const ActorClipRequest& request, std::span<BoneMatrix> nodes) -> std::string;

    private:
        Log& m_Log;
        const ClipStore& m_Store;
        PoseEditStore& m_EditStore;

        std::shared_ptr<const ClipLibrary> m_Library{ std::make_shared<const ClipLibrary>() };
        // The models joined to the skeleton, by definition, of the match with this number.
        std::unordered_map<std::uint32_t, ClipRig> m_Rigs{};
        std::uint32_t m_Match{ 0 };
        std::vector<ActorPlayer> m_Players{};

        // Writes the pose that is edited. The first time it is the one the actor had, or the rest of one that was not playing a clip.
        auto HoldPose(const PoseEdit& edit, const ClipRig& rig, const ActorClipRequest& request, std::span<BoneMatrix> nodes) -> std::string;

        // Takes the last clips, and forgets the models of another match or skeleton and the actors of another match.
        auto Refresh(std::uint32_t match) -> void;
    };
}
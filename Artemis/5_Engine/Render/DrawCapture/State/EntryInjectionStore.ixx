export module Engine.Render.DrawCapture.State:Injection;

import Engine.Render.DrawCapture.Type;
import Blam.Layout.Pose.Type;
import std;

namespace
{
    using Blam::Layout::Pose::Type::PosePart;
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::FarPartLimits;
    using Engine::Render::DrawCapture::Type::GhostLodLimits;
    using Engine::Render::DrawCapture::Type::GhostPoseOptions;

    using Engine::Render::DrawCapture::Type::k_HalfRateDistance;
    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the render entries (RE-H1) share between the panel and the render thread: whether the ghosts of the theater are drawn as objects of the engine,
    // whether their times are logged, the requests of the panel, and
    // the status of the last frame.
    // note: The requests are atomics, read by the pass list hook without a lock. The status has a mutex. Nothing here is saved in the settings.
    class EntryInjectionStore
    {
    public:
        EntryInjectionStore() = default;
        ~EntryInjectionStore() = default;

        EntryInjectionStore(const EntryInjectionStore&) = delete;
        auto operator=(const EntryInjectionStore&) -> EntryInjectionStore& = delete;

        // Draws the ghosts of the theater (GhostFrameStore) as objects of the engine or not. Off by default, and turned off when the engine is unhooked.
        auto SetDrawingGhosts(bool isDrawingGhosts) -> void;
        auto IsDrawingGhosts() const -> bool;

        // Leaves out the small parts of a ghost (the knife, the armor ability, the weapons) past a distance, seen at normal zoom (GL1, DA0437). On by default.
        auto SetDroppingFarParts(bool isDroppingFarParts) -> void;
        auto IsDroppingFarParts() const -> bool;

        // The distance in wu past which a part is dropped. Unknown has none (never dropped), setting it does nothing.
        auto SetFarPartLimit(PosePart part, float distance) -> void;
        auto GetFarPartLimits() const -> FarPartLimits;

        // Prepares the objects of a far ghost (see HalfRateDistance) in one frame of every two, and draws them the other frame with what the frame before
        // built (GL2, DA0438). On by default.
        auto SetHalvingFarGhosts(bool isHalvingFarGhosts) -> void;
        auto IsHalvingFarGhosts() const -> bool;

        // The distance in wu, at normal zoom, past which the biped of a ghost makes it far.
        auto SetHalfRateDistance(float distance) -> void;
        auto GetHalfRateDistance() const -> float;

        // Draws the far ghost objects with simplified meshes of their own (GhostLod, GR0), each at the level GetGhostLodLimits allows. Off by default.
        auto SetUsingGhostLod(bool isUsingGhostLod) -> void;
        auto IsUsingGhostLod() const -> bool;

        // The most error on screen, in pixels, a level of the own LOD may have (GhostLodLimits::MaxPixels). Clamped to 0 to k_GhostLodMaxPixels, the default
        // when it is not finite.
        auto SetGhostLodMaxPixels(float pixels) -> void;

        // Draws the ghost objects of one definition, team and cell as one (GhostInstancing, R2a): the engine draws the first object of each group and each of its
        // draws is made instanced for the whole group, which takes the light of that first object. Off by default, not saved.
        auto SetInstancing(bool isInstancing) -> void;
        auto IsInstancing() const -> bool;

        // Skins every vertex of the instanced ghosts with the first bone of its object (a test of what the bones cost on the GPU: the ghosts are drawn rigid).
        // Off by default, not saved.
        auto SetOneBoneSkinning(bool isOneBoneSkinning) -> void;
        auto IsOneBoneSkinning() const -> bool;

        // Leaves the ghost objects out of the view unbuilt and unprepared, not only undrawn. On by default, not saved.
        auto SetSkippingUnseenGhosts(bool isSkippingUnseenGhosts) -> void;
        auto IsSkippingUnseenGhosts() const -> bool;

        // Writes the change colors of each ghost object to its block of render state when the block holds the ones of another object (the slot passed to another ghost).
        // On by default, not saved.
        auto SetCorrectingBlockColors(bool isCorrectingBlockColors) -> void;
        auto IsCorrectingBlockColors() const -> bool;

        // Copies the palettes of the frame from the buffer the CPU writes to one in video memory before the rows of the instanced ghosts are built from them (GR9b F).
        // On by default, not saved.
        auto SetCopyingGhostPalettes(bool isCopyingGhostPalettes) -> void;
        auto IsCopyingGhostPalettes() const -> bool;

        // Builds the palettes of the instanced ghosts that come from their nodes on the GPU, so only the nodes are uploaded (GR9b G). It works only with the copy of the
        // palettes to video memory on. Off by default (TV.8: a draw whose rows are built on the CPU has bones a little different from the ones of the GPU, so a piece
        // whose passes took one of each has two poses, the probable cause of the triangles that flicker), not saved.
        auto SetSkinningGhostPalettes(bool isSkinningGhostPalettes) -> void;
        auto IsSkinningGhostPalettes() const -> bool;

        // The size in wu of the cells of the groups (0 puts every object of a definition and team in one group, whatever its place). Clamped to 0 to 1000.
        auto SetInstanceCellSize(float size) -> void;
        auto GetInstanceCellSize() const -> float;
        auto GetGhostLodLimits() const -> GhostLodLimits;

        // Writes the times of the ghosts averaged over each window of k_TimingWindowSeconds to the log. Off by default.
        auto SetLoggingTimings(bool isLoggingTimings) -> void;
        auto IsLoggingTimings() const -> bool;

        // Asks to forget the templates of the theater, so they are taken again from the entries of the game. The render thread takes the request.
        auto RequestTemplateReset() -> void;
        auto TakeTemplateResetRequest() -> bool;

        // Asks to write every used entry of the next color pass to the log. The render thread takes the request.
        auto RequestEntryLog() -> void;
        auto TakeEntryLogRequest() -> bool;

        // GR9a: asks for the dump of the vertex format of the instanced ghosts (a text file in the captures folder). The render thread takes the request.
        auto RequestVertexDump() -> void;
        auto TakeVertexDumpRequest() -> bool;

        // Asks to forget the peaks since the last reset. The render thread takes the request at its next frame.
        auto RequestReset() -> void;
        auto TakeResetRequest() -> bool;

        // POSE.1: the custom pose the theater asks for its bipeds (PoseKind::None keeps the recorded poses).
        auto SetGhostPoseOptions(const GhostPoseOptions& options) -> void;
        auto GetGhostPoseOptions() const -> GhostPoseOptions;

        // POSE.1: asks the engine path to write the skeleton of the first biped of the theater (nodes, parents, rest pose, rig) to the log once.
        auto RequestSkeletonLog() -> void;
        auto TakeSkeletonLogRequest() -> bool;

        auto PublishStatus(const EntryInjectionStatus& status) -> void;
        auto GetStatus() const -> EntryInjectionStatus;

    private:
        std::atomic<bool> m_IsDrawingGhosts{ false };
        std::atomic<bool> m_IsResetRequested{ false };
        std::atomic<bool> m_IsEntryLogRequested{ false };
        std::atomic<bool> m_IsVertexDumpRequested{ false };
        std::atomic<bool> m_IsTemplateResetRequested{ false };
        std::atomic<bool> m_IsLoggingTimings{ false };
        std::atomic<bool> m_IsDroppingFarParts{ true };
        std::atomic<float> m_OtherChildLimit{ FarPartLimits{}.OtherChild };
        std::atomic<float> m_ArmorAbilityLimit{ FarPartLimits{}.ArmorAbility };
        std::atomic<float> m_UnequippedWeaponLimit{ FarPartLimits{}.UnequippedWeapon };
        std::atomic<float> m_EquippedWeaponLimit{ FarPartLimits{}.EquippedWeapon };
        std::atomic<bool> m_IsHalvingFarGhosts{ true };
        std::atomic<float> m_HalfRateDistance{ k_HalfRateDistance };
        std::atomic<bool> m_IsUsingGhostLod{ true };
        std::atomic<bool> m_IsInstancing{ true };
        std::atomic<bool> m_IsOneBoneSkinning{ false };
        std::atomic<bool> m_IsSkippingUnseenGhosts{ true };
        std::atomic<bool> m_IsCorrectingBlockColors{ true };
        std::atomic<bool> m_IsCopyingGhostPalettes{ true };
        std::atomic<bool> m_IsSkinningGhostPalettes{ false };
        std::atomic<float> m_InstanceCellSize{ k_InstanceCellSize };
        std::atomic<float> m_LodMaxPixels{ GhostLodLimits{}.MaxPixels };

        std::atomic<bool> m_IsSkeletonLogRequested{ false };

        mutable std::mutex m_Mutex{};
        EntryInjectionStatus m_Status{};
        GhostPoseOptions m_PoseOptions{};
    };
}
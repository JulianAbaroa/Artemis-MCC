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
    using Engine::Render::DrawCapture::Type::InjectionPass;

    using Engine::Render::DrawCapture::Type::k_DefaultInjectionPasses;
    using Engine::Render::DrawCapture::Type::k_HalfRateDistance;
    using Engine::Render::DrawCapture::Type::k_InstanceCellSize;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the render entries (RE-H1) share between the panel and the render thread: whether the ghosts of the theater are drawn as objects of the engine, in
    // which passes, whether they are culled, whether they share one slot of the palette cache, whether their times are logged, the requests of the panel, and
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

        // Draws the ghosts in the pass or not. Depth, albedo and color by default.
        auto SetPass(InjectionPass pass, bool isEnabled) -> void;
        auto IsPassEnabled(InjectionPass pass) const -> bool;

        // Leaves out the ghost objects outside the view of the camera the pass draws with. On by default.
        auto SetCulling(bool isCulling) -> void;
        auto IsCulling() const -> bool;

        // Draws the ghosts with one slot of the palette cache for all of them: each palette is taken out of the cache after the engine builds the entry and copied
        // back into the slot before each draw, so the cache no longer limits them to about 50 spartans. Off by default.
        auto SetSharingPalette(bool isSharingPalette) -> void;
        auto IsSharingPalette() const -> bool;

        // Leaves out the small parts of a ghost (the knife, the armor ability, the weapons) past a distance, seen at normal zoom (GL1, D437). On by default.
        auto SetDroppingFarParts(bool isDroppingFarParts) -> void;
        auto IsDroppingFarParts() const -> bool;

        // The distance in wu past which a part is dropped. Unknown has none (never dropped), setting it does nothing.
        auto SetFarPartLimit(PosePart part, float distance) -> void;
        auto GetFarPartLimits() const -> FarPartLimits;

        // Prepares the objects of a far ghost (see HalfRateDistance) in one frame of every two, and draws them the other frame with what the frame before
        // built (GL2, D438). Only works while the ghosts share one palette slot. On by default.
        auto SetHalvingFarGhosts(bool isHalvingFarGhosts) -> void;
        auto IsHalvingFarGhosts() const -> bool;

        // The distance in wu, at normal zoom, past which the biped of a ghost makes it far.
        auto SetHalfRateDistance(float distance) -> void;
        auto GetHalfRateDistance() const -> float;

        // Draws the far ghost objects with simplified meshes of their own (GhostLod, GR0), from the distances of GetGhostLodLimits. Off by default.
        auto SetUsingGhostLod(bool isUsingGhostLod) -> void;
        auto IsUsingGhostLod() const -> bool;

        // The distance in wu, at normal zoom, from which each level is used (0 to 2: Half, Fifth, Twelfth). Another level does nothing.
        auto SetGhostLodLimit(std::size_t level, float distance) -> void;

        // A test of what the ghosts cost: each draw of a ghost object draws one triangle only, so the engine and the driver work as always and the GPU has
        // almost no geometry. Off by default, not saved.
        auto SetDrawingOneTriangle(bool isDrawingOneTriangle) -> void;
        auto IsDrawingOneTriangle() const -> bool;

        // Draws the ghost objects of one definition, team and cell as one (GhostInstancing, R2a): the engine draws the first object of each group and each of its
        // draws is made instanced for the whole group, which takes the light of that first object. Needs the shared palette slot. Off by default, not saved.
        auto SetInstancing(bool isInstancing) -> void;
        auto IsInstancing() const -> bool;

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

        // Asks to forget the peaks since the last reset. The render thread takes the request at its next frame.
        auto RequestReset() -> void;
        auto TakeResetRequest() -> bool;

        auto PublishStatus(const EntryInjectionStatus& status) -> void;
        auto GetStatus() const -> EntryInjectionStatus;

    private:
        std::atomic<bool> m_IsDrawingGhosts{ false };
        std::atomic<bool> m_IsResetRequested{ false };
        std::atomic<bool> m_IsEntryLogRequested{ false };
        std::atomic<bool> m_IsTemplateResetRequested{ false };
        std::atomic<std::uint8_t> m_Passes{ k_DefaultInjectionPasses };
        std::atomic<bool> m_IsCulling{ true };
        std::atomic<bool> m_IsSharingPalette{ false };
        std::atomic<bool> m_IsLoggingTimings{ false };
        std::atomic<bool> m_IsDroppingFarParts{ true };
        std::atomic<float> m_OtherChildLimit{ FarPartLimits{}.OtherChild };
        std::atomic<float> m_ArmorAbilityLimit{ FarPartLimits{}.ArmorAbility };
        std::atomic<float> m_UnequippedWeaponLimit{ FarPartLimits{}.UnequippedWeapon };
        std::atomic<float> m_EquippedWeaponLimit{ FarPartLimits{}.EquippedWeapon };
        std::atomic<bool> m_IsHalvingFarGhosts{ true };
        std::atomic<float> m_HalfRateDistance{ k_HalfRateDistance };
        std::atomic<bool> m_IsUsingGhostLod{ false };
        std::atomic<bool> m_IsDrawingOneTriangle{ false };
        std::atomic<bool> m_IsInstancing{ false };
        std::atomic<float> m_InstanceCellSize{ k_InstanceCellSize };
        std::atomic<float> m_LodHalfLimit{ GhostLodLimits{}.Half };
        std::atomic<float> m_LodFifthLimit{ GhostLodLimits{}.Fifth };
        std::atomic<float> m_LodTwelfthLimit{ GhostLodLimits{}.Twelfth };

        mutable std::mutex m_Mutex{};
        EntryInjectionStatus m_Status{};
    };
}
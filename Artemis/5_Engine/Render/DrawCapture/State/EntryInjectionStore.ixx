export module Engine.Render.DrawCapture.State:Injection;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::InjectionPass;
    using Engine::Render::DrawCapture::Type::InjectionSlot;
    using Engine::Render::DrawCapture::Type::InjectionSource;

    using Engine::Render::DrawCapture::Type::k_DefaultGroupRadius;
    using Engine::Render::DrawCapture::Type::k_DefaultInjectionPasses;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the entry injection test (TEMPORAL RE-H1) shares between the panel and the render thread: whether it injects, what (copies or the ghosts of the
    // theater), how many copies, how far apart, how they get their palette, in which passes, which entry they copy, and the status of the last frame.
    // note: The requests are atomics, read by the pass list hook without a lock. The status has a mutex. Nothing here is saved in the settings.
    class EntryInjectionStore
    {
    public:
        EntryInjectionStore() = default;
        ~EntryInjectionStore() = default;

        EntryInjectionStore(const EntryInjectionStore&) = delete;
        auto operator=(const EntryInjectionStore&) -> EntryInjectionStore& = delete;

        // Turns the injection on or off. Off by default, and turned off when the engine is unhooked.
        auto SetInjecting(bool isInjecting) -> void;
        auto IsInjecting() const -> bool;

        // Copies drawn per pass, kept between 1 and k_MaxInjectedEntries.
        auto SetCount(std::uint32_t count) -> void;
        auto GetCount() const -> std::uint32_t;

        // Distance between two copies on the grid, in world units.
        auto SetSpacing(float spacing) -> void;
        auto GetSpacing() const -> float;

        auto SetSlot(InjectionSlot slot) -> void;
        auto GetSlot() const -> InjectionSlot;

        // Draws the copies in the pass or not. Depth, albedo and color by default.
        auto SetPass(InjectionPass pass, bool isEnabled) -> void;
        auto IsPassEnabled(InjectionPass pass) const -> bool;

        // The entry of the table the copies are made of, or -1 for the visible entry with the most matrices.
        auto SetSourceIndex(std::int32_t index) -> void;
        auto GetSourceIndex() const -> std::int32_t;

        // The radius around the source, in world units, of the entries copied with it (a spartan and what it carries). 0 copies the source alone.
        auto SetGroupRadius(float radius) -> void;
        auto GetGroupRadius() const -> float;

        // Leaves out the copies outside the view of the camera the pass draws with. On by default.
        auto SetCulling(bool isCulling) -> void;
        auto IsCulling() const -> bool;

        // Keeps drawing the copies of the last source while it is out of view, as they were when it was last seen. On by default.
        auto SetHolding(bool isHolding) -> void;
        auto IsHolding() const -> bool;

        // Draws copies of a group of visible entries (by default) or the ghosts of the theater from their recorded poses.
        auto SetSource(InjectionSource source) -> void;
        auto GetSource() const -> InjectionSource;

        // Asks to forget the templates of the theater, so they are taken again from the entries of the game. The render thread takes the request.
        auto RequestTemplateReset() -> void;
        auto TakeTemplateResetRequest() -> bool;

        // The probe of the fake object (Diseno A24): one ghost prepared by the engine itself from a fake table of objects.
        auto SetFakeObjectTest(bool isOn) -> void;
        auto IsFakeObjectTest() const -> bool;

        // Asks to write every used entry of the next color pass to the log. The render thread takes the request.
        auto RequestEntryLog() -> void;
        auto TakeEntryLogRequest() -> bool;

        // Asks to forget the peaks since the last reset. The render thread takes the request at its next frame.
        auto RequestReset() -> void;
        auto TakeResetRequest() -> bool;

        auto PublishStatus(const EntryInjectionStatus& status) -> void;
        auto GetStatus() const -> EntryInjectionStatus;

    private:
        std::atomic<bool> m_IsInjecting{ false };
        std::atomic<bool> m_IsResetRequested{ false };
        std::atomic<bool> m_IsEntryLogRequested{ false };
        std::atomic<bool> m_IsTemplateResetRequested{ false };
        std::atomic<bool> m_IsFakeObjectTest{ false };
        std::atomic<InjectionSource> m_Source{ InjectionSource::Copies };
        std::atomic<std::uint32_t> m_Count{ 1 };
        std::atomic<float> m_Spacing{ 1.5f };
        std::atomic<InjectionSlot> m_Slot{ InjectionSlot::Own };
        std::atomic<std::uint8_t> m_Passes{ k_DefaultInjectionPasses };
        std::atomic<std::int32_t> m_SourceIndex{ -1 };
        std::atomic<float> m_GroupRadius{ k_DefaultGroupRadius };
        std::atomic<bool> m_IsCulling{ true };
        std::atomic<bool> m_IsHolding{ true };

        mutable std::mutex m_Mutex{};
        EntryInjectionStatus m_Status{};
    };
}
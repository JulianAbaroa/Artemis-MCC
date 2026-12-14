export module Engine.Render.DrawCapture.State:Injection;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::EntryInjectionStatus;
    using Engine::Render::DrawCapture::Type::InjectionPass;

    using Engine::Render::DrawCapture::Type::k_DefaultInjectionPasses;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the render entries (RE-H1) share between the panel and the render thread: whether the ghosts of the theater are drawn as objects of the engine, in
    // which passes, whether they are culled, the requests of the panel, and the status of the last frame.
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

        mutable std::mutex m_Mutex{};
        EntryInjectionStatus m_Status{};
    };
}
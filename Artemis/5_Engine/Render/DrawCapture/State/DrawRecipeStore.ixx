export module Engine.Render.DrawCapture.State:Recipe;

import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;

    using Engine::Render::DrawCapture::Type::k_RecipeAllHooks;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the recipe emission shares between the panel, the hooks and the render thread (TEMPORAL RE-G2d.B, D425): whether it emits, whether it hides the
    // target, and the status the panel shows. The number of ghosts and the offset are the ones of the clone (DrawCloneStore).
    // note: The two requests are atomics, read by the hooks without a lock. The status has a mutex. Nothing here is saved in the settings.
    class DrawRecipeStore
    {
    public:
        DrawRecipeStore() = default;
        ~DrawRecipeStore() = default;

        DrawRecipeStore(const DrawRecipeStore&) = delete;
        auto operator=(const DrawRecipeStore&) -> DrawRecipeStore& = delete;

        // Turns the emission on or off. The render thread turns it off by itself (stop, failure).
        auto SetEmitting(bool isEmitting) -> void;
        auto IsEmitting() const -> bool;

        // Asks to hide the target of the recipe while it is emitted (the original disappears and the ghosts stay). Let go when the emission stops.
        auto SetHideTarget(bool isHidden) -> void;
        auto IsHideTarget() const -> bool;

        // The hooks that follow the targets that are NOT installed (bits of k_RecipeHook*). All of them until the detour installs them: without all three the
        // emission would run on bindings it did not see, so the service refuses.
        auto SetMissingHooks(std::uint32_t mask) -> void;
        auto GetMissingHooks() const -> std::uint32_t;

        auto PublishStatus(const DrawRecipeStatus& status) -> void;
        auto GetStatus() const -> DrawRecipeStatus;

    private:
        std::atomic<bool> m_IsEmitting{ false };
        std::atomic<bool> m_IsHideTarget{ false };
        std::atomic<std::uint32_t> m_MissingHooks{ k_RecipeAllHooks };

        mutable std::mutex m_Mutex{};
        DrawRecipeStatus m_Status{};
    };
}
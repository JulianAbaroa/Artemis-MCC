export module Engine.Render.DrawCapture.State:Recipe;

import Common.Math.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Math::Type::Vec3;

    using Engine::Render::DrawCapture::Type::DrawRecipeStatus;
    using Engine::Render::DrawCapture::Type::GhostPlacement;
    using Engine::Render::DrawCapture::Type::RecipeSwitches;

    using Engine::Render::DrawCapture::Type::k_RecipeAllHooks;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the recipe emission shares between the panel, the hooks and the render thread (TEMPORAL RE-G2d.B, D425): whether it emits, whether it hides the
    // target, how many ghosts and how far apart, and the status the panel shows.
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

        // Ghosts of the recipe outside the theater, kept between 1 and k_MaxClones.
        auto SetCount(std::uint32_t count) -> void;
        auto GetCount() const -> std::uint32_t;

        // Offset between a ghost and the next, in world units: ghost i is moved by i times it.
        auto SetOffset(const Vec3& offset) -> void;
        auto GetOffset() const -> Vec3;

        // Where the ghosts go (IN.1): on a line (default) or on a grid.
        auto SetPlacement(GhostPlacement placement) -> void;
        auto GetPlacement() const -> GhostPlacement;

        // IN.1 C: draws the ghosts of each draw in batches with one instanced call (the vertex shaders patched to read the palette of their instance) and not with a call
        // per ghost. Off by default.
        auto SetInstanced(bool isInstanced) -> void;
        auto IsInstanced() const -> bool;

        // Asks for the dump of the vertex shaders of the recipe (IN.1 B). The render thread takes the request at its next Present.
        auto RequestShaderDump() -> void;
        auto TakeShaderDumpRequest() -> bool;

        // The hooks that follow the targets that are NOT installed (bits of k_RecipeHook*). All of them until the detour installs them: without all three the
        // emission would run on bindings it did not see, so the service refuses.
        auto SetMissingHooks(std::uint32_t mask) -> void;
        auto GetMissingHooks() const -> std::uint32_t;

        // The switches of the panel: a whole shape or a single draw of the recipe left out of the emission (all on by default, forgotten when a recipe is made).
        auto SetShapeEnabled(std::uint32_t shape, bool isEnabled) -> void;
        auto SetDrawEnabled(std::uint32_t shape, std::uint32_t draw, bool isEnabled) -> void;
        auto SetDrawOldPath(std::uint32_t shape, std::uint32_t draw, bool isOldPath) -> void;
        auto ClearSwitches() -> void;
        auto GetSwitches() const -> RecipeSwitches;

        // return: A number that goes up at each change of the switches, so the render thread copies them only when they changed.
        auto GetSwitchVersion() const -> std::uint64_t;

        auto PublishStatus(const DrawRecipeStatus& status) -> void;
        auto GetStatus() const -> DrawRecipeStatus;

    private:
        std::atomic<bool> m_IsEmitting{ false };
        std::atomic<bool> m_IsHideTarget{ false };
        std::atomic<bool> m_IsShaderDumpRequested{ false };
        std::atomic<bool> m_IsInstanced{ false };
        std::atomic<std::uint32_t> m_Count{ 1 };
        std::atomic<float> m_OffsetX{ 1.0f };
        std::atomic<float> m_OffsetY{ 0.0f };
        std::atomic<float> m_OffsetZ{ 0.0f };
        std::atomic<GhostPlacement> m_Placement{ GhostPlacement::Line };
        std::atomic<std::uint32_t> m_MissingHooks{ k_RecipeAllHooks };
        std::atomic<std::uint64_t> m_SwitchVersion{ 0 };

        mutable std::mutex m_Mutex{};
        DrawRecipeStatus m_Status{};
        RecipeSwitches m_Switches{};
    };
}
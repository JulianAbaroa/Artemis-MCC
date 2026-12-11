export module Engine.Render.DrawCapture.State:Capture;

import Common.Engine.Type;
import Engine.Render.DrawCapture.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;

    using Engine::Render::DrawCapture::Type::DrawCaptureMode;
    using Engine::Render::DrawCapture::Type::DrawCaptureStatus;
    using Engine::Render::DrawCapture::Type::k_NoPassMark;
}

export namespace Engine::Render::DrawCapture::State
{
    // What the draw capture shares between the panel, the draw hooks and the render thread (TEMPORAL RE-G2a): the request, the mode the draw hooks read, the
    // status the panel shows and the marks of the thread that draws (the pass of the game in progress, and whether the overlay is drawing).
    // note: The request, the cancel and the mode are atomics, the status has a mutex. The marks are thread local: each thread sees only its own, and a draw of
    // another thread never carries the pass of the render thread.
    class DrawCaptureStore
    {
    public:
        DrawCaptureStore() = default;
        ~DrawCaptureStore() = default;

        DrawCaptureStore(const DrawCaptureStore&) = delete;
        auto operator=(const DrawCaptureStore&) -> DrawCaptureStore& = delete;

        // Sets the pass mark of the thread for as long as it lives and puts the previous one back at the end, so passes can nest.
        class PassScope
        {
        public:
            explicit PassScope(std::int32_t mark) : m_Previous(s_Pass)
            {
                s_Pass = mark;
            }
            ~PassScope()
            {
                s_Pass = m_Previous;
            }

            PassScope(const PassScope&) = delete;
            auto operator=(const PassScope&) -> PassScope& = delete;

        private:
            std::int32_t m_Previous{ 0 };
        };

        // Marks the thread as drawing the overlay for as long as it lives, so the capture does not take those draws.
        class OverlayScope
        {
        public:
            OverlayScope() : m_IsPrevious(s_IsOverlay)
            {
                s_IsOverlay = true;
            }
            ~OverlayScope()
            {
                s_IsOverlay = m_IsPrevious;
            }

            OverlayScope(const OverlayScope&) = delete;
            auto operator=(const OverlayScope&) -> OverlayScope& = delete;

        private:
            bool m_IsPrevious{ false };
        };

        // Asks for a capture of the object. Does nothing for no handle.
        auto Request(std::uint32_t target) -> void;

        // Asks for a capture of the object that ends in a recipe (RE-G2d.B): the same capture, and when it is done the service puts the capture of the recipe
        // for the emitter to take. Does nothing for no handle.
        auto RequestRecipe(std::uint32_t target) -> void;

        // P6: asks for the capture of an object to add to the recipe there is (a flag): a recipe capture whose result says IsAddition. Does nothing for no handle.
        auto RequestRecipeAddition(std::uint32_t target) -> void;

        // return: Whether the request just taken was for a recipe. The flag is taken.
        auto TakeRecipeRequested() -> bool;

        // return: Whether the recipe request just taken was an addition. The flag is taken.
        auto TakeAdditionRequested() -> bool;

        // The finished capture of a recipe, for the emitter. A new one replaces one that was not taken.
        auto PutRecipeCapture(Engine::Render::DrawCapture::Type::RecipeCapture&& capture) -> void;

        // return: The capture of a recipe if there is one, and forgets it.
        auto TakeRecipeCapture() -> std::optional<Engine::Render::DrawCapture::Type::RecipeCapture>;

        // return: The object of the pending request, or nothing. The request is taken.
        auto TakeRequest() -> std::optional<std::uint32_t>;

        // Asks to stop the capture in progress, the object is shown again.
        auto Cancel() -> void;
        auto TakeCancel() -> bool;

        // Whether a capture is in progress (started, not Done or Failed), set by the capture at each frame boundary. The clone pauses while it is.
        auto SetRunning(bool isRunning) -> void;
        auto IsRunning() const -> bool;

        // The mode the draw hooks work in, set by the capture at each frame boundary.
        auto SetMode(DrawCaptureMode mode) -> void;
        auto GetMode() const -> DrawCaptureMode;

        auto PublishStatus(const DrawCaptureStatus& status) -> void;
        auto GetStatus() const -> DrawCaptureStatus;

        // return: The pass mark of the calling thread, k_NoPassMark outside every pass.
        auto GetPass() const -> std::int32_t;

        // return: Whether the calling thread is drawing the overlay.
        auto IsOverlay() const -> bool;

    private:
        static inline thread_local std::int32_t s_Pass{ k_NoPassMark };
        static inline thread_local bool s_IsOverlay{ false };

        std::atomic<std::uint32_t> m_Request{ k_NoHandle };
        std::atomic<bool> m_IsRecipeRequested{ false };
        std::atomic<bool> m_IsAdditionRequested{ false };
        std::atomic<bool> m_IsCancelPending{ false };
        std::atomic<bool> m_IsRunning{ false };
        std::atomic<DrawCaptureMode> m_Mode{ DrawCaptureMode::None };

        mutable std::mutex m_Mutex{};
        DrawCaptureStatus m_Status{};
        std::optional<Engine::Render::DrawCapture::Type::RecipeCapture> m_RecipeCapture{};
    };
}
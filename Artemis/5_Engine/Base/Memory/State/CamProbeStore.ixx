export module Engine.Base.Memory.State:CamProbe;

import Engine.Base.Memory.Type;
import std;

export namespace Engine::Base::Memory::State
{
    // TEMPORAL VW.24 A: the controls of the CamProbe, which travel from the Viewer to the game thread, and the little the detour of the camera
    // effects leaves for the service. Data only.
    // note: Every field is an atomic read with relaxed order. The controls are written by the thread of the UI. The rest is written by the game thread
    // (the service and the detour both run on it), so the maximums are read, compared and stored without a compare and swap.
    class CamProbeStore
    {
    private:
        using CamProbeFx = Engine::Base::Memory::Type::CamProbe::CamProbeFx;
        using CamProbeMode = Engine::Base::Memory::Type::CamProbe::CamProbeMode;

    public:
        CamProbeStore() = default;
        ~CamProbeStore() = default;

        CamProbeStore(const CamProbeStore&) = delete;
        auto operator=(const CamProbeStore&) -> CamProbeStore& = delete;

        // Own camera: the debug director for user 0.
        auto SetOwnCameraOn(bool isOn) -> void;
        auto IsOwnCameraOn() const -> bool;

        // The camera mode the debug director is asked for. Fly by default.
        auto SetMode(CamProbeMode mode) -> void;
        auto GetMode() const -> CamProbeMode;

        // No clip: the camera of user 0 skips the collision.
        auto SetNoClipOn(bool isOn) -> void;
        auto IsNoClipOn() const -> bool;

        // Drop anchor: the Viewer does not ask for the anchor of the view while the local player is out (VW.22).
        auto SetAnchorDropped(bool isDropped) -> void;
        auto IsAnchorDropped() const -> bool;

        // The address of the observer block of user 0 as the last update read it, 0 when there is none.
        // note: The detour does not read the thread context: the service gives it this block, so the engine is read in one place.
        auto SetObserver(std::uintptr_t observer) -> void;
        auto GetObserver() const -> std::uintptr_t;

        // Whether the detour must read the camera of user 0 (the service decides: own camera, no clip or the Viewer driving the camera).
        auto SetMeasuring(bool isMeasuring) -> void;
        auto IsMeasuring() const -> bool;

        // Whether the no clip bit of the observer is set because of the probe. The probe never clears a bit it did not set.
        auto SetNoClipApplied(bool isApplied) -> void;
        auto IsNoClipApplied() const -> bool;

        // The no clip bit as the detour found it when it was entered, before it touched it. Nothing until the first frame.
        auto SetEntryNoClip(bool isSet) -> void;
        auto GetEntryNoClip() const -> std::optional<bool>;

        // Counts a frame of user 0 seen by the detour. return: The frame count since the last Reset.
        auto CountFrame() -> std::uint32_t;
        auto GetFrame() const -> std::uint32_t;

        // Adds what one frame did to the effects of the second.
        auto AddFx(bool isMoved, float move, float angle) -> void;

        // return: The effects since the last call, and starts over.
        auto TakeFx() -> CamProbeFx;

        // Forgets everything the game thread wrote (not the controls).
        auto Reset() -> void;

    private:
        std::atomic<bool> m_IsOwnCameraOn{ false };
        std::atomic<CamProbeMode> m_Mode{ CamProbeMode::Fly };
        std::atomic<bool> m_IsNoClipOn{ false };
        std::atomic<bool> m_IsAnchorDropped{ false };

        std::atomic<std::uintptr_t> m_Observer{ 0 };
        std::atomic<bool> m_IsMeasuring{ false };
        std::atomic<bool> m_IsNoClipApplied{ false };
        std::atomic<std::int32_t> m_EntryNoClip{ -1 };
        std::atomic<std::uint32_t> m_Frame{ 0 };

        std::atomic<std::uint32_t> m_FxFrames{ 0 };
        std::atomic<std::uint32_t> m_FxMoved{ 0 };
        std::atomic<float> m_FxMaxMove{ 0.0f };
        std::atomic<float> m_FxMaxAngle{ 0.0f };
    };
}
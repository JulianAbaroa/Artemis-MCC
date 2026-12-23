export module Engine.Base.Memory.State:OwnCamera;

import :PresentBeat;
import :RequestLife;

import Engine.Base.Memory.Type;
import std;

namespace
{
    using Engine::Base::Memory::Type::OwnCamera::k_NotRead;
}

export namespace Engine::Base::Memory::State
{
    // The request of the own camera, which travels from the Viewer to the game thread, and what the game thread did with it. Data only, no keys on disk.
    // note: Every field is an atomic read with relaxed order. One thread asks (the Present of the Viewer), the game thread reads, and the game thread
    // writes the status (the telemetry reads it on another thread).
    class OwnCameraStore
    {
    private:
        using OwnCameraMode = Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;
        using OwnCameraStatus = Engine::Base::Memory::Type::OwnCamera::OwnCameraStatus;

    public:
        explicit OwnCameraStore(const PresentBeatStore& presentBeatStore) :
            m_Life(presentBeatStore) {}
        ~OwnCameraStore() = default;

        OwnCameraStore(const OwnCameraStore&) = delete;
        auto operator=(const OwnCameraStore&) -> OwnCameraStore& = delete;

        // Asks for the own camera in a mode, or withdraws the request, and stamps it with the steady clock.
        // note: Called at every Present while the Viewer runs, active or not: a request that is not repeated ages out (Read).
        auto Publish(bool isActive, OwnCameraMode mode) -> void;

        // param maxAge: A request published longer ago than this is taken as none. The stalls of the readers do not count (DA0379).
        // return: The mode asked for, or nothing when there is no request, it is withdrawn or it is older than maxAge.
        // note: Wait free and without allocations, for the game thread.
        auto Read(std::chrono::nanoseconds maxAge) const -> std::optional<OwnCameraMode>;

        // return: The life of the request: how late it has been, for the log.
        auto GetLife() -> RequestLifeStore&;

        // Writes what the game thread did in its last update: whether the own camera is on, and the director type and camera mode it read.
        auto SetApplied(bool isOn, std::uint32_t type, std::uint32_t mode) -> void;

        // Counts a time the game took the director back after the own camera set it.
        auto CountReclaim() -> void;

        // Counts a fault of an engine call.
        auto CountFault() -> void;

        auto GetStatus() const -> OwnCameraStatus;

        // Forgets everything the game thread wrote (not the request).
        auto Reset() -> void;

    private:
        // The request: 0 none, 1 fly, 2 static.
        std::atomic<std::uint8_t> m_Request{ 0 };
        std::atomic<std::int64_t> m_StampNanoseconds{ 0 };
        std::atomic<std::uint64_t> m_StampFrame{ 0 };
        mutable RequestLifeStore m_Life;

        std::atomic<bool> m_IsOn{ false };
        std::atomic<std::uint32_t> m_Type{ k_NotRead };
        std::atomic<std::uint32_t> m_Mode{ k_NotRead };
        std::atomic<std::uint32_t> m_Reclaims{ 0 };
        std::atomic<std::uint32_t> m_Faults{ 0 };
    };
}
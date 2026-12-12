export module Engine.Base.Puppet.System;

export import :RenderProbe;

import Common.Log.System;
import Engine.Base.Memory.System;
import Engine.Base.Lifecycle.State;
import Engine.Base.Puppet.Type;
import Engine.Base.Puppet.State;
import std;

export namespace Engine::Base::Puppet::System
{
    // TEMPORAL RE-G1b (A22 sec. 7): where the slot of an object is in a frame of the interpolation buffer the render reads.
    // param buffer: The buffer the game keeps (0 when it has none).
    // param frame: 0 to 3, the four frames of the ring.
    // return: buffer + frame * frame size + (handle & 0xFFFF) * slot size, nothing for a buffer 0, a frame out of range or an index of 0x800 or more.
    auto FindInterpolationSlot(std::uintptr_t buffer, std::size_t frame, std::uint32_t handle) -> std::optional<std::uintptr_t>;

    // Decides what the game thread does with the hide state the draw capture asked for (RE-G2a).
    // param request: What was asked for.
    // param applied: What the game thread applied last.
    // param isAlive: Whether the object of the request is alive.
    // return: None when both are the same, Drop when the request names no object or a dead one (it is taken as applied without calling the engine), else Call.
    auto DecideObjectHide(const Engine::Base::Puppet::Type::ObjectHide& request, const Engine::Base::Puppet::Type::ObjectHide& applied, bool isAlive)
        -> Engine::Base::Puppet::Type::ObjectHideAction;

    // TEMPORAL RE-G2a (D422): hides and shows the object the draw capture and the draw recipe ask for, with object_hide of the engine. The puppets of
    // RE-G1 (D416, A22) that gave this service its name were removed on 2026-12-12. The name stays until the draw capture closes.
    // note: Game thread only: Update calls the engine. Only handles are kept, never addresses: the datums move. object_hide not found is one ERROR and
    // the capture refuses. A fault in the call drops the hide until the next Install.
    class PuppetService
    {
    private:
        using Log = Common::Log::System::Log;
        using steady_clock = std::chrono::steady_clock;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using PuppetRequestStore = Engine::Base::Puppet::State::PuppetRequestStore;
        using ObjectHideFunction = Engine::Base::Puppet::Type::ObjectHideFunction;

    public:
        PuppetService(Log& log, AOBService& aobService, LifecycleStore& lifecycleStore, PuppetRequestStore& requestStore) :
            m_Log(log), m_AOBService(aobService), m_LifecycleStore(lifecycleStore), m_RequestStore(requestStore) {}
        ~PuppetService() = default;

        PuppetService(const PuppetService&) = delete;
        auto operator=(const PuppetService&) -> PuppetService& = delete;

        // Finds object_hide by rva and prologue.
        // return: Whether it was found. Missing is an ERROR and the draw capture refuses.
        // note: Call it when the engine is created, it is code of the game module.
        auto Install() -> bool;

        // Forgets the function and the hide state, without calling the engine.
        auto Uninstall() -> void;

        // Applies the hide state that was asked for and publishes what was applied. Drops it when the map was unloaded since the last call.
        // param threadContext: The engine thread context of the game thread, 0 if there is none.
        // note: Game thread only, before the ticks of the frame. Also in a pause.
        auto Update(std::uintptr_t threadContext) -> void;

        // Shows the object the draw capture hid, if it is hidden: asks for the show and waits for the game thread to apply it. On the game thread it applies it at once.
        // param timeout: Longest wait when called from another thread.
        // note: Call it before Uninstall (which drops the hide without calling the engine), with the draw capture stopped so nothing hides again. Does nothing
        // when object_hide was not found. A WARNING if the game thread did not apply the show in time.
        auto ReleaseHide(std::chrono::milliseconds timeout) -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        LifecycleStore& m_LifecycleStore;
        PuppetRequestStore& m_RequestStore;

        ObjectHideFunction m_ObjectHide{ nullptr };

        // The game thread and its context of the last Update, so ReleaseHide called from that thread can apply the show itself.
        std::atomic<std::thread::id> m_GameThread{};
        std::atomic<std::uintptr_t> m_GameThreadContext{ 0 };

        std::uint64_t m_Epoch{ std::numeric_limits<std::uint64_t>::max() };

        // Applies the hide state the draw capture asked for (RE-G2a) and publishes what was applied.
        auto ApplyHide(std::uintptr_t threadContext) -> void;

        // Drops the hide state when the game was torn down since the last call: the object that was hidden is gone with the map.
        auto CheckEpoch() -> void;
    };
}
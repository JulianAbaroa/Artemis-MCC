export module Bridge.Transport.System:Service;

import :Engine;

import Common.Log.System;
import Services.Settings.State;
import Control.Lockstep.Type;
import Bridge.Transport.Type;
import Bridge.Transport.State;
import Bridge.Codec.Flat.Type;
import std;

export namespace Bridge::Transport::System
{
    // Bridge between Artemis and a Python client on the same PC (DA0135-DA0138): the shared memory, the control the client asks for, the
    // decision ticks and the actions of the players the client controls.
    // note: Three threads use it. The bridge thread opens and closes the region, runs Update and publishes the ticks. The AI thread
    // captures the clock while the game thread waits for the read of a tick. The game thread applies the actions in the PlayerAction
    // hook and, in Lockstep, waits there for them (DA0105).
    class BridgeService
    {
    private:
        using Log = Common::Log::System::Log;

        using SettingsStore = Services::Settings::State::SettingsStore;

        using BridgeControlState = Control::Lockstep::Type::BridgeControlState;
        using BridgeHold = Control::Lockstep::Type::BridgeHold;
        using BridgeHookState = Control::Lockstep::Type::BridgeHookState;

        using BridgeRegion = Contract::Bridge::Type::BridgeRegion;
        using BridgeTick = Contract::Bridge::Type::BridgeTick;
        using BridgeAction = Contract::Bridge::Type::BridgeAction;
        using BridgeClock = Bridge::Codec::Flat::Type::BridgeClock;
        using BridgeLinkState = Bridge::Transport::Type::BridgeLinkState;
        using BridgeSlot = Bridge::Transport::Type::BridgeSlot;
        using BridgeStatus = Bridge::Transport::Type::BridgeStatus;

        using BridgeStore = Bridge::Transport::State::BridgeStore;

    public:
        BridgeService(Log& log, SettingsStore& settingsStore, BridgeEngine& engine, BridgeStore& bridgeStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_Engine(engine), m_BridgeStore(bridgeStore) {}
        ~BridgeService() = default;

        BridgeService(const BridgeService&) = delete;
        auto operator=(const BridgeService&) -> BridgeService& = delete;

        // Creates the region "Local\Artemis.Bridge.<pid>", its two events and the discovery file (DA0136).
        // return: False if the region could not be created (the bridge stays off, the game is not affected).
        // note: Bridge thread.
        auto Open() -> bool;

        // Tells the client the bridge is gone (Magic 0, discovery file removed) and stops the waits of the game thread.
        // note: The view stays mapped until the process ends, because a hook in flight may still read it.
        auto Close() -> void;

        // Stops the Lockstep waits of the game thread until the next BeginMatch (unhook, shutdown).
        auto Stop() -> void;

        // Starts the state of a new engine: the action tick of the PlayerAction hook starts over, so the decisions, the players and
        // the overrides of the previous match are forgotten, and the waits are allowed again.
        // note: Game thread (engine initialization), before the PlayerAction hook is installed.
        auto BeginMatch() -> void;

        // Heartbeat, client connection, owner, mode, scale, pause and counters of the control block. Bridge thread, every k_ControlInterval.
        // note: When the client leaves or is lost its players are released on the next tick: locals go back to their input, bots stand
        // still.
        auto Update() -> void;

        // return: QueryPerformanceCounter, the clock of PublishQpc and of every mark of BridgeClock. Any thread.
        static auto ReadQpc() -> std::uint64_t;

        // Reads the clock of the tick about to be copied, with the possessed player and the last window of what it did, read together (DA0364). Game thread,
        // between two ticks, right before the capture (DA0305).
        // param isConsecutive: False after dropped ticks or a reset, so a jump is not counted as a clock skip.
        // note: Sets CaptureQpc and copies the Need marks Apply left (P.3 C). The first read of a new match is not a skip either: every engine starts the clock again (DA0139).
        auto CaptureClock(bool isConsecutive, BridgeClock& out) -> void;

        // return: The id of the current match, the one the flat tick header and the control block carry (the engine starts of the match cycle). Any thread.
        auto GetMatchId() const -> std::uint32_t;

        // return: The name of the map variant of the active setup (empty = the one the match loaded with). Any thread.
        auto GetActiveMapName() const -> std::string;

        // Forgets the last read tick. Game thread, when the first tick of a new teardown epoch is produced.
        auto ResetClock() -> void;

        // Records that this decision tick was handed to the AI thread (queued, DA0305): its frame goes to the client, so the game thread
        // waits for the answer at the tick of the decision plus the latency. Game thread, right after the tick was queued.
        auto MarkPushed(std::uint64_t tick) -> void;

        // return: The buffer the next tick goes to, marked as being written, or null when the bridge is closed.
        // note: Bridge thread. Every BeginTick is followed by EndTick.
        auto BeginTick() -> BridgeTick*;

        // Completes the BridgeTick of BeginTick with the clock (the QPC marks and the Need block included), publishes it and wakes the client.
        auto EndTick(BridgeTick& flat, const BridgeClock& clock) -> void;

        // Gives the AgentInput of the client to its players before the engine applies the actions of a tick, waiting for them in
        // Lockstep, and closes the window of the possessed player where a window ends. Game thread (PlayerAction hook), once per tick.
        // param actionTick: Number of the action tick about to be applied (1 + the ticks applied before).
        auto Apply(std::uint64_t actionTick) -> void;

        // Waits between ticks, before the tick that needs a decision nobody answered yet, so the engine can draw while it waits (TG.1, DA0380).
        // Game thread, from the tick gate before each tick of SimulationTicks.
        // return: True when the frame has to end here (a pause is requested, or the budget k_LockstepHoldBudget passed without the answer):
        // the engine draws and the next frame asks again. False when the tick can run: it needs nothing, the answer is there, the cap
        // k_LockstepTimeout passed, or the client or the bridge is gone.
        // note: Apply continues the wait of the hold and counts it once (waits, timeouts and the Need marks): this only waits and decides.
        // A pause requested ends the frame at once, with or without a decision pending, and the cap counts again when the pause ends.
        auto HoldTick() -> bool;

        auto CopyStatus(BridgeStatus& out) const -> void;

        // Longest Lockstep wait since the previous call, in nanoseconds, then restarts it (the bench takes one per match).
        auto TakeLockstepWaitMax() -> std::uint64_t;

    private:
        Log& m_Log;
        SettingsStore& m_SettingsStore;
        BridgeEngine& m_Engine;
        BridgeStore& m_BridgeStore;

        auto WriteDiscovery(std::uint32_t pid, const std::string& name) -> std::string;
        auto LogTransition(const BridgeControlState& previous, const BridgeControlState& control, bool isClientLeft) -> void;
        auto WriteArtemisControl(BridgeRegion& region, const BridgeControlState& control) -> void;
        auto ApplyPause(bool isRequested) -> void;

        // param begin: When the wait started, its time cap and whether a pause was seen: the ones of the hold of the tick gate if it began
        // this wait, or the present moment with the full cap.
        // param needFlags: BridgeNeedFlag bits of how the wait ended (TimedOut, PauseSeen, Cut) are added to it.
        auto WaitForDecision(BridgeRegion& region, std::uint64_t decision, BridgeHookState& hook, const BridgeHold& begin,
            std::uint32_t& needFlags) -> std::uint64_t;
        auto ApplyDecision(const BridgeRegion& region, std::uint64_t decision, std::uint32_t agentMask, std::uint8_t windowTicks, BridgeHookState& hook) -> void;
        auto ReleasePlayers(BridgeHookState& hook, std::uint32_t keepMask) -> void;
        auto ReleasePlayer(BridgeHookState& hook, std::size_t player, const BridgeSlot& slot) -> void;
    };
}
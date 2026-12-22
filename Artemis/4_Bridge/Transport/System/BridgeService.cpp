module;

#include <windows.h>

module Bridge.Transport.System;
import :Service;

import Common.Engine.Type;
import Control.Client.Type;
import Control.Lockstep.Type;
import Control.Lockstep.System;
import Blam.Layout.Action.Type;
import std;

namespace
{
    using Control::Client::Type::AgentInput;
    using Control::Lockstep::Type::ApplyTiming;
    using Control::Lockstep::Type::BridgeControlState;
    using Control::Lockstep::Type::BridgeHold;
    using Control::Lockstep::Type::BridgeHookState;
    using Control::Lockstep::Type::ClockReading;
    using Control::Lockstep::Type::HoldAction;
    using Control::Lockstep::Type::WaitResult;
    using Control::Lockstep::System::ApplyConnection;
    using Control::Lockstep::System::DecideControl;
    using Control::Lockstep::System::GetApplyTiming;
    using Control::Lockstep::System::DecideHold;
    using Control::Lockstep::System::GetDueDecision;
    using Control::Lockstep::System::GetNeedDecision;
    using Control::Lockstep::System::IsDecisionTick;
    using Control::Lockstep::System::IsImitationWindowEnd;
    using Control::Lockstep::System::IsSparse;
    using Control::Lockstep::System::ReadClock;
    using Control::Lockstep::System::RecordWait;
    using Control::Lockstep::System::ResumeIfAnswered;
    using Control::Lockstep::System::ToAgentInput;
    using Control::Lockstep::System::ToBridgeAgentInput;

    using Contract::Bridge::Type::BridgeOwner;
    using Contract::Bridge::Type::BridgeMode;
    using Contract::Bridge::Type::BridgeNeedFlag;
    using Contract::Bridge::Type::BridgePhase;
    using Bridge::Transport::Type::BridgeCounters;
    using Bridge::Transport::Type::BridgeImitation;
    using Bridge::Transport::Type::BridgeSlot;

    using std::chrono::steady_clock;
    using std::chrono::nanoseconds;
    using std::chrono::milliseconds;

    using Common::Engine::Type::k_MaxPlayers;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_HandleIndexMask;
    using Blam::Layout::Action::Type::Size::k_MaxActionPlayers;
    using Contract::Bridge::Type::k_BridgeMagic;
    using Contract::Bridge::Type::k_BridgeLayoutVersion;
    using Contract::Bridge::Type::k_BridgeLayoutHash;
    using Contract::Bridge::Type::k_BridgeRegionPrefix;
    using Contract::Bridge::Type::k_BridgeTickEventSuffix;
    using Contract::Bridge::Type::k_BridgeActionEventSuffix;
    using Contract::Bridge::Type::k_BridgeDiscoveryFolder;
    using Bridge::Transport::Type::k_ClientTimeout;
    using Bridge::Transport::Type::k_LockstepHoldBudget;
    using Bridge::Transport::Type::k_LockstepTimeout;
    using Bridge::Transport::Type::k_LockstepWaitSlice;
    using Contract::Bridge::Type::k_BridgeNotLocal;
    using Contract::Bridge::Type::k_BridgeMapNameSize;
    using Contract::Bridge::Type::k_BridgePresetNameSize;
    using Contract::Bridge::Type::k_BridgeSetupMap;
    using Contract::Bridge::Type::k_BridgeSetupPreset;
    using Contract::Bridge::Type::k_BridgeSetupRoster;
    using Contract::Bridge::Type::k_BridgeSetupReasonSize;
    using Bridge::Transport::Type::BridgeActiveSetup;
    using Bridge::Transport::Type::BridgeSetupInfo;
    using Bridge::Transport::Type::BridgeSetupRequest;
    using Contract::Bridge::Type::BridgeRoster;

    static_assert(k_MaxPlayers <= k_MaxActionPlayers, "Every bridge slot must have an override in the PlayerActionStore.");

    // return: The ASCII name as a wide string (the names of the bridge are ASCII).
    auto Widen(std::string_view text) -> std::wstring
    {
        return std::wstring(text.begin(), text.end());
    }

    // Loads a counter of the region written by the other process.
    auto LoadShared(const std::uint64_t& value) -> std::uint64_t
    {
        // note: atomic_ref of a const object only exists from C++26. The load does not write.
        return std::atomic_ref<std::uint64_t>(const_cast<std::uint64_t&>(value)).load(std::memory_order_acquire);
    }

    // return: The instant as nanoseconds of the steady clock, how BridgeHold keeps it.
    auto ToNs(steady_clock::time_point instant) -> std::int64_t
    {
        return std::chrono::duration_cast<nanoseconds>(instant.time_since_epoch()).count();
    }

    // return: The instant of BridgeHold, back as a time point of the steady clock.
    auto ToInstant(std::int64_t ns) -> steady_clock::time_point
    {
        return steady_clock::time_point{ std::chrono::duration_cast<steady_clock::duration>(nanoseconds{ ns }) };
    }

    auto LoadShared(const std::uint32_t& value) -> std::uint32_t
    {
        return std::atomic_ref<std::uint32_t>(const_cast<std::uint32_t&>(value)).load(std::memory_order_acquire);
    }

    auto StoreShared(std::uint64_t& value, std::uint64_t newValue) -> void
    {
        std::atomic_ref<std::uint64_t>(value).store(newValue, std::memory_order_release);
    }

    auto StoreShared(std::uint32_t& value, std::uint32_t newValue) -> void
    {
        std::atomic_ref<std::uint32_t>(value).store(newValue, std::memory_order_release);
    }
}

namespace Bridge::Transport::System
{
    auto BridgeService::Open() -> bool
    {
        const std::uint32_t pid{ static_cast<std::uint32_t>(GetCurrentProcessId()) };
        const std::string name{ std::string(k_BridgeRegionPrefix) + std::to_string(pid) };
        const std::wstring wideName{ Widen(name) };
        constexpr DWORD size{ static_cast<DWORD>(sizeof(BridgeRegion)) };

        HANDLE mapping{ CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, size, wideName.c_str()) };
        if (mapping == nullptr)
        {
            m_Log.Message("[BridgeService] ERROR: Failed to create the shared memory {} (error {}).", name, GetLastError());
            return false;
        }

        void* view{ MapViewOfFile(mapping, FILE_MAP_ALL_ACCESS, 0, 0, size) };
        HANDLE tickEvent{ CreateEventW(nullptr, FALSE, FALSE, Widen(name + std::string(k_BridgeTickEventSuffix)).c_str()) };
        HANDLE actionEvent{ CreateEventW(nullptr, FALSE, FALSE, Widen(name + std::string(k_BridgeActionEventSuffix)).c_str()) };
        if (view == nullptr || tickEvent == nullptr || actionEvent == nullptr)
        {
            m_Log.Message("[BridgeService] ERROR: Failed to map the shared memory {} or create its events (error {}).", name,
                GetLastError());
            if (view != nullptr) UnmapViewOfFile(view);
            if (tickEvent != nullptr) CloseHandle(tickEvent);
            if (actionEvent != nullptr) CloseHandle(actionEvent);
            CloseHandle(mapping);
            return false;
        }

        // The region is new for this process: a client that kept an old one open starts over when it sees the new Magic.
        auto* region{ static_cast<BridgeRegion*>(view) };
        std::memset(region, 0, sizeof(BridgeRegion));

        LARGE_INTEGER frequency{};
        QueryPerformanceFrequency(&frequency);

        auto& artemis{ region->Control.Artemis };
        artemis.LayoutVersion = k_BridgeLayoutVersion;
        artemis.LayoutHash = k_BridgeLayoutHash;
        artemis.RegionSize = static_cast<std::uint32_t>(sizeof(BridgeRegion));
        artemis.Pid = pid;
        artemis.QpcFrequency = static_cast<std::uint64_t>(frequency.QuadPart);
        artemis.DecisionPeriod = BridgeControlState{}.DecisionPeriod;
        artemis.Latency = BridgeControlState{}.Latency;

        // Magic goes last: a client that sees it sees the rest of the header.
        std::atomic_ref<std::uint32_t>(artemis.Magic).store(k_BridgeMagic, std::memory_order_release);

        const std::string discovery{ this->WriteDiscovery(pid, name) };
        m_BridgeStore.GetLinkState() = BridgeLinkState{};
        m_BridgeStore.SetRegion(region, mapping, tickEvent, actionEvent, pid, discovery);

        m_Log.Message("[BridgeService] INFO: Shared memory {} open ({} bytes).", name, sizeof(BridgeRegion));
        return true;
    }

    auto BridgeService::Close() -> void
    {
        this->Stop();

        BridgeRegion* region{ m_BridgeStore.GetRegion() };
        if (region == nullptr) return;

        std::atomic_ref<std::uint32_t>(region->Control.Artemis.Magic).store(0, std::memory_order_release);
        region->Control.Artemis.Phase = BridgePhase::Idle;

        const std::string discovery{ m_BridgeStore.GetDiscoveryPath() };
        if (!discovery.empty())
        {
            std::error_code error{};
            std::filesystem::remove(discovery, error);
        }

        // Wakes a client waiting for a tick, so it sees Magic 0.
        SetEvent(static_cast<HANDLE>(m_BridgeStore.GetTickEvent()));

        m_BridgeStore.ClearRegion();
        m_Log.Message("[BridgeService] INFO: Shared memory closed.");
    }

    auto BridgeService::Stop() -> void
    {
        m_BridgeStore.SetStopped(true);
    }

    auto BridgeService::BeginMatch() -> void
    {
        m_BridgeStore.GetHookState() = BridgeHookState{};
        m_BridgeStore.SetActionTick(0);
        m_BridgeStore.SetPushedDecision(0);
        for (std::size_t player{ 0 }; player < k_MaxPlayers; ++player) m_BridgeStore.SetAppliedDecision(player, 0);
        m_BridgeStore.SetSlots({});
        m_BridgeStore.SetStopped(false);
        // A request left from the previous match must not end the first round of this one (DA0144).
        m_Engine.SetEndRoundRequested(false);
    }

    auto BridgeService::Update() -> void
    {
        BridgeRegion* region{ m_BridgeStore.GetRegion() };
        if (region == nullptr) return;

        auto& link{ m_BridgeStore.GetLinkState() };
        const auto now{ steady_clock::now() };

        const std::uint64_t clientHeartbeat{ LoadShared(region->Control.Client.ClientHeartbeat) };
        if (clientHeartbeat != link.LastClientHeartbeat)
        {
            link.LastClientHeartbeat = clientHeartbeat;
            link.LastClientBeatTime = now;
        }

        // A client that closes writes heartbeat 0: it leaves at once instead of timing out.
        const bool isClientLeft{ clientHeartbeat == 0 };
        const BridgeControlState previous{ m_BridgeStore.GetControl() };
        const bool isConnected{ !isClientLeft && (now - link.LastClientBeatTime) < k_ClientTimeout };
        const BridgeControlState control{ ApplyConnection(DecideControl(region->Control.Client, previous), isConnected) };

        // The client owns the scale while it owns the instance (DA0106). The UI gets its own back when the client leaves.
        // The pause follows the same owner (DA0143).
        if (control.Owner == BridgeOwner::Python && previous.Owner != BridgeOwner::Python)
        {
            link.SavedTimeScale = m_Engine.GetRequestedTimeScale();
            link.IsSavedPauseRequested = m_Engine.IsPauseRequested();
        }
        if (control.Owner == BridgeOwner::Python)
        {
            const float scale{ region->Control.Client.RequestScale };
            if (std::isfinite(scale) && scale >= 0.0f && scale != m_Engine.GetRequestedTimeScale())
            {
                m_Engine.SetRequestedTimeScale(scale);
            }

            this->ApplyPause(region->Control.Client.RequestPause != 0);
        }
        else if (previous.Owner == BridgeOwner::Python)
        {
            m_Engine.SetRequestedTimeScale(link.SavedTimeScale);
            this->ApplyPause(link.IsSavedPauseRequested);
            m_Engine.SetEndRoundRequested(false);
            // A setup that still waits for a round break goes with the client that asked for it.
            m_Engine.CancelSetupRequest();
        }

        // A raise of the counter is a request (DA0144). Raises seen between two updates, or before the game thread takes them, count as
        // one. Seen also without ownership, so it is dropped and not queued.
        const std::uint32_t endRound{ region->Control.Client.RequestEndRound };
        if (endRound != link.LastClientEndRound && control.Owner == BridgeOwner::Python)
        {
            m_Engine.SetEndRoundRequested(true);
            m_Log.Message("[BridgeService] INFO: End of round requested at action tick {}.", m_BridgeStore.GetActionTick());
        }
        link.LastClientEndRound = endRound;

        // The same for a setup (LS.2): Python writes the mask and the fields before it raises the counter. The counter is loaded with
        // acquire, so the plain reads below see the fields of that raise. The result is Pending in the engine before the echo says it was
        // seen. The names have no end zero when they fill their field.
        const std::uint32_t setupCounter{ LoadShared(region->Control.Client.RequestSetup) };
        if (setupCounter != link.LastClientSetup && control.Owner == BridgeOwner::Python)
        {
            const auto& client{ region->Control.Client };
            const std::uint8_t fields{ client.RequestSetupFields };
            BridgeSetupRequest request{};

            if ((fields & k_BridgeSetupPreset) != 0)
            {
                const auto nameEnd{ std::ranges::find(client.RequestSetupPreset, std::uint8_t{ 0 }) };
                request.Preset = std::string(client.RequestSetupPreset.begin(), nameEnd);
            }

            if ((fields & k_BridgeSetupMap) != 0)
            {
                const auto nameEnd{ std::ranges::find(client.RequestSetupMap, std::uint8_t{ 0 }) };
                request.Map = std::string(client.RequestSetupMap.begin(), nameEnd);
            }

            if ((fields & k_BridgeSetupRoster) != 0) request.Roster = client.RequestSetupRoster;

            m_Engine.RequestSetup(request);
            m_Log.Message("[BridgeService] INFO: Setup requested (preset {}, map {}, roster {}).",
                request.Preset ? "\"" + *request.Preset + "\"" : std::string{ "-" }, request.Map ? "\"" + *request.Map + "\"" : std::string{ "-" },
                request.Roster ? "set" : "-");
        }
        link.LastClientSetup = setupCounter;

        this->LogTransition(previous, control, isClientLeft);
        m_BridgeStore.SetControl(control);

        link.Heartbeat++;
        this->WriteArtemisControl(*region, control);
    }

    auto BridgeService::ReadQpc() -> std::uint64_t
    {
        LARGE_INTEGER counter{};
        QueryPerformanceCounter(&counter);
        return static_cast<std::uint64_t>(counter.QuadPart);
    }

    auto BridgeService::GetMatchId() const -> std::uint32_t
    {
        return static_cast<std::uint32_t>(m_Engine.GetEngineStarts());
    }

    auto BridgeService::GetActiveMapName() const -> std::string
    {
        return m_Engine.GetActiveSetup().Map;
    }

    auto BridgeService::CaptureClock(bool isConsecutive, BridgeClock& out) -> void
    {
        out.CaptureQpc = this->ReadQpc();
        out.ActionTick = m_BridgeStore.GetActionTick();

        // A tick where the engine applied no actions (the action tick repeats, seen when a match ends) is not a new action tick, so
        // not a decision either.
        const std::uint64_t last{ m_BridgeStore.GetLastReadTick() };
        const std::uint64_t match{ m_Engine.GetEngineStarts() };
        const ClockReading reading{ ReadClock(out.ActionTick, last, m_BridgeStore.GetLastReadMatch(), match, isConsecutive) };
        if (reading.IsNewMatch)
        {
            if (last != 0)
            {
                m_Log.Message("[BridgeService] INFO: Clock restarted for match {}: action tick {} after {}.", match,
                    out.ActionTick, last);
            }
        }
        else if (reading.IsSkip)
        {
            m_BridgeStore.AddClockSkip();
            m_Log.Message("[BridgeService] WARNING: Clock skip in match {}: action tick {} after {}.", match, out.ActionTick,
                last);
        }
        m_BridgeStore.SetLastReadTick(out.ActionTick);
        m_BridgeStore.SetLastReadMatch(match);

        for (std::size_t player{ 0 }; player < k_MaxPlayers; ++player)
        {
            out.AppliedDecisions[player] = m_BridgeStore.GetAppliedDecision(player);
        }

        const BridgeHookState& hook{ m_BridgeStore.GetHookState() };
        out.NeedDecision = hook.NeedDecision;
        out.NeedQpc = hook.NeedQpc;
        out.NeedEndQpc = hook.NeedEndQpc;
        out.NeedFlags = hook.NeedFlags;

        const BridgeImitation imitation{ m_Engine.GetImitation() };
        out.PossessedPlayer = imitation.PlayerHandle;
        out.PossessedInput = ToBridgeAgentInput(imitation.Input);

        const BridgeControlState control{ m_BridgeStore.GetControl() };
        out.IsDecision = IsDecisionTick(m_BridgeStore.GetRegion() != nullptr, control, out.ActionTick, reading.IsRepeated);
        out.IsSparse = IsSparse(control, m_SettingsStore.GetEveryTickDemand());
    }

    auto BridgeService::ResetClock() -> void
    {
        m_BridgeStore.SetLastReadTick(0);
    }

    auto BridgeService::MarkPushed(std::uint64_t tick) -> void
    {
        m_BridgeStore.SetPushedDecision(tick);
    }

    auto BridgeService::BeginTick() -> BridgeTick*
    {
        BridgeRegion* region{ m_BridgeStore.GetRegion() };
        if (region == nullptr) return nullptr;

        m_BridgeStore.GetLinkState().PublishStart = steady_clock::now();

        const std::uint32_t active{ std::atomic_ref<std::uint32_t>(region->Control.Artemis.ActiveBuffer).load(std::memory_order_relaxed) };
        BridgeTick& flat{ region->Ticks[(active + 1) % region->Ticks.size()] };

        // Odd sequence: being written. A client that copies the buffer now sees it changed and reads again.
        const std::uint64_t sequence{ flat.Sequence + 1 };
        std::atomic_ref<std::uint64_t>(flat.Sequence).store(sequence, std::memory_order_relaxed);
        std::atomic_ref<std::uint64_t>(flat.SequenceEnd).store(sequence, std::memory_order_relaxed);
        std::atomic_thread_fence(std::memory_order_release);

        return &flat;
    }

    auto BridgeService::EndTick(BridgeTick& flat, const BridgeClock& clock) -> void
    {
        BridgeRegion* region{ m_BridgeStore.GetRegion() };
        if (region == nullptr) return;

        flat.Header.MatchId = static_cast<std::uint32_t>(m_Engine.GetEngineStarts());
        flat.Header.ActionTick = clock.ActionTick;
        flat.Header.PossessedPlayer = clock.PossessedPlayer;
        flat.Header.PossessedInput = clock.PossessedInput;
        flat.Header.CaptureQpc = clock.CaptureQpc;
        flat.Header.AiStartQpc = clock.AiStartQpc;
        flat.Header.AiEndQpc = clock.AiEndQpc;
        flat.Header.FlattenStartQpc = clock.FlattenStartQpc;
        flat.Header.NeedDecision = clock.NeedDecision;
        flat.Header.NeedQpc = clock.NeedQpc;
        flat.Header.NeedEndQpc = clock.NeedEndQpc;
        flat.Header.NeedFlags = clock.NeedFlags;
        flat.Header.PublishQpc = this->ReadQpc();

        // The actions of a slot must carry the handle of its player in this tick (DA0040).
        std::array<BridgeSlot, k_MaxPlayers> slots{};
        for (std::size_t row{ 0 }; row < flat.Header.PlayerCount; ++row)
        {
            auto& player{ flat.Players[row] };
            const std::size_t index{ player.Handle & k_HandleIndexMask };
            if (index >= k_MaxPlayers) continue;

            player.AppliedDecision = clock.AppliedDecisions[index];
            slots[index].Handle = player.Handle;
            if (player.LocalIndex != k_BridgeNotLocal) slots[index].LocalIndex = player.LocalIndex;
        }
        m_BridgeStore.SetSlots(slots);

        const std::uint64_t sequence{ flat.Sequence + 1 };
        std::atomic_ref<std::uint64_t>(flat.SequenceEnd).store(sequence, std::memory_order_release);
        std::atomic_ref<std::uint64_t>(flat.Sequence).store(sequence, std::memory_order_release);

        const auto index{ static_cast<std::uint32_t>(&flat - region->Ticks.data()) };
        std::atomic_ref<std::uint32_t>(region->Control.Artemis.ActiveBuffer).store(index, std::memory_order_release);

        const auto flattenNs{ std::chrono::duration_cast<nanoseconds>(steady_clock::now() - m_BridgeStore.GetLinkState().PublishStart) };
        m_BridgeStore.AddPublishedTick(static_cast<std::uint64_t>(flattenNs.count()));
        BridgeCounters counters{};
        m_BridgeStore.CopyCounters(counters);
        StoreShared(region->Control.Artemis.PublishedTicks, counters.PublishedTicks);

        SetEvent(static_cast<HANDLE>(m_BridgeStore.GetTickEvent()));
    }

    auto BridgeService::Apply(std::uint64_t actionTick) -> void
    {
        BridgeHookState& hook{ m_BridgeStore.GetHookState() };
        BridgeRegion* region{ m_BridgeStore.GetRegion() };
        const BridgeControlState control{ m_BridgeStore.GetControl() };

        const std::uint32_t agentMask{ region != nullptr && control.Owner == BridgeOwner::Python ? control.AgentMask : 0u };
        this->ReleasePlayers(hook, agentMask);

        if (agentMask != 0)
        {
            std::uint64_t sequence{ LoadShared(region->Control.Client.ActionSequence) };

            // In Lockstep the tick of a decision plus the latency waits for the actions of that decision (DA0105), if it was published.
            // The arrival at the tick t + d of a decision is marked for the timeline of the tick (P.3 C): QPC on arrival, and at the end of
            // the wait, or the same instant when the answer was there. Only the marks are measured here, the rule is GetNeedDecision.
            // When the tick gate started the wait for this decision between ticks (TG.1, DA0380), the arrival and the cost are counted from there.
            const std::uint64_t need{ GetNeedDecision(actionTick, control, hook, m_BridgeStore.GetPushedDecision()) };
            const std::uint64_t due{ GetDueDecision(actionTick, control, hook, m_BridgeStore.GetPushedDecision(), sequence) };
            // Only the tick the gate predicted continues its wait: a hold of another prediction is left as it is.
            const BridgeHold held{ hook.Hold.Decision != 0 && hook.Hold.ActionTick == actionTick ? hook.Hold : BridgeHold{} };
            if (need != 0)
            {
                hook.NeedDecision = need;
                hook.NeedQpc = held.Decision == need ? held.StartQpc : this->ReadQpc();
                hook.NeedEndQpc = hook.NeedQpc;
                hook.NeedFlags = 0;
            }

            if (due != 0)
            {
                std::uint32_t needFlags{ static_cast<std::uint32_t>(BridgeNeedFlag::Waited) };
                const auto now{ steady_clock::now() };
                const BridgeHold begin{ held.Decision == due ? held : BridgeHold{ .StartNs = ToNs(now), .DeadlineNs = ToNs(now + k_LockstepTimeout) } };
                sequence = this->WaitForDecision(*region, due, hook, begin, needFlags);
                if (need != 0)
                {
                    hook.NeedEndQpc = this->ReadQpc();
                    hook.NeedFlags = needFlags;
                }
            }
            else if (held.Decision != 0 && sequence >= held.Decision)
            {
                // The answer arrived while the gate held the frame: one wait, as if the tick had waited for it. A pause is not a cost.
                if (!held.IsPauseSeen)
                {
                    const auto waitNs{ ToNs(steady_clock::now()) - held.StartNs };
                    m_BridgeStore.AddLockstepWait(static_cast<std::uint64_t>(waitNs));
                }

                RecordWait(hook, WaitResult::Answered);
                if (need != 0 && need == held.Decision)
                {
                    hook.NeedEndQpc = this->ReadQpc();
                    hook.NeedFlags = static_cast<std::uint32_t>(BridgeNeedFlag::Waited) |
                        (held.IsPauseSeen ? static_cast<std::uint32_t>(BridgeNeedFlag::PauseSeen) : 0u);
                }
            }

            if (ResumeIfAnswered(hook, sequence)) m_Log.Message("[BridgeService] INFO: The client answers again: Lockstep resumed.");

            const ApplyTiming timing{ GetApplyTiming(sequence, hook.AppliedSequence, control.Latency, actionTick) };
            if (timing != ApplyTiming::None)
            {
                if (timing == ApplyTiming::Late) m_BridgeStore.AddLateAction();
                this->ApplyDecision(*region, sequence, agentMask, control.Latency, hook);
            }
        }

        if (IsImitationWindowEnd(actionTick, control.DecisionPeriod, control.Latency)) m_Engine.CloseImitationWindow();

        // The wait of the gate ends with the tick it was for (or a later one). A tick before the predicted one leaves it.
        if (actionTick >= hook.Hold.ActionTick) hook.Hold = BridgeHold{};

        m_BridgeStore.SetActionTick(actionTick);
    }

    auto BridgeService::HoldTick() -> bool
    {
        BridgeHookState& hook{ m_BridgeStore.GetHookState() };
        BridgeRegion* region{ m_BridgeStore.GetRegion() };

        // A pause ends the frame at the edge of the next tick, with or without a decision pending (SimulationTicksDetour already runs the
        // frames after it with no ticks). The cap of a wait that is held counts again when the pause ends.
        if (m_Engine.IsPauseRequested())
        {
            if (hook.Hold.Decision != 0)
            {
                hook.Hold.IsPauseSeen = true;
                hook.Hold.DeadlineNs = ToNs(steady_clock::now() + k_LockstepTimeout);
            }
            return true;
        }

        const BridgeControlState control{ m_BridgeStore.GetControl() };
        if (region == nullptr || control.Owner != BridgeOwner::Python || control.AgentMask == 0)
        {
            hook.Hold = BridgeHold{};
            return false;
        }

        // The tick that follows. If the engine repeats the action tick the prediction is off by one and the wait happens in the tick, as
        // before the gate.
        std::uint64_t sequence{ LoadShared(region->Control.Client.ActionSequence) };
        const std::uint64_t nextTick{ m_BridgeStore.GetActionTick() + 1 };
        const std::uint64_t due{ GetDueDecision(nextTick, control, hook, m_BridgeStore.GetPushedDecision(), sequence) };
        if (due == 0) return false;

        auto now{ steady_clock::now() };
        if (hook.Hold.Decision != due)
        {
            hook.Hold = BridgeHold{ .Decision = due, .ActionTick = nextTick, .StartNs = ToNs(now), .DeadlineNs = ToNs(now + k_LockstepTimeout), .StartQpc = this->ReadQpc(),
                .PausedFrames = m_Engine.GetPausedFrames(), .IsPauseSeen = false };
        }

        // The same decision held for another next tick: the prediction moves, the wait goes on.
        hook.Hold.ActionTick = nextTick;

        // Frames went by in a pause since the last check: the cap counts again from here.
        const std::uint64_t pausedFrames{ m_Engine.GetPausedFrames() };
        if (pausedFrames != hook.Hold.PausedFrames)
        {
            hook.Hold.PausedFrames = pausedFrames;
            hook.Hold.IsPauseSeen = true;
            hook.Hold.DeadlineNs = ToNs(now + k_LockstepTimeout);
        }

        const auto event{ static_cast<HANDLE>(m_BridgeStore.GetActionEvent()) };
        const auto budgetEnd{ now + k_LockstepHoldBudget };
        while (true)
        {
            now = steady_clock::now();
            sequence = LoadShared(region->Control.Client.ActionSequence);

            const BridgeControlState current{ m_BridgeStore.GetControl() };
            const bool isClientGone{ current.Owner != BridgeOwner::Python || !current.IsClientConnected };
            const bool isPaused{ m_Engine.IsPauseRequested() };
            if (isPaused)
            {
                hook.Hold.IsPauseSeen = true;
                hook.Hold.DeadlineNs = ToNs(now + k_LockstepTimeout);
            }

            switch (DecideHold(sequence >= due, isClientGone, m_BridgeStore.IsStopped(), isPaused, ToNs(now) >= hook.Hold.DeadlineNs, now >= budgetEnd))
            {
            case HoldAction::Run:
                return false;
            case HoldAction::Hold:
                return true;
            case HoldAction::Wait:
                break;
            }

            // At least 1 ms, so the loop never spins on a budget that is about to end.
            const auto left{ std::chrono::duration_cast<milliseconds>(budgetEnd - now) };
            const auto slice{ (std::max)(milliseconds{ 1 }, (std::min)(k_LockstepWaitSlice, left)) };
            WaitForSingleObject(event, static_cast<DWORD>(slice.count()));
        }
    }

    auto BridgeService::CopyStatus(BridgeStatus& out) const -> void
    {
        const BridgeControlState control{ m_BridgeStore.GetControl() };
        out.IsOpen = m_BridgeStore.GetRegion() != nullptr;
        out.Control = control;
        out.Pid = m_BridgeStore.GetPid();
        m_BridgeStore.CopyCounters(out.Counters);
    }

    auto BridgeService::TakeLockstepWaitMax() -> std::uint64_t
    {
        return m_BridgeStore.TakeLockstepWaitWindowMax();
    }

    auto BridgeService::WriteDiscovery(std::uint32_t pid, const std::string& name) -> std::string
    {
        const std::string appData{ m_SettingsStore.GetAppDataDirectory() };
        if (appData.empty())
        {
            m_Log.Message("[BridgeService] WARNING: No Artemis folder in LOCALAPPDATA: the client must be given the pid.");
            return {};
        }

        const std::filesystem::path folder{ std::filesystem::path(appData) / k_BridgeDiscoveryFolder };
        const std::filesystem::path path{ folder / (std::to_string(pid) + ".json") };

        std::error_code error{};
        std::filesystem::create_directories(folder, error);

        // The json escapes the backslash of the name.
        std::string escaped{};
        for (const char c : name)
        {
            if (c == '\\') escaped += '\\';
            escaped += c;
        }

        std::ofstream file{ path, std::ios::trunc };
        file << std::format("{{\"pid\": {}, \"region\": \"{}\", \"layoutHash\": \"0x{:016X}\", \"layoutVersion\": {}}}", pid, escaped,
            k_BridgeLayoutHash, k_BridgeLayoutVersion);
        if (!file)
        {
            m_Log.Message("[BridgeService] WARNING: Failed to write the discovery file {}.", path.string());
            return {};
        }

        return path.string();
    }

    auto BridgeService::LogTransition(const BridgeControlState& previous, const BridgeControlState& control, bool isClientLeft) -> void
    {
        if (control.IsClientConnected != previous.IsClientConnected)
        {
            if (control.IsClientConnected) m_Log.Message("[BridgeService] INFO: Client connected.");
            else if (isClientLeft) m_Log.Message("[BridgeService] INFO: Client left.");
            else m_Log.Message("[BridgeService] WARNING: Client lost (no heartbeat for {} ms).", k_ClientTimeout.count());
        }

        if (control.Owner != previous.Owner || control.Mode != previous.Mode || control.AgentMask != previous.AgentMask ||
            control.DecisionPeriod != previous.DecisionPeriod || control.Latency != previous.Latency)
        {
            m_Log.Message("[BridgeService] INFO: Owner {}, mode {}, N {}, d {}, agents 0x{:04X}.",
                control.Owner == BridgeOwner::Python ? "Python" : "UI", control.Mode == BridgeMode::Lockstep ? "Lockstep" : "Free",
                control.DecisionPeriod, control.Latency, control.AgentMask);
        }
    }

    auto BridgeService::WriteArtemisControl(BridgeRegion& region, const BridgeControlState& control) -> void
    {
        auto& artemis{ region.Control.Artemis };
        BridgeCounters counters{};
        m_BridgeStore.CopyCounters(counters);

        artemis.Phase = m_Engine.GetPhase();
        artemis.Owner = control.Owner;
        artemis.Mode = control.Mode;
        artemis.DecisionPeriod = control.DecisionPeriod;
        artemis.Latency = control.Latency;
        artemis.IsClientConnected = control.IsClientConnected ? 1 : 0;
        artemis.IsSparse = IsSparse(control, m_SettingsStore.GetEveryTickDemand()) ? 1 : 0;
        artemis.IsPaused = m_Engine.IsPauseRequested() ? 1 : 0;
        artemis.MatchId = static_cast<std::uint32_t>(m_Engine.GetEngineStarts());
        artemis.Scale = m_Engine.GetRequestedTimeScale();
        artemis.EndRoundSequence = m_BridgeStore.GetLinkState().LastClientEndRound;

        // The names and the result first, the sequence that says they answer it last: Python reads the sequence with the result after it.
        const BridgeActiveSetup active{ m_Engine.GetActiveSetup() };
        std::array<std::uint8_t, k_BridgePresetNameSize> activeName{};
        std::copy_n(active.Preset.begin(), (std::min)(active.Preset.size(), activeName.size() - 1), activeName.begin());
        artemis.ActivePreset = activeName;

        std::array<std::uint8_t, k_BridgeMapNameSize> activeMapName{};
        std::copy_n(active.Map.begin(), (std::min)(active.Map.size(), activeMapName.size()), activeMapName.begin());
        artemis.ActiveMap = activeMapName;

        artemis.ActiveRoster = active.Roster.value_or(BridgeRoster{});
        artemis.ActiveHasRoster = active.Roster ? 1 : 0;

        const BridgeSetupInfo info{ m_Engine.GetSetupResult() };
        artemis.SetupResult = info.Result;
        artemis.SetupRound = info.Round;
        std::array<std::uint8_t, k_BridgeSetupReasonSize> reason{};
        std::copy_n(info.Reason.begin(), (std::min)(info.Reason.size(), reason.size()), reason.begin());
        artemis.SetupReason = reason;
        StoreShared(artemis.SetupSequence, m_BridgeStore.GetLinkState().LastClientSetup);

        StoreShared(artemis.ActionTick, m_BridgeStore.GetActionTick());
        StoreShared(artemis.LateActions, counters.LateActions);
        StoreShared(artemis.LockstepWaits, counters.LockstepWaits);
        StoreShared(artemis.LockstepWaitNs, counters.LockstepWaitNs);
        StoreShared(artemis.LockstepTimeouts, counters.LockstepTimeouts);
        StoreShared(artemis.HandleMismatches, counters.HandleMismatches);
        StoreShared(artemis.RejectedActions, counters.RejectedActions);
        StoreShared(artemis.ClockSkips, counters.ClockSkips);
        StoreShared(artemis.LockstepWaitMaxNs, counters.LockstepWaitMaxNs);
        StoreShared(artemis.FlattenNs, counters.FlattenNs);
        StoreShared(artemis.FlattenMaxNs, counters.FlattenMaxNs);
        StoreShared(artemis.PausedFrames, m_Engine.GetPausedFrames());
        StoreShared(artemis.Heartbeat, m_BridgeStore.GetLinkState().Heartbeat);
    }

    auto BridgeService::ApplyPause(bool isRequested) -> void
    {
        if (isRequested == m_Engine.IsPauseRequested()) return;

        m_Engine.SetPauseRequested(isRequested);
        m_Log.Message("[BridgeService] INFO: {} at action tick {}.", isRequested ? "Paused" : "Resumed",
            m_BridgeStore.GetActionTick());
    }

    auto BridgeService::WaitForDecision(BridgeRegion& region, std::uint64_t decision, BridgeHookState& hook, const BridgeHold& begin,
        std::uint32_t& needFlags) -> std::uint64_t
    {
        const auto start{ ToInstant(begin.StartNs) };
        auto deadline{ ToInstant(begin.DeadlineNs) };
        const auto event{ static_cast<HANDLE>(m_BridgeStore.GetActionEvent()) };
        const auto slice{ static_cast<DWORD>(k_LockstepWaitSlice.count()) };
        bool isPauseSeen{ begin.IsPauseSeen };
        bool isClientGone{ false };

        std::uint64_t sequence{ LoadShared(region.Control.Client.ActionSequence) };
        while (sequence < decision && !m_BridgeStore.IsStopped())
        {
            // Only a live client that owns the instance can answer this wait: when it leaves or is lost the game goes on at once.
            const BridgeControlState control{ m_BridgeStore.GetControl() };
            isClientGone = control.Owner != BridgeOwner::Python || !control.IsClientConnected;
            if (isClientGone) break;

            // A pause of the client holds the wait without a cap (DA0143). The cap starts again when the pause ends.
            const auto now{ steady_clock::now() };
            if (m_Engine.IsPauseRequested())
            {
                isPauseSeen = true;
                deadline = now + k_LockstepTimeout;
            }
            else if (now >= deadline)
            {
                break;
            }

            WaitForSingleObject(event, slice);
            sequence = LoadShared(region.Control.Client.ActionSequence);
        }

        // A wait that held a pause is pause time, and one cut by a client that left is not a decision: neither is a cost.
        if (!isPauseSeen && !isClientGone)
        {
            const auto waitNs{ std::chrono::duration_cast<nanoseconds>(steady_clock::now() - start).count() };
            m_BridgeStore.AddLockstepWait(static_cast<std::uint64_t>(waitNs));
        }

        WaitResult result{ WaitResult::TimedOut };
        if (sequence >= decision) result = WaitResult::Answered;
        else if (m_BridgeStore.IsStopped() || isClientGone) result = WaitResult::Cut;

        if (result == WaitResult::TimedOut) m_BridgeStore.AddLockstepTimeout();
        if (result == WaitResult::TimedOut) needFlags |= static_cast<std::uint32_t>(BridgeNeedFlag::TimedOut);
        if (result == WaitResult::Cut) needFlags |= static_cast<std::uint32_t>(BridgeNeedFlag::Cut);
        if (isPauseSeen) needFlags |= static_cast<std::uint32_t>(BridgeNeedFlag::PauseSeen);
        if (RecordWait(hook, result))
        {
            m_Log.Message("[BridgeService] WARNING: No actions for decision {} after {} waits of {} ms: Lockstep suspended until "
                "the client answers.", decision, hook.TimeoutsInRow, k_LockstepTimeout.count());
        }

        return sequence;
    }

    auto BridgeService::ApplyDecision(const BridgeRegion& region, std::uint64_t decision, std::uint32_t agentMask, std::uint8_t windowTicks,
        BridgeHookState& hook) -> void
    {
        std::array<BridgeSlot, k_MaxPlayers> slots{};
        m_BridgeStore.CopySlots(slots);

        // The turn limit of the client goes with each decision, so all its agents turn alike from the tick it is applied (DA0363).
        const float turnLimit{ region.Control.Client.RequestTurnLimit };

        for (std::size_t player{ 0 }; player < k_MaxPlayers; ++player)
        {
            if ((agentMask & (1u << player)) == 0) continue;

            // A slot without an answer for this decision keeps its previous action. The client writes DecisionTick 0, the fields, then
            // the decision, so a slot it was writing during the copy is skipped too.
            const auto& slot{ region.Actions[player] };
            if (LoadShared(slot.DecisionTick) != decision) continue;

            BridgeAction action{};
            std::memcpy(&action, &slot, sizeof(action));
            std::atomic_thread_fence(std::memory_order_acquire);
            if (action.DecisionTick != decision || LoadShared(slot.DecisionTick) != decision) continue;

            if (slots[player].Handle == k_NoHandle || action.PlayerHandle != slots[player].Handle)
            {
                m_BridgeStore.AddHandleMismatch();
                if ((hook.ControlledMask & (1u << player)) != 0) this->ReleasePlayer(hook, player, slots[player]);
                continue;
            }

            bool isRejected{ false };
            const AgentInput input{ ToAgentInput(action.Input, isRejected) };
            if (isRejected) m_BridgeStore.AddRejectedAction();

            m_Engine.SetAgentInput(player, slots[player].Handle, input, windowTicks, turnLimit);
            hook.ControlledMask |= 1u << player;
            m_BridgeStore.SetAppliedDecision(player, decision);
        }

        hook.AppliedSequence = decision;
    }

    auto BridgeService::ReleasePlayers(BridgeHookState& hook, std::uint32_t keepMask) -> void
    {
        const std::uint32_t released{ hook.ControlledMask & ~keepMask };
        if (released == 0) return;

        std::array<BridgeSlot, k_MaxPlayers> slots{};
        m_BridgeStore.CopySlots(slots);

        for (std::size_t player{ 0 }; player < k_MaxPlayers; ++player)
        {
            if ((released & (1u << player)) != 0) this->ReleasePlayer(hook, player, slots[player]);
        }
    }

    auto BridgeService::ReleasePlayer(BridgeHookState& hook, std::size_t player, const BridgeSlot& slot) -> void
    {
        // A local player goes back to its own input. A bot has none: the engine would repeat its last action forever, so it gets an AgentInput
        // that asks for nothing, which leaves it standing with the facing it had (repetition without look, DA0363).
        if (slot.LocalIndex || slot.Handle == k_NoHandle) m_Engine.ClearAgentInput(player);
        else m_Engine.SetAgentInput(player, slot.Handle, AgentInput{}, 1, 0.0f);

        hook.ControlledMask &= ~(1u << player);
        m_BridgeStore.SetAppliedDecision(player, 0);
    }
}
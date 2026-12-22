export module Engine.Control.Simulation.System;

export import :UnitContext;

import Common.Log.System;
import Control.Action.Type;
import Control.Action.System;
import Control.Client.Type;
import Engine.Base.MatchSetup.Type;
import Engine.Base.MatchSetup.System;
import Engine.Base.Memory.System;
import Engine.Control.Input.State;
import Engine.Control.Simulation.Type;
import Engine.Control.Simulation.State;
import Blam.Layout.Action.Type;
import std;

namespace
{
    using Blam::Layout::Action::Type::Size::k_MaxActionPlayers;
}

export namespace Engine::Control::Simulation::System
{
    // Adds bots to the match: each one is a player of a machine that only Artemis knows, created like a player that joins in progress
    // (A9 M5b). Also publishes the machines and players of the engine every tick (A9 M5a).
    // note: The simulation sees a bot as a remote player: no view, no local input. Its action of each tick comes from the overrides of
    // the PlayerAction hook (DA0109). The bots skip the session and the simulation queue, so the film does not have them (A9 sec. 13.4).
    // It is also the bots port of MatchSetupService (DA0286): the setup service decides when a roster is applied, this one how.
    class BotService : public ::Control::Action::System::UnitRules, public Engine::Base::MatchSetup::System::RosterPort
    {
    private:
        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;

        using SetMachinesFunction = Engine::Control::Simulation::Type::SetMachinesFunction;
        using ApplyPlayerAddedFunction = Engine::Control::Simulation::Type::ApplyPlayerAddedFunction;
        using ApplyPlayerUpdateFunction = Engine::Control::Simulation::Type::ApplyPlayerUpdateFunction;
        using ApplyPlayerConfigurationFunction = Engine::Control::Simulation::Type::ApplyPlayerConfigurationFunction;
        using GatherInteractionsFunction = Engine::Control::Simulation::Type::GatherInteractionsFunction;
        using UnitSelectorFunction = Engine::Control::Simulation::Type::UnitSelectorFunction;
        using NextZoomLevelFunction = Engine::Control::Simulation::Type::NextZoomLevelFunction;
        using CanUnitZoomFunction = Engine::Control::Simulation::Type::CanUnitZoomFunction;
        using UnitFunctions = Engine::Control::Simulation::Type::UnitFunctions;
        using ClientContextSource = ::Control::Client::Type::ClientContextSource;
        using ClientSettings = ::Control::Client::Type::ClientSettings;
        using UnitClientState = ::Control::Action::Type::UnitClientState;
        using UnitContext = ::Control::Client::Type::UnitContext;
        using Bot = Engine::Control::Simulation::Type::Bot;
        using TeamRequest = Engine::Control::Simulation::Type::TeamRequest;
        using RosterPlan = Engine::Control::Simulation::Type::RosterPlan;
        using Roster = Engine::Base::MatchSetup::Type::Roster;
        using RosterApplication = Engine::Base::MatchSetup::Type::RosterApplication;
        using PlayerActionStore = Engine::Control::Input::State::PlayerActionStore;

        using BotStore = Engine::Control::Simulation::State::BotStore;

    public:
        BotService(Log& log, AOBService& aobService, BotStore& botStore, PlayerActionStore& playerActionStore) :
            m_Log(log), m_AOBService(aobService), m_BotStore(botStore), m_PlayerActionStore(playerActionStore) {}
        ~BotService() = default;

        BotService(const BotService&) = delete;
        auto operator=(const BotService&) -> BotService& = delete;

        // Publishes the session snapshot, removes the bots asked to be removed since the last tick, adds the ones asked for and applies
        // their team changes.
        // param threadContext: Thread context of the engine, or 0 if unknown (then it does nothing).
        // note: Game thread only, before the player actions of the tick are applied.
        auto Update(std::uintptr_t threadContext) -> void;

        // return: The action slot of the unit of the player (unit +0x288), or nullopt if the player has no live unit.
        // note: Game thread only. A bot needs it in its action so the engine moves its unit (A9 sec. 13.10).
        auto GetUnitActionSlot(std::uintptr_t threadContext, std::size_t playerIndex) const -> std::optional<std::uint8_t>;

        // Writes the interaction of the player with the engine functions that build it for a local player (0x4f280), so every agent,
        // local or bot, gets the interaction of the engine at every tick (A9 M5d, DA0118).
        // param interaction: k_InteractionRecordCount records (the interaction of the action of the player).
        // return: False if the functions were not found or the player is gone. The interaction is then left as it was.
        // note: Game thread only. The interaction comes from the unit (its position and its weapon), not from a view. Without a unit
        // it is empty, as the engine leaves it. The call 0x4f280 makes to tell MCC that the prompt changed (/enableSingleInteract) is
        // skipped: it belongs to the HUD of the local user, not to this player.
        auto WriteInteraction(std::uintptr_t threadContext, std::size_t playerIndex, std::span<std::uint8_t> interaction) const
            -> bool;

        // return: The handle (with salt) of the player in the slot, or nullopt if the slot is free.
        // note: Game thread only.
        auto GetPlayerHandle(std::uintptr_t threadContext, std::size_t playerIndex) const -> std::optional<std::uint32_t>;

        // return: The handle (with salt) of the Artemis bot in each player slot, 0xFFFFFFFF where the slot has none (a human or a free slot).
        // note: Game thread only. The possession only takes a bot of this list (VW.9c.2 B, DA0352: never a human).
        auto GetBotPlayerHandles(std::uintptr_t threadContext) const -> std::array<std::uint32_t, k_MaxActionPlayers>;

        // return: The client state of the unit of the player, or nullopt if the player is gone or has no live unit.
        // note: Game thread only.
        auto GetUnitClientState(std::uintptr_t threadContext, std::size_t playerIndex) const -> std::optional<UnitClientState>;

        // return: The slot the engine picks when the player switches weapon (0x48b618 from the slot in the state, as a local client
        // asks for it), or nullopt if it has no other weapon, sits in a seat or the functions were not found (DA0120).
        // note: Game thread only. A local client only switches in a seat whose tag allows it (seat flag bit 5, 0x61a38). That flag is
        // not read yet, so a seated unit never asks (v1 has no vehicles, DA0115).
        auto GetNextWeaponSlot(const UnitClientState& state) const -> std::optional<std::int8_t> override;

        // return: The next grenade type with grenades left (0x48b58c), or nullopt if there is no other one (DA0120).
        // note: Game thread only.
        auto GetNextGrenadeType(const UnitClientState& state) const -> std::optional<std::int8_t> override;

        // return: The next zoom level of the weapon in the hands (0x485838, -1 = not zoomed), or nullopt if the unit cannot zoom
        // now (0x4852a0) (DA0120).
        // note: Game thread only.
        auto GetNextZoomLevel(const UnitClientState& state) const -> std::optional<std::int8_t> override;
        auto CanZoom(const UnitClientState& state) const -> bool override;

        // return: What the client asks of the unit in the state (DA0356, VW.9c.2): every fact of UnitFact, resolved with the memory of the
        // unit, its weapon, its parent and their tags and with the engine functions the decompiled 0x5df80 calls (see BuildUnitContext).
        // A fact whose function was not found or whose memory is not there stays outside UnitContext::Known.
        // note: Game thread only. The source carries the thread context.
        auto GetClientContext(const UnitClientState& state, const ClientContextSource& source, const ClientSettings& settings,
            float deltaTime) const -> UnitContext override;

        // return: Why the roster does not fit the match as it is now (more bots than k_MaxBots or than the free slots of the player table,
        // or the team of the local player when it has auto bots), or nothing. Nothing is changed.
        // note: Game thread only.
        auto CheckRoster(std::uintptr_t threadContext, const Roster& roster) -> std::optional<std::string> override;

        // Plans the roster against the bots in the engine and does moves, removes and adds in that order.
        // return: The operations done of the total, or the reason when the roster does not fit (nothing was done). An operation that fails
        // is logged and the others stay done: no rollback, and the ones after a failed add are skipped and count as not done.
        // note: Game thread only.
        auto ApplyRoster(std::uintptr_t threadContext, const Roster& roster) -> RosterApplication override;

        // Finds the engine functions by signature, in four sets: the ones that add and remove bots, the ones that build the
        // interaction, the client selectors (weapon, grenade, zoom) and the ones behind the unit facts of the client (VW.9c.2).
        // return: False if one is not found. The cause is logged. Without the first set no bot can be added (without only the player
        // update function, bots are added but not removed), without the second the agents keep the interaction the engine built (none
        // for a bot), without the third the agents cannot switch weapon, grenade or zoom.
        // A function of the fourth set that is not found is one ERROR and only its facts stay unknown: it does not change the result.
        // note: Call it before the SetMachines hook is installed: the hook overwrites the bytes the signature matches.
        auto ResolveFunctions() -> bool;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        BotStore& m_BotStore;
        PlayerActionStore& m_PlayerActionStore;

        // Ticks seen. Game thread only.
        std::uint64_t m_Sequence{ 0 };

        // Base of the game module the engine functions below were found in (0 before the first resolve).
        std::uintptr_t m_Module{ 0 };

        // Engine functions. The SetMachines call goes through its hook, which keeps the fake machines.
        SetMachinesFunction m_SetMachines{ nullptr };
        ApplyPlayerAddedFunction m_ApplyPlayerAdded{ nullptr };
        ApplyPlayerUpdateFunction m_ApplyPlayerUpdate{ nullptr };
        ApplyPlayerConfigurationFunction m_ApplyPlayerConfiguration{ nullptr };
        bool m_IsResolved{ false };

        GatherInteractionsFunction m_GatherNearbyInteractions{ nullptr };
        GatherInteractionsFunction m_GatherAimedInteractions{ nullptr };
        bool m_IsInteractionResolved{ false };

        UnitSelectorFunction m_NextWeaponSlot{ nullptr };
        UnitSelectorFunction m_NextGrenadeType{ nullptr };
        NextZoomLevelFunction m_NextZoomLevel{ nullptr };
        CanUnitZoomFunction m_CanUnitZoom{ nullptr };
        bool m_IsClientResolved{ false };

        UnitFunctions m_UnitFunctions{};
        bool m_IsUnitFactsResolved{ false };

        // Finds the engine functions and the tag globals behind the unit facts of the client. Each one not found is logged.
        auto ResolveUnitFacts() -> void;

        // Reads the machines, the players and the game options of the engine into the store.
        auto PublishSnapshot(std::uintptr_t threadContext) -> void;

        // Creates the machine of the next bot if needed, then the bot.
        // param team: Team in team games, or nullopt for the team of the local player.
        // return: False if the engine refused it. The cause is logged.
        auto AddBot(std::uintptr_t threadContext, std::optional<std::int8_t> team) -> bool;

        // Plans the roster against the bots in the engine.
        // param bots: Out. The bots of the store.
        // return: The plan, or why the roster does not fit.
        auto PlanCurrentRoster(std::uintptr_t threadContext, const Roster& roster, std::vector<Bot>& bots) -> std::expected<RosterPlan, std::string>;

        // Removes a bot from the match: the "left" update, then the "remove" update, both through the engine function that applies the
        // player updates, so the slot is free at once and the bot leaves the scoreboard.
        // param number: Number of the bot. Only the bots Artemis added are touched, never a local or real player.
        // return: True if the bot is no longer in the match. False if the engine refused a step or the function was not found: the
        // cause is logged and the bot stays in the store while its slot is taken (a retry resumes where it stopped).
        // note: Game thread only. It is the one way a bot leaves: it also clears the action override of its player index, so a new bot
        // at that index starts clean.
        auto RemoveBot(std::uintptr_t threadContext, std::size_t number) -> bool;

        // Forgets a bot that is out of the engine and clears the action override of its player index.
        auto ForgetBot(const Bot& bot) -> void;

        // Moves a player to another team through its configuration, as a team change in the game does (the unit dies and respawns).
        // return: True if the player is on the team afterwards. The cause is logged.
        auto ApplyTeam(std::uintptr_t threadContext, const TeamRequest& request) -> bool;

        // Makes sure the fake machine exists in the engine.
        // return: False if the slot belongs to a real machine or the engine did not take it.
        auto EnsureFakeMachine(std::uintptr_t playersGlobals, std::size_t machineIndex) -> bool;
    };
}
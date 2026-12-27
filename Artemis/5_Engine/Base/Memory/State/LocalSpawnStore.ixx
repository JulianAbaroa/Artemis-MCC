export module Engine.Base.Memory.State:LocalSpawn;

import std;

export namespace Engine::Base::Memory::State
{
    // Whether the first local player is kept out of the match (Q128): the spawn hook refuses his biped. Three independent requests, the option of the
    // Viewer, the key of the bench for one match and the theater for the match it launched, so each one ends its own and leaves the option as the user had it.
    // note: Atomics only: the Viewer, the bench and the theater threads write them and the game thread reads them inside the hook.
    class LocalSpawnStore
    {
    public:
        LocalSpawnStore() = default;
        ~LocalSpawnStore() = default;

        LocalSpawnStore(const LocalSpawnStore&) = delete;
        auto operator=(const LocalSpawnStore&) -> LocalSpawnStore& = delete;

        auto IsOptionOn() const -> bool;
        auto SetOptionOn(bool isOn) -> void;

        auto IsBenchOn() const -> bool;
        auto SetBenchOn(bool isOn) -> void;

        auto IsTheaterOn() const -> bool;
        auto SetTheaterOn(bool isOn) -> void;

        // return: Whether any of the requests is on.
        auto IsKeptOut() const -> bool;

        // Counts a spawn the hook refused.
        // return: True for the first one since the last Cleanup, so the hook logs once per match.
        auto CountBlocked() -> bool;

        auto GetBlockedCount() const -> std::uint32_t;

        // Counts a spawn the store asked to refuse but whose local player the hook could not resolve (VW.22 B1), so the local player may have spawned.
        // return: True for the first one since the last Cleanup, so the hook logs once per match.
        auto CountUnresolved() -> bool;

        auto GetUnresolvedCount() const -> std::uint32_t;

        // Zeroes the counts of the match. The requests stay: the option and the bench key outlive a match.
        auto Cleanup() -> void;

    private:
        std::atomic<bool> m_IsOptionOn{ false };
        std::atomic<bool> m_IsBenchOn{ false };
        std::atomic<bool> m_IsTheaterOn{ false };
        std::atomic<std::uint32_t> m_BlockedCount{ 0 };
        std::atomic<std::uint32_t> m_UnresolvedCount{ 0 };
    };
}
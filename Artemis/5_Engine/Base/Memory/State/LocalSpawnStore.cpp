module Engine.Base.Memory.State;
import :LocalSpawn;

import std;

namespace Engine::Base::Memory::State
{
    auto LocalSpawnStore::IsOptionOn() const -> bool
    {
        return m_IsOptionOn.load(std::memory_order_relaxed);
    }

    auto LocalSpawnStore::SetOptionOn(bool isOn) -> void
    {
        m_IsOptionOn.store(isOn, std::memory_order_relaxed);
    }

    auto LocalSpawnStore::IsBenchOn() const -> bool
    {
        return m_IsBenchOn.load(std::memory_order_relaxed);
    }

    auto LocalSpawnStore::SetBenchOn(bool isOn) -> void
    {
        m_IsBenchOn.store(isOn, std::memory_order_relaxed);
    }

    auto LocalSpawnStore::IsTheaterOn() const -> bool
    {
        return m_IsTheaterOn.load(std::memory_order_relaxed);
    }

    auto LocalSpawnStore::SetTheaterOn(bool isOn) -> void
    {
        m_IsTheaterOn.store(isOn, std::memory_order_relaxed);
    }

    auto LocalSpawnStore::IsKeptOut() const -> bool
    {
        return this->IsOptionOn() || this->IsBenchOn() || this->IsTheaterOn();
    }

    auto LocalSpawnStore::CountBlocked() -> bool
    {
        return m_BlockedCount.fetch_add(1, std::memory_order_relaxed) == 0;
    }

    auto LocalSpawnStore::GetBlockedCount() const -> std::uint32_t
    {
        return m_BlockedCount.load(std::memory_order_relaxed);
    }

    auto LocalSpawnStore::CountUnresolved() -> bool
    {
        return m_UnresolvedCount.fetch_add(1, std::memory_order_relaxed) == 0;
    }

    auto LocalSpawnStore::GetUnresolvedCount() const -> std::uint32_t
    {
        return m_UnresolvedCount.load(std::memory_order_relaxed);
    }

    auto LocalSpawnStore::Cleanup() -> void
    {
        m_BlockedCount.store(0, std::memory_order_relaxed);
        m_UnresolvedCount.store(0, std::memory_order_relaxed);
    }
}
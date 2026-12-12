module Engine.Base.Puppet.State;
import :Request;

import Common.Engine.Type;
import Engine.Base.Puppet.Type;
import std;

namespace
{
    using Common::Engine::Type::k_NoHandle;
    using Engine::Base::Puppet::Type::ObjectHide;

    constexpr std::uint64_t k_HiddenBit{ 1ull << 32 };

    auto PackHide(const ObjectHide& hide) -> std::uint64_t
    {
        return static_cast<std::uint64_t>(hide.Handle) | (hide.IsHidden ? k_HiddenBit : 0);
    }

    auto UnpackHide(std::uint64_t packed) -> ObjectHide
    {
        return ObjectHide{ .Handle = static_cast<std::uint32_t>(packed), .IsHidden = (packed & k_HiddenBit) != 0 };
    }
}

namespace Engine::Base::Puppet::State
{
    auto PuppetRequestStore::SetSourceBiped(std::uint32_t bipedHandle) -> void
    {
        m_SourceBiped.store(bipedHandle, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::GetSourceBiped() const -> std::uint32_t
    {
        return m_SourceBiped.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetHideAvailable(bool isAvailable) -> void
    {
        m_IsHideAvailable.store(isAvailable, std::memory_order_relaxed);
    }

    auto PuppetRequestStore::IsHideAvailable() const -> bool
    {
        return m_IsHideAvailable.load(std::memory_order_relaxed);
    }

    auto PuppetRequestStore::SetHideRequest(const ObjectHide& request) -> void
    {
        m_HideRequest.store(PackHide(request), std::memory_order_release);
    }

    auto PuppetRequestStore::GetHideRequest() const -> ObjectHide
    {
        return UnpackHide(m_HideRequest.load(std::memory_order_acquire));
    }

    auto PuppetRequestStore::SetHideApplied(const ObjectHide& applied) -> void
    {
        m_HideApplied.store(PackHide(applied), std::memory_order_release);
    }

    auto PuppetRequestStore::GetHideApplied() const -> ObjectHide
    {
        return UnpackHide(m_HideApplied.load(std::memory_order_acquire));
    }

    auto PuppetRequestStore::ClearHide() -> void
    {
        m_HideRequest.store(PackHide(ObjectHide{}), std::memory_order_release);
        m_HideApplied.store(PackHide(ObjectHide{}), std::memory_order_release);
    }

    auto PuppetRequestStore::Cleanup() -> void
    {
        this->ClearHide();
        m_SourceBiped.store(k_NoHandle, std::memory_order_relaxed);
    }
}
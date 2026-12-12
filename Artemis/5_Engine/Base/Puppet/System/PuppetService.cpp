module;

#include <windows.h>

module Engine.Base.Puppet.System;

import Common.Engine.Type;
import Engine.Base.Memory.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Common::Engine::Type::k_HandleIndexMask;
    using Common::Engine::Type::k_MaxObjects;
    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_SaltShift;
    using Engine::Base::Memory::Type::Signature::k_ObjectHidePrologue;
    using Engine::Base::Memory::Type::Signature::k_ObjectHideRva;
    using Engine::Base::Memory::Type::Signature::k_ObjectHideWindow;
    using Engine::Base::Puppet::Type::ObjectHide;
    using Engine::Base::Puppet::Type::ObjectHideAction;
    using Engine::Base::Puppet::Type::ObjectHideFunction;
    using Engine::Base::Puppet::Type::k_InterpolationFrameCount;
    using Engine::Base::Puppet::Type::k_InterpolationFrameStride;
    using Engine::Base::Puppet::Type::k_InterpolationSlotStride;
    using Blam::Layout::Object::Type::Constant::k_DataArrayCapacity;
    using Blam::Layout::Object::Type::Constant::k_EntryAddressOffset;
    using Blam::Layout::Object::Type::Constant::k_EntryDatumSizeOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySaltOffset;
    using Blam::Layout::Object::Type::Constant::k_EntrySize;
    using Blam::Layout::Object::Type::Constant::k_MinDatumSize;
    using Blam::Layout::Object::Type::Constant::k_ObjectDataTableOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextObjectDataOffset;

    constexpr std::chrono::milliseconds k_HideReleasePoll{ 5 };

    // Exception filter: only an access violation is handled, anything else goes on to its own handler.
    auto FilterAccessViolation(unsigned long exceptionCode) -> int
    {
        return exceptionCode == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
    }

    // Whether the handle is alive in the object table of the game thread. The salt of the entry must be the one of the handle, so a handle of an object
    // that was deleted (and its slot reused) is not found.
    // note: Guarded: it reads engine memory.
    auto IsObjectAlive(std::uintptr_t threadContext, std::uint32_t handle) -> bool
    {
        __try
        {
            const std::uintptr_t objectArray{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextObjectDataOffset) };
            if (objectArray == 0) return false;

            const std::uintptr_t table{ *reinterpret_cast<const std::uintptr_t*>(objectArray + k_ObjectDataTableOffset) };
            const std::int32_t capacity{ *reinterpret_cast<const std::int32_t*>(objectArray + k_DataArrayCapacity) };
            const std::uint32_t index{ handle & k_HandleIndexMask };
            if (table == 0 || capacity <= 0 || index >= static_cast<std::uint32_t>(capacity)) return false;

            const std::uintptr_t entry{ table + (index * k_EntrySize) };
            const std::uint16_t salt{ *reinterpret_cast<const std::uint16_t*>(entry + k_EntrySaltOffset) };
            if (salt == 0 || salt != (handle >> k_SaltShift)) return false;

            const std::uintptr_t address{ *reinterpret_cast<const std::uintptr_t*>(entry + k_EntryAddressOffset) };
            const std::uint16_t size{ *reinterpret_cast<const std::uint16_t*>(entry + k_EntryDatumSizeOffset) };
            return address != 0 && size >= k_MinDatumSize;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }

    // return: False if the engine function faulted.
    auto CallHide(ObjectHideFunction hide, std::uint32_t handle, bool isHidden) -> bool
    {
        __try
        {
            hide(handle, isHidden);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }
}

namespace Engine::Base::Puppet::System
{
    auto FindInterpolationSlot(std::uintptr_t buffer, std::size_t frame, std::uint32_t handle) -> std::optional<std::uintptr_t>
    {
        const std::uint32_t index{ handle & k_HandleIndexMask };
        if (buffer == 0 || frame >= k_InterpolationFrameCount || index >= k_MaxObjects) return std::nullopt;

        return buffer + (frame * k_InterpolationFrameStride) + (index * k_InterpolationSlotStride);
    }

    auto DecideObjectHide(const ObjectHide& request, const ObjectHide& applied, bool isAlive) -> ObjectHideAction
    {
        if (request == applied) return ObjectHideAction::None;
        return request.Handle == k_NoHandle || !isAlive ? ObjectHideAction::Drop : ObjectHideAction::Call;
    }

    auto PuppetService::Install() -> bool
    {
        this->Uninstall();

        m_ObjectHide = reinterpret_cast<ObjectHideFunction>(m_AOBService.FindFunctionAtRva(k_ObjectHidePrologue, k_ObjectHideRva, k_ObjectHideWindow));
        if (m_ObjectHide == nullptr) m_Log.Message("[ObjectHide] ERROR: ObjectHide was not found at rva {:X}, the draw capture is refused.", k_ObjectHideRva);
        m_RequestStore.SetHideAvailable(m_ObjectHide != nullptr);

        return m_ObjectHide != nullptr;
    }

    auto PuppetService::Uninstall() -> void
    {
        m_ObjectHide = nullptr;
        m_RequestStore.SetHideAvailable(false);
        m_RequestStore.ClearHide();
    }

    auto PuppetService::CheckEpoch() -> void
    {
        const std::uint64_t epoch{ m_LifecycleStore.GetTeardownEpoch() };
        if (epoch == m_Epoch) return;

        m_Epoch = epoch;

        // The object that was hidden is gone with the map: nothing to show again.
        m_RequestStore.ClearHide();
    }

    auto PuppetService::ApplyHide(std::uintptr_t threadContext) -> void
    {
        const ObjectHideFunction hide{ m_ObjectHide };
        if (hide == nullptr) return;

        const ObjectHide request{ m_RequestStore.GetHideRequest() };
        const ObjectHide applied{ m_RequestStore.GetHideApplied() };

        const ObjectHideAction action{ DecideObjectHide(request, applied, request.Handle != k_NoHandle && IsObjectAlive(threadContext, request.Handle)) };
        if (action == ObjectHideAction::None) return;

        if (action == ObjectHideAction::Call && !CallHide(hide, request.Handle, request.IsHidden))
        {
            m_Log.Message("[ObjectHide] ERROR: ObjectHide faulted {} the object {:X}, the draw capture is refused.{}", request.IsHidden ? "hiding" : "showing", request.Handle,
                request.IsHidden ? "" : " The object may stay hidden.");
            m_ObjectHide = nullptr;
            m_RequestStore.SetHideAvailable(false);
            m_RequestStore.ClearHide();
            return;
        }

        m_RequestStore.SetHideApplied(request);
    }

    auto PuppetService::ReleaseHide(std::chrono::milliseconds timeout) -> void
    {
        if (m_ObjectHide == nullptr) return;

        ObjectHide request{ m_RequestStore.GetHideRequest() };
        if (request.Handle == k_NoHandle) return;

        request.IsHidden = false;
        m_RequestStore.SetHideRequest(request);

        if (std::this_thread::get_id() == m_GameThread.load())
        {
            const std::uintptr_t threadContext{ m_GameThreadContext.load() };
            if (threadContext != 0) this->ApplyHide(threadContext);
            return;
        }

        const auto deadline{ steady_clock::now() + timeout };
        while (m_RequestStore.GetHideApplied().IsHidden)
        {
            if (steady_clock::now() >= deadline)
            {
                m_Log.Message("[ObjectHide] WARNING: The game thread did not show the object hidden by the draw capture in time.");
                return;
            }

            std::this_thread::sleep_for(k_HideReleasePoll);
        }
    }

    auto PuppetService::Update(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0) return;

        m_GameThread.store(std::this_thread::get_id());
        m_GameThreadContext.store(threadContext);

        this->CheckEpoch();
        this->ApplyHide(threadContext);
    }
}
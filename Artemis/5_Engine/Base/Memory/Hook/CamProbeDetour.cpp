module;

#include <windows.h>

module Engine.Base.Memory.Hook;
import :CamProbe;

import Common.Math.Type;
import Common.Math.System;
import Engine.Base.Hook.System;
import std;

namespace
{
    namespace VecMath = Common::Math::System;

    using Common::Math::Type::Vec3;

    using Engine::Base::Hook::System::k_DrainTimeout;
    using Engine::Base::Memory::Type::CamProbe::k_CamProbeAngleEpsilon;
    using Engine::Base::Memory::Type::CamProbe::k_CamProbeMoveEpsilon;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverFlagsOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverForwardOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverNoClipBit;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverPositionOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverUpOffset;
    using Engine::Base::Memory::Type::ObserverCamera::k_OverrideUser;
    using Engine::Base::Memory::Type::Signature::k_CameraEffectsPrologue;
    using Engine::Base::Memory::Type::Signature::k_CameraEffectsRva;
    using Engine::Base::Memory::Type::Signature::k_CamProbeWindow;

    // The pose in the result of the camera of the observer.
    struct ResultPose
    {
        Vec3 Position{};
        Vec3 Forward{};
        Vec3 Up{};
    };

    // return: Whether the pose was read. Guarded: the observer block comes from a context that can be stale.
    auto ReadPose(std::uintptr_t observer, ResultPose& out) -> bool
    {
        __try
        {
            std::memcpy(&out.Position, reinterpret_cast<const void*>(observer + k_ObserverPositionOffset), sizeof(Vec3));
            std::memcpy(&out.Forward, reinterpret_cast<const void*>(observer + k_ObserverForwardOffset), sizeof(Vec3));
            std::memcpy(&out.Up, reinterpret_cast<const void*>(observer + k_ObserverUpOffset), sizeof(Vec3));
            return true;
        }
        __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            return false;
        }
    }

    // return: Whether the flags byte was read.
    auto ReadFlags(std::uintptr_t observer, std::uint8_t& out) -> bool
    {
        __try
        {
            out = *reinterpret_cast<const std::uint8_t*>(observer + k_ObserverFlagsOffset);
            return true;
        }
        __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            return false;
        }
    }

    // Sets or clears the no clip bit and nothing else of the flags byte.
    // return: Whether the byte was written.
    auto WriteNoClip(std::uintptr_t observer, bool isSet) -> bool
    {
        __try
        {
            auto* flags{ reinterpret_cast<std::uint8_t*>(observer + k_ObserverFlagsOffset) };
            *flags = isSet ? static_cast<std::uint8_t>(*flags | k_ObserverNoClipBit) : static_cast<std::uint8_t>(*flags & ~k_ObserverNoClipBit);
            return true;
        }
        __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            return false;
        }
    }

    // return: The angle between two directions in degrees, 0 when one of them is not a direction.
    auto AngleDegrees(const Vec3& a, const Vec3& b) -> float
    {
        if (!VecMath::IsFinite(a) || !VecMath::IsFinite(b) || VecMath::Length(a) < 1e-6f || VecMath::Length(b) < 1e-6f) return 0.0f;

        const float cosine{ std::clamp(VecMath::Dot(VecMath::Normalize(a), VecMath::Normalize(b)), -1.0f, 1.0f) };
        return std::acos(cosine) * (180.0f / std::numbers::pi_v<float>);
    }
}

namespace Engine::Base::Memory::Hook
{
    // note: The in flight scope spans the call of the original, so Uninstall waits for the threads inside the trampoline too. The original is always
    // called when there is one: the statics are only cleared after the hook is removed and drained.
    auto __fastcall CamProbeDetour::HookedCameraEffects(std::uint64_t user, std::uint64_t second, std::uint64_t third) -> void
    {
        Engine::Base::Hook::System::InFlightScope scope{ s_InFlight };

        CamProbeDetour* self{ s_Instance.load() };
        const CameraEffectsFunction original{ s_OriginalFunction };
        if (original == nullptr) return;

        if (self == nullptr || static_cast<std::uint32_t>(user) != k_OverrideUser)
        {
            original(user, second, third);
            return;
        }

        auto& store{ self->m_Store };
        const bool isMeasuring{ store.IsMeasuring() };
        const bool wantsNoClip{ store.IsNoClipOn() };
        const bool hasNoClip{ store.IsNoClipApplied() };
        const std::uintptr_t observer{ store.GetObserver() };

        if (observer == 0 || (!isMeasuring && !wantsNoClip && !hasNoClip))
        {
            original(user, second, third);
            return;
        }

        // The bit is noted before anything touches it, so the log shows whether the engine clears it between frames.
        std::uint8_t entryFlags{};
        const bool isFlagsRead{ ReadFlags(observer, entryFlags) };

        ResultPose before{};
        const bool isBeforeRead{ ReadPose(observer, before) };

        original(user, second, third);

        ResultPose after{};
        if (isMeasuring && isBeforeRead && ReadPose(observer, after))
        {
            const float move{ VecMath::Distance(before.Position, after.Position) };
            const float angle{ (std::max)(AngleDegrees(before.Forward, after.Forward), AngleDegrees(before.Up, after.Up)) };

            store.AddFx(move > k_CamProbeMoveEpsilon || angle > k_CamProbeAngleEpsilon, move, angle);
        }

        if (isFlagsRead) store.SetEntryNoClip((entryFlags & k_ObserverNoClipBit) != 0);
        store.CountFrame();

        if (wantsNoClip)
        {
            // A bit the engine set itself is not ours: it is left alone until the engine clears it.
            const bool isEngineBit{ isFlagsRead && !hasNoClip && (entryFlags & k_ObserverNoClipBit) != 0 };
            if (!isEngineBit && WriteNoClip(observer, true)) store.SetNoClipApplied(true);
        }
        else if (hasNoClip)
        {
            WriteNoClip(observer, false);
            store.SetNoClipApplied(false);
        }
    }

    auto CamProbeDetour::Install() -> bool
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (m_IsInstalled.load()) return true;

        // The window is 0: the prologue must begin exactly at the RVA.
        void* functionAddress{ reinterpret_cast<void*>(m_AOBService.FindFunctionAtRva(k_CameraEffectsPrologue, k_CameraEffectsRva, k_CamProbeWindow)) };

        if (functionAddress == nullptr)
        {
            m_Log.Message("[CamProbeDetour] ERROR: The camera effects were not found at rva {:X}, their hook is not installed.", k_CameraEffectsRva);
            return false;
        }

        s_Instance.store(this);

        if (!Engine::Base::Hook::System::InstallDetour(functionAddress, reinterpret_cast<void*>(&HookedCameraEffects),
            reinterpret_cast<void**>(&s_OriginalFunction), "[CamProbeDetour]", m_Log))
        {
            s_Instance.store(nullptr);
            s_OriginalFunction = nullptr;
            return false;
        }

        m_FunctionAddress.store(functionAddress);
        m_IsInstalled.store(true);
        m_Log.Message("[CamProbeDetour] INFO: The camera effects are hooked at rva {:X}.", k_CameraEffectsRva);
        return true;
    }

    auto CamProbeDetour::Uninstall() -> void
    {
        const std::lock_guard<std::mutex> lock{ m_Mutex };

        if (!m_IsInstalled.load()) return;

        void* functionAddress{ m_FunctionAddress.exchange(nullptr) };

        if (functionAddress != nullptr)
        {
            Engine::Base::Hook::System::DisableDetour(functionAddress);

            if (!Engine::Base::Hook::System::WaitForDrain(s_InFlight, k_DrainTimeout))
            {
                m_Log.Message("[CamProbeDetour] WARNING: A call was still running when the hook was removed.");
            }

            Engine::Base::Hook::System::RemoveDetour(functionAddress, "[CamProbeDetour]", m_Log);
        }

        // Only now: until the hook is removed a thread can still be inside the detour.
        s_OriginalFunction = nullptr;
        s_Instance.store(nullptr);
        m_IsInstalled.store(false);
    }
}
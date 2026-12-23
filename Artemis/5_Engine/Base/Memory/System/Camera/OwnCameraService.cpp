module;

#include <windows.h>

module Engine.Base.Memory.System;
import :OwnCamera;

import std;

namespace
{
    using std::chrono::steady_clock;

    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Base::Memory::Type::OwnCamera::DebugSetFlyingFunction;
    using Engine::Base::Memory::Type::OwnCamera::DirectorSetModeFunction;
    using Engine::Base::Memory::Type::OwnCamera::OwnCameraMode;

    using Engine::Base::Memory::Type::OwnCamera::k_CameraVtableFly;
    using Engine::Base::Memory::Type::OwnCamera::k_CameraVtableStatic;
    using Engine::Base::Memory::Type::OwnCamera::k_DirectorBlockStride;
    using Engine::Base::Memory::Type::OwnCamera::k_DirectorCameraOffset;
    using Engine::Base::Memory::Type::OwnCamera::k_DirectorModeOffset;
    using Engine::Base::Memory::Type::OwnCamera::k_DirectorStateOffset;
    using Engine::Base::Memory::Type::OwnCamera::k_DirectorStateStride;
    using Engine::Base::Memory::Type::OwnCamera::k_DirectorTypeDebug;
    using Engine::Base::Memory::Type::OwnCamera::k_NoDirectorType;
    using Engine::Base::Memory::Type::OwnCamera::k_NotRead;
    using Engine::Base::Memory::Type::OwnCamera::k_OwnCameraMaxAge;
    using Engine::Base::Memory::Type::OwnCamera::k_OwnCameraReleasePoll;
    using Engine::Base::Memory::Type::OwnCamera::k_ThreadContextDirectorOffset;
    using Engine::Base::Memory::Type::ObserverCamera::k_OverrideUser;
    using Engine::Base::Memory::Type::Signature::k_DebugSetFlyingPrologue;
    using Engine::Base::Memory::Type::Signature::k_DebugSetFlyingRva;
    using Engine::Base::Memory::Type::Signature::k_DirectorSetModePrologue;
    using Engine::Base::Memory::Type::Signature::k_DirectorSetModeRva;
    using Engine::Base::Memory::Type::Signature::k_OwnCameraWindow;
    using Engine::Base::Memory::Type::Store::k_RequestLogPeriod;

    // return: The value at the address, or nothing when it cannot be read.
    template<typename T>
    auto ReadValue(MemoryReaderService& reader, std::uintptr_t address) -> std::optional<T>
    {
        T value{};
        if (!reader.ReadRaw(address, &value, sizeof(T))) return std::nullopt;
        return value;
    }

    // return: False if the engine function faulted.
    auto CallSetMode(DirectorSetModeFunction function, std::uint32_t user, std::int32_t type) -> bool
    {
        __try
        {
            function(user, type);
            return true;
        }
        __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            return false;
        }
    }

    // return: False if the engine function faulted.
    auto CallSetFlying(DebugSetFlyingFunction function, std::uintptr_t block, bool isFlying) -> bool
    {
        __try
        {
            function(reinterpret_cast<void*>(block), isFlying ? std::uint8_t{ 1 } : std::uint8_t{ 0 });
            return true;
        }
        __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
            return false;
        }
    }
}

namespace Engine::Base::Memory::System
{
    auto OwnCameraService::Install() -> bool
    {
        // The window is 0: the prologue must begin exactly at the RVA.
        const std::uintptr_t setMode{ m_AOBService.FindFunctionAtRva(k_DirectorSetModePrologue, k_DirectorSetModeRva, k_OwnCameraWindow) };
        const std::uintptr_t setFlying{ m_AOBService.FindFunctionAtRva(k_DebugSetFlyingPrologue, k_DebugSetFlyingRva, k_OwnCameraWindow) };

        if (setMode == 0)
        {
            m_Log.Message("[OwnCameraService] ERROR: The director set mode was not found at rva {:X}, the own camera does nothing.", k_DirectorSetModeRva);
        }

        if (setFlying == 0)
        {
            m_Log.Message("[OwnCameraService] ERROR: The debug flying switch was not found at rva {:X}, the camera mode is not set.", k_DebugSetFlyingRva);
        }

        if (setMode == 0 && setFlying == 0) return false;

        // A new engine starts with its own director: nothing of a previous one is kept.
        m_Original.store(k_NoDirectorType);
        m_IsReleased.store(false);
        m_IsResetPending.store(true);
        m_Store.Reset();

        m_ImageBase.store(setMode != 0 ? setMode - k_DirectorSetModeRva : setFlying - k_DebugSetFlyingRva);
        m_SetMode.store(reinterpret_cast<DirectorSetModeFunction>(setMode));
        m_SetFlying.store(reinterpret_cast<DebugSetFlyingFunction>(setFlying));
        m_Log.Message("[OwnCameraService] INFO: The own camera is ready (set mode {}, flying switch {}).", setMode != 0, setFlying != 0);
        return true;
    }

    auto OwnCameraService::Uninstall() -> void
    {
        m_SetMode.store(nullptr);
        m_SetFlying.store(nullptr);
        m_Original.store(k_NoDirectorType);
        m_GameThread.store(std::thread::id{});
        m_IsResetPending.store(true);
        m_Store.Reset();
    }

    auto OwnCameraService::Disable(std::string_view what, bool isFlyingFault) -> void
    {
        // The first fault is the one that logs: the exchange tells it.
        const bool isFlyingSet{ m_SetFlying.exchange(nullptr) != nullptr };

        // A fault of the flying switch: the director type can still be given back, so user 0 does not stay on the debug director. Then the type is
        // not driven any more.
        if (isFlyingFault) this->RestoreOriginal();

        const bool isModeSet{ m_SetMode.exchange(nullptr) != nullptr };

        m_Original.store(k_NoDirectorType);
        m_Store.CountFault();

        if (isModeSet || isFlyingSet) m_Log.Message("[OwnCameraService] ERROR: Fault in {}, the own camera is off until the next engine.", what);
    }

    auto OwnCameraService::ResetLocal() -> void
    {
        m_IsSetDone = false;
        m_NextReclaimLine = steady_clock::time_point{};
    }

    auto OwnCameraService::RestoreOriginal() -> void
    {
        const std::int64_t original{ m_Original.exchange(k_NoDirectorType) };
        if (original == k_NoDirectorType) return;

        const DirectorSetModeFunction setMode{ m_SetMode.load() };
        if (setMode == nullptr) return;

        if (!CallSetMode(setMode, k_OverrideUser, static_cast<std::int32_t>(original)))
        {
            this->Disable("director_set_mode", false);
        }
    }

    auto OwnCameraService::DriveDirector(std::uintptr_t block, std::optional<std::uint32_t> type, OwnCameraMode mode) -> void
    {
        if (!type) return;

        const DirectorSetModeFunction setMode{ m_SetMode.load() };
        const DebugSetFlyingFunction setFlying{ m_SetFlying.load() };

        if (setMode != nullptr && *type != k_DirectorTypeDebug)
        {
            // Only the type the game had is saved: a later set is the game taking the director back.
            if (m_Original.load() == k_NoDirectorType) m_Original.store(*type);

            if (!CallSetMode(setMode, k_OverrideUser, static_cast<std::int32_t>(k_DirectorTypeDebug)))
            {
                this->Disable("director_set_mode", false);
                return;
            }

            if (m_IsSetDone)
            {
                m_Store.CountReclaim();

                const steady_clock::time_point now{ steady_clock::now() };
                if (now >= m_NextReclaimLine)
                {
                    m_NextReclaimLine = now + k_RequestLogPeriod;
                    m_Log.Message("[OwnCameraService] WARNING: The game took the director back (type {}), the own camera sets it again ({} times in the match).",
                        *type, m_Store.GetStatus().Reclaims);
                }
            }

            m_IsSetDone = true;
        }

        // The flying switch belongs to the debug director: only with its type.
        if (setFlying != nullptr && *type == k_DirectorTypeDebug)
        {
            const bool isFlying{ mode == OwnCameraMode::Fly };
            const std::uint32_t wanted{ isFlying ? k_CameraVtableFly : k_CameraVtableStatic };
            const std::uintptr_t imageBase{ m_ImageBase.load() };

            const std::optional<std::uint64_t> camera{ ReadValue<std::uint64_t>(m_Reader, block + k_DirectorCameraOffset) };
            const bool isWanted{ camera && imageBase != 0 && *camera >= imageBase && *camera - imageBase == wanted };

            if (camera && !isWanted && !CallSetFlying(setFlying, block, isFlying)) this->Disable("debug_set_flying", true);
        }
    }

    auto OwnCameraService::Update(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0) return;

        // Update runs on the game thread only: Release finds it through this.
        m_GameThread.store(std::this_thread::get_id());

        this->Apply(threadContext);

        // The pass is over: a Release that waits for it can go on.
        m_Passes.fetch_add(1);
    }

    auto OwnCameraService::Apply(std::uintptr_t threadContext) -> void
    {
        if (m_IsResetPending.exchange(false)) this->ResetLocal();

        // The request ages out (DA0379): a Viewer that stops asking turns the own camera off by itself.
        const std::optional<OwnCameraMode> request{ m_IsReleased.load() ? std::nullopt : m_Store.Read(k_OwnCameraMaxAge) };

        // Nothing asked and nothing to give back: no engine memory is read.
        if (!request && m_Original.load() == k_NoDirectorType)
        {
            m_IsSetDone = false;
            m_Store.SetApplied(false, k_NotRead, k_NotRead);
            return;
        }

        const std::optional<std::uintptr_t> directorsValue{ ReadValue<std::uintptr_t>(m_Reader, threadContext + k_ThreadContextDirectorOffset) };
        const std::uintptr_t directors{ directorsValue ? *directorsValue : 0 };
        const std::uintptr_t block{ directors + (k_OverrideUser * k_DirectorBlockStride) };
        const std::uintptr_t state{ directors + k_DirectorStateOffset + (k_OverrideUser * k_DirectorStateStride) };

        if (request)
        {
            std::optional<std::uint32_t> type{};
            if (directors != 0) type = ReadValue<std::uint32_t>(m_Reader, state);

            this->DriveDirector(block, type, *request);
        }
        else
        {
            this->RestoreOriginal();
            m_IsSetDone = false;
        }

        // The status for the telemetry: what the engine has after this update.
        std::uint32_t type{ k_NotRead };
        std::uint32_t mode{ k_NotRead };

        if (directors != 0)
        {
            type = ReadValue<std::uint32_t>(m_Reader, state).value_or(k_NotRead);
            mode = ReadValue<std::uint32_t>(m_Reader, state + k_DirectorModeOffset).value_or(k_NotRead);
        }

        m_Store.SetApplied(request.has_value() && type == k_DirectorTypeDebug, type, mode);
    }

    auto OwnCameraService::Release(std::chrono::milliseconds timeout) -> void
    {
        // First: from now on Update takes the request as none, so it cannot set the debug director again while this restores the type.
        m_IsReleased.store(true);

        // On the game thread nobody else can serve the return, so it is done here and it never waits.
        if (std::this_thread::get_id() == m_GameThread.load())
        {
            this->RestoreOriginal();
            return;
        }

        // Nothing ever ran on the game thread, or the engine calls are off: there is no director to give back.
        if (m_GameThread.load() == std::thread::id{} || m_SetMode.load() == nullptr) return;

        // Another thread: an Update that was already running when the request went off may still save the type and set the debug director after this
        // looks at it. So first one whole pass that started after the flag, then Update gives the type back in the next one.
        const auto deadline{ std::chrono::steady_clock::now() + timeout };
        const std::uint64_t passes{ m_Passes.load() };

        while (m_Passes.load() == passes)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                m_Log.Message("[OwnCameraService] WARNING: The game thread did not finish its update in time.");
                return;
            }

            std::this_thread::sleep_for(k_OwnCameraReleasePoll);
        }

        while (m_SetMode.load() != nullptr && m_Original.load() != k_NoDirectorType)
        {
            if (std::chrono::steady_clock::now() >= deadline)
            {
                m_Log.Message("[OwnCameraService] WARNING: The game thread did not give the director type back in time.");
                return;
            }

            std::this_thread::sleep_for(k_OwnCameraReleasePoll);
        }
    }
}
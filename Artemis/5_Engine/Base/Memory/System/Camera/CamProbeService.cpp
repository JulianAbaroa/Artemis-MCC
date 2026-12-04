module;

#include <windows.h>

module Engine.Base.Memory.System;
import :CamProbe;

import Blam.Layout.Object.Type;
import Blam.Layout.Player.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::Constant::k_ThreadContextMappingOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextTimeGlobalsOffset;
    using Blam::Layout::Object::Type::Constant::k_TimeGlobalsEngineTickOffset;
    using Blam::Layout::Player::Type::Mapping::k_OutputUserPlayer;

    using Engine::Base::Memory::System::MemoryReaderService;
    using Engine::Base::Memory::Type::CamProbe::CamProbeMode;
    using Engine::Base::Memory::Type::CamProbe::DebugSetFlyingFunction;
    using Engine::Base::Memory::Type::CamProbe::DirectorSetModeFunction;

    using Engine::Base::Memory::Type::CamProbe::k_CameraVtableFly;
    using Engine::Base::Memory::Type::CamProbe::k_CameraVtableStatic;
    using Engine::Base::Memory::Type::CamProbe::k_CamProbeCameraNames;
    using Engine::Base::Memory::Type::CamProbe::k_CamProbeMaxLinesPerSecond;
    using Engine::Base::Memory::Type::CamProbe::k_CamProbeReleasePoll;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorBlockStride;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorCameraOffset;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorModeOffset;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorPerspectiveOffset;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorStateOffset;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorStateStride;
    using Engine::Base::Memory::Type::CamProbe::k_DirectorTypeDebug;
    using Engine::Base::Memory::Type::CamProbe::k_MappingViewUnitOffset;
    using Engine::Base::Memory::Type::CamProbe::k_NoDirectorType;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverCommandPointerOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverFlagsOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverLocationOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverNoClipBit;
    using Engine::Base::Memory::Type::CamProbe::k_ObserverResultValidOffset;
    using Engine::Base::Memory::Type::CamProbe::k_ThreadContextDirectorOffset;
    using Engine::Base::Memory::Type::ObserverCamera::k_ObserverUserStride;
    using Engine::Base::Memory::Type::ObserverCamera::k_OverrideUser;
    using Engine::Base::Memory::Type::ObserverCamera::k_ThreadContextObserverGlobalsOffset;
    using Engine::Base::Memory::Type::Signature::k_CamProbeWindow;
    using Engine::Base::Memory::Type::Signature::k_DebugSetFlyingPrologue;
    using Engine::Base::Memory::Type::Signature::k_DebugSetFlyingRva;
    using Engine::Base::Memory::Type::Signature::k_DirectorSetModePrologue;
    using Engine::Base::Memory::Type::Signature::k_DirectorSetModeRva;

    constexpr std::chrono::seconds k_Second{ 1 };

    // return: The value at the address, or nothing when it cannot be read.
    template<typename T>
    auto ReadValue(MemoryReaderService& reader, std::uintptr_t address) -> std::optional<T>
    {
        T value{};
        if (!reader.ReadRaw(address, &value, sizeof(T))) return std::nullopt;
        return value;
    }

    // return: The hex value, or "??" when it was not read.
    auto Hex(std::optional<std::uint32_t> value) -> std::string
    {
        return value ? std::format("{:X}", *value) : std::string{ "??" };
    }

    // return: The rva of a vtable with the name of the camera when A21 knows it, or "??" when it was not read or is not inside the image.
    auto VtableText(std::optional<std::uint64_t> vtable, std::uintptr_t imageBase, bool isCamera) -> std::string
    {
        if (!vtable || imageBase == 0 || *vtable < imageBase) return "??";

        const std::uint32_t rva{ static_cast<std::uint32_t>(*vtable - imageBase) };

        if (isCamera)
        {
            for (const auto& entry : k_CamProbeCameraNames)
            {
                if (entry.Rva == rva) return std::format("{:X}({})", rva, entry.Name);
            }
        }

        return std::format("{:X}", rva);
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

    // Clears the no clip bit and nothing else of the flags byte of the observer.
    auto ClearNoClip(std::uintptr_t observer) -> void
    {
        __try
        {
            auto* flags{ reinterpret_cast<std::uint8_t*>(observer + k_ObserverFlagsOffset) };
            *flags = static_cast<std::uint8_t>(*flags & ~k_ObserverNoClipBit);
        }
        __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH)
        {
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
    auto CamProbeService::Install() -> bool
    {
        // The window is 0: the prologue must begin exactly at the RVA.
        const std::uintptr_t setMode{ m_AOBService.FindFunctionAtRva(k_DirectorSetModePrologue, k_DirectorSetModeRva, k_CamProbeWindow) };
        const std::uintptr_t setFlying{ m_AOBService.FindFunctionAtRva(k_DebugSetFlyingPrologue, k_DebugSetFlyingRva, k_CamProbeWindow) };

        if (setMode == 0)
        {
            m_Log.Message("[CamProbeService] ERROR: The director set mode was not found at rva {:X}, the own camera does nothing.", k_DirectorSetModeRva);
        }

        if (setFlying == 0)
        {
            m_Log.Message("[CamProbeService] ERROR: The debug flying switch was not found at rva {:X}, the camera mode is not set.", k_DebugSetFlyingRva);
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
        m_Log.Message("[CamProbeService] INFO: The probe is ready (set mode {}, flying switch {}).", setMode != 0, setFlying != 0);
        return true;
    }

    auto CamProbeService::Uninstall() -> void
    {
        m_SetMode.store(nullptr);
        m_SetFlying.store(nullptr);
        m_Original.store(k_NoDirectorType);
        m_GameThread.store(std::thread::id{});
        m_GameThreadContext.store(0);
        m_IsResetPending.store(true);
        m_Store.Reset();
    }

    auto CamProbeService::Disable(std::string_view what, bool isFlyingFault) -> void
    {
        // The first fault is the one that logs: the exchange tells it.
        const bool isFlyingSet{ m_SetFlying.exchange(nullptr) != nullptr };
        bool isModeSet{ false };

        if (isFlyingFault)
        {
            // The director type can still be given back, so user 0 does not stay on the debug director. Then the type is not driven any more.
            this->RestoreOriginal();
            isModeSet = m_SetMode.exchange(nullptr) != nullptr;
        }
        else
        {
            isModeSet = m_SetMode.exchange(nullptr) != nullptr;
        }

        m_Original.store(k_NoDirectorType);

        if (isModeSet || isFlyingSet) m_Log.Message("[CamProbe] ERROR: fault in {}, the probe is off until the next engine.", what);
    }

    auto CamProbeService::ResetLocal() -> void
    {
        m_IsOwnOn = false;
        m_IsSetDone = false;
        m_Sets = 0;
        m_Reclaims = 0;
        m_Flies = 0;
        m_FxFrames = 0;
        m_FxMoved = 0;
        m_LastPhoto.clear();
        m_Stamp.clear();
        m_FxSecond = steady_clock::time_point{};
        m_LineWindow = steady_clock::time_point{};
        m_Lines = 0;
        m_Dropped = 0;
    }

    auto CamProbeService::RollWindow(steady_clock::time_point now) -> void
    {
        if (now - m_LineWindow < k_Second) return;

        if (m_Dropped > 0) m_Log.Message("[CamProbe] INFO: dropped {}.", m_Dropped);

        m_Dropped = 0;
        m_Lines = 0;
        m_LineWindow = now;
    }

    auto CamProbeService::Emit(std::string_view text) -> void
    {
        if (m_Lines >= k_CamProbeMaxLinesPerSecond)
        {
            ++m_Dropped;
            return;
        }

        ++m_Lines;
        m_Log.Message("[CamProbe] INFO: {}", text);
    }

    auto CamProbeService::RestoreOriginal() -> void
    {
        const std::int64_t original{ m_Original.exchange(k_NoDirectorType) };
        if (original == k_NoDirectorType) return;

        const DirectorSetModeFunction setMode{ m_SetMode.load() };
        if (setMode == nullptr) return;

        if (!CallSetMode(setMode, k_OverrideUser, static_cast<std::int32_t>(original)))
        {
            this->Disable("director_set_mode", false);
            return;
        }

        this->Emit(std::format("{} restore type {}", m_Stamp, original));
    }

    auto CamProbeService::DriveDirector(std::uintptr_t block, std::optional<std::uint32_t> type) -> void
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

            ++m_Sets;

            if (m_IsSetDone)
            {
                ++m_Reclaims;
                this->Emit(std::format("{} reclaim #{} (was {})", m_Stamp, m_Reclaims, *type));
            }
            else
            {
                this->Emit(std::format("{} set type 3 (was {})", m_Stamp, *type));
            }

            m_IsSetDone = true;
        }

        // The flying switch belongs to the debug director: only with its type.
        if (setFlying != nullptr && *type == k_DirectorTypeDebug)
        {
            const bool isFlying{ m_Store.GetMode() == CamProbeMode::Fly };
            const std::uint32_t wanted{ isFlying ? k_CameraVtableFly : k_CameraVtableStatic };
            const std::uintptr_t imageBase{ m_ImageBase.load() };

            const std::optional<std::uint64_t> camera{ ReadValue<std::uint64_t>(m_Reader, block + k_DirectorCameraOffset) };
            const bool isWanted{ camera && imageBase != 0 && *camera >= imageBase && *camera - imageBase == wanted };

            if (camera && !isWanted)
            {
                if (!CallSetFlying(setFlying, block, isFlying))
                {
                    this->Disable("debug_set_flying", true);
                    return;
                }

                ++m_Flies;
                this->Emit(std::format("{} fly {}", m_Stamp, isFlying ? 1 : 0));
            }
        }
    }

    auto CamProbeService::FlushFx(steady_clock::time_point now, bool isForced) -> void
    {
        if (!isForced && now - m_FxSecond < k_Second) return;
        m_FxSecond = now;

        const auto fx{ m_Store.TakeFx() };
        m_FxFrames += fx.Frames;
        m_FxMoved += fx.Moved;

        if (fx.Moved == 0 && fx.MaxMove == 0.0f && fx.MaxAngle == 0.0f) return;

        this->Emit(std::format("fx frames={} moved={} dpos={:.4f} dang={:.3f}", fx.Frames, fx.Moved, fx.MaxMove, fx.MaxAngle));
    }

    auto CamProbeService::LogPhoto(std::uintptr_t threadContext, std::uintptr_t directors, std::uintptr_t block, std::uintptr_t observer) -> void
    {
        const std::uintptr_t user{ k_OverrideUser };
        const std::uintptr_t imageBase{ m_ImageBase.load() };

        const std::uintptr_t state{ directors + k_DirectorStateOffset + (user * k_DirectorStateStride) };
        std::optional<std::uint32_t> type{};
        std::optional<std::uint32_t> perspective{};
        std::optional<std::uint32_t> mode{};
        std::optional<std::uint64_t> camera{};
        std::optional<std::uint64_t> director{};

        if (directors != 0)
        {
            type = ReadValue<std::uint32_t>(m_Reader, state);
            perspective = ReadValue<std::uint32_t>(m_Reader, state + k_DirectorPerspectiveOffset);
            mode = ReadValue<std::uint32_t>(m_Reader, state + k_DirectorModeOffset);
            camera = ReadValue<std::uint64_t>(m_Reader, block + k_DirectorCameraOffset);
            director = ReadValue<std::uint64_t>(m_Reader, block);
        }

        std::optional<std::uint32_t> view{};
        std::optional<std::uint32_t> unit{};
        const std::optional<std::uintptr_t> mapping{ ReadValue<std::uintptr_t>(m_Reader, threadContext + k_ThreadContextMappingOffset) };

        if (mapping && *mapping != 0)
        {
            view = ReadValue<std::uint32_t>(m_Reader, *mapping + k_OutputUserPlayer);
            unit = ReadValue<std::uint32_t>(m_Reader, *mapping + k_MappingViewUnitOffset);
        }

        std::optional<std::uint32_t> valid{};
        std::optional<std::uint32_t> location{};
        std::optional<std::uint32_t> command{};

        if (observer != 0)
        {
            valid = ReadValue<std::uint32_t>(m_Reader, observer + k_ObserverResultValidOffset);
            location = ReadValue<std::uint32_t>(m_Reader, observer + k_ObserverLocationOffset);

            const std::optional<std::uintptr_t> commandPointer{ ReadValue<std::uintptr_t>(m_Reader, observer + k_ObserverCommandPointerOffset) };
            if (commandPointer && *commandPointer != 0) command = ReadValue<std::uint32_t>(m_Reader, *commandPointer);
        }

        const std::optional<bool> entryNoClip{ m_Store.GetEntryNoClip() };

        const std::string photo{ std::format("type={} persp={} mode={} cam={} dir={} view={} unit={} valid={} loc={} cmd={} nc={}",
            Hex(type), Hex(perspective), Hex(mode), VtableText(camera, imageBase, true), VtableText(director, imageBase, false), Hex(view), Hex(unit),
            Hex(valid), Hex(location), Hex(command), entryNoClip ? (*entryNoClip ? "1" : "0") : "??") };

        if (photo == m_LastPhoto) return;
        m_LastPhoto = photo;

        this->Emit(std::format("{} {}", m_Stamp, photo));
    }

    auto CamProbeService::Update(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0) return;

        // Update runs on the game thread only: Release finds it through these.
        m_GameThread.store(std::this_thread::get_id());
        m_GameThreadContext.store(threadContext);

        if (m_IsResetPending.exchange(false)) this->ResetLocal();

        const steady_clock::time_point now{ steady_clock::now() };
        this->RollWindow(now);

        // The observer block of user 0, for the detour.
        const std::optional<std::uintptr_t> observerGlobals{ ReadValue<std::uintptr_t>(m_Reader, threadContext + k_ThreadContextObserverGlobalsOffset) };
        const std::uintptr_t observer{ observerGlobals && *observerGlobals != 0 ? *observerGlobals + (k_OverrideUser * k_ObserverUserStride) : 0 };
        m_Store.SetObserver(observer);

        const bool isOwn{ m_Store.IsOwnCameraOn() && !m_IsReleased.load() };
        const bool isMeasuring{ isOwn || m_Store.IsNoClipOn() || m_OverrideStore.IsActive() };
        m_Store.SetMeasuring(isMeasuring);

        const std::optional<std::uintptr_t> directorsValue{ ReadValue<std::uintptr_t>(m_Reader, threadContext + k_ThreadContextDirectorOffset) };
        const std::uintptr_t directors{ directorsValue ? *directorsValue : 0 };
        const std::uintptr_t block{ directors + (k_OverrideUser * k_DirectorBlockStride) };

        // The stamp of the events of this update.
        std::optional<std::uint32_t> tick{};
        const std::optional<std::uintptr_t> timeGlobals{ ReadValue<std::uintptr_t>(m_Reader, threadContext + k_ThreadContextTimeGlobalsOffset) };
        if (timeGlobals && *timeGlobals != 0) tick = ReadValue<std::uint32_t>(m_Reader, *timeGlobals + k_TimeGlobalsEngineTickOffset);
        m_Stamp = std::format("t={} f={}", tick ? std::format("{}", *tick) : std::string{ "??" }, m_Store.GetFrame());

        if (isOwn)
        {
            if (!m_IsOwnOn)
            {
                // Own camera just went on: the summary counts from here.
                m_Sets = 0;
                m_Reclaims = 0;
                m_Flies = 0;
                m_FxFrames = 0;
                m_FxMoved = 0;
                m_IsOwnOn = true;
            }

            std::optional<std::uint32_t> type{};
            if (directors != 0) type = ReadValue<std::uint32_t>(m_Reader, directors + k_DirectorStateOffset + (k_OverrideUser * k_DirectorStateStride));

            this->DriveDirector(block, type);
        }
        else
        {
            this->RestoreOriginal();
            m_IsSetDone = false;

            if (m_IsOwnOn)
            {
                m_IsOwnOn = false;
                this->FlushFx(now, true);
                this->Emit(std::format("summary sets={} reclaims={} flies={} fxmoved={}/{}", m_Sets, m_Reclaims, m_Flies, m_FxMoved, m_FxFrames));
            }
        }

        if (!isMeasuring)
        {
            m_LastPhoto.clear();
            return;
        }

        this->FlushFx(now, false);
        this->LogPhoto(threadContext, directors, block, observer);
    }

    auto CamProbeService::Release(std::chrono::milliseconds timeout) -> void
    {
        // First: from now on Update takes the own camera as off, so it cannot set the debug director again while this restores the type.
        m_IsReleased.store(true);

        // The no clip request goes off too, and the bit the probe set must be cleared: Update cannot set it again.
        m_Store.SetNoClipOn(false);
        const bool isGameThread{ std::this_thread::get_id() == m_GameThread.load() };

        if (isGameThread)
        {
            const std::uintptr_t observer{ m_Store.GetObserver() };

            if (m_Store.IsNoClipApplied() && observer != 0)
            {
                ClearNoClip(observer);
                m_Store.SetNoClipApplied(false);
            }
        }
        else
        {
            // Another thread: the detour clears the bit in its next call.
            const auto clipDeadline{ steady_clock::now() + timeout };

            while (m_Store.IsNoClipApplied())
            {
                if (steady_clock::now() >= clipDeadline)
                {
                    m_Log.Message("[CamProbeService] WARNING: The game thread did not clear the no clip bit in time.");
                    break;
                }

                std::this_thread::sleep_for(k_CamProbeReleasePoll);
            }
        }

        if (m_Original.load() == k_NoDirectorType) return;

        // On the game thread nobody else can serve the return, so it is done here and it never waits.
        if (isGameThread)
        {
            this->RestoreOriginal();
            return;
        }

        // Another thread: Update does it, in a frame, once it takes the own camera as off.
        const auto deadline{ steady_clock::now() + timeout };
        while (m_SetMode.load() != nullptr && m_Original.load() != k_NoDirectorType)
        {
            if (steady_clock::now() >= deadline)
            {
                m_Log.Message("[CamProbeService] WARNING: The game thread did not give the director type back in time.");
                return;
            }

            std::this_thread::sleep_for(k_CamProbeReleasePoll);
        }
    }
}
module;

#include <windows.h>

module Engine.Base.Audio.System;

import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import std;

namespace
{
    using Engine::Base::Audio::Type::k_AnnouncerDefaultGain;
    using Engine::Base::Audio::Type::k_AnnouncerFadeSeconds;
    using Engine::Base::Audio::Type::k_AnnouncerRefreshPeriod;
    using Engine::Base::Audio::Type::k_AnnouncerSoundClass;
    using Engine::Base::Audio::Type::k_SoundClassCount;
    using Engine::Base::Audio::Type::k_SoundClassNamesRva;
    using Engine::Base::Audio::Type::k_SoundClassStateStride;
    using Engine::Base::Audio::Type::k_ThreadContextSoundClassStatesOffset;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Memory::Type::Signature::k_SetEventAudioVolumePrologue;
    using Engine::Base::Memory::Type::Signature::k_SetEventAudioVolumeRva;
    using Engine::Base::Memory::Type::Signature::k_SetEventAudioVolumeWindow;

    // The gain of a class at its default is exactly 0 dB: anything within this of it counts as default.
    constexpr float k_DefaultDecibelsTolerance{ 0.001f };

    // Exception filter: only an access violation is handled, anything else goes on to its own handler.
    auto FilterAccessViolation(unsigned long exceptionCode) -> int
    {
        return exceptionCode == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH;
    }

    // return: The index of the first sound class whose name holds the announcer class name (the match the engine does), nothing when none does.
    // Guarded: it reads the name table of the game module.
    // note: Only the first match is kept, so only that class is measured. The call itself reaches every class that matches, because the engine
    // matches by strstr. The index found in the game is 51.
    auto FindClassIndex(std::uintptr_t module) -> std::optional<std::uint32_t>
    {
        __try
        {
            const auto* names{ reinterpret_cast<const char* const*>(module + k_SoundClassNamesRva) };
            for (std::uint32_t index{ 0 }; index < k_SoundClassCount; ++index)
            {
                if (names[index] != nullptr && std::strstr(names[index], k_AnnouncerSoundClass) != nullptr) return index;
            }

            return std::nullopt;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return std::nullopt;
        }
    }

    // return: False if the engine command faulted.
    auto CallSetGain(Engine::Base::Audio::Type::SetEventAudioVolumeFunction setGain, float gain) -> bool
    {
        __try
        {
            setGain(k_AnnouncerSoundClass, gain, k_AnnouncerFadeSeconds);
            return true;
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return false;
        }
    }
}

namespace Engine::Base::Audio::System
{
    auto DecideAnnouncerCall(float requested, std::optional<float> lastApplied, bool isNewEpoch, std::chrono::nanoseconds sinceLastCall) -> bool
    {
        if (!lastApplied) return requested != k_AnnouncerDefaultGain;
        if (*lastApplied != requested) return true;
        if (requested == k_AnnouncerDefaultGain) return false;
        return isNewEpoch || sinceLastCall >= k_AnnouncerRefreshPeriod;
    }

    auto AnnouncerService::Forget() -> void
    {
        m_SetEventAudioVolume = nullptr;
        m_ClassIndex.reset();
        m_LastApplied.reset();
        m_IsResolveTried = false;
        m_IsDisabled = false;
    }

    auto AnnouncerService::EndEpoch() -> void
    {
        if (m_Store.GetCallCount() > 0)
        {
            m_Log.Message("[AnnouncerService] INFO: Match over: {} calls, the engine had put the announcer back {} times.", m_Store.GetCallCount(),
                m_Store.GetResetCount());
        }

        m_Store.ResetCounts();
        m_IsAppliedLogged = false;
        m_IsResetLogged = false;
    }

    auto AnnouncerService::Resolve() -> bool
    {
        if (m_SetEventAudioVolume != nullptr) return true;
        if (m_IsResolveTried || m_IsDisabled) return false;

        m_IsResolveTried = true;

        // The window is 0: the function must begin exactly at the RVA.
        const std::uintptr_t address{ m_AOBService.FindFunctionAtRva(k_SetEventAudioVolumePrologue, k_SetEventAudioVolumeRva,
            k_SetEventAudioVolumeWindow) };

        if (address == 0)
        {
            m_Log.Message("[AnnouncerService] ERROR: The sound class gain command was not found at rva {:X}, the announcer volume does nothing.",
                k_SetEventAudioVolumeRva);
            return false;
        }

        m_SetEventAudioVolume = reinterpret_cast<SetEventAudioVolumeFunction>(address);
        m_ClassIndex = FindClassIndex(m_Module);
        m_Log.Message("[AnnouncerService] INFO: The sound class gain command was found at rva {:X}, class index {}.", k_SetEventAudioVolumeRva,
            m_ClassIndex ? static_cast<int>(*m_ClassIndex) : -1);
        return true;
    }

    auto AnnouncerService::ReadDecibels(std::uintptr_t threadContext) const -> std::optional<float>
    {
        if (!m_ClassIndex) return std::nullopt;

        __try
        {
            const std::uintptr_t states{ *reinterpret_cast<const std::uintptr_t*>(threadContext + k_ThreadContextSoundClassStatesOffset) };
            if (states == 0) return std::nullopt;

            return *reinterpret_cast<const float*>(states + (static_cast<std::uintptr_t>(*m_ClassIndex) * k_SoundClassStateStride));
        }
        __except (FilterAccessViolation(GetExceptionCode()))
        {
            return std::nullopt;
        }
    }

    auto AnnouncerService::Update(std::uintptr_t threadContext) -> void
    {
        if (threadContext == 0) return;

        // The default gain with nothing ever sent leaves the game untouched: nothing else is looked at, not even the module or the clock. The
        // epoch is not tracked meanwhile, and the first epoch seen after this is a new one, which only resets counts that are zero.
        const float requested{ m_Store.GetRequestedGain() };
        if (!m_LastApplied && requested == k_AnnouncerDefaultGain) return;

        // The game module can be loaded again at another base for the next match (bc313f9), so what was found in the old one is found again.
        const auto module{ reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_GameModuleName)) };
        if (module != m_Module)
        {
            if (m_Module != 0 && m_SetEventAudioVolume != nullptr)
            {
                m_Log.Message("[AnnouncerService] INFO: The game module moved to {:X}: the sound class gain command is found again.", module);
            }

            m_Module = module;
            this->Forget();
        }

        if (module == 0) return;

        const std::uint64_t epoch{ m_LifecycleStore.GetTeardownEpoch() };
        const bool isNewEpoch{ epoch != m_Epoch };
        if (isNewEpoch)
        {
            this->EndEpoch();
            m_Epoch = epoch;

            // A map load tries again what failed before: a command not found or one that faulted.
            m_IsDisabled = false;
            m_IsResolveTried = false;
        }

        const auto now{ steady_clock::now() };
        const auto sinceLastCall{ m_LastApplied ? std::chrono::duration_cast<std::chrono::nanoseconds>(now - m_LastCall) : (std::chrono::nanoseconds::max)() };
        if (!DecideAnnouncerCall(requested, m_LastApplied, isNewEpoch, sinceLastCall)) return;
        if (!this->Resolve()) return;

        // A refresh of the same gain in the middle of a match: a class found at 0 dB means the engine put its default back since the last call.
        if (m_LastApplied && *m_LastApplied == requested && !isNewEpoch)
        {
            const std::optional<float> decibels{ this->ReadDecibels(threadContext) };
            if (decibels && std::abs(*decibels) < k_DefaultDecibelsTolerance)
            {
                m_Store.CountReset();
                if (!m_IsResetLogged)
                {
                    m_IsResetLogged = true;
                    m_Log.Message("[AnnouncerService] INFO: The engine put the announcer back at 0 dB {} ms after the last call.",
                        std::chrono::duration_cast<std::chrono::milliseconds>(sinceLastCall).count());
                }
            }
        }

        if (!CallSetGain(m_SetEventAudioVolume, requested))
        {
            m_Log.Message("[AnnouncerService] ERROR: The sound class gain command faulted, the announcer volume is off until the next map.");
            m_SetEventAudioVolume = nullptr;
            m_IsDisabled = true;
            return;
        }

        m_Store.CountCall();
        m_LastApplied = requested;
        m_LastCall = now;

        if (!m_IsAppliedLogged)
        {
            m_IsAppliedLogged = true;
            m_Log.Message("[AnnouncerService] INFO: Announcer volume set to {:.2f}.", requested);
        }
    }
}
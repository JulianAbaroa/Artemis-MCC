module;

#include <windows.h>

module Engine.Base.Film.System;

import Engine.Base.Film.Type;
import Engine.Base.Host.Type;
import Engine.Base.Memory.Type;
import Blam.Layout.Object.Type;
import std;

namespace
{
    using Blam::Layout::Object::Type::Constant::k_GameGlobalsTheaterOffset;
    using Blam::Layout::Object::Type::Constant::k_ThreadContextGameModeOffset;
    using Engine::Base::Film::Type::FilmScaleGlobals;
    using Engine::Base::Film::Type::k_FilmScaleRva;
    using Engine::Base::Film::Type::k_FilmScaleSourceRva;
    using Engine::Base::Film::Type::k_FilmSpeedDelay;
    using Engine::Base::Film::Type::k_MaxEngineFilmSpeed;
    using Engine::Base::Film::Type::k_NormalFilmSpeed;
    using Engine::Base::Film::Type::k_SetFilmScaleRva;
    using Engine::Base::Film::Type::k_SetFilmScaleSize;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Memory::Type::Signature::k_SetFilmScale;

    // The writes of the setter: where the 32 bit displacement of each one is, and where its instruction ends (the displacement counts from there).
    struct GlobalWrite
    {
        std::size_t Displacement{ 0 };
        std::size_t End{ 0 };
    };

    constexpr GlobalWrite k_ScaleWrite{ .Displacement = 0x19, .End = 0x1D };
    constexpr GlobalWrite k_ClampedScaleWrite{ .Displacement = 0x21, .End = 0x29 };
    constexpr GlobalWrite k_SourceWrite{ .Displacement = 0x2B, .End = 0x2F };
}

namespace Engine::Base::Film::System
{
    auto ReadFilmScaleGlobals(std::span<const std::uint8_t, k_SetFilmScaleSize> code, std::uint32_t rva) -> std::optional<FilmScaleGlobals>
    {
        const auto targetOf{ [&](const GlobalWrite& write) {
            std::uint32_t displacement{ 0 };
            std::memcpy(&displacement, code.data() + write.Displacement, sizeof(displacement));
            return rva + static_cast<std::uint32_t>(write.End) + displacement;
        } };

        const FilmScaleGlobals globals{ .Scale = targetOf(k_ScaleWrite), .Source = targetOf(k_SourceWrite) };
        if (targetOf(k_ClampedScaleWrite) != globals.Scale) return std::nullopt;
        return globals;
    }

    auto DecideFilmSpeed(float requested, float applied, float current, bool isEngineBusy) -> std::optional<float>
    {
        if (isEngineBusy) return std::nullopt;

        // A menu saves the speed and gives it back with the setter of the engine, so a higher one comes back clamped.
        const bool isOurs{ applied > 0.0f && (current == applied || current == (std::min)(applied, k_MaxEngineFilmSpeed)) };
        if (!isOurs && current != k_NormalFilmSpeed) return std::nullopt;

        const float target{ requested > 0.0f ? requested : k_NormalFilmSpeed };
        if (current == target) return std::nullopt;
        return target;
    }

    auto FilmSpeedService::Install() -> bool
    {
        // Globals of an engine whose teardown nobody saw may be gone.
        this->Attach(nullptr, nullptr);

        const auto module{ reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(k_GameModuleName)) };
        const std::uintptr_t function{ module != 0 ? m_AOBService.FindPattern(k_SetFilmScale) : 0 };

        std::optional<FilmScaleGlobals> globals{};
        if (function == module + k_SetFilmScaleRva)
        {
            globals = ReadFilmScaleGlobals(std::span<const std::uint8_t, k_SetFilmScaleSize>{ reinterpret_cast<const std::uint8_t*>(function),
                k_SetFilmScaleSize }, k_SetFilmScaleRva);
        }

        const bool isKnown{ globals == FilmScaleGlobals{ .Scale = k_FilmScaleRva, .Source = k_FilmScaleSourceRva } };
        m_Store.SetUnsupported(!isKnown);
        if (!isKnown)
        {
            m_Log.Message("[FilmSpeedService] ERROR: The speed of the films is not at rva {:X} of this Reach, the film speed does nothing.",
                k_FilmScaleRva);
            return false;
        }

        this->Attach(reinterpret_cast<float*>(module + globals->Scale), reinterpret_cast<const std::uint8_t*>(module + globals->Source));
        m_Module = module;
        m_Log.Message("[FilmSpeedService] INFO: The speed of the films was found at rva {:X}.", globals->Scale);
        return true;
    }

    auto FilmSpeedService::Attach(float* scale, const std::uint8_t* source) -> void
    {
        this->Reset();
        m_Module = 0;
        m_Scale = scale;
        m_Source = source;
    }

    auto FilmSpeedService::Uninstall() -> void
    {
        const bool isLoaded{ m_Module == 0 || reinterpret_cast<std::uintptr_t>(::GetModuleHandleW(k_GameModuleName)) == m_Module };
        if (m_Scale != nullptr && isLoaded && m_Applied > 0.0f)
        {
            if (const auto speed{ DecideFilmSpeed(0.0f, m_Applied, *m_Scale, *m_Source != 0) }) *m_Scale = *speed;
        }

        this->Attach(nullptr, nullptr);
    }

    auto FilmSpeedService::Update(std::uintptr_t threadContext, steady_clock::time_point now) -> void
    {
        if (m_Scale == nullptr) return;

        if (!this->IsFilm(threadContext))
        {
            this->Reset();
            return;
        }

        const float current{ *m_Scale };
        m_Store.SetCurrentSpeed(current);

        // Until the resources of the map are loaded no tick is recorded, and the ones that pass are lost: a fast film would lose more.
        if (m_LifecycleStore.GetLoadedEpoch() != m_LifecycleStore.GetTeardownEpoch()) return;
        if (!m_LoadedTime) m_LoadedTime = now;
        if (now - *m_LoadedTime < k_FilmSpeedDelay) return;

        const float requested{ m_Store.GetRequestedSpeed() };
        if (requested <= 0.0f && m_Applied <= 0.0f) return;

        if (const auto speed{ DecideFilmSpeed(requested, m_Applied, current, *m_Source != 0) })
        {
            *m_Scale = *speed;
            m_Applied = requested;
            m_Store.SetCurrentSpeed(*speed);

            if (*speed != m_Logged) m_Log.Message("[FilmSpeedService] INFO: Film speed x{:g}.", *speed);
            m_Logged = *speed;
        }
        else if (requested <= 0.0f && current == k_NormalFilmSpeed)
        {
            // The engine already put the film back at the normal speed (the end of a jump).
            m_Applied = 0.0f;
        }
    }

    auto FilmSpeedService::IsFilm(std::uintptr_t threadContext) const -> bool
    {
        if (threadContext == 0) return false;

        const auto gameGlobals{ m_MemoryReaderService.Read<std::uintptr_t>(threadContext, k_ThreadContextGameModeOffset) };
        return gameGlobals != 0 && m_MemoryReaderService.Read<std::uint8_t>(gameGlobals, k_GameGlobalsTheaterOffset) != 0;
    }

    auto FilmSpeedService::Reset() -> void
    {
        m_Applied = 0.0f;
        m_Logged = 0.0f;
        m_LoadedTime.reset();
        m_Store.SetCurrentSpeed(std::nullopt);
    }
}
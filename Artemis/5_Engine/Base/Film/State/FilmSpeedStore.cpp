module Engine.Base.Film.State;
import :FilmSpeed;

import Engine.Base.Film.Type;
import std;

namespace
{
    using Engine::Base::Film::Type::k_MaxFilmSpeed;
    using Engine::Base::Film::Type::k_MinFilmSpeed;
}

namespace Engine::Base::Film::State
{
    auto FilmSpeedStore::SetRequestedSpeed(float speed) -> void
    {
        const bool isRequest{ std::isfinite(speed) && speed > 0.0f };
        m_RequestedSpeed.store(isRequest ? std::clamp(speed, k_MinFilmSpeed, k_MaxFilmSpeed) : 0.0f, std::memory_order_relaxed);
    }

    auto FilmSpeedStore::GetRequestedSpeed() const -> float
    {
        return m_RequestedSpeed.load(std::memory_order_relaxed);
    }

    auto FilmSpeedStore::SetCurrentSpeed(std::optional<float> speed) -> void
    {
        m_CurrentSpeed.store(speed.value_or(k_NoFilm), std::memory_order_relaxed);
    }

    auto FilmSpeedStore::GetCurrentSpeed() const -> std::optional<float>
    {
        const float speed{ m_CurrentSpeed.load(std::memory_order_relaxed) };
        if (speed == k_NoFilm) return std::nullopt;
        return speed;
    }

    auto FilmSpeedStore::SetUnsupported(bool value) -> void
    {
        m_IsUnsupported.store(value, std::memory_order_relaxed);
    }

    auto FilmSpeedStore::IsUnsupported() const -> bool
    {
        return m_IsUnsupported.load(std::memory_order_relaxed);
    }
}
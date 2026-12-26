export module Engine.Base.Film.State:FilmSpeed;

import std;

export namespace Engine::Base::Film::State
{
    // The speed the films of the theater must play at (BOT4), and the one they play at now. The request holds for every film until it changes.
    // note: Atomics only: the UI and the bench write the request, the game thread reads it and writes the rest. Not saved in the settings:
    // Artemis always starts without changing the speed.
    class FilmSpeedStore
    {
    public:
        FilmSpeedStore() = default;
        ~FilmSpeedStore() = default;

        FilmSpeedStore(const FilmSpeedStore&) = delete;
        auto operator=(const FilmSpeedStore&) -> FilmSpeedStore& = delete;

        // param speed: Clamped to k_MinFilmSpeed..k_MaxFilmSpeed. 0, less or a value that is not a number leaves the speed to the theater.
        auto SetRequestedSpeed(float speed) -> void;

        // return: The speed asked for, 0 when it is left to the theater.
        auto GetRequestedSpeed() const -> float;

        // param speed: The speed of the film being played, or nothing without a film.
        auto SetCurrentSpeed(std::optional<float> speed) -> void;
        auto GetCurrentSpeed() const -> std::optional<float>;

        // Whether the last Reach that was loaded is a build whose films Artemis cannot change.
        auto SetUnsupported(bool value) -> void;
        auto IsUnsupported() const -> bool;

    private:
        // The current speed without a film.
        static constexpr float k_NoFilm{ -1.0f };

        std::atomic<float> m_RequestedSpeed{ 0.0f };
        std::atomic<float> m_CurrentSpeed{ k_NoFilm };
        std::atomic<bool> m_IsUnsupported{ false };
    };
}
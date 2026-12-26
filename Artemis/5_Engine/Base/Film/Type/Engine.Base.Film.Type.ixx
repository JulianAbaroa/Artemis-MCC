export module Engine.Base.Film.Type;

import std;

// The speed of the films of the theater (BOT4). The rvas are of the haloreach.dll linked at 0x68A0EFE1 (md5 012f4079af9a8bb0f624c178af8e0753).
export namespace Engine::Base::Film::Type
{
    // Setter of the speed of a film (k_SetFilmScale in Engine.Base.Memory.Type): clamps it to 0..k_MaxEngineFilmSpeed and writes both globals below.
    // note: It is not called: its code is only read, to prove that the globals are where Artemis expects them.
    inline constexpr std::uint32_t k_SetFilmScaleRva{ 0x5BF64 };
    inline constexpr std::size_t k_SetFilmScaleSize{ 48 };

    // The speed (0 = paused, and at the end of the film), and the byte that is not zero while the engine keeps the speed for itself (a jump).
    inline constexpr std::uint32_t k_FilmScaleRva{ 0x278EE3C };
    inline constexpr std::uint32_t k_FilmScaleSourceRva{ 0x278EE40 };

    // Highest speed the functions of the engine write. Above it the global is written directly, and a menu that gives the speed back gives this.
    inline constexpr float k_MaxEngineFilmSpeed{ 3.0f };

    inline constexpr float k_NormalFilmSpeed{ 1.0f };

    // Limits of a request. The engine runs at most 10 ticks per frame, so a higher speed would change nothing at 60 frames per second.
    inline constexpr float k_MinFilmSpeed{ 0.1f };
    inline constexpr float k_MaxFilmSpeed{ 10.0f };

    // How long a film runs at its own speed after the map is loaded, so the recorders ask for every tick before the ticks come faster.
    inline constexpr std::chrono::milliseconds k_FilmSpeedDelay{ 1000 };

    // Rvas of the globals the code of the setter writes.
    struct FilmScaleGlobals
    {
        std::uint32_t Scale{ 0 };
        std::uint32_t Source{ 0 };

        auto operator==(const FilmScaleGlobals&) const -> bool = default;
    };
}
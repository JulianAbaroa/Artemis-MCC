export module Engine.Base.Film.System;

import Common.Log.System;
import Engine.Base.Film.Type;
import Engine.Base.Film.State;
import Engine.Base.Lifecycle.State;
import Engine.Base.Memory.System;
import std;

namespace
{
    using Engine::Base::Film::Type::FilmScaleGlobals;
    using Engine::Base::Film::Type::k_SetFilmScaleSize;
}

export namespace Engine::Base::Film::System
{
    // Reads from the code of the setter of the speed which globals it writes.
    // param code: The bytes of the function, which must match its signature.
    // param rva: Rva of the function.
    // return: Nothing when its two writes of the speed do not go to the same place.
    auto ReadFilmScaleGlobals(std::span<const std::uint8_t, k_SetFilmScaleSize> code, std::uint32_t rva) -> std::optional<FilmScaleGlobals>;

    // Decides the speed to write into a film.
    // param requested: The speed asked for, 0 to leave it to the theater.
    // param applied: The last speed Artemis wrote in this film and did not take back, 0 for none.
    // param current: The speed of the film now.
    // param isEngineBusy: Whether the engine keeps the speed for itself (a jump).
    // return: Nothing when the speed stays. Only the normal speed and the one of Artemis are changed: a paused or ended film (0) and the
    // speed the user gives with the trigger stay as they are, and the request comes back when the film goes back to the normal speed.
    // note: A menu gives a speed over 3 back as 3, so with a request over 3 a film at 3 counts as the one of Artemis, also when the trigger put it there.
    auto DecideFilmSpeed(float requested, float applied, float current, bool isEngineBusy) -> std::optional<float>;

    // Keeps the films of the theater at the speed asked for (BOT4). It writes the speed the theater itself uses, and only while a film plays: the time
    // scale of a match is another one (LifecycleStore), which a film ignores.
    // note: Install and Uninstall run while the hook that calls Update is not installed. Update runs on the game thread only.
    class FilmSpeedService
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using AOBService = Engine::Base::Memory::System::AOBService;
        using MemoryReaderService = Engine::Base::Memory::System::MemoryReaderService;
        using LifecycleStore = Engine::Base::Lifecycle::State::LifecycleStore;
        using FilmSpeedStore = Engine::Base::Film::State::FilmSpeedStore;

    public:
        FilmSpeedService(Log& log, AOBService& aobService, MemoryReaderService& memoryReaderService, LifecycleStore& lifecycleStore,
            FilmSpeedStore& store) :
            m_Log(log), m_AOBService(aobService), m_MemoryReaderService(memoryReaderService), m_LifecycleStore(lifecycleStore), m_Store(store) {}
        ~FilmSpeedService() = default;

        FilmSpeedService(const FilmSpeedService&) = delete;
        auto operator=(const FilmSpeedService&) -> FilmSpeedService& = delete;

        // Finds the speed of the films in the game module, again on every call. If the setter is not where it was, or writes other globals, it logs an ERROR, tells
        // the store and Update does nothing.
        // return: True if it is found.
        // note: The module is loaded again for every match and film: find it with the engine, forget it at the unhook.
        auto Install() -> bool;

        // Uses these globals. Install calls it with the ones of the game.
        // param source: Not zero while the engine keeps the speed for itself.
        auto Attach(float* scale, const std::uint8_t* source) -> void;

        // Puts the film back at the normal speed if it plays at the one of Artemis, and forgets the globals. The request stays.
        // note: A paused film is not touched. If a menu is open, it gives its saved speed back later, 3 at most.
        // note: Without the module Install found (a teardown nobody saw) nothing is written: the globals went with it.
        auto Uninstall() -> void;

        // Writes the speed DecideFilmSpeed gives, if any, once the film is loaded and k_FilmSpeedDelay passed. Publishes the speed of the film.
        // param threadContext: The engine thread context of the game thread, 0 if there is none.
        // note: The engine already used the speed for the ticks of this frame, so a change applies from the next one.
        auto Update(std::uintptr_t threadContext, steady_clock::time_point now) -> void;

    private:
        Log& m_Log;
        AOBService& m_AOBService;
        MemoryReaderService& m_MemoryReaderService;
        LifecycleStore& m_LifecycleStore;
        FilmSpeedStore& m_Store;

        // Base of the module the globals are in, 0 when they were given with Attach.
        std::uintptr_t m_Module{ 0 };
        float* m_Scale{ nullptr };
        const std::uint8_t* m_Source{ nullptr };

        // The last speed written in this film and not taken back, 0 for none.
        float m_Applied{ 0.0f };

        // The speed of the last line of the log, so the ones after a pause or a jump are not logged.
        float m_Logged{ 0.0f };

        // When the film was seen with its map loaded.
        std::optional<steady_clock::time_point> m_LoadedTime{};

        auto IsFilm(std::uintptr_t threadContext) const -> bool;
        auto Reset() -> void;
    };
}
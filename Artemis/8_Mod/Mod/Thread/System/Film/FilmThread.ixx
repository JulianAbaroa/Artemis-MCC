export module Mod.Thread.System:Film;

import Services.Layer;
import Engine.Base.Layer;
import Engine.Match.Layer;
import std;

export namespace Mod::Thread::System
{
    // Thread that serves the requests to open a film of the theater (BOT4) while the lifecycle runs. It copies files of hundreds of MB, so nothing else
    // runs in it.
    class FilmThread
    {
    public:
        FilmThread(Services::Layer& service, Engine::Base::Layer& base, Engine::Match::Layer& match) :
            m_Service(service), m_Base(base), m_Match(match) {}
        ~FilmThread() = default;

        // Blocks until the lifecycle stops.
        auto Run() -> void;

    private:
        Services::Layer& m_Service;
        Engine::Base::Layer& m_Base;
        Engine::Match::Layer& m_Match;
    };
}
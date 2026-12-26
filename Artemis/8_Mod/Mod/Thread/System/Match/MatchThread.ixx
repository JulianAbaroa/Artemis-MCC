export module Mod.Thread.System:Match;

import Services.Layer;
import Engine.Base.Layer;
import Engine.Match.Layer;
import Mod.Match.System;
import std;

export namespace Mod::Thread::System
{
    // Thread that writes the match recording (BOT1). Its own, like the one of the poses, so a slow disk of one does not hold the other.
    // note: Runs until the lifecycle stops, then writes what is queued. A recording in progress gets the time to end.
    class MatchThread
    {
    private:
        using MatchRecorderService = Mod::Match::System::MatchRecorderService;

    public:
        MatchThread(Services::Layer& service, Engine::Base::Layer& base, Engine::Match::Layer& match, MatchRecorderService& recorder) :
            m_Service(service), m_Base(base), m_Match(match), m_Recorder(recorder) {}
        ~MatchThread() = default;

        // Runs the thread loop until the lifecycle stops.
        auto Run() -> void;

    private:
        Services::Layer& m_Service;
        Engine::Base::Layer& m_Base;
        Engine::Match::Layer& m_Match;
        MatchRecorderService& m_Recorder;

        // Marks the end of the film being recorded once it stands at its last frame.
        // note: Here and not in the AI thread, which never reads the memory of the game. The reads are the safe ones of the film probe.
        auto LookForFilmEnd() -> void;
    };
}
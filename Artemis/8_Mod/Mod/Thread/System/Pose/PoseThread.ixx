export module Mod.Thread.System:Pose;

import Services.Layer;
import Engine.Base.Layer;
import Engine.Match.Layer;
import Mod.Pose.System;
import std;

export namespace Mod::Thread::System
{
    // Thread that writes the pose recording (GRAB.2, DA0426). It has its own thread and does not share the one of the TickDump: that one serves a
    // development tool that the user starts and stops from the UI, and it blocks on its own requests, while the recording runs through a whole training
    // and must drain its queue at its own pace without waiting for anybody.
    // note: Runs until the lifecycle stops, then writes what is queued and the footer of the file.
    class PoseThread
    {
    private:
        using PoseRecorderService = Mod::Pose::System::PoseRecorderService;

    public:
        PoseThread(Services::Layer& service, Engine::Base::Layer& base, Engine::Match::Layer& match, PoseRecorderService& recorder) :
            m_Service(service), m_Base(base), m_Match(match), m_Recorder(recorder) {}
        ~PoseThread() = default;

        // Runs the thread loop until the lifecycle stops.
        auto Run() -> void;

    private:
        Services::Layer& m_Service;
        Engine::Base::Layer& m_Base;
        Engine::Match::Layer& m_Match;
        PoseRecorderService& m_Recorder;
    };
}
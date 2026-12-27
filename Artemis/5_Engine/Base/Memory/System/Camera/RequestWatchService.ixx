export module Engine.Base.Memory.System:RequestWatch;

import Common.Log.System;
import Engine.Base.Memory.Type;
import Engine.Base.Memory.State;
import std;

export namespace Engine::Base::Memory::System
{
    // Writes in the log how late the requests of the Viewer are (own camera, POV, camera override), which ones ended without being withdrawn and which threads run Present and the game, so a camera
    // that goes back to the player can be told from the log.
    // note: At most one line per request and kind every k_RequestLogPeriod, plus one of the whole match at its end, with zeros too.
    class RequestWatchService
    {
    private:
        using steady_clock = std::chrono::steady_clock;

        using Log = Common::Log::System::Log;

        using RequestLogState = Engine::Base::Memory::Type::Store::RequestLogState;

        using PresentBeatStore = Engine::Base::Memory::State::PresentBeatStore;
        using RequestLifeStore = Engine::Base::Memory::State::RequestLifeStore;

    public:
        RequestWatchService(Log& log, PresentBeatStore& presentBeatStore, RequestLifeStore& ownCamera, RequestLifeStore& pov, RequestLifeStore& cameraOverride) :
            m_Log(log), m_PresentBeatStore(presentBeatStore), m_Lives{ &ownCamera, &pov, &cameraOverride } {}
        ~RequestWatchService() = default;

        RequestWatchService(const RequestWatchService&) = delete;
        auto operator=(const RequestWatchService&) -> RequestWatchService& = delete;

        // Counts the frame of the game and logs what changed since the last line.
        // param gameThread: The thread it runs on.
        // note: Game thread only, after the requests of the frame were read.
        auto Update(std::uint32_t gameThread, steady_clock::time_point now) -> void;

        // Logs the match that ends, if Update ran in it, and starts over.
        // note: After the hook that calls Update is removed: it runs on the thread of the unhook.
        auto Finish() -> void;

    private:
        static constexpr std::size_t k_RequestCount{ 3 };

        Log& m_Log;
        PresentBeatStore& m_PresentBeatStore;
        std::array<RequestLifeStore*, k_RequestCount> m_Lives;

        std::array<RequestLogState, k_RequestCount> m_States{};
        bool m_IsStarted{ false };
        std::uint64_t m_FirstFrame{ 0 };

        // The threads of the last line about them.
        std::uint32_t m_PresentThread{ 0 };
        std::uint32_t m_GameThread{ 0 };
        steady_clock::time_point m_NextThreadLine{};

        auto CheckThreads(std::uint32_t gameThread, steady_clock::time_point now) -> void;

        // The late requests, which still held.
        auto CheckRequest(std::size_t request, steady_clock::time_point now) -> void;

        // The requests that ended: the camera or the view went back to the game.
        auto CheckEnded(std::size_t request, steady_clock::time_point now) -> void;
    };
}
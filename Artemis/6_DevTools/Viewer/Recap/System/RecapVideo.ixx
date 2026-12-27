export module DevTools.Viewer.Recap.System:Video;

import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Recap.State;
import DevTools.Viewer.Theater.Type;
import DevTools.Viewer.Theater.State;
import std;

export namespace DevTools::Viewer::Recap::System
{
    // return: The speeds of a video of the whole match that lasts that long with its closing (k_VideoClosingSeconds): k_PlaySpeed in its plays and as fast as it takes in
    // the rest, going from one to the other little by little. A match that does not fit at k_MaxFilmSpeed gives a longer video, and a very short one is never slowed down
    // under its real speed. Without points for a match without ticks.
    auto MakeSpeedPlan(const Recap::Type::RecapMatch& match, float videoSeconds) -> Theater::Type::SpeedPlan;

    // Gives the theater the speeds of the video its film was asked to last (TheaterControls::VideoSeconds), once the match of the film is read.
    // note: Thread of Present.
    class VideoPlanService
    {
    private:
        using RecapStore = DevTools::Viewer::Recap::State::RecapStore;
        using TheaterFilmTick = DevTools::Viewer::Theater::Type::TheaterFilmTick;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;

    public:
        VideoPlanService(const RecapStore& recapStore, TheaterStore& theaterStore) : m_RecapStore(recapStore), m_TheaterStore(theaterStore) {}
        ~VideoPlanService() = default;

        VideoPlanService(const VideoPlanService&) = delete;
        auto operator=(const VideoPlanService&) -> VideoPlanService& = delete;

        // Makes the plan when the one of the theater is of another film or length.
        // param film: None without a film in the theater.
        // return: Whether a video wants the match of its film and the recap has another. Said once for each load and length, so a file that is not read is not asked again.
        auto Follow(const std::optional<TheaterFilmTick>& film) -> bool;

    private:
        const RecapStore& m_RecapStore;
        TheaterStore& m_TheaterStore;

        // The load of the theater and the length the match was asked for.
        std::optional<std::pair<std::uint64_t, float>> m_Asked{};
    };
}
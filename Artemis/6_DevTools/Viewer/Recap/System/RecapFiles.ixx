export module DevTools.Viewer.Recap.System:Files;

import Common.Log.System;
import Services.Settings.State;
import Blam.Layout.MatchFile.Type;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Recap.State;
import DevTools.Viewer.Theater.Type;
import std;

export namespace DevTools::Viewer::Recap::System
{
    // return: The match of a recording: its living players with a body, without the ones that left, and who has each flag.
    auto MakeRecapMatch(const Blam::Layout::MatchFile::Type::MatchRecording& recording) -> Recap::Type::RecapMatch;

    // return: The match files of the folder, the last written first. Empty when there is no folder.
    auto ListRecapFiles(const std::filesystem::path& folder) -> std::vector<Recap::Type::RecapFile>;

    // Reads the match files (.gmatch) of the folder Matches of Artemis for the recap, on a thread of its own: a long match has millions of rows.
    // note: The requests are for one thread, the one of Present (the panel is drawn there too). One made while another is read is dropped.
    class RecapReaderService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using RecapStore = DevTools::Viewer::Recap::State::RecapStore;
        using TheaterFilmTick = DevTools::Viewer::Theater::Type::TheaterFilmTick;

    public:
        RecapReaderService(Log& log, const SettingsStore& settingsStore, RecapStore& recapStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_RecapStore(recapStore) {}
        ~RecapReaderService() = default;

        RecapReaderService(const RecapReaderService&) = delete;
        auto operator=(const RecapReaderService&) -> RecapReaderService& = delete;

        // Looks at what files there are.
        auto RequestList() -> void;

        // Loads a match for the film that is open now.
        // return: Whether it is being read. It is not while another one is.
        auto RequestLoad(std::filesystem::path path) -> bool;

        // Loads the match of the film the theater plays, once for each load of the theater and each match the game starts.
        // param film: None without a film in the theater: the match read for the last one is taken away, for its tick would be the one of the game.
        auto FollowTheater(const std::optional<TheaterFilmTick>& film) -> void;

        // The next FollowTheater puts the match of the film back when another one was loaded over it.
        auto FollowAgain() -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        RecapStore& m_RecapStore;

        // The load of the theater and the engine starts the match of its film was asked for.
        std::optional<std::pair<std::uint64_t, std::uint64_t>> m_Followed{};
        // The match read for the film of the theater, empty when it was there already.
        std::filesystem::path m_FollowedFile{};

        // Last, so it ends before what it uses.
        std::jthread m_Reader{};

        // Runs the work on the thread when nobody reads. The work gives the message to show, empty for none.
        // return: Whether nobody was reading.
        auto Start(std::function<std::string()> work) -> bool;

        // note: Throws std::runtime_error with the reason when it cannot be loaded.
        auto Load(const std::filesystem::path& path, std::uint64_t engineStarts) -> void;
    };
}
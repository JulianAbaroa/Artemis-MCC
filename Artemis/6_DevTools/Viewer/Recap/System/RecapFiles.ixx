export module DevTools.Viewer.Recap.System:Files;

import Common.Log.System;
import Services.Settings.State;
import Blam.Layout.MatchFile.Type;
import DevTools.Viewer.Recap.Type;
import DevTools.Viewer.Recap.State;
import std;

export namespace DevTools::Viewer::Recap::System
{
    // return: The match of a recording: its living players with a body, without the ones that left, and who has each flag.
    auto MakeRecapMatch(const Blam::Layout::MatchFile::Type::MatchRecording& recording) -> Recap::Type::RecapMatch;

    // return: The match files of the folder, the last written first. Empty when there is no folder.
    auto ListRecapFiles(const std::filesystem::path& folder) -> std::vector<Recap::Type::RecapFile>;

    // Reads the match files (.gmatch) of the folder Matches of Artemis for the recap, on a thread of its own: a long match has millions of rows.
    // note: The requests are for one thread, the one of the panel. One made while another is read is dropped.
    class RecapReaderService
    {
    private:
        using Log = Common::Log::System::Log;
        using SettingsStore = Services::Settings::State::SettingsStore;
        using RecapStore = DevTools::Viewer::Recap::State::RecapStore;

    public:
        RecapReaderService(Log& log, const SettingsStore& settingsStore, RecapStore& recapStore) :
            m_Log(log), m_SettingsStore(settingsStore), m_RecapStore(recapStore) {}
        ~RecapReaderService() = default;

        RecapReaderService(const RecapReaderService&) = delete;
        auto operator=(const RecapReaderService&) -> RecapReaderService& = delete;

        // Looks at what files there are.
        auto RequestList() -> void;

        // Loads a match for the film that is open now.
        auto RequestLoad(std::filesystem::path path) -> void;

    private:
        Log& m_Log;
        const SettingsStore& m_SettingsStore;
        RecapStore& m_RecapStore;

        // Last, so it ends before what it uses.
        std::jthread m_Reader{};

        // Runs the work on the thread when nobody reads. The work gives the message to show.
        auto Start(std::function<std::string()> work) -> void;

        // return: What was loaded, for the panel.
        // note: Throws std::runtime_error with the reason when it cannot be loaded.
        auto Load(const std::filesystem::path& path, std::uint64_t engineStarts) -> std::string;
    };
}
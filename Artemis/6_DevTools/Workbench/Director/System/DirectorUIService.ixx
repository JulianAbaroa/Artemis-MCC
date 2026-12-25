export module DevTools.Workbench.Director.System;

import DevTools.Viewer.Options.State;
import DevTools.Viewer.Animator.State;
import DevTools.Viewer.Camera.State;
import DevTools.Viewer.Director.Type;
import DevTools.Viewer.Director.State;
import DevTools.Viewer.Theater.State;
import std;

namespace
{
    constexpr std::size_t k_SequenceNameSize{ 64 };
}

export namespace DevTools::Workbench::Director::System
{
    // Draws the Director tab (VW.14, VW.16, DA0461): play and stop, the file of the map, the options, the buttons that add shots, the sequences and the
    // library. The shot that plays is marked.
    // note: Render thread. It only writes requests and edits to the store of the director.
    class DirectorUIService
    {
    private:
        using OptionsStore = DevTools::Viewer::Options::State::OptionsStore;
        using AnimatorStore = DevTools::Viewer::Animator::State::AnimatorStore;
        using ClockStore = DevTools::Viewer::Animator::State::ClockStore;
        using CameraStore = DevTools::Viewer::Camera::State::CameraStore;
        using PathStore = DevTools::Viewer::Director::State::PathStore;
        using ShotSubject = DevTools::Viewer::Director::Type::ShotSubject;
        using ShotPath = DevTools::Viewer::Director::Type::ShotPath;
        using DirectorFile = DevTools::Viewer::Director::Type::DirectorFile;
        using DirectorStatus = DevTools::Viewer::Director::Type::DirectorStatus;
        using Shot = DevTools::Viewer::Director::Type::Shot;
        using DirectorStore = DevTools::Viewer::Director::State::DirectorStore;
        using ShotMark = DevTools::Viewer::Director::Type::ShotMark;
        using TrackStore = DevTools::Viewer::Director::State::TrackStore;
        using TheaterStore = DevTools::Viewer::Theater::State::TheaterStore;

    public:
        DirectorUIService(OptionsStore& optionsStore, CameraStore& cameraStore, DirectorStore& directorStore, const TheaterStore& theaterStore,
            const TrackStore& trackStore, const PathStore& pathStore, const AnimatorStore& animatorStore, const ClockStore& clockStore);
        ~DirectorUIService() = default;

        DirectorUIService(const DirectorUIService&) = delete;
        auto operator=(const DirectorUIService&) -> DirectorUIService& = delete;

        // Draws the content of the Director tab.
        auto Draw() -> void;

    private:
        OptionsStore& m_OptionsStore;
        CameraStore& m_CameraStore;
        DirectorStore& m_DirectorStore;
        const TheaterStore& m_TheaterStore;
        const TrackStore& m_TrackStore;
        const PathStore& m_PathStore;
        const AnimatorStore& m_AnimatorStore;
        const ClockStore& m_ClockStore;

        // The name typed for the next New or Rename of a sequence.
        std::array<char, k_SequenceNameSize> m_SequenceName{};

        // The import: the maps with a file, the one chosen with its file as last read, and what the last import did.
        std::vector<std::string> m_ImportMaps{};
        std::string m_ImportKey{};
        DirectorFile m_ImportFile{};
        std::string m_ImportMessage{};
        // The open file before the last import, to undo it while nothing else changed: the revision and the load right after it.
        std::optional<DirectorFile> m_BeforeImport{};
        std::uint64_t m_ImportRevision{ 0 };
        std::uint64_t m_ImportLoadSerial{ 0 };

        // Draws play and stop with the progress of the shot, then the map and the file of its shots.
        auto DrawPlayback(const DirectorStatus& status) -> void;

        // Draws the buttons that add a shot of each kind.
        auto DrawAddButtons(const DirectorFile& file) -> void;

        // Draws the combo of the active sequence with New, Rename and Delete, and its list of shots, which is reordered by dragging. A shot dragged from the
        // library is inserted where it is dropped.
        auto DrawSequences(const DirectorFile& file, const DirectorStatus& status) -> void;

        // Makes the item just drawn a drop target of the list of the sequence: a slot of the list moves there and a shot of the library is inserted there.
        auto AcceptIntoSequence(const std::string& sequenceName, std::size_t slot) -> void;

        // Draws the library as a table: drag handle (reorders), on, name, type, end, add to the active sequence and delete.
        auto DrawLibrary(const DirectorFile& file, const DirectorStatus& status) -> void;

        // Draws the end of a shot (kind and value) and, for an orbit, its turn speed.
        auto DrawShotEnd(const Shot& shot) -> void;

        // Draws, folded, the import of shots or of a sequence of the file of another map into the one that is open.
        // param file: The open one, to say which shots of it an import replaces.
        auto DrawImport(const DirectorFile& file) -> void;

        // Reads the file of the map chosen again and copies the shots, or the sequence when it has a name, into the open one.
        auto Import(const std::filesystem::path& folder, const std::vector<std::uint32_t>& ids, const std::string& sequence) -> void;

        // Asks for the retake of a shot (0 the one that plays, or the last one) and turns the Viewer on.
        auto Retake(std::uint32_t id) -> void;

        // Draws, folded, the mark of a shot: its start in the clock of the theater with the button that takes the one of now, the speed, the real time of the runs
        // and, for an orbit, its real clock.
        auto DrawMark(const Shot& shot) -> void;

        // Draws, folded, the ghost a Follow shot takes with runs loaded: the pick, its seed and its updates, and which run that is now.
        auto DrawGhost(const Shot& shot) -> void;

        // Draws, folded, what a shot has apart from its kind (CAM.1): whether a Fixed one goes along a file, and the field of view of every one but a POV.
        auto DrawMove(const Shot& shot) -> void;

        // Draws the file of a path: which one, the actor it is relative to and the second it starts at.
        auto DrawPath(std::uint32_t id, const ShotPath& path) -> void;

        // Draws the points a Fixed shot goes through (CAM.2): their second, how the camera is there and their field of view, and the button that adds one.
        auto DrawKeys(const Shot& shot) -> void;

        // Draws what a rail or a chase goes with (CAM.4): an actor and its node, or an object of the scene of the Animator.
        auto DrawSubject(std::uint32_t id, const ShotSubject& subject) -> void;
        auto DrawRail(const Shot& shot) -> void;
        auto DrawChase(const Shot& shot) -> void;

        // Draws whose clip gives the time of a Fixed shot or an Orbit, and the second it starts at.
        auto DrawScene(const Shot& shot) -> void;

        // Draws the sway of a shot (CAM.3): on or off, how far, how slow and which one.
        auto DrawFloat(const Shot& shot) -> void;

        // Draws the fields of a Follow shot after its end: the preset and the frame, and folded the azimuth, elevation, distance, side, look ahead, spin and lag.
        auto DrawFollowFields(std::uint32_t id, const Shot& shot) -> void;
    };
}
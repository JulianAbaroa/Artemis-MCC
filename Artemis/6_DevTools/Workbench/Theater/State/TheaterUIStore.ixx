export module DevTools.Workbench.Theater.State;

import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

namespace
{
    // The text field of the runs folder.
    constexpr std::size_t k_RunsFolderSize{ 512 };
}

export namespace DevTools::Workbench::Theater::State
{
    // Choices of the Theater tab and what it remembers while it plays.
    // note: UI thread only. The runs folder, the training, the configuration of each training and Start when game engine starts are saved in the preferences.
    class TheaterUIStore
    {
    private:
        using RunsMap = DevTools::Viewer::Theater::Type::RunsMap;
        using TheaterLoadRequest = DevTools::Viewer::Theater::Type::TheaterLoadRequest;
        using TheaterMeasureInput = DevTools::Workbench::Theater::Type::TheaterMeasureInput;
        using TheaterPlay = DevTools::Workbench::Theater::Type::TheaterPlay;
        using TheaterTraining = DevTools::Workbench::Theater::Type::TheaterTraining;

    public:
        // Prefix of the keys of this store in the preferences file.
        static constexpr std::string_view k_TheaterPreferencePrefix{ "Theater_" };

        TheaterUIStore() = default;
        ~TheaterUIStore() = default;

        TheaterUIStore(const TheaterUIStore&) = delete;
        auto operator=(const TheaterUIStore&) -> TheaterUIStore& = delete;

        // The text of the runs folder field, edited in place by ImGui.
        auto GetRunsFolderBuffer() -> std::span<char>;
        auto GetRunsFolder() const -> std::string;

        // The trainings read from the runs folder, and whether they were read since the folder changed. Setting them forgets the map variants of their runs.
        auto GetTrainings() const -> const std::vector<TheaterTraining>&;
        auto SetTrainings(std::vector<TheaterTraining> trainings) -> void;
        auto IsTrainingsListed() const -> bool;
        auto SetTrainingsListed(bool isListed) -> void;

        // The name of the chosen training. Empty for none.
        auto GetTraining() const -> const std::string&;
        auto SetTraining(std::string name) -> void;

        // The map chosen for a training: one of the maps of its runs or a recorded configuration, k_RunningMatchConfig for the match the user started, empty
        // for the map with the most runs.
        auto GetMapConfig(std::string_view training) const -> std::string;
        auto SetMapConfig(std::string_view training, std::string config) -> void;

        // The map variants the runs of a training were recorded on (ReadRunsMaps), null while they were not read. Not saved.
        auto GetRunsMaps(std::string_view training) const -> const std::vector<RunsMap>*;
        auto SetRunsMaps(std::string_view training, std::vector<RunsMap> maps) -> void;

        // The recorded configurations of the map combo, read when it opens.
        auto GetConfigNames() const -> const std::vector<std::string>&;
        auto SetConfigNames(std::vector<std::string> names) -> void;
        auto IsConfigComboOpen() const -> bool;
        auto SetConfigComboOpen(bool isOpen) -> void;

        // The filter of the runs: the outcome, the best N and the updates. The paths and the map variant are filled at Play.
        auto GetRequest() const -> const TheaterLoadRequest&;
        auto SetRequest(const TheaterLoadRequest& request) -> void;

        auto GetPlay() const -> const TheaterPlay&;
        auto SetPlay(const TheaterPlay& play) -> void;

        // Start when game engine starts (DA0435): every match that starts on the map of the runs plays them by itself. Saved.
        auto IsStartWithEngine() const -> bool;
        auto SetStartWithEngine(bool isOn) -> void;

        // Keep my player out (BOT7 4): the local player does not spawn in the matches a Play launches. On by default. Saved.
        auto IsPlayerKeptOut() const -> bool;
        auto SetPlayerKeptOut(bool isOn) -> void;

        // The last engine start a Play ended or was stopped on, so Start when game engine starts does not start it again in that match. 0 for none. Not saved.
        auto GetHandledStart() const -> std::uint64_t;
        auto SetHandledStart(std::uint64_t engineStarts) -> void;

        // What the panel asks of a measurement of the test of performance, edited in place by the panel. Not saved.
        auto GetMeasureInput() -> TheaterMeasureInput&;


        // Writes the runs folder, the training, the configuration of each training and the two options as "<prefix><key>=<value>" lines.
        // note: A name with a line break or an equals sign is not written, because the line could not be read back.
        auto Save(std::ostream& stream) const -> void;

        // Reads a key written by Save (without the prefix). Unknown keys are ignored.
        auto Load(std::string_view key, std::string_view value) -> void;

    private:
        std::array<char, k_RunsFolderSize> m_RunsFolder{};
        std::vector<TheaterTraining> m_Trainings{};
        bool m_IsTrainingsListed{ false };
        std::string m_Training{};
        std::map<std::string, std::string, std::less<>> m_MapConfigs{};
        std::map<std::string, std::vector<RunsMap>, std::less<>> m_RunsMaps{};
        std::vector<std::string> m_ConfigNames{};
        bool m_IsConfigComboOpen{ false };
        TheaterLoadRequest m_Request{};
        TheaterPlay m_Play{};
        bool m_IsStartWithEngine{ false };
        bool m_IsPlayerKeptOut{ true };
        std::uint64_t m_HandledStart{ 0 };
        TheaterMeasureInput m_MeasureInput{};
    };

}
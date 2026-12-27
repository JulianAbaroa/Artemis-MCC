module DevTools.Workbench.Theater.State;

import DevTools.Viewer.Theater.Type;
import DevTools.Workbench.Theater.Type;
import std;

namespace
{
    using DevTools::Viewer::Theater::Type::RunsMap;
    using DevTools::Viewer::Theater::Type::TheaterLoadRequest;
    using DevTools::Workbench::Theater::Type::TheaterMeasureInput;
    using DevTools::Workbench::Theater::Type::TheaterPlay;
    using DevTools::Workbench::Theater::Type::TheaterTraining;

    constexpr std::string_view k_RunsFolderKey{ "RunsFolder" };
    constexpr std::string_view k_TrainingKey{ "Training" };
    constexpr std::string_view k_StartWithEngineKey{ "StartWithEngine" };
    constexpr std::string_view k_PlayerKeptOutKey{ "PlayerKeptOut" };
    // The configuration of a training is saved as Map.<training>.
    constexpr std::string_view k_MapKeyPrefix{ "Map." };

    // return: Whether a text can be written in a preferences line and read back whole.
    auto IsSavable(std::string_view text) -> bool
    {
        return text.find_first_of("=\r\n") == std::string_view::npos;
    }
}

namespace DevTools::Workbench::Theater::State
{
    auto TheaterUIStore::GetRunsFolderBuffer() -> std::span<char>
    {
        return m_RunsFolder;
    }

    auto TheaterUIStore::GetRunsFolder() const -> std::string
    {
        return std::string{ m_RunsFolder.data() };
    }

    auto TheaterUIStore::GetTrainings() const -> const std::vector<TheaterTraining>&
    {
        return m_Trainings;
    }

    auto TheaterUIStore::SetTrainings(std::vector<TheaterTraining> trainings) -> void
    {
        m_Trainings = std::move(trainings);
        m_RunsMaps.clear();
    }

    auto TheaterUIStore::IsTrainingsListed() const -> bool
    {
        return m_IsTrainingsListed;
    }

    auto TheaterUIStore::SetTrainingsListed(bool isListed) -> void
    {
        m_IsTrainingsListed = isListed;
    }

    auto TheaterUIStore::GetTraining() const -> const std::string&
    {
        return m_Training;
    }

    auto TheaterUIStore::SetTraining(std::string name) -> void
    {
        m_Training = std::move(name);
    }

    auto TheaterUIStore::GetMapConfig(std::string_view training) const -> std::string
    {
        const auto it{ m_MapConfigs.find(training) };
        return it == m_MapConfigs.end() ? std::string{} : it->second;
    }

    auto TheaterUIStore::SetMapConfig(std::string_view training, std::string config) -> void
    {
        if (config.empty())
        {
            const auto it{ m_MapConfigs.find(training) };
            if (it != m_MapConfigs.end()) m_MapConfigs.erase(it);
            return;
        }

        m_MapConfigs.insert_or_assign(std::string{ training }, std::move(config));
    }

    auto TheaterUIStore::GetRunsMaps(std::string_view training) const -> const std::vector<RunsMap>*
    {
        const auto it{ m_RunsMaps.find(training) };
        return it == m_RunsMaps.end() ? nullptr : &it->second;
    }

    auto TheaterUIStore::SetRunsMaps(std::string_view training, std::vector<RunsMap> maps) -> void
    {
        m_RunsMaps.insert_or_assign(std::string{ training }, std::move(maps));
    }

    auto TheaterUIStore::GetConfigNames() const -> const std::vector<std::string>&
    {
        return m_ConfigNames;
    }

    auto TheaterUIStore::SetConfigNames(std::vector<std::string> names) -> void
    {
        m_ConfigNames = std::move(names);
    }

    auto TheaterUIStore::IsConfigComboOpen() const -> bool
    {
        return m_IsConfigComboOpen;
    }

    auto TheaterUIStore::SetConfigComboOpen(bool isOpen) -> void
    {
        m_IsConfigComboOpen = isOpen;
    }

    auto TheaterUIStore::GetRequest() const -> const TheaterLoadRequest&
    {
        return m_Request;
    }

    auto TheaterUIStore::SetRequest(const TheaterLoadRequest& request) -> void
    {
        m_Request = request;
    }

    auto TheaterUIStore::GetPlay() const -> const TheaterPlay&
    {
        return m_Play;
    }

    auto TheaterUIStore::SetPlay(const TheaterPlay& play) -> void
    {
        m_Play = play;
    }

    auto TheaterUIStore::IsStartWithEngine() const -> bool
    {
        return m_IsStartWithEngine;
    }

    auto TheaterUIStore::SetStartWithEngine(bool isOn) -> void
    {
        m_IsStartWithEngine = isOn;
    }

    auto TheaterUIStore::IsPlayerKeptOut() const -> bool
    {
        return m_IsPlayerKeptOut;
    }

    auto TheaterUIStore::SetPlayerKeptOut(bool isOn) -> void
    {
        m_IsPlayerKeptOut = isOn;
    }

    auto TheaterUIStore::GetHandledStart() const -> std::uint64_t
    {
        return m_HandledStart;
    }

    auto TheaterUIStore::GetMeasureInput() -> TheaterMeasureInput&
    {
        return m_MeasureInput;
    }


    auto TheaterUIStore::SetHandledStart(std::uint64_t engineStarts) -> void
    {
        m_HandledStart = engineStarts;
    }

    auto TheaterUIStore::Save(std::ostream& stream) const -> void
    {
        const std::string folder{ this->GetRunsFolder() };
        if (IsSavable(folder)) stream << k_TheaterPreferencePrefix << k_RunsFolderKey << '=' << folder << '\n';
        if (IsSavable(m_Training)) stream << k_TheaterPreferencePrefix << k_TrainingKey << '=' << m_Training << '\n';
        stream << k_TheaterPreferencePrefix << k_StartWithEngineKey << '=' << (m_IsStartWithEngine ? '1' : '0') << '\n';
        stream << k_TheaterPreferencePrefix << k_PlayerKeptOutKey << '=' << (m_IsPlayerKeptOut ? '1' : '0') << '\n';

        for (const auto& [training, config] : m_MapConfigs)
        {
            if (!IsSavable(training) || !IsSavable(config)) continue;

            stream << k_TheaterPreferencePrefix << k_MapKeyPrefix << training << '=' << config << '\n';
        }
    }

    auto TheaterUIStore::Load(std::string_view key, std::string_view value) -> void
    {
        if (key == k_RunsFolderKey)
        {
            m_RunsFolder.fill('\0');
            const std::size_t length{ (std::min)(value.size(), m_RunsFolder.size() - 1) };
            std::ranges::copy(value.substr(0, length), m_RunsFolder.begin());
            m_IsTrainingsListed = false;
        }
        else if (key == k_TrainingKey)
        {
            m_Training = std::string{ value };
        }
        else if (key == k_StartWithEngineKey)
        {
            m_IsStartWithEngine = value == "1";
        }
        else if (key == k_PlayerKeptOutKey)
        {
            m_IsPlayerKeptOut = value == "1";
        }
        else if (key.starts_with(k_MapKeyPrefix) && key.size() > k_MapKeyPrefix.size())
        {
            this->SetMapConfig(key.substr(k_MapKeyPrefix.size()), std::string{ value });
        }
    }
}
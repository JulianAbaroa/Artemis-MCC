module;

#include <windows.h>
#include "External/imgui/imgui.h"

module DevTools.Workbench.Bench.System;

import Common.Engine.Type;
import Common.Log.Type;
import Common.Semantic.Type;
import Common.Math.System;
import Common.Text.System;
import Services.Logs.Type;
import Services.Telemetry.Type;
import Services.Telemetry.System;
import Control.Client.Type;
import Control.Client.System;
import Bridge.Transport.Type;
import Engine.Base.Film.Type;
import Engine.Base.Host.Type;
import Engine.Base.MapVariant.Type;
import Engine.Base.MatchSetup.Type;
import Engine.Control.Input.Type;
import Engine.Match.Type;
import Engine.Match.System;
import Blam.Layout.Object.Type;
import Blam.Layout.MapVariantFile.Type;
import Perception.Players.Type;
import Perception.Events.Type;
import Bridge.Codec.Tick.Type;
import DevTools.Gui.Style.Type;
import DevTools.Gui.Widget.System;
import DevTools.Viewer.Director.System;
import DevTools.Workbench.Skip.Type;
import DevTools.Workbench.Skip.System;
import DevTools.Workbench.Simulation.Type;
import DevTools.Workbench.Simulation.System;
import std;

namespace
{
    namespace FileParse = Blam::Layout::MapVariantFile::Type::Parse;

    using std::chrono::steady_clock;
    using std::chrono::system_clock;
    using std::chrono::duration;
    using std::chrono::milliseconds;
    using std::chrono::seconds;
    using std::filesystem::path;

    using Common::Math::System::Distance;
    using Common::Text::System::JsonEscape;
    using Common::Log::Type::LogLevel;
    using Control::Client::System::AreTickRangesOverlapping;
    using Control::Client::System::ParseAgentInputLine;
    using Control::Client::Type::AgentInputLine;
    using Engine::Base::Film::Type::k_MaxFilmSpeed;
    using Engine::Base::Film::Type::k_MinFilmSpeed;
    using Engine::Control::Input::Type::InputState;
    using Engine::Control::Input::Type::LocalInputSource;
    using Engine::Control::Input::Type::PlayerActions;
    using Engine::Match::Type::FilmQueue::FilmJob;
    using Engine::Match::Type::FilmQueue::FilmJobState;
    using Engine::Match::Type::FilmQueue::FilmQueueRequest;
    using Engine::Match::Type::FilmQueue::FilmQueueStatus;
    using Engine::Match::System::FilmQueueService;
    using Engine::Match::System::LobbyOpenService;
    using Engine::Match::Type::LobbyOpen::LobbyOpenState;
    using Engine::Match::Type::LobbyOpen::LobbyOpenTarget;
    using DevTools::Gui::Style::Type::StatusKind;
    using DevTools::Gui::Widget::System::DisabledScope;
    using DevTools::Gui::Widget::System::StatusGuiService;
    using DevTools::Viewer::Director::System::ParseSequenceRequest;
    using DevTools::Workbench::Skip::System::DecideCancel;
    using DevTools::Workbench::Skip::System::DecideSkip;
    using DevTools::Workbench::Skip::Type::SkipDecision;
    using DevTools::Workbench::Simulation::Type::LocalPlayerAction;
    using DevTools::Workbench::Simulation::System::BuildActionOverride;
    using Services::Logs::Type::LogEntry;
    using Services::Telemetry::Type::PerfSnapshot;
    using Services::Telemetry::System::HistogramPercentileNs;
    using Services::Telemetry::System::Subtract;
    using Bridge::Transport::Type::BridgeCounters;
    using Bridge::Transport::Type::BridgeStatus;
    using Perception::Players::Type::Player;
    using Perception::Events::Type::GameEvent;
    using Common::Semantic::Type::EventKey::EventKeyLabel;
    using Common::Semantic::Type::EventKey::FindEventKey;
    using DevTools::Workbench::Bench::Type::BenchAction;
    using DevTools::Workbench::Bench::Type::BenchAppliedInput;
    using DevTools::Workbench::Bench::Type::BenchCheck;
    using DevTools::Workbench::Bench::Type::BenchDecode;
    using DevTools::Workbench::Bench::Type::BenchInput;
    using DevTools::Workbench::Bench::Type::BenchLastResult;
    using DevTools::Workbench::Bench::Type::BenchPlayers;
    using DevTools::Workbench::Bench::Type::BenchPlayerSample;
    using DevTools::Workbench::Bench::Type::BenchProbe;
    using DevTools::Workbench::Bench::Type::BenchProbeState;
    using DevTools::Workbench::Bench::Type::BenchRequest;
    using DevTools::Workbench::Bench::Type::BenchSetup;
    using DevTools::Workbench::Bench::Type::BenchSetupRow;
    using Engine::Base::MapVariant::Type::DecodedMapVariant;
    using Blam::Layout::Object::Type::Constant::k_ConfigurationMapVariantOffset;
    using Blam::Layout::Object::Type::Constant::k_MapVariantSize;
    using Engine::Base::MatchSetup::Type::ActiveMatchSetup;
    using Engine::Base::MatchSetup::Type::MatchSetup;
    using Engine::Base::MatchSetup::Type::MatchSetupOrigin;
    using Engine::Base::MatchSetup::Type::MatchSetupOutcome;
    using Engine::Base::MatchSetup::Type::MatchSetupResult;
    using Engine::Base::MatchSetup::Type::Roster;
    using Engine::Base::MatchSetup::Type::ToText;
    using Common::Engine::Type::k_MaxTeams;
    using Common::Semantic::Type::RoundState;
    using DevTools::Workbench::Bench::Type::BenchCheckResult;
    using DevTools::Workbench::Bench::Type::BenchMatch;
    using DevTools::Workbench::Bench::Type::BenchMatchReport;
    using DevTools::Workbench::Bench::Type::BenchPhase;
    using DevTools::Workbench::Bench::Type::BenchRun;
    using DevTools::Workbench::Bench::Type::BenchScenario;

    using Common::Engine::Type::k_NoHandle;
    using Common::Engine::Type::k_HandleIndexMask;
    using Engine::Base::Host::Type::k_GameModuleName;
    using Engine::Base::Host::Type::k_HostModuleName;
    using DevTools::Workbench::Bench::Type::k_BenchFileName;

    // How long each phase may take before the match is given up. The launch includes the wait for the lobby (180 s in the hook).
    constexpr seconds k_LaunchTimeout{ 200 };
    constexpr seconds k_LoadTimeout{ 180 };
    constexpr seconds k_LeaveTimeout{ 60 };

    // How long a decode of a .mvar waits for the lifecycle hook, and how long a lobby decode waits for the lobby screen.
    constexpr seconds k_DecodeTimeout{ 10 };
    constexpr seconds k_DecodeLobbyTimeout{ 120 };

    // Runs of differing bytes the report lists for a decode.
    constexpr std::size_t k_MaxDiffRanges{ 48 };

    // Ceiling of a match without limits (the gametype ends it): a paused or stuck match is left anyway. A match with max_seconds or
    // max_ticks ends by its own limit only (an overnight training asks for hours).
    constexpr seconds k_RunTimeout{ 3600 };

    // Time after START was pressed without an engine start before the launch is requested again (START can be ignored by MCC).
    constexpr seconds k_RelaunchAfter{ 45 };

    // Time between two writes of state.json. Tools/game.py takes a state older than 10 s as a dead bench.
    constexpr seconds k_StateInterval{ 1 };

    // The skip request of Tools/game.py (in the exchange folder, outside inbox/) and the time between two looks at it while a match runs.
    using Engine::Match::Type::FilmQueue::k_MaxFilmLimit;

    constexpr const char* k_SkipFileName{ "skip.txt" };
    constexpr const char* k_CancelFileName{ "cancel.txt" };
    constexpr const char* k_LobbyFileName{ "lobby.txt" };
    constexpr const char* k_FilmFileName{ "film.txt" };
    constexpr const char* k_FilmCancelFileName{ "film_cancel.txt" };
    constexpr milliseconds k_SkipInterval{ 500 };

    // Lines of the list of films the panel shows, and the width of the field of the minutes.
    constexpr float k_FilmLines{ 5.0f };
    constexpr float k_FilmMinutesWidth{ 60.0f };

    // Tries to replace a file of the exchange that Tools/game.py may hold open, and the wait between them.
    constexpr int k_RenameAttempts{ 5 };
    constexpr milliseconds k_RenameRetryDelay{ 20 };

    // Lines of the log kept per match in the report.
    constexpr std::size_t k_MaxLogLines{ 60 };

    // Rows a probe writes at most per match, and the largest value it reads.
    constexpr std::size_t k_MaxProbeRows{ 20000 };
    constexpr std::size_t k_MaxProbeSize{ 256 };

    // return: Whether some player is in both selections.
    auto ArePlayersOverlapping(BenchPlayers first, BenchPlayers second) -> bool
    {
        return first == BenchPlayers::All || second == BenchPlayers::All || first == second;
    }

    // return: Whether the action or request reaches the player.
    auto IsSelected(const Player& player, BenchPlayers players) -> bool
    {
        switch (players)
        {
        case BenchPlayers::All: return true;
        case BenchPlayers::Bots: return !player.LocalIndex.has_value();
        case BenchPlayers::Locals: return player.LocalIndex.has_value();
        }
        return false;
    }

    auto ParsePlayers(std::string_view text) -> std::optional<BenchPlayers>
    {
        if (text == "all") return BenchPlayers::All;
        if (text == "bots") return BenchPlayers::Bots;
        if (text == "locals") return BenchPlayers::Locals;
        return std::nullopt;
    }

    auto ParseMode(std::string_view text) -> std::optional<LocalPlayerAction>
    {
        if (text == "engine") return LocalPlayerAction::Engine;
        if (text == "hold_still") return LocalPlayerAction::HoldStill;
        if (text == "test_action") return LocalPlayerAction::TestAction;
        if (text == "test_use") return LocalPlayerAction::TestUse;
        if (text == "hold_use") return LocalPlayerAction::HoldUse;
        return std::nullopt;
    }

    // return: The number in hex (with or without 0x), empty if the text is not one.
    auto ParseHex(std::string_view text) -> std::optional<std::uintptr_t>
    {
        if (text.starts_with("0x") || text.starts_with("0X")) text.remove_prefix(2);
        std::uintptr_t value{};
        const auto* end{ text.data() + text.size() };
        const auto result{ std::from_chars(text.data(), end, value, 16) };
        if (text.empty() || result.ec != std::errc{} || result.ptr != end) return std::nullopt;
        return value;
    }

    // Reads "haloreach+0x1234>0x10>0x8": the base, the first offset, then the offsets added after reading each pointer.
    // return: False if the text is not in that form.
    auto ParseProbeAddress(std::string_view text, BenchProbe& probe) -> bool
    {
        const std::size_t plus{ text.find('+') };
        if (plus == std::string_view::npos) return false;
        probe.Module = text.substr(0, plus);
        if (probe.Module != "haloreach" && probe.Module != "mcc" && probe.Module != "abs") return false;

        std::string_view rest{ text.substr(plus + 1) };
        while (!rest.empty())
        {
            const std::size_t next{ (std::min)(rest.find('>'), rest.size()) };
            const auto offset{ ParseHex(rest.substr(0, next)) };
            if (!offset.has_value()) return false;
            probe.Offsets.push_back(*offset);
            rest.remove_prefix((std::min)(next + 1, rest.size()));
        }
        return !probe.Offsets.empty();
    }

    // return: The bytes as hex, most significant byte first (how a little-endian value reads).
    auto ToHexValue(std::span<const std::byte> bytes) -> std::string
    {
        std::string text{};
        for (auto it{ bytes.rbegin() }; it != bytes.rend(); ++it) text += std::format("{:02X}", static_cast<unsigned>(*it));
        return text;
    }

    // return: Seconds from the time point to now.
    auto SecondsSince(steady_clock::time_point start) -> double
    {
        return duration<double>(steady_clock::now() - start).count();
    }

    // return: The current time in UTC, ISO 8601 with milliseconds (what Python's fromisoformat reads).
    auto UtcNow() -> std::string
    {
        return std::format("{:%FT%T}+00:00", std::chrono::floor<milliseconds>(system_clock::now()));
    }

    // return: The local time as HH:MM.
    auto LocalClockText() -> std::string
    {
        SYSTEMTIME time{};
        GetLocalTime(&time);
        return std::format("{:02}:{:02}", time.wHour, time.wMinute);
    }

    // return: The text without spaces, tabs and line ends at both sides.
    auto Trim(std::string_view text) -> std::string_view
    {
        const std::size_t first{ text.find_first_not_of(" \t\r\n") };
        if (first == std::string_view::npos) return {};
        const std::size_t last{ text.find_last_not_of(" \t\r\n") };
        return text.substr(first, last - first + 1);
    }

    // return: The number in the text, empty if the whole text is not one.
    template <typename T>
    auto ParseNumber(std::string_view text) -> std::optional<T>
    {
        T value{};
        const auto* end{ text.data() + text.size() };
        const auto result{ std::from_chars(text.data(), end, value) };
        if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
        return value;
    }

    // return: The words of the text, split by spaces.
    auto SplitWords(std::string_view text) -> std::vector<std::string>
    {
        std::vector<std::string> words{};
        std::size_t position{ 0 };
        while (position < text.size())
        {
            const std::size_t start{ text.find_first_not_of(' ', position) };
            if (start == std::string_view::npos) break;
            const std::size_t end{ (std::min)(text.find(' ', start), text.size()) };
            words.emplace_back(text.substr(start, end - start));
            position = end;
        }
        return words;
    }

    // return: The roster of the words: k_MaxTeams counts, the word auto and its count. Nothing if they do not fit.
    auto ParseRoster(const std::vector<std::string>& words) -> std::optional<Roster>
    {
        if (words.size() != k_MaxTeams + 2 || words[k_MaxTeams] != "auto") return std::nullopt;

        Roster roster{};
        for (std::size_t team{ 0 }; team < k_MaxTeams; ++team)
        {
            const auto count{ ParseNumber<std::size_t>(words[team]) };
            if (!count.has_value()) return std::nullopt;
            roster.Teams[team] = *count;
        }

        const auto autoCount{ ParseNumber<std::size_t>(words[k_MaxTeams + 1]) };
        if (!autoCount.has_value()) return std::nullopt;
        roster.Auto = *autoCount;

        return roster;
    }

    // Sets the fields of a round setup from its text: "preset=<name or none>, map=<config or none> and roster=<counts>" separated by
    // semicolons, with the fields it changes in any order. The map is a config name, which can hold spaces.
    // return: Why the text is wrong, or empty when the setup was read.
    auto ParseSetupFields(std::string_view text, BenchSetup& setup) -> std::string
    {
        bool isAny{ false };

        while (!Trim(text).empty())
        {
            const std::size_t end{ (std::min)(text.find(';'), text.size()) };
            const std::string_view field{ Trim(text.substr(0, end)) };
            text.remove_prefix((std::min)(end + 1, text.size()));

            if (field.empty()) continue;

            const std::size_t equals{ (std::min)(field.find('='), field.size()) };
            const std::string_view key{ Trim(field.substr(0, equals)) };
            const std::string_view value{ Trim(field.substr(equals + (equals < field.size() ? 1 : 0))) };

            if (key == "preset")
            {
                if (value.empty() || value.find(' ') != std::string_view::npos) return "preset takes a name or none";
                setup.Preset = value == "none" ? std::string{} : std::string{ value };
            }
            else if (key == "map")
            {
                if (value.empty()) return "map takes the name of a recorded config or none";
                setup.MapVariant = value == "none" ? std::string{} : std::string{ value };
            }
            else if (key == "roster")
            {
                const auto roster{ ParseRoster(SplitWords(value)) };
                if (!roster.has_value()) return std::format("roster takes {} counts per team, then auto and a count", k_MaxTeams);
                setup.Bots = *roster;
            }
            else
            {
                return std::format("unknown setup field {}", key);
            }

            isAny = true;
        }

        return isAny ? std::string{} : std::string{ "round_setup takes at least one field" };
    }

    auto ToText(BenchPhase phase) -> std::string_view
    {
        switch (phase)
        {
        case BenchPhase::Idle: return "Idle";
        case BenchPhase::Launching: return "Launching";
        case BenchPhase::Loading: return "Loading";
        case BenchPhase::Running: return "Running";
        case BenchPhase::Leaving: return "Leaving";
        }
        return "Unknown";
    }

    auto ToText(FilmJobState state) -> std::string_view
    {
        switch (state)
        {
        case FilmJobState::Waiting: return "Waiting";
        case FilmJobState::Preparing: return "Preparing";
        case FilmJobState::Opening: return "Opening";
        case FilmJobState::Playing: return "Playing";
        case FilmJobState::Leaving: return "Leaving";
        case FilmJobState::Saved: return "Saved";
        case FilmJobState::Closed: return "Closed";
        case FilmJobState::NotListed: return "NotListed";
        case FilmJobState::Failed: return "Failed";
        case FilmJobState::Cancelled: return "Cancelled";
        }

        return "Waiting";
    }

    auto ToKind(FilmJobState state) -> StatusKind
    {
        switch (state)
        {
        case FilmJobState::Waiting:
        case FilmJobState::Cancelled: return StatusKind::Off;
        case FilmJobState::Saved: return StatusKind::Ok;
        case FilmJobState::Closed:
        case FilmJobState::NotListed:
        case FilmJobState::Failed: return StatusKind::Error;
        default: return StatusKind::Active;
        }
    }

    // return: A path in UTF-8, for the JSON and the UI.
    auto ToUtf8(const std::filesystem::path& file) -> std::string
    {
        const std::u8string text{ file.u8string() };
        return std::string{ text.begin(), text.end() };
    }

    // return: How the last request of films goes. The state is the one of the current film.
    auto ToJson(const FilmQueueStatus& films) -> std::string
    {
        std::string jobs{};
        for (const FilmJob& job : films.Jobs)
        {
            jobs += std::format("{}{{\"film\":\"{}\",\"state\":\"{}\",\"message\":\"{}\",\"match\":\"{}\",\"poses\":\"{}\"}}", jobs.empty() ? "" : ",",
                JsonEscape(ToUtf8(job.Film)), ToText(job.State), JsonEscape(job.Message), JsonEscape(ToUtf8(job.Match)), JsonEscape(ToUtf8(job.Poses)));
        }

        const FilmJob current{ films.Jobs.empty() ? FilmJob{} : films.Jobs[films.Current] };
        return std::format("{{\"id\":\"{}\",\"working\":{},\"state\":\"{}\",\"message\":\"{}\",\"current\":{},\"jobs\":[{}]}}", JsonEscape(films.Id),
            films.IsWorking, films.Jobs.empty() ? "Idle" : ToText(current.State), JsonEscape(current.Message), films.Current, jobs);
    }

    auto ToText(LobbyOpenState state) -> std::string_view
    {
        switch (state)
        {
        case LobbyOpenState::Idle: return "Idle";
        case LobbyOpenState::Working: return "Working";
        case LobbyOpenState::Ready: return "Ready";
        case LobbyOpenState::Failed: return "Failed";
        }
        return "Unknown";
    }

    // return: The word of the request of a tool (LobbyOpenService::ParseTarget).
    auto ToText(LobbyOpenTarget target) -> std::string_view
    {
        return target == LobbyOpenTarget::Theatre ? "theater" : target == LobbyOpenTarget::MainMenu ? "menu" : "lobby";
    }

    // return: The list as a JSON array of strings.
    auto ToJson(const std::vector<std::string>& values) -> std::string
    {
        std::string text{ "[" };
        for (std::size_t i{ 0 }; i < values.size(); ++i)
        {
            if (i > 0) text += ',';
            text += std::format("\"{}\"", JsonEscape(values[i]));
        }
        return text + "]";
    }

    // return: Whether the match ended in a way that does not fail it by itself.
    auto IsCleanEnd(std::string_view end) -> bool
    {
        return end == "gametype" || end == "limit" || end == "skipped" || end == "cancelled";
    }

    // Stages that average less than this per sweep are left out of the perf block, in milliseconds.
    constexpr double k_MinPerfStageMs{ 0.005 };

    // return: The perf block of a match as a JSON object: where the wall clock went per tick and per sweep, and the Lockstep wait.
    // Empty without sweeps.
    // param delta: What the telemetry counted during the run. object_slots_max and objects_max are the highest first-unused slot and
    // live count of the engine object table seen during it.
    // param lockstep: What the Lockstep counters of the bridge counted during the run, with the maximum of the run.
    // param runSeconds: Wall time of the run. ticks: Ticks of the run as the bench counted them.
    // note: The engine time of the telemetry includes the Lockstep wait, because the wait happens inside the simulation call (the
    // PlayerAction hook applies the actions there). engine_ms takes it out, and lockstep reports it by itself.
    auto BuildPerfJson(const PerfSnapshot& delta, std::span<const std::string_view> stageNames, const BridgeCounters& lockstep,
        double runSeconds, std::uint64_t ticks) -> std::string
    {
        if (delta.Sweeps == 0) return {};

        const double perTick{ delta.Ticks > 0 ? 1.0 / static_cast<double>(delta.Ticks) : 0.0 };
        const double perSweep{ 1.0 / static_cast<double>(delta.Sweeps) };
        const double engineNs{ static_cast<double>(delta.EngineNs > lockstep.LockstepWaitNs ? delta.EngineNs - lockstep.LockstepWaitNs : 0) };
        const double wallMs{ ticks > 0 ? runSeconds * 1000.0 / static_cast<double>(ticks) : 0.0 };
        const auto percentileMs{ [&](double fraction) {
            return static_cast<double>(HistogramPercentileNs(delta.SweepHistogram, fraction, delta.SweepMaxNs)) / 1e6;
        } };

        std::string stages{};
        for (std::size_t i{ 0 }; i < stageNames.size(); ++i)
        {
            const double ms{ static_cast<double>(delta.StageNs[i]) * perSweep / 1e6 };
            if (ms < k_MinPerfStageMs) continue;
            if (!stages.empty()) stages += ',';
            stages += std::format("\"{}\":{:.3f}", JsonEscape(std::string{ stageNames[i] }), ms);
        }

        // The light ticks of the sparse mode are apart from the sweeps: the average is over them only.
        const double lightAvgUs{ delta.LightTicks > 0 ? static_cast<double>(delta.LightNs) / static_cast<double>(delta.LightTicks) / 1e3 : 0.0 };
        const double queueDepthAvg{ delta.QueuePushes > 0 ? static_cast<double>(delta.QueueDepthSum) / static_cast<double>(delta.QueuePushes) : 0.0 };
        const double waitMs{ lockstep.LockstepWaits > 0
            ? static_cast<double>(lockstep.LockstepWaitNs) / static_cast<double>(lockstep.LockstepWaits) / 1e6 : 0.0 };

        return std::format("{{\"ticks\":{},\"wall_ms_per_tick\":{:.3f},\"engine_ms\":{:.3f},\"read_wait_ms\":{:.3f},"
            "\"read_timeouts\":{},\"sweep_ms\":{{\"avg\":{:.3f},\"p50\":{:.3f},\"p99\":{:.3f},\"max\":{:.3f}}},"
            "\"stages\":{{{}}},\"lockstep\":{{\"waits\":{},\"avg_ms\":{:.3f},\"max_ms\":{:.3f},\"timeouts\":{}}},"
            "\"light\":{{\"ticks\":{},\"avg_us\":{:.1f},\"max_us\":{:.1f}}},"
            "\"object_slots_max\":{},\"objects_max\":{},"
            "\"capture_ms\":{:.3f},\"queue_wait_ms\":{:.3f},\"queue_depth\":{{\"avg\":{:.2f},\"max\":{}}}}}",
            delta.Ticks, wallMs, engineNs * perTick / 1e6, static_cast<double>(delta.ReadWaitNs) * perTick / 1e6, delta.ReadTimeouts,
            static_cast<double>(delta.SweepNs) * perSweep / 1e6, percentileMs(0.5), percentileMs(0.99),
            static_cast<double>(delta.SweepMaxNs) / 1e6, stages, lockstep.LockstepWaits, waitMs,
            static_cast<double>(lockstep.LockstepWaitMaxNs) / 1e6, lockstep.LockstepTimeouts, delta.LightTicks, lightAvgUs,
            static_cast<double>(delta.LightMaxNs) / 1e3, delta.ObjectSlotsMax, delta.ObjectsMax,
            static_cast<double>(delta.CaptureNs) * perTick / 1e6, static_cast<double>(delta.QueueWaitNs) * perTick / 1e6, queueDepthAvg,
            delta.QueueDepthMax);
    }

    // return: Players of the tick, null without one.
    auto GetPlayers(const std::shared_ptr<const Bridge::Codec::Tick::Type::Tick>& tick) -> const std::vector<Player>*
    {
        return tick != nullptr && tick->Players != nullptr ? &tick->Players->Rows : nullptr;
    }
}

namespace DevTools::Workbench::Bench::System
{
    auto BenchUIService::Initialize() -> void
    {
        const path file{ path{ m_SettingsStore.GetBaseDirectory() } / k_BenchFileName };
        std::error_code error{};

        if (!std::filesystem::exists(file, error)) return;

        std::ifstream input{ file };
        std::string text{ std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{} };
        const path folder{ std::string{ Trim(text) } };

        if (folder.empty())
        {
            m_Log.Message("[BenchUIService] WARNING: The bench file is empty, the bench stays off.");
            return;
        }

        for (const char* name : { "inbox", "taken", "report", "probes", "events", "scenarios" })
        {
            std::filesystem::create_directories(folder / name, error);
            if (error) break;
        }

        if (error)
        {
            m_Log.Message("[BenchUIService] WARNING: Failed to create the folders of {} ({}), the bench stays off.",
                folder.string(), error.message());
            return;
        }

        // A request left by a process that ended does not reach this one, which the user may have opened by hand. If the file cannot be deleted
        // now, TakeOpenRequest drops it for its time.
        m_StartTime = std::filesystem::file_time_type::clock::now();
        std::filesystem::remove(folder / k_LobbyFileName, error);
        std::filesystem::remove(folder / k_FilmFileName, error);
        std::filesystem::remove(folder / k_FilmCancelFileName, error);

        m_BenchUIStore.SetFolder(folder);
        m_BenchUIStore.SetStatus("Waiting for a scenario.");
        m_Log.Message("[BenchUIService] INFO: Bench on, exchange folder {}.", folder.string());
    }

    auto BenchUIService::Update() -> void
    {
        if (!m_BenchUIStore.IsEnabled()) return;

        BenchRun& run{ m_BenchUIStore.GetRun() };

        // A failure of one step must not stop the heartbeat of state.json, or Tools/game.py takes the bench for dead.
        try
        {
            this->TakeOpenRequests(run);
            // The scenario waits in the inbox while MCC is on its way to a film.
            if (!run.Scenario.has_value() && !m_FilmQueueStore.IsWorking()) this->TakeScenario(run);
            if (run.Scenario.has_value()) this->Step(run);
        }
        catch (const std::exception& exception)
        {
            if (run.Message != exception.what())
            {
                run.Message = exception.what();
                m_Log.Message("[BenchUIService] ERROR: Bench step failed ({}).", run.Message);
            }
        }

        m_BenchUIStore.SetScenarioRunning(run.Scenario.has_value());

        if (steady_clock::now() - run.LastStateWrite >= k_StateInterval) this->WriteState(run);
    }

    auto BenchUIService::DrawFilmQueue() -> void
    {
        ImGui::SeparatorText("Record films");

        const FilmQueueStatus films{ m_FilmQueueStore.GetStatus() };

        if (films.IsWorking)
        {
            StatusGuiService::DrawChip(films.IsCancelled ? "Cancelling" : "Running", StatusKind::Active);
            ImGui::SameLine();
            ImGui::TextWrapped("Film %zu of %zu: %s", films.Current + 1, films.Jobs.size(), films.Jobs[films.Current].Message.c_str());

            if (ImGui::Button("Cancel films")) m_FilmQueueStore.Cancel();
            StatusGuiService::ShowTooltip("Leaves the film that is playing and does not open the rest.");
        }
        else
        {
            const DisabledScope scenario{ m_BenchUIStore.IsScenarioRunning(), "A bench scenario is running" };

            ImGui::InputTextMultiline("##FilmPaths", m_FilmPaths.data(), m_FilmPaths.size(), ImVec2{ -1.0f, ImGui::GetTextLineHeight() * k_FilmLines });
            scenario.Tooltip("Path of a film (.mov or .film) per line, from any folder.");

            ImGui::SetNextItemWidth(k_FilmMinutesWidth);
            ImGui::InputInt("minutes per film", &m_FilmMinutes, 0);
            m_FilmMinutes = std::clamp(m_FilmMinutes, 1, static_cast<int>(std::chrono::duration_cast<std::chrono::minutes>(k_MaxFilmLimit).count()));
            scenario.Tooltip("A film that takes longer is left, and the next one goes on.");

            ImGui::SameLine();
            if (ImGui::Button("Record films"))
            {
                FilmQueueRequest request{ .Id = "workbench", .IsRecording = true, .Limit = std::chrono::minutes{ m_FilmMinutes } };
                std::istringstream input{ m_FilmPaths.data() };
                for (std::string line{}; std::getline(input, line);)
                {
                    const std::string file{ Trim(line) };
                    if (!file.empty()) request.Films.emplace_back(std::u8string{ file.begin(), file.end() });
                }
                m_FilmQueueStore.Request(std::move(request));
            }
            scenario.Tooltip("Opens each film from the menus of MCC, records its .gmatch at the speed of Films above, and leaves it. MCC keeps 12 films: the "
                "ones of yours it would delete are first copied to the ArtemisFilmBackup folder of LOCALAPPDATA.");
        }

        for (const FilmJob& job : films.Jobs)
        {
            StatusGuiService::DrawChip(std::string{ ToText(job.State) }.c_str(), ToKind(job.State));
            ImGui::SameLine();
            ImGui::TextWrapped("%s  %s", ToUtf8(job.Film.filename()).c_str(), job.Message.c_str());
        }
    }

    auto BenchUIService::Draw() -> void
    {
        this->DrawFilmQueue();

        ImGui::SeparatorText("Test bench");

        if (!m_BenchUIStore.IsEnabled())
        {
            StatusGuiService::DrawChip("Off", StatusKind::Off, "The game watcher turns the bench on when it deploys the DLL.");
            return;
        }

        if (m_BenchUIStore.IsScenarioRunning())
        {
            const std::string status{ m_BenchUIStore.GetStatus() };

            StatusGuiService::DrawChip("Running", StatusKind::Active, "The bench is playing a scenario.");
            ImGui::SameLine();
            ImGui::TextWrapped("%s", status.c_str());
        }
        else
        {
            StatusGuiService::DrawChip("Waiting", StatusKind::Pending, "No scenario is running.");
        }

        if (const std::optional<BenchLastResult> last{ m_BenchUIStore.GetLastResult() }; last.has_value())
        {
            ImGui::AlignTextToFramePadding();
            ImGui::TextUnformatted("Last:");
            ImGui::SameLine();
            StatusGuiService::DrawChip(last->IsOk ? "PASS" : "FAIL", last->IsOk ? StatusKind::Ok : StatusKind::Error);
            ImGui::SameLine();
            ImGui::AlignTextToFramePadding();
            ImGui::TextWrapped("%s %s", last->Scenario.c_str(), last->Time.c_str());
        }

        // The setup the bench asked for is shown only while its scenario runs: a setup of the Simulation tab has its own chip there.
        const MatchSetupResult result{ m_MatchSetupService.GetResult() };

        if (m_BenchUIStore.IsScenarioRunning() && result.Outcome != MatchSetupOutcome::None)
        {
            const std::string setup{ ToText(m_MatchSetupService.GetActive(), result) };
            const bool isApplied{ result.Outcome == MatchSetupOutcome::AtLoad || result.Outcome == MatchSetupOutcome::Applied };

            if (result.Outcome == MatchSetupOutcome::Rejected) StatusGuiService::DrawChip("Rejected", StatusKind::Error);
            else if (isApplied && result.Reason.empty()) StatusGuiService::DrawChip("Applied", StatusKind::Ok);
            else StatusGuiService::DrawChip("Pending", StatusKind::Pending);

            ImGui::SameLine();
            ImGui::TextWrapped("%s", setup.c_str());
        }
    }

    auto BenchUIService::TakeScenario(BenchRun& run) -> void
    {
        const path folder{ m_BenchUIStore.GetFolder() };
        std::error_code error{};
        std::optional<path> oldest{};

        for (const auto& entry : std::filesystem::directory_iterator{ folder / "inbox", error })
        {
            if (entry.path().extension() != ".txt") continue;
            if (!oldest.has_value() || entry.path().filename() < oldest->filename()) oldest = entry.path();
        }

        if (!oldest.has_value()) return;

        std::string text{};
        {
            std::ifstream input{ *oldest };
            text.assign(std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{});
        }

        // Moved out before it runs: a scenario that crashes the game is not taken again after the restart. If the file cannot be
        // moved yet (the writer still holds it), it is taken on a later update.
        std::filesystem::rename(*oldest, folder / "taken" / oldest->filename(), error);
        if (error) return;

        // A scenario that was cut before its last EndMatch left its requests on: a new one starts without them.
        this->ReleaseMatchRequests();

        BenchScenario scenario{};
        scenario.Id = oldest->stem().string();
        const std::string problem{ this->Parse(text, scenario) };

        run = BenchRun{};
        run.ScenarioStart = steady_clock::now();
        run.Scenario = std::move(scenario);

        // A request left from an earlier scenario never reaches this one.
        std::filesystem::remove(folder / k_SkipFileName, error);
        std::filesystem::remove(folder / k_CancelFileName, error);

        for (std::size_t i{ 0 }; i < run.Scenario->Matches.size(); ++i)
        {
            const BenchMatch& match{ run.Scenario->Matches[i] };
            run.Reports.push_back(BenchMatchReport{ .Index = i + 1, .Name = match.Name, .Config = match.Config });
        }

        const bool isEmpty{ run.Scenario->Matches.empty() && !run.Scenario->FilmSpeed };
        if (!problem.empty() || isEmpty)
        {
            run.Message = problem.empty() ? "The scenario has no matches." : problem;
            m_Log.Message("[BenchUIService] WARNING: Scenario {} rejected: {}", run.Scenario->Id, run.Message);
            this->WriteReport(run, true);
            run = BenchRun{};
            return;
        }

        m_Log.Message("[BenchUIService] INFO: Scenario {} ({}) started, {} matches.", run.Scenario->Id, run.Scenario->Name,
            run.Scenario->Matches.size());

        if (run.Scenario->FilmSpeed)
        {
            m_FilmSpeedStore.SetRequestedSpeed(*run.Scenario->FilmSpeed);
            m_Log.Message("[BenchUIService] INFO: Speed of the films asked: x{:g} (0 = the one of the theater).", *run.Scenario->FilmSpeed);
        }

        if (run.Scenario->Matches.empty()) this->FinishScenario(run);
        else this->WriteReport(run, false);
    }

    auto BenchUIService::Parse(std::string_view text, BenchScenario& scenario) const -> std::string
    {
        std::size_t lineNumber{ 0 };

        while (!text.empty())
        {
            const std::size_t lineEnd{ (std::min)(text.find('\n'), text.size()) };
            const std::string_view line{ Trim(text.substr(0, lineEnd)) };
            text.remove_prefix((std::min)(lineEnd + 1, text.size()));
            ++lineNumber;

            if (line.empty() || line.front() == '#') continue;

            const std::size_t space{ (std::min)(line.find(' '), line.size()) };
            const std::string_view key{ line.substr(0, space) };
            const std::string_view value{ Trim(line.substr(space)) };
            const auto fail{ [&](std::string_view why)
            {
                return std::format("line {}: {} ({}).", lineNumber, why, line);
            } };

            if (key == "name")
            {
                scenario.Name = value;
                continue;
            }

            if (key == "match")
            {
                scenario.Matches.push_back(BenchMatch{ .Name = std::string{ value } });
                continue;
            }

            if (key == "film_speed")
            {
                const auto speed{ ParseNumber<float>(value) };
                const bool isSpeed{ speed && (*speed == 0.0f || (*speed >= k_MinFilmSpeed && *speed <= k_MaxFilmSpeed)) };
                if (!isSpeed) return fail(std::format("film_speed takes 0 or a number from {:g} to {:g}", k_MinFilmSpeed, k_MaxFilmSpeed));
                scenario.FilmSpeed = speed;
                continue;
            }

            if (scenario.Matches.empty()) return fail("key before the first match");

            BenchMatch& match{ scenario.Matches.back() };

            if (key == "config")
            {
                match.Config = value;
            }
            else if (key == "locals")
            {
                const auto count{ ParseNumber<std::size_t>(value) };
                if (!count.has_value()) return fail("locals takes a number");
                match.Locals = count;
            }
            else if (key == "roster")
            {
                const auto roster{ ParseRoster(SplitWords(value)) };
                if (!roster.has_value()) return fail(std::format("roster takes {} counts per team, then auto and a count", k_MaxTeams));

                match.SetupAtLoad.Bots = *roster;
            }
            else if (key == "decode_mvar")
            {
                // decode_mvar lobby|match <file>|<config to compare with, optional>
                const std::size_t split{ (std::min)(value.find(' '), value.size()) };
                const std::string_view when{ value.substr(0, split) };
                const std::string_view rest{ Trim(value.substr(split)) };
                const std::size_t bar{ (std::min)(rest.find('|'), rest.size()) };
                const std::string_view file{ Trim(rest.substr(0, bar)) };
                const std::string_view compare{ Trim(rest.substr((std::min)(bar + 1, rest.size()))) };
                if ((when != "lobby" && when != "match") || file.empty()) return fail("decode_mvar takes lobby|match, a file and optionally |config");
                match.Decodes.push_back(BenchDecode{ .IsLobby = when == "lobby", .File = path{ file }, .CompareConfig = std::string{ compare } });
            }
            else if (key == "create_config")
            {
                // create_config lobby|match <file>|<template>|<name>|<config to compare the whole file with, optional>
                const std::size_t split{ (std::min)(value.find(' '), value.size()) };
                const std::string_view when{ value.substr(0, split) };
                std::vector<std::string_view> fields{};
                std::string_view rest{ Trim(value.substr(split)) };

                for (std::size_t bar{ rest.find('|') }; bar != std::string_view::npos; bar = rest.find('|'))
                {
                    fields.push_back(Trim(rest.substr(0, bar)));
                    rest = rest.substr(bar + 1);
                }

                fields.push_back(Trim(rest));

                if ((when != "lobby" && when != "match") || fields.size() < 3 || fields.size() > 4 || fields[0].empty() || fields[1].empty() || fields[2].empty())
                {
                    return fail("create_config takes lobby|match, a file, a template, a name and optionally a config to compare with, separated by |");
                }

                match.Decodes.push_back(BenchDecode{ .IsLobby = when == "lobby", .File = path{ fields[0] },
                    .CompareConfig = fields.size() == 4 ? std::string{ fields[3] } : std::string{}, .Template = std::string{ fields[1] },
                    .Name = std::string{ fields[2] } });
            }
            else if (key == "create_film")
            {
                // create_film lobby|match <film>|<template>|<name>|<still or all>
                const std::size_t split{ (std::min)(value.find(' '), value.size()) };
                const std::string_view when{ value.substr(0, split) };
                std::vector<std::string_view> fields{};
                for (const auto field : std::views::split(value.substr(split), '|')) fields.push_back(Trim(std::string_view{ field }));

                if ((when != "lobby" && when != "match") || fields.size() != 4 || fields[0].empty() || fields[1].empty() || fields[2].empty() ||
                    fields[1] == fields[2] || (fields[3] != "still" && fields[3] != "all"))
                {
                    return fail("create_film takes lobby|match, a film, a template, a name that is not the template and still or all, separated by |");
                }

                match.Decodes.push_back(BenchDecode{ .IsLobby = when == "lobby", .File = path{ fields[0] }, .Template = std::string{ fields[1] },
                    .Name = std::string{ fields[2] }, .IsFilm = true, .IsWithoutMovable = fields[3] == "still" });
            }
            else if (key == "round_setup")
            {
                BenchSetup setup{};
                if (const std::string why{ ParseSetupFields(value, setup) }; !why.empty()) return fail(why);

                match.RoundSetups.push_back(std::move(setup));
            }
            else if (key == "preset")
            {
                if (value.empty() || value.find(' ') != std::string_view::npos) return fail("preset takes a name or none");
                match.SetupAtLoad.Preset = value == "none" ? std::string{} : std::string{ value };
            }
            else if (key == "map")
            {
                if (value.empty()) return fail("map takes the name of a recorded config or none");
                match.SetupAtLoad.MapVariant = value == "none" ? std::string{} : std::string{ value };
            }
            else if (key == "scale")
            {
                const auto scale{ ParseNumber<float>(value) };
                if (!scale.has_value() || *scale < 0.0f) return fail("scale takes a number >= 0");
                match.TimeScale = scale;
            }
            else if (key == "max_ticks")
            {
                const auto ticks{ ParseNumber<std::uint64_t>(value) };
                if (!ticks.has_value()) return fail("max_ticks takes a number");
                match.MaxTicks = *ticks;
            }
            else if (key == "max_seconds")
            {
                const auto limit{ ParseNumber<double>(value) };
                if (!limit.has_value()) return fail("max_seconds takes a number");
                match.MaxSeconds = *limit;
            }
            else if (key == "action")
            {
                const std::vector<std::string> words{ SplitWords(value) };
                const auto players{ words.size() >= 2 ? ParsePlayers(words[0]) : std::nullopt };
                const auto mode{ words.size() >= 2 ? ParseMode(words[1]) : std::nullopt };
                const auto from{ words.size() >= 3 ? ParseNumber<std::uint64_t>(words[2]) : std::optional<std::uint64_t>{ 0 } };
                const auto to{ words.size() >= 4 ? ParseNumber<std::uint64_t>(words[3]) : std::optional<std::uint64_t>{ 0 } };
                if (!players || !mode || !from || !to) return fail("action takes all|bots|locals, a mode and optional from and to ticks");
                match.Actions.push_back(BenchAction{ .Players = *players, .Mode = *mode, .FromTick = *from, .ToTick = *to });
            }
            else if (key == "input")
            {
                // input <all|bots|locals> <from tick> <to tick> <window ticks> [move=f,l] [look=yaw,pitch] [level=a,b|-] [edge=a,b|-] [turn=radians]
                const std::vector<std::string> words{ SplitWords(value) };
                const auto players{ !words.empty() ? ParsePlayers(words[0]) : std::nullopt };
                if (!players) return fail("input takes all|bots|locals, from and to ticks (to 0 = the end, not before from), a window of 1 or more ticks and the fields of the AgentInput");

                AgentInputLine line{};
                const std::string why{ ParseAgentInputLine(std::span<const std::string>{ words }.subspan(1), line) };
                if (!why.empty()) return fail(std::format("input: {}", why));

                match.Inputs.push_back(BenchInput{ .Players = *players, .FromTick = line.FromTick, .ToTick = line.ToTick, .WindowTicks = line.WindowTicks,
                    .Input = line.Input, .TurnLimit = line.TurnLimit });
            }
            else if (key == "request")
            {
                const std::vector<std::string> words{ SplitWords(value) };
                const auto players{ words.size() == 3 ? ParsePlayers(words[0]) : std::nullopt };
                const auto at{ words.size() == 3 ? ParseNumber<std::uint64_t>(words[2]) : std::nullopt };
                BenchRequest request{ .AtTick = at.value_or(0) };
                request.Requests.IsWeaponSwitch = words.size() == 3 && words[1] == "weapon";
                request.Requests.IsGrenadeSwitch = words.size() == 3 && words[1] == "grenade";
                request.Requests.IsZoom = words.size() == 3 && words[1] == "zoom";
                const bool isKnown{ request.Requests.IsWeaponSwitch || request.Requests.IsGrenadeSwitch || request.Requests.IsZoom };
                if (!players || !at || !isKnown) return fail("request takes all|bots|locals, weapon|grenade|zoom and a tick");
                request.Players = *players;
                match.Requests.push_back(request);
            }
            else if (key == "probe")
            {
                const std::vector<std::string> words{ SplitWords(value) };
                BenchProbe probe{};
                const auto size{ words.size() == 3 ? ParseNumber<std::size_t>(words[2]) : std::nullopt };
                if (!size || *size == 0 || *size > k_MaxProbeSize || !ParseProbeAddress(words[1], probe))
                {
                    return fail("probe takes a name, an address like haloreach+0x1234>0x10 and a size of 1-256 bytes");
                }
                probe.Name = words[0];
                probe.Size = *size;
                match.Probes.push_back(std::move(probe));
            }
            else if (key == "tickdump")
            {
                if (!value.empty() && value != "full") return fail("tickdump takes nothing or full");
                match.IsTickDump = true;
                match.IsTickDumpFull = value == "full";
            }
            else if (key == "events")
            {
                match.IsEvents = true;
            }
            else if (key == "every_tick")
            {
                if (value != "off") return fail("every_tick takes off");
                match.IsEveryTick = false;
            }
            else if (key == "local_spawn")
            {
                if (value != "off") return fail("local_spawn takes off");
                match.IsLocalStayingOut = true;
            }
            else if (key == "poses")
            {
                if (value != "off") return fail("poses takes off");
                match.IsPosesOff = true;
            }
            else if (key == "match_data")
            {
                if (value != "on" && value != "off") return fail("match_data takes on or off");
                match.IsMatchData = value == "on";
            }
            else if (key == "announcer")
            {
                const auto percent{ ParseNumber<std::uint32_t>(value) };
                if (!percent.has_value() || *percent > 100) return fail("announcer takes a whole number from 0 to 100");
                match.AnnouncerPercent = *percent;
            }
            else if (key == "director")
            {
                const std::optional<std::string> sequence{ ParseSequenceRequest(value) };
                if (!sequence) return fail("director takes the name of a sequence of the map");
                match.Director = *sequence;
            }
            else if (key == "check")
            {
                std::vector<std::string> words{ SplitWords(value) };
                if (words.empty()) return fail("check takes a name");
                BenchCheck check{ .Name = words.front() };
                check.Arguments.assign(words.begin() + 1, words.end());
                match.Checks.push_back(std::move(check));
            }
            else
            {
                return fail("unknown key");
            }
        }

        for (const BenchMatch& match : scenario.Matches)
        {
            if (match.Config.empty()) return std::format("match {} has no config.", match.Name);

            // note: An action mode (an override) and an input for the same player in the same ticks exclude each other in the store: the one set last wins,
            // so the scenario would not play what it says.
            for (const BenchAction& action : match.Actions)
            {
                if (action.Mode == LocalPlayerAction::Engine) continue;

                for (const BenchInput& input : match.Inputs)
                {
                    if (!ArePlayersOverlapping(action.Players, input.Players)
                        || !AreTickRangesOverlapping(action.FromTick, action.ToTick, input.FromTick, input.ToTick)) continue;

                    return std::format("match {} has an action mode and an input for the same players in the same ticks (they exclude each other).", match.Name);
                }
            }

            if (!match.IsEveryTick && (match.IsTickDump || match.IsEvents))
            {
                return std::format("match {} has every_tick off with tickdump or events, which need every tick.", match.Name);
            }
        }

        return {};
    }

    auto BenchUIService::ResolveSetup(const BenchSetup& setup, const std::optional<Roster>& defaultBots, MatchSetup& request) -> std::string
    {
        request = MatchSetup{ .Bots = setup.Bots ? setup.Bots : defaultBots };

        if (setup.Preset.has_value())
        {
            auto preset{ m_PresetService.Resolve(*setup.Preset) };
            if (!preset)
            {
                m_MatchSetupService.Reject(preset.error());
                return "no-preset";
            }

            request.Preset = std::move(*preset);
        }

        if (setup.MapVariant.has_value())
        {
            const std::string& name{ *setup.MapVariant };
            auto mapVariant{ m_MapVariantService.Resolve(name, name.empty() ? std::vector<std::byte>{} : m_MatchConfigService.ReadMapVariant(name)) };
            if (!mapVariant)
            {
                m_MatchSetupService.Reject(mapVariant.error());
                return "no-map";
            }

            request.Map = std::move(*mapVariant);
        }

        return {};
    }

    auto BenchUIService::RequestSetup(const BenchSetup& setup, const std::optional<Roster>& defaultBots) -> std::string
    {
        MatchSetup request{};
        if (std::string failure{ this->ResolveSetup(setup, defaultBots, request) }; !failure.empty()) return failure;

        m_MatchSetupService.Request(std::move(request), MatchSetupOrigin::Bench);
        return {};
    }

    auto BenchUIService::StepDecodes(BenchRun& run, bool isLobby) -> bool
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        BenchMatchReport& report{ run.Reports[run.MatchIndex] };

        if (run.DecodesDone.size() != match.Decodes.size()) run.DecodesDone.assign(match.Decodes.size(), false);

        std::size_t index{ 0 };
        while (index < match.Decodes.size() && (run.DecodesDone[index] || match.Decodes[index].IsLobby != isLobby)) ++index;

        if (index == match.Decodes.size()) return false;

        const BenchDecode& decode{ match.Decodes[index] };
        const auto finish{ [&](bool isOk, const std::string& detail)
        {
            report.Checks.push_back(BenchCheckResult{ .Name = decode.Template.empty() ? std::format("decode_mvar {}", decode.File.filename().string())
                : std::format("create_config {}", decode.Name), .IsOk = isOk,
                .Detail = std::format("{}: {}", isLobby ? "lobby" : "match", detail) });
            run.DecodesDone[index] = true;
            run.DecodeTicket = 0;
            run.IsDecodeStarted = false;
        } };

        if (!run.IsDecodeStarted)
        {
            // The lobby decode waits for the lobby screen: the lifecycle hook runs in the main menu too, but the bench asks for it to be the
            // lobby so the report says where it ran.
            if (isLobby && !m_MatchCycleStore.IsLobbyOpen())
            {
                if (run.DecodeStart == steady_clock::time_point{}) run.DecodeStart = steady_clock::now();
                if (SecondsSince(run.DecodeStart) > static_cast<double>(k_DecodeLobbyTimeout.count()))
                {
                    run.DecodeStart = {};
                    finish(false, "the lobby did not open");
                }
                return true;
            }

            if (decode.IsFilm)
            {
                // A scenario runs again: the config of an earlier run goes to _deleted first.
                if (std::ranges::contains(m_MatchConfigService.ListConfigs(), decode.Name)) m_MatchConfigService.DeleteConfig(decode.Name);

                const auto created{ m_MatchConfigService.CreateFromFilm(decode.Template, decode.File, decode.Name, decode.IsWithoutMovable) };
                run.DecodeStart = {};
                finish(created.has_value(), created ? std::format("film={} map_variant={} placements={} removed={} template={}", decode.File.filename().string(),
                    created->Name, created->Placements, created->Removed, decode.Template) : created.error());
                return true;
            }

            std::ifstream stream{ decode.File, std::ios::binary };
            const std::vector<char> text{ std::istreambuf_iterator<char>{ stream }, std::istreambuf_iterator<char>{} };

            if (!stream || text.empty())
            {
                finish(false, std::format("cannot read {}", decode.File.string()));
                return true;
            }

            run.DecodeTicket = m_MapVariantDecodeStore.Request(std::vector<std::byte>{ reinterpret_cast<const std::byte*>(text.data()),
                reinterpret_cast<const std::byte*>(text.data() + text.size()) });
            run.DecodeStart = steady_clock::now();
            run.IsDecodeStarted = true;
            return true;
        }

        auto outcome{ m_MapVariantDecodeStore.TakeOutcome(run.DecodeTicket) };

        if (!outcome)
        {
            if (SecondsSince(run.DecodeStart) > static_cast<double>(k_DecodeTimeout.count()))
            {
                run.DecodeStart = {};
                finish(false, "the lifecycle hook did not answer");
            }
            return true;
        }

        run.DecodeStart = {};
        const DecodedMapVariant& decoded{ outcome->Decoded };

        if (!decoded.IsOk())
        {
            finish(false, std::format("name={} error={}", decoded.Name, decoded.Error));
            return true;
        }

        std::string detail{ std::format("name={} version=0x{:X} quotas={} map_id={} placements={}", decoded.Name, decoded.Version,
            decoded.Quotas, decoded.MapId, decoded.PlacementsInUse) };
        bool isOk{ true };

        if (!decode.Template.empty())
        {
            // A scenario runs again: the config of an earlier run goes to _deleted first.
            if (std::ranges::contains(m_MatchConfigService.ListConfigs(), decode.Name)) m_MatchConfigService.DeleteConfig(decode.Name);

            if (const std::string reason{ m_MatchConfigService.CreateFromMvar(decode.Template, decoded.Block, decode.Name) }; !reason.empty())
            {
                finish(false, std::format("{} rejected: {}", detail, reason));
                return true;
            }

            detail += std::format(" created={} template={}", decode.Name, decode.Template);

            if (!decode.CompareConfig.empty())
            {
                const std::vector<std::byte> created{ m_MatchConfigService.ReadConfigBytes(decode.Name) };
                const std::vector<std::byte> expected{ m_MatchConfigService.ReadConfigBytes(decode.CompareConfig) };

                if (created.empty() || expected.empty())
                {
                    finish(false, std::format("{} compare={} cannot be read", detail, decode.CompareConfig));
                    return true;
                }

                // The whole file: bytes inside the map variant block are the decode and are reported apart from the ones outside it.
                const FileParse::BlockDiff diff{ FileParse::Diff(created, expected) };
                const std::size_t blockEnd{ k_ConfigurationMapVariantOffset + k_MapVariantSize };
                std::size_t insideBytes{ 0 };
                std::string outside{};
                std::size_t outsideRuns{ 0 };

                for (const FileParse::DiffRange& range : diff.Ranges)
                {
                    const std::size_t from{ (std::max)(range.Offset, k_ConfigurationMapVariantOffset) };
                    const std::size_t to{ (std::min)(range.Offset + range.Size, blockEnd) };
                    if (from < to) insideBytes += to - from;
                    if (range.Offset >= k_ConfigurationMapVariantOffset && range.Offset + range.Size <= blockEnd) continue;

                    if (++outsideRuns <= k_MaxDiffRanges) outside += std::format("{}0x{:X}+{}", outside.empty() ? "" : ",", range.Offset, range.Size);
                }

                detail += std::format(" bin_compare={} bin_diff_bytes={} in_map_variant={} outside_runs={} outside=[{}]", decode.CompareConfig, diff.Bytes,
                    insideBytes, outsideRuns, outside);
            }

            finish(true, detail);
            return true;
        }

        if (!decode.CompareConfig.empty())
        {
            const std::vector<std::byte> expected{ m_MatchConfigService.ReadMapVariant(decode.CompareConfig) };

            if (expected.empty())
            {
                isOk = false;
                detail += std::format(" compare={} cannot be read", decode.CompareConfig);
            }
            else
            {
                const FileParse::BlockDiff diff{ FileParse::Diff(decoded.Block, expected) };
                std::string ranges{};

                for (std::size_t range{ 0 }; range < (std::min)(diff.Ranges.size(), k_MaxDiffRanges); ++range)
                {
                    ranges += std::format("{}0x{:X}+{}", range == 0 ? "" : ",", diff.Ranges[range].Offset, diff.Ranges[range].Size);
                }

                if (diff.Ranges.size() > k_MaxDiffRanges) ranges += std::format(",...({} runs)", diff.Ranges.size());

                detail += std::format(" compare={} diff_bytes={} ranges=[{}]", decode.CompareConfig, diff.Bytes, ranges);
            }
        }

        finish(isOk, detail);
        return true;
    }

    auto BenchUIService::BeginMatch(BenchRun& run) -> void
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        BenchMatchReport& report{ run.Reports[run.MatchIndex] };
        std::vector<LogEntry> ignored{};

        run.LogSequence = m_LogsStore.CopySince((std::numeric_limits<std::uint64_t>::max)(), ignored);
        run.LastTick = nullptr;
        run.PhaseStart = steady_clock::now();
        report.Result = "running";

        // A match needs the pipeline on every tick unless the scenario turned it off (Q101): the TickDump raises its own demand.
        if (!match.IsEveryTick) m_EveryTickDemand.Reset();
        else if (!m_EveryTickDemand.IsHeld()) m_EveryTickDemand = m_SettingsStore.RaiseEveryTickDemand();

        m_Log.Message("[BenchUIService] INFO: Match {} of {} ({}, config {}).", report.Index, run.Reports.size(), match.Name,
            match.Config);

        // One request carries the preset, the map variant and the bots of the match (DA0286). The names are resolved first, so a name
        // that cannot be resolved ends the match before anything is pending, and the request is only made once the configuration is
        // pending, so a failed load leaves no setup behind. A match with no roster has no bots, as before the setups (DA0284): the empty
        // roster takes away the one of the previous match.
        MatchSetup setupAtLoad{};
        if (const std::string failure{ this->ResolveSetup(match.SetupAtLoad, Roster{}, setupAtLoad) }; !failure.empty())
        {
            report.End = failure;
            this->EndMatch(run);
            return;
        }

        if (!m_MatchConfigService.LoadPending(match.Config))
        {
            report.End = "no-config";
            this->EndMatch(run);
            return;
        }

        m_MatchSetupService.Request(std::move(setupAtLoad), MatchSetupOrigin::Bench);

        if (match.Locals.has_value())
        {
            m_LocalUserStore.SetRequestedCount(*match.Locals);

            // Without a real gamepad, Device pauses the game for an Artemis user (gamepad disconnected, black screen), so the users
            // the bench adds play an idle virtual gamepad, as the Simulation tab does. User 0 is the person and keeps the devices.
            // The Simulation tab still lists them as Device: its choice is its own, the source is what the input hook reads.
            for (std::size_t user{ 1 }; user < *match.Locals; ++user)
            {
                if (m_VirtualInputStore.GetSource(user) != LocalInputSource::Device) continue;

                m_VirtualInputStore.SetState(user, InputState{});
                m_VirtualInputStore.SetSource(user, LocalInputSource::Virtual);
            }
        }

        const auto tick{ m_TickStore.Acquire() };
        run.GenerationBefore = tick != nullptr ? tick->Generation : 0;
        run.EngineStarts = m_MatchCycleStore.GetEngineStarts();

        // The director plays the sequence from the load of this match (VW.16). The request belongs to the first engine start above the count read here, so
        // no other start takes it, and EndMatch drops it if the match never got one (a failed launch or load, a timeout). A match without the key clears
        // whatever was left.
        if (match.Director.empty()) m_DirectorStore.ClearLoadRequest();
        else m_DirectorStore.SetLoadRequest(match.Director, run.EngineStarts);

        // The local player stays out of this match only (Q128): EndMatch gives the store back to the option of the Viewer.
        m_LocalSpawnStore.SetBenchOn(match.IsLocalStayingOut);

        // The pose recorder is off for this match only when the scenario says so (DA0426): ReleaseMatchRequests gives it back to the option.
        m_SettingsStore.SetPoseRecordingBenchOff(match.IsPosesOff);

        // The match recorder is on or off for this match only when the scenario says so (BOT1), given back the same way.
        m_SettingsStore.SetMatchRecordingBench(match.IsMatchData);

        // The announcer volume of this match only (RE.1): ReleaseMatchRequests gives it back to the option of the Viewer.
        if (match.AnnouncerPercent) m_AnnouncerStore.SetBenchGain(static_cast<float>(*match.AnnouncerPercent) / 100.0f);
        else m_AnnouncerStore.ClearBenchGain();

        run.EngineDestroys = m_MatchCycleStore.GetEngineDestroys();
        run.Phase = BenchPhase::Launching;
        run.LaunchRequest = steady_clock::now();

        m_MatchConfigService.RequestLaunch();
    }

    auto BenchUIService::Step(BenchRun& run) -> void
    {
        this->TakeCancel(run);

        // Between matches (or before the first) a cancelled scenario has nothing to wait for.
        if (run.IsCancelled && run.Phase == BenchPhase::Idle)
        {
            this->CancelRemaining(run);
            this->FinishScenario(run);
            return;
        }

        if (run.Phase == BenchPhase::Idle)
        {
            if (!this->StepDecodes(run, true)) this->BeginMatch(run);
            return;
        }

        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        BenchMatchReport& report{ run.Reports[run.MatchIndex] };
        const double elapsed{ SecondsSince(run.PhaseStart) };
        const bool isDestroyed{ m_MatchCycleStore.GetEngineDestroys() > run.EngineDestroys };

        switch (run.Phase)
        {
        case BenchPhase::Launching:
            if (m_MatchCycleStore.GetEngineStarts() > run.EngineStarts)
            {
                report.LaunchSeconds = elapsed;
                run.Phase = BenchPhase::Loading;
                run.PhaseStart = steady_clock::now();

                // A relaunch still pending would press START in the next lobby. A start means the engine before it is gone, so
                // its late destruction and its last ticks belong to the previous match.
                m_MatchConfigService.CancelLaunch();
                run.EngineDestroys = m_MatchCycleStore.GetEngineDestroys();
                const auto last{ m_TickStore.Acquire() };
                if (last != nullptr) run.GenerationBefore = last->Generation;
            }
            else if (elapsed > static_cast<double>(k_LaunchTimeout.count()))
            {
                m_MatchConfigService.CancelLaunch();
                report.End = "launch-timeout";
                this->EndMatch(run);
            }
            else if (!m_MatchConfigStore.IsLaunchRequested() && steady_clock::now() - run.LaunchRequest > k_RelaunchAfter)
            {
                m_Log.Message("[BenchUIService] WARNING: No engine start {} s after the launch (MCC ignored START or showed a dialog), "
                    "requesting it again.",
                    k_RelaunchAfter.count());
                run.LaunchRequest = steady_clock::now();
                m_MatchConfigService.RequestLaunch();
            }
            break;

        case BenchPhase::Loading:
        {
            const auto tick{ m_TickStore.Acquire() };

            if (isDestroyed)
            {
                report.End = "destroyed-while-loading";
                this->EndMatch(run);
            }
            else if (tick != nullptr && tick->Generation != run.GenerationBefore)
            {
                report.LoadSeconds = elapsed;
                run.FirstGeneration = tick->Generation;
                run.LastGeneration = tick->Generation;
                run.LastTick = tick;
                run.Phase = BenchPhase::Running;
                run.PhaseStart = steady_clock::now();

                // The bots come from the roster the service applies at the first tick (DA0284). The speed is set when the match runs, so
                // loading is not scaled.
                if (match.TimeScale.has_value()) m_LifecycleStore.SetRequestedTimeScale(*match.TimeScale);

                this->BeginPerf(run);
                this->StartTools(run);
                this->Sample(run, 1);
            }
            else if (elapsed > static_cast<double>(k_LoadTimeout.count()))
            {
                this->Leave(run, "load-timeout");
            }
            break;
        }

        case BenchPhase::Running:
        {
            const auto tick{ m_TickStore.Acquire() };

            this->StepDecodes(run, false);

            if (tick != nullptr && tick->Generation != run.LastGeneration)
            {
                run.LastGeneration = tick->Generation;
                run.LastTick = tick;
                report.Ticks = run.LastGeneration - run.FirstGeneration + 1;
                this->Sample(run, report.Ticks);
            }

            if (isDestroyed)
            {
                report.RunSeconds = elapsed;
                report.End = "gametype";
                this->EndMatch(run);
            }
            else if (run.IsCancelled)
            {
                report.RunSeconds = elapsed;
                this->EndPerf(run, report);
                this->Leave(run, "cancelled");
            }
            else if (this->TakeSkip(run))
            {
                report.RunSeconds = elapsed;
                this->EndPerf(run, report);
                this->Leave(run, "skipped");
            }
            else if ((match.MaxTicks > 0 && report.Ticks >= match.MaxTicks) || (match.MaxSeconds > 0.0 && elapsed >= match.MaxSeconds))
            {
                report.RunSeconds = elapsed;
                this->EndPerf(run, report);
                this->Leave(run, "limit");
            }
            else if (match.MaxTicks == 0 && match.MaxSeconds <= 0.0 && elapsed >= static_cast<double>(k_RunTimeout.count()))
            {
                report.RunSeconds = elapsed;
                this->EndPerf(run, report);
                this->Leave(run, "run-timeout");
            }
            break;
        }

        case BenchPhase::Leaving:
            if (isDestroyed)
            {
                this->EndMatch(run);
            }
            else if (elapsed > static_cast<double>(k_LeaveTimeout.count()))
            {
                report.End = "leave-timeout";
                this->EndMatch(run);
            }
            break;

        case BenchPhase::Idle:
            break;
        }
    }

    auto BenchUIService::StartTools(BenchRun& run) -> void
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        BenchMatchReport& report{ run.Reports[run.MatchIndex] };

        run.SentRequests.assign(match.Requests.size(), false);
        run.LastRound = -1;
        run.SetupsRequested = 0;
        run.SetupRows.clear();
        run.Probes.clear();

        for (const BenchProbe& probe : match.Probes)
        {
            BenchProbeState state{ .File = m_BenchUIStore.GetFolder() / "probes" / std::format("{}_m{}_{}.csv", run.Scenario->Id,
                report.Index, probe.Name) };
            std::ofstream output{ state.File, std::ios::trunc };
            output << "tick,seconds,address,value\n";
            report.Files.emplace_back("probe " + probe.Name, state.File.string());
            run.Probes.push_back(std::move(state));
        }

        run.EventCursor = 0;
        if (match.IsEvents)
        {
            run.EventsFile = m_BenchUIStore.GetFolder() / "events" / std::format("{}_m{}.csv", run.Scenario->Id, report.Index);
            std::ofstream output{ run.EventsFile, std::ios::trunc };
            output << "sequence,game_tick,seconds,key,name,kind,cause_player,cause_object,effect_player,effect_object,drt,modifier,extra,data\n";
            report.Files.emplace_back("events", run.EventsFile.string());
        }

        if (match.IsTickDump)
        {
            const std::string& scenarioName{ run.Scenario->Name.empty() ? run.Scenario->Id : run.Scenario->Name };
            m_TickDumpUIStore.SetWaitingForLoad(false);
            m_TickDumpUIStore.RequestStart(std::format("{}/{}", scenarioName, match.Name), match.IsTickDumpFull);
        }
    }

    auto BenchUIService::Sample(BenchRun& run, std::uint64_t ticks) -> void
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        BenchMatchReport& report{ run.Reports[run.MatchIndex] };
        const auto* players{ GetPlayers(run.LastTick) };

        if (match.IsTickDump && !run.IsTickDumpNoted && m_TickDumpUIStore.IsRecording())
        {
            run.IsTickDumpNoted = true;
            const std::filesystem::path tickDumpPath{ m_TickDumpUIStore.GetFilePath() };
            report.Files.emplace_back("tickdump", tickDumpPath.string());
            if (match.IsTickDumpFull) report.Files.emplace_back("snapshot", std::filesystem::path{ tickDumpPath }.replace_extension(".sdump").string());
        }

        if (players != nullptr)
        {
            PlayerActions latest{};
            bool isLatestCopied{ false };

            for (const Player& player : *players)
            {
                if (player.IsAlive())
                {
                    auto [sample, isNew]{ run.FirstSamples.try_emplace(player.Handle, BenchPlayerSample{
                        .Position = player.CameraPosition, .Weapon = player.Body->Loadout.EquippedWeapon }) };
                    if (!isNew)
                    {
                        sample->second.FarthestDistance = (std::max)(sample->second.FarthestDistance,
                            Distance(sample->second.Position, player.CameraPosition));
                    }
                    if (player.Body->Loadout.Objective != k_NoHandle) run.IsObjectiveSeen = true;
                }

                const std::size_t index{ player.Handle & k_HandleIndexMask };
                if (index >= latest.Actions.size()) continue;

                // The last action of the scenario whose window holds the tick wins. Outside every window the engine plays.
                LocalPlayerAction desired{ LocalPlayerAction::Engine };
                for (const BenchAction& action : match.Actions)
                {
                    const bool isInside{ ticks >= action.FromTick && (action.ToTick == 0 || ticks <= action.ToTick) };
                    if (isInside && IsSelected(player, action.Players)) desired = action.Mode;
                }

                const auto applied{ run.AppliedModes.find(player.Handle) };
                const LocalPlayerAction current{ applied != run.AppliedModes.end() ? applied->second : LocalPlayerAction::Engine };

                if (desired != current)
                {
                    if (!isLatestCopied)
                    {
                        m_PlayerActionStore.CopyLatest(latest);
                        isLatestCopied = true;
                    }

                    const std::optional<std::size_t> localPlayer{ player.LocalIndex.has_value()
                        ? std::optional<std::size_t>{ *player.LocalIndex } : std::nullopt };
                    m_PlayerActionStore.SetOverride(index, BuildActionOverride(desired, latest.Actions[index], localPlayer));
                    run.AppliedModes[player.Handle] = desired;
                }

                // The last input of the scenario whose window holds the tick wins. A new input, or one whose window ran out, is delivered again (a new
                // window for the client), and outside every window the player gets its engine action back. The store keeps an override and an AgentInput
                // exclusive, so an action mode that sets an override of the same player ends the input.
                std::optional<std::size_t> wantedInput{};
                for (std::size_t i{ 0 }; i < match.Inputs.size(); ++i)
                {
                    const BenchInput& input{ match.Inputs[i] };
                    const bool isInside{ ticks >= input.FromTick && (input.ToTick == 0 || ticks <= input.ToTick) };
                    if (isInside && IsSelected(player, input.Players)) wantedInput = i;
                }

                const auto appliedInput{ run.AppliedInputs.find(player.Handle) };
                if (!wantedInput)
                {
                    if (appliedInput != run.AppliedInputs.end())
                    {
                        m_PlayerActionStore.ClearAgentInput(index, player.Handle);
                        run.AppliedInputs.erase(appliedInput);
                    }
                }
                else
                {
                    const BenchInput& input{ match.Inputs[*wantedInput] };
                    const bool isDue{ appliedInput == run.AppliedInputs.end() || appliedInput->second.Index != *wantedInput
                        || ticks >= appliedInput->second.DeliveredTick + input.WindowTicks };
                    if (isDue)
                    {
                        m_PlayerActionStore.SetAgentInput(index, player.Handle, input.Input, input.WindowTicks, input.TurnLimit);
                        run.AppliedInputs[player.Handle] = BenchAppliedInput{ .Index = *wantedInput, .DeliveredTick = ticks };
                    }
                }

                for (std::size_t i{ 0 }; i < match.Requests.size(); ++i)
                {
                    const BenchRequest& request{ match.Requests[i] };
                    if (!run.SentRequests[i] && ticks >= request.AtTick && IsSelected(player, request.Players))
                    {
                        m_PlayerActionStore.RequestClient(index, request.Requests);
                    }
                }
            }

            for (std::size_t i{ 0 }; i < match.Requests.size(); ++i)
            {
                if (ticks >= match.Requests[i].AtTick) run.SentRequests[i] = true;
            }
        }

        this->UpdateSetups(run);

        for (std::size_t i{ 0 }; i < match.Probes.size(); ++i)
        {
            const BenchProbe& probe{ match.Probes[i] };
            BenchProbeState& state{ run.Probes[i] };
            const auto address{ this->ResolveProbe(probe) };
            std::vector<std::byte> bytes(probe.Size);
            const bool isReadable{ address.has_value() && m_MemoryReaderService.ReadRaw(*address, bytes.data(), bytes.size()) };

            if (state.Rows > 0 && isReadable == state.IsReadable && (!isReadable || bytes == state.Last)) continue;
            if (state.Rows >= k_MaxProbeRows) continue;

            std::ofstream output{ state.File, std::ios::app };
            output << std::format("{},{:.3f},{:016X},{}\n", ticks, SecondsSince(run.PhaseStart), address.value_or(0),
                isReadable ? ToHexValue(bytes) : "unreadable");
            state.Last = std::move(bytes);
            state.IsReadable = isReadable;
            ++state.Rows;
        }

        const auto& events{ run.LastTick ? run.LastTick->Events : nullptr };
        if (match.IsEvents && events && events->LastSequence > run.EventCursor)
        {
            std::ofstream output{ run.EventsFile, std::ios::app };
            for (const GameEvent& event : events->Rows)
            {
                if (event.Sequence <= run.EventCursor) continue;

                const EventKeyLabel* label{ FindEventKey(event.Key) };
                output << std::format("{},{},{:.3f},{:06X},{},{},{:08X},{:08X},{:08X},{:08X},{},{},{:08X},{}\n", event.Sequence,
                    event.GameTick, SecondsSince(run.PhaseStart), event.Key, label ? label->Name : std::string_view{},
                    NameOf(event.Kind), event.CausePlayer, event.CauseObject, event.EffectPlayer, event.EffectObject,
                    event.DamageReportingType, event.Modifier, event.Extra, ToHexValue(std::as_bytes(std::span{ event.Data })));
            }
            run.EventCursor = events->LastSequence;
        }
    }

    auto BenchUIService::UpdateSetups(BenchRun& run) -> void
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        const auto* players{ GetPlayers(run.LastTick) };
        const auto& status{ run.LastTick ? run.LastTick->Match : nullptr };

        if (players == nullptr || !status || status->RoundState != RoundState::InPlay || status->RoundIndex == run.LastRound) return;

        const bool isAny{ match.SetupAtLoad.Preset || match.SetupAtLoad.MapVariant || match.SetupAtLoad.Bots || !match.RoundSetups.empty() };
        if (!isAny) return;

        run.LastRound = status->RoundIndex;

        // The setup of round R was asked for while round R - 1 ran, and the last one asked for holds on. A field a setup leaves out keeps
        // what the one before it set.
        const auto round{ static_cast<std::size_t>((std::max)(status->RoundIndex, std::int16_t{ 0 })) };
        const std::size_t requests{ (std::min)(round, match.RoundSetups.size()) };

        BenchSetupRow row{ .Round = status->RoundIndex };
        std::optional<Roster> expected{};

        const auto take = [&](const BenchSetup& setup) {
            if (setup.Preset.has_value()) row.ExpectedPreset = setup.Preset;
            if (setup.MapVariant.has_value()) row.ExpectedMap = setup.MapVariant;
            if (setup.Bots.has_value()) expected = setup.Bots;
        };

        take(match.SetupAtLoad);
        for (std::size_t request{ 0 }; request < requests; ++request) take(match.RoundSetups[request]);

        // note: The bots are the players without a local index. The auto ones are on the team of the local player 0.
        std::optional<std::size_t> localTeam{};
        for (const Player& player : *players)
        {
            const auto team{ static_cast<std::size_t>(player.Team) };

            if (player.LocalIndex == 0) localTeam = team;
            if (player.LocalIndex.has_value()) continue;

            if (team < k_MaxTeams) ++row.SeenBots[team];
            else                   ++row.SeenElsewhere;
        }

        if (expected.has_value())
        {
            row.ExpectedBots = expected->Teams;
            if (expected->Auto > 0 && localTeam && *localTeam < k_MaxTeams) (*row.ExpectedBots)[*localTeam] += expected->Auto;
        }

        const ActiveMatchSetup active{ m_MatchSetupService.GetActive() };
        const MatchSetupResult result{ m_MatchSetupService.GetResult() };
        row.SeenPreset = active.Preset;
        row.SeenMap = active.Map;
        row.IsRequested = true;
        row.Outcome = result.Outcome;
        row.Reason = result.Reason;
        run.SetupRows.push_back(std::move(row));

        while (run.SetupsRequested <= static_cast<std::size_t>(status->RoundIndex) && run.SetupsRequested < match.RoundSetups.size())
        {
            if (this->RequestSetup(match.RoundSetups[run.SetupsRequested], std::nullopt).empty())
            {
                m_Log.Message("[BenchUIService] INFO: Setup {} asked for at round {}.", run.SetupsRequested + 1, status->RoundIndex);
            }

            ++run.SetupsRequested;
        }
    }

    auto BenchUIService::BeginPerf(BenchRun& run) -> void
    {
        PerfSnapshot start{};
        BridgeStatus status{};

        m_TelemetryStore.CopyPerf(start);
        m_BridgeService.CopyStatus(status);
        m_BridgeService.TakeLockstepWaitMax();

        run.PerfStart = start;
        run.LockstepStart = status.Counters;
    }

    auto BenchUIService::EndPerf(BenchRun& run, BenchMatchReport& report) -> void
    {
        if (!run.PerfStart.has_value()) return;

        PerfSnapshot end{};
        BridgeStatus status{};

        m_TelemetryStore.CopyPerf(end);
        m_BridgeService.CopyStatus(status);

        BridgeCounters lockstep{};
        lockstep.LockstepWaits = status.Counters.LockstepWaits - run.LockstepStart.LockstepWaits;
        lockstep.LockstepWaitNs = status.Counters.LockstepWaitNs - run.LockstepStart.LockstepWaitNs;
        lockstep.LockstepTimeouts = status.Counters.LockstepTimeouts - run.LockstepStart.LockstepTimeouts;
        lockstep.LockstepWaitMaxNs = m_BridgeService.TakeLockstepWaitMax();

        report.Perf = BuildPerfJson(Subtract(end, *run.PerfStart), m_TelemetryStore.GetStageNames(), lockstep, report.RunSeconds,
            report.Ticks);
        run.PerfStart.reset();
    }

    auto BenchUIService::StopTools(BenchRun& run) -> void
    {
        for (const auto& [handle, mode] : run.AppliedModes)
        {
            if (mode != LocalPlayerAction::Engine) m_PlayerActionStore.SetOverride(handle & k_HandleIndexMask, std::nullopt);
        }

        for (const auto& [handle, input] : run.AppliedInputs) m_PlayerActionStore.ClearAgentInput(handle & k_HandleIndexMask, handle);

        run.AppliedInputs.clear();
        run.AppliedModes.clear();
        run.FirstSamples.clear();
        run.IsObjectiveSeen = false;
        run.IsTickDumpNoted = false;

        m_EveryTickDemand.Reset();

        if (run.Scenario->Matches[run.MatchIndex].IsTickDump) m_TickDumpUIStore.RequestStop();
    }

    auto BenchUIService::ResolveProbe(const BenchProbe& probe) -> std::optional<std::uintptr_t>
    {
        std::uintptr_t address{ 0 };
        if (probe.Module == "haloreach") address = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_GameModuleName));
        if (probe.Module == "mcc") address = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(k_HostModuleName));
        if (probe.Module != "abs" && address == 0) return std::nullopt;

        address += probe.Offsets.front();

        for (std::size_t i{ 1 }; i < probe.Offsets.size(); ++i)
        {
            std::uintptr_t pointer{ 0 };
            if (!m_MemoryReaderService.ReadRaw(address, &pointer, sizeof(pointer)) || pointer == 0) return std::nullopt;
            address = pointer + probe.Offsets[i];
        }

        return address;
    }

    auto BenchUIService::TakeSkip(BenchRun& run) -> bool
    {
        if (steady_clock::now() - run.LastSkipCheck < k_SkipInterval) return false;

        run.LastSkipCheck = steady_clock::now();

        const path file{ m_BenchUIStore.GetFolder() / k_SkipFileName };
        std::error_code error{};

        if (!std::filesystem::exists(file, error)) return false;

        std::string text{};
        {
            std::ifstream input{ file };
            text.assign(std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{});
        }

        // Deleted whatever it holds: the writer replaces the file whole, so it is never read half written.
        std::filesystem::remove(file, error);

        const SkipDecision decision{ DecideSkip(text, run.Scenario->Id, run.MatchIndex + 1) };

        if (decision == SkipDecision::Apply)
        {
            m_Log.Message("[BenchUIService] INFO: Skip requested for match {}.", run.MatchIndex + 1);
            return true;
        }

        m_Log.Message("[BenchUIService] WARNING: Skip request dropped ({}), read \"{}\" while running {} match {}.",
            decision == SkipDecision::Stale ? "not this match" : "unreadable", Trim(text), run.Scenario->Id, run.MatchIndex + 1);
        return false;
    }

    auto BenchUIService::TakeCancel(BenchRun& run) -> void
    {
        if (steady_clock::now() - run.LastCancelCheck < k_SkipInterval) return;

        run.LastCancelCheck = steady_clock::now();

        const path file{ m_BenchUIStore.GetFolder() / k_CancelFileName };
        std::error_code error{};

        if (!std::filesystem::exists(file, error)) return;

        std::string text{};
        {
            std::ifstream input{ file };
            text.assign(std::istreambuf_iterator<char>{ input }, std::istreambuf_iterator<char>{});
        }

        // Deleted whatever it holds: the writer replaces the file whole, so it is never read half written.
        std::filesystem::remove(file, error);

        const SkipDecision decision{ DecideCancel(text, run.Scenario->Id) };

        if (decision == SkipDecision::Apply)
        {
            m_Log.Message("[BenchUIService] INFO: Cancel requested for scenario {}.", run.Scenario->Id);
            run.IsCancelled = true;
            return;
        }

        m_Log.Message("[BenchUIService] WARNING: Cancel request dropped ({}), read \"{}\" while running {}.",
            decision == SkipDecision::Stale ? "not this scenario" : "unreadable", Trim(text), run.Scenario->Id);
    }

    auto BenchUIService::TakeOpenRequests(BenchRun& run) -> void
    {
        if (steady_clock::now() - run.LastLobbyCheck < k_SkipInterval) return;

        run.LastLobbyCheck = steady_clock::now();

        if (const auto cancel{ this->TakeOpenRequest(run, k_FilmCancelFileName) }; !cancel.empty())
        {
            m_FilmQueueStore.Cancel();
            m_Log.Message("[BenchUIService] INFO: The films were cancelled.");
        }

        if (const auto lobby{ this->TakeOpenRequest(run, k_LobbyFileName) }; !lobby.empty())
        {
            const auto target{ LobbyOpenService::ParseTarget(lobby) };
            if (target && m_LobbyOpenStore.Request(lobby.front(), *target)) m_Log.Message("[BenchUIService] INFO: Requested to open the {} ({}).", ToText(*target), lobby.front());
            else m_Log.Message("[BenchUIService] WARNING: Lobby request {} dropped, it is unreadable or another one is being served.", lobby.front());
        }

        if (const auto lines{ this->TakeOpenRequest(run, k_FilmFileName) }; !lines.empty())
        {
            auto films{ FilmQueueService::ParseRequest(lines) };
            if (films && m_FilmQueueStore.Request(std::move(*films))) m_Log.Message("[BenchUIService] INFO: {} films requested ({}).", lines.size() - 2, lines.front());
            else m_Log.Message("[BenchUIService] WARNING: Film request {} dropped, it is unreadable or another one is being served.", lines.front());
        }
    }

    auto BenchUIService::TakeOpenRequest(const BenchRun& run, std::string_view fileName) -> std::vector<std::string>
    {
        const path file{ m_BenchUIStore.GetFolder() / fileName };
        std::error_code error{};

        if (!std::filesystem::exists(file, error)) return {};

        std::vector<std::string> lines{};
        {
            std::ifstream input{ file };
            for (std::string line{}; std::getline(input, line);) lines.emplace_back(Trim(line));
        }

        const std::filesystem::file_time_type writeTime{ std::filesystem::last_write_time(file, error) };
        const bool isOld{ error || writeTime < m_StartTime };

        // A file that cannot be deleted would be taken again and again: it is not a request until it is gone.
        if (!std::filesystem::remove(file, error)) return {};

        const bool isReadable{ !lines.empty() && !std::ranges::contains(lines, std::string{}) && !lines.front().contains(' ') };
        const bool isBusy{ m_FilmQueueStore.IsWorking() && fileName != k_FilmCancelFileName };
        const char* problem{ isOld ? "left by another run" : run.Scenario.has_value() ? "a scenario is running" : isBusy ? "a film is being opened"
            : !isReadable ? "unreadable" : nullptr };

        if (problem == nullptr) return lines;

        m_Log.Message("[BenchUIService] WARNING: Request of {} dropped ({}), read \"{}\".", fileName, problem, lines.empty() ? std::string{} : lines.front());
        return {};
    }

    auto BenchUIService::CancelRemaining(BenchRun& run) -> void
    {
        for (; run.MatchIndex < run.Reports.size(); ++run.MatchIndex)
        {
            run.Reports[run.MatchIndex].End = "cancelled";
            run.Reports[run.MatchIndex].Result = "ok";
        }
    }

    auto BenchUIService::FinishScenario(BenchRun& run) -> void
    {
        this->WriteReport(run, true);
        m_Log.Message("[BenchUIService] INFO: Scenario {} finished{}.", run.Scenario->Id, run.IsCancelled ? " (cancelled)" : "");
        run.Scenario.reset();
        run.Reports.clear();
        run.MatchIndex = 0;
        run.IsCancelled = false;
    }

    auto BenchUIService::Leave(BenchRun& run, std::string_view end) -> void
    {
        run.Reports[run.MatchIndex].End = end;
        run.Phase = BenchPhase::Leaving;
        run.PhaseStart = steady_clock::now();

        m_MatchCycleStore.RequestLeave();
        m_Log.Message("[BenchUIService] INFO: Leaving match {} ({}).", run.MatchIndex + 1, end);
    }

    auto BenchUIService::ReleaseMatchRequests() -> void
    {
        m_DirectorStore.ClearLoadRequest();
        m_LocalSpawnStore.SetBenchOn(false);
        m_SettingsStore.SetPoseRecordingBenchOff(false);
        m_SettingsStore.SetMatchRecordingBench(std::nullopt);
        m_AnnouncerStore.ClearBenchGain();
    }

    auto BenchUIService::EndMatch(BenchRun& run) -> void
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        BenchMatchReport& report{ run.Reports[run.MatchIndex] };

        m_MatchConfigService.CancelLaunch();
        this->ReleaseMatchRequests();

        // Back to the engine speed between matches, so the lobby and the next load run at normal speed.
        if (match.TimeScale.has_value()) m_LifecycleStore.SetRequestedTimeScale(0.0f);

        std::vector<LogEntry> entries{};
        m_LogsStore.CopySince(run.LogSequence, entries);

        for (const LogEntry& entry : entries)
        {
            if (entry.Level != LogLevel::Warning && entry.Level != LogLevel::Error) continue;
            if (report.Log.size() < k_MaxLogLines) report.Log.push_back(entry.FullText);
        }

        for (std::size_t index{ 0 }; index < run.DecodesDone.size(); ++index)
        {
            if (!run.DecodesDone[index])
            {
                report.Checks.push_back(BenchCheckResult{ .Name = match.Decodes[index].Template.empty() ? std::format("decode_mvar {}", match.Decodes[index].File.filename().string())
                    : std::format("create_config {}", match.Decodes[index].Name),
                    .IsOk = false, .Detail = "the match ended before the decode ran" });
            }
        }

        run.DecodesDone.clear();
        run.DecodeTicket = 0;
        run.IsDecodeStarted = false;
        run.DecodeStart = {};

        this->EndPerf(run, report);
        this->Check(run, report);
        this->StopTools(run);

        const bool isOk{ IsCleanEnd(report.End) && std::ranges::all_of(report.Checks, [](const BenchCheckResult& check) {
            return check.IsOk;
            }) };
        report.Result = isOk ? "ok" : "fail";

        m_Log.Message("[BenchUIService] INFO: Match {} ended ({}): {}, {} ticks.", report.Index, report.End, report.Result,
            report.Ticks);

        run.Phase = BenchPhase::Idle;
        ++run.MatchIndex;

        if (run.IsCancelled) this->CancelRemaining(run);

        if (run.MatchIndex < run.Reports.size())
        {
            this->WriteReport(run, false);
            return;
        }

        this->FinishScenario(run);
    }

    auto BenchUIService::Check(const BenchRun& run, BenchMatchReport& report) const -> void
    {
        const BenchMatch& match{ run.Scenario->Matches[run.MatchIndex] };
        const auto* players{ GetPlayers(run.LastTick) };

        for (const BenchCheck& check : match.Checks)
        {
            BenchCheckResult result{ .Name = check.Name };
            const auto& arguments{ check.Arguments };
            const auto number{ [&](std::size_t index) -> std::optional<long long>
            {
                return index < arguments.size() ? ParseNumber<long long>(arguments[index]) : std::nullopt;
            } };

            if (check.Name == "no_errors")
            {
                const auto errors{ std::ranges::count_if(report.Log, [](const std::string& line) {
                    return line.find("ERROR") != std::string::npos;
                    }) };
                result.IsOk = errors == 0;
                result.Detail = std::format("{} ERROR lines", errors);
            }
            else if (check.Name == "ended_by" && !arguments.empty())
            {
                result.IsOk = report.End == arguments.front();
                result.Detail = std::format("ended by {}", report.End);
            }
            else if (check.Name == "min_ticks" && number(0).has_value())
            {
                result.IsOk = report.Ticks >= static_cast<std::uint64_t>(*number(0));
                result.Detail = std::format("{} ticks", report.Ticks);
            }
            else if ((check.Name == "players" || check.Name == "min_players") && number(0).has_value())
            {
                const long long count{ players != nullptr ? static_cast<long long>(players->size()) : -1 };
                result.IsOk = check.Name == "players" ? count == *number(0) : count >= *number(0);
                result.Detail = std::format("{} players on the last tick", count);
            }
            else if (check.Name == "team_players" && number(0).has_value() && number(1).has_value())
            {
                const long long count{ players == nullptr ? -1 : static_cast<long long>(std::ranges::count_if(*players,
                    [&](const Player& player) { return static_cast<long long>(player.Team) == *number(0); })) };
                result.IsOk = count == *number(1);
                result.Detail = std::format("{} players in team {}", count, *number(0));
            }
            else if (check.Name == "alive" && arguments.size() == 2 && ParsePlayers(arguments[0]) && number(1).has_value())
            {
                const auto selection{ *ParsePlayers(arguments[0]) };
                const long long count{ players == nullptr ? -1 : static_cast<long long>(std::ranges::count_if(*players,
                    [&](const Player& player) { return IsSelected(player, selection) && player.IsAlive(); })) };
                result.IsOk = count >= *number(1);
                result.Detail = std::format("{} alive on the last tick", count);
            }
            else if ((check.Name == "moved" || check.Name == "weapon_changed") && !arguments.empty() && ParsePlayers(arguments[0])
                && (check.Name == "weapon_changed" || (arguments.size() == 2 && ParseNumber<float>(arguments[1]).has_value())))
            {
                // Every selected player alive on the last tick, against the first tick it was seen alive (moved: the farthest it got).
                const auto selection{ *ParsePlayers(arguments[0]) };
                const float minimum{ check.Name == "moved" ? *ParseNumber<float>(arguments[1]) : 0.0f };
                std::size_t compared{ 0 };
                std::size_t passed{ 0 };
                float least{ (std::numeric_limits<float>::max)() };

                for (std::size_t i{ 0 }; players != nullptr && i < players->size(); ++i)
                {
                    const Player& player{ (*players)[i] };
                    const auto first{ run.FirstSamples.find(player.Handle) };
                    if (!IsSelected(player, selection) || !player.IsAlive() || first == run.FirstSamples.end()) continue;

                    ++compared;
                    const float moved{ (std::max)(first->second.FarthestDistance, Distance(first->second.Position, player.CameraPosition)) };
                    least = (std::min)(least, moved);
                    const bool isOk{ check.Name == "moved" ? moved >= minimum : player.Body->Loadout.EquippedWeapon != first->second.Weapon };
                    if (isOk) ++passed;
                }

                result.IsOk = compared > 0 && passed == compared;
                result.Detail = check.Name == "moved" ? std::format("{}/{} players moved >= {} (least {:.2f})", passed, compared, minimum,
                    compared > 0 ? least : 0.0f) : std::format("{}/{} players changed weapon", passed, compared);
            }
            else if (check.Name == "preset_applied")
            {
                const MatchSetupResult applied{ m_MatchSetupService.GetResult() };
                const ActiveMatchSetup active{ m_MatchSetupService.GetActive() };
                result.IsOk = applied.Outcome == MatchSetupOutcome::AtLoad && (arguments.empty() || active.Preset == arguments.front());
                result.Detail = ToText(active, applied);
            }
            else if (check.Name == "map_applied")
            {
                const MatchSetupResult applied{ m_MatchSetupService.GetResult() };
                const ActiveMatchSetup active{ m_MatchSetupService.GetActive() };
                // The name of a config can hold spaces, which split the arguments of the check: they are joined back.
                std::string expected{};
                for (const auto& argument : arguments) expected += (expected.empty() ? "" : " ") + argument;
                result.IsOk = applied.Outcome == MatchSetupOutcome::AtLoad && (arguments.empty() || active.Map == expected);
                result.Detail = ToText(active, applied);
            }
            else if (check.Name == "roster_ok" || check.Name == "setup_ok")
            {
                const bool isSetup{ check.Name == "setup_ok" };
                std::string detail{};
                bool isOk{ true };

                const auto bots = [](const std::array<std::size_t, k_MaxTeams>& counts) {
                    Roster roster{ .Teams = counts };
                    return ToText(roster);
                };
                const auto name = [](const std::optional<std::string>& expected) {
                    return expected ? (expected->empty() ? std::string{ "none" } : *expected) : std::string{ "any" };
                };

                // roster_ok looks at the rounds that expect bots, setup_ok at every round of a match with setups.
                for (const BenchSetupRow& row : run.SetupRows)
                {
                    if (!isSetup && !row.ExpectedBots.has_value()) continue;

                    isOk = isOk && (isSetup ? row.IsOk() : row.IsBotsOk());
                    detail += std::format("{}round {} ", detail.empty() ? "" : "; ", row.Round);

                    if (isSetup)
                    {
                        detail += std::format("expected preset {} map {} roster {} seen preset {} map {} roster {}", name(row.ExpectedPreset),
                            name(row.ExpectedMap), row.ExpectedBots ? bots(*row.ExpectedBots) : std::string{ "any" },
                            row.SeenPreset.empty() ? std::string{ "none" } : row.SeenPreset,
                            row.SeenMap.empty() ? std::string{ "none" } : row.SeenMap, bots(row.SeenBots));

                        const bool isApplied{ row.Outcome == MatchSetupOutcome::AtLoad || row.Outcome == MatchSetupOutcome::Applied };
                        if (row.Outcome == MatchSetupOutcome::Rejected) detail += " (rejected: " + row.Reason + ")";
                        else if (row.IsRequested && !isApplied) detail += " (not applied)";
                    }
                    else
                    {
                        detail += std::format("expected {} seen {}", bots(*row.ExpectedBots), bots(row.SeenBots));
                    }

                    if (row.SeenElsewhere > 0) detail += std::format(" (+{} off teams)", row.SeenElsewhere);
                }

                result.IsOk = isOk && !detail.empty();
                result.Detail = !detail.empty() ? detail : std::string{ isSetup ? "no round start seen with a setup" : "no round start seen with a roster" };
            }
            else if (check.Name == "objective_taken")
            {
                result.IsOk = run.IsObjectiveSeen;
                result.Detail = run.IsObjectiveSeen ? "a player held the objective" : "no player held the objective on a sampled tick";
            }
            else
            {
                result.Detail = "unknown check or wrong arguments";
            }

            report.Checks.push_back(std::move(result));
        }
    }

    auto BenchUIService::WriteState(BenchRun& run) -> void
    {
        run.LastStateWrite = steady_clock::now();

        const bool hasScenario{ run.Scenario.has_value() };
        const std::size_t index{ hasScenario ? (std::min)(run.MatchIndex, run.Reports.size() - 1) : 0 };
        const BenchMatchReport* report{ hasScenario ? &run.Reports[index] : nullptr };
        const std::string status{ hasScenario ? std::format("{} match {}/{} {}", ToText(run.Phase), index + 1, run.Reports.size(),
            report->Name) : std::string{ "Waiting for a scenario." } };
        m_BenchUIStore.SetStatus(hasScenario ? std::format("{} - match {}/{} {} ({})", run.Scenario->Name.empty() ? run.Scenario->Id
            : run.Scenario->Name, index + 1, run.Reports.size(), report->Name, ToText(run.Phase)) : status);

        const auto lobbyOpen{ m_LobbyOpenStore.GetStatus() };
        const std::string text{ std::format("{{\"heartbeat\":\"{}\",\"lobbyReady\":{},\"phase\":\"{}\",\"scenario\":\"{}\","
            "\"match\":\"{}\",\"matchIndex\":{},\"matchCount\":{},\"tick\":{},\"engineStarts\":{},\"engineDestroys\":{},"
            "\"lastLaunch\":\"{}\",\"lastLeave\":\"{}\",\"lobbyOpen\":{{\"id\":\"{}\",\"target\":\"{}\",\"state\":\"{}\",\"message\":\"{}\"}},"
            "\"film\":{},"
            "\"message\":\"{}\",\"configs\":{}}}",
            UtcNow(), m_MatchCycleStore.IsLobbyOpen(), hasScenario ? ToText(run.Phase) : "Waiting",
            hasScenario ? JsonEscape(run.Scenario->Id) : "", report != nullptr ? JsonEscape(report->Name) : "",
            hasScenario ? index + 1 : 0, run.Reports.size(), report != nullptr ? report->Ticks : 0,
            m_MatchCycleStore.GetEngineStarts(), m_MatchCycleStore.GetEngineDestroys(),
            JsonEscape(m_MatchConfigStore.GetLastLaunch()), JsonEscape(m_MatchCycleStore.GetLastLeave()),
            JsonEscape(lobbyOpen.Id), ToText(lobbyOpen.Target), ToText(lobbyOpen.State), JsonEscape(lobbyOpen.Message),
            ToJson(m_FilmQueueStore.GetStatus()), JsonEscape(status),
            ToJson(m_MatchConfigService.ListConfigs())) };

        this->WriteFile(m_BenchUIStore.GetFolder() / "state.json", text);
    }

    auto BenchUIService::WriteReport(const BenchRun& run, bool isDone) const -> void
    {
        std::string matches{};
        bool isOk{ run.Message.empty() };

        for (const BenchMatchReport& report : run.Reports)
        {
            std::string checks{};
            for (const BenchCheckResult& check : report.Checks)
            {
                if (!checks.empty()) checks += ',';
                checks += std::format("{{\"name\":\"{}\",\"ok\":{},\"detail\":\"{}\"}}", JsonEscape(check.Name), check.IsOk,
                    JsonEscape(check.Detail));
            }

            std::string files{};
            for (const auto& [name, file] : report.Files)
            {
                if (!files.empty()) files += ',';
                files += std::format("\"{}\":\"{}\"", JsonEscape(name), JsonEscape(file));
            }

            if (report.Result != "ok") isOk = false;
            if (!matches.empty()) matches += ',';
            matches += std::format("{{\"index\":{},\"name\":\"{}\",\"config\":\"{}\",\"result\":\"{}\",\"end\":\"{}\",\"ticks\":{},"
                "\"timing\":{{\"launch\":{:.1f},\"load\":{:.1f},\"run\":{:.1f}}},\"checks\":[{}],\"log\":{},\"files\":{{{}}}{}}}",
                report.Index, JsonEscape(report.Name), JsonEscape(report.Config), report.Result, JsonEscape(report.End), report.Ticks,
                report.LaunchSeconds, report.LoadSeconds, report.RunSeconds, checks, ToJson(report.Log), files,
                report.Perf.empty() ? std::string{} : ",\"perf\":" + report.Perf);
        }

        const std::string result{ isDone ? (isOk ? "ok" : "fail") : "running" };

        if (isDone)
        {
            m_BenchUIStore.SetLastResult(BenchLastResult{ .Scenario = run.Scenario->Name.empty() ? run.Scenario->Id : run.Scenario->Name,
                .IsOk = isOk, .Time = LocalClockText() });
        }
        const std::string text{ std::format("{{\"id\":\"{}\",\"scenario\":\"{}\",\"done\":{},\"result\":\"{}\",\"seconds\":{:.1f},"
            "\"message\":\"{}\",\"cancelled\":{},\"matches\":[{}]}}", JsonEscape(run.Scenario->Id), JsonEscape(run.Scenario->Name), isDone, result,
            SecondsSince(run.ScenarioStart), JsonEscape(run.Message), run.IsCancelled, matches) };

        this->WriteFile(m_BenchUIStore.GetFolder() / "report" / (run.Scenario->Id + ".json"), text);
    }

    auto BenchUIService::WriteFile(const path& file, const std::string& text) const -> void
    {
        path temporary{ file };
        temporary += ".tmp";

        {
            std::ofstream output{ temporary, std::ios::binary | std::ios::trunc };
            if (!output) return;
            output << text;
        }

        // Tools/game.py may be reading the file: a few tries before the write is given up.
        std::error_code error{};
        for (int attempt{ 0 }; attempt < k_RenameAttempts; ++attempt)
        {
            std::filesystem::rename(temporary, file, error);
            if (!error) return;
            std::this_thread::sleep_for(k_RenameRetryDelay);
        }

        m_Log.Message("[BenchUIService] WARNING: Failed to write {} ({}).", file.filename().string(), error.message());
    }
}
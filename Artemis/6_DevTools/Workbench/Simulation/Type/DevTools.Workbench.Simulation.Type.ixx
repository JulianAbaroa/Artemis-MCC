export module DevTools.Workbench.Simulation.Type;

import Engine.Match.Type;
import std;

namespace
{
    using Engine::Match::Type::k_MaxMatchConfigNameLength;
}

export namespace DevTools::Workbench::Simulation::Type
{
    // Characters of the name field of the match config section, with the final null.
    inline constexpr std::size_t k_RecordNameSize{ k_MaxMatchConfigNameLength + 1 };

    // Default template of "New from .mvar": a Forge World configuration whose map variant is replaced (Q106, DA0290).
    inline constexpr std::string_view k_DefaultTemplate{ "Map CTF 1v1 First" };

    // Where the creation of a configuration from a .mvar is.
    enum class CreateStatus : std::uint8_t
    {
        None,
        // The file is being decoded by the MCC thread.
        Pending,
        Created,
        Rejected,
    };

    // The last creation of a configuration from a .mvar the tab asked for (U11): what it was and how it ended.
    struct MapVariantCreate
    {
        CreateStatus Status{ CreateStatus::None };
        // The name of the configuration, and the reason of a rejection or the details of a creation.
        std::string Name{};
        std::string Message{};
        std::string Template{};
        std::uint64_t Ticket{ 0 };
        std::chrono::steady_clock::time_point Start{};
    };

    // Collapsible sections of the simulation tab, in the order they are drawn.
    enum class SimulationSection : std::uint8_t
    {
        Match = 0,
        Bots,
        TickDump,
        LocalPlayers,
        Development,

        Count
    };

    inline constexpr std::size_t k_SimulationSectionCount{ static_cast<std::size_t>(SimulationSection::Count) };

    // Titles of the section headers, in the order of SimulationSection.
    inline constexpr std::array<const char*, k_SimulationSectionCount> k_SimulationSectionTitles
    {
        "MATCH",
        "BOTS",
        "TICK DUMP",
        "LOCAL PLAYERS",
        "DEVELOPMENT",
    };

    // Keys of the sections in the preferences file, in the order of SimulationSection.
    inline constexpr std::array<std::string_view, k_SimulationSectionCount> k_SimulationSectionKeys
    {
        "Match",
        "Bots",
        "TickDump",
        "LocalPlayers",
        "Development",
    };

    // Input the simulation tab gives a local player (A9 M2 test).
    enum class LocalPlayerInput : std::uint8_t
    {
        // MCC reads the real devices.
        Device = 0,
        // Virtual input with nothing pressed.
        Idle,
        // Virtual keyboard and mouse: W held and the mouse turning right.
        TestKeyboardMouse,
        // Virtual gamepad: left stick forward and right stick turning right.
        TestGamepad,

        Count
    };

    inline constexpr std::size_t k_LocalPlayerInputCount{ static_cast<std::size_t>(LocalPlayerInput::Count) };

    // Combo labels, in the order of LocalPlayerInput.
    inline constexpr std::array<const char*, k_LocalPlayerInputCount> k_LocalPlayerInputLabels
    {
        "Device (MCC)",
        "Idle",
        "Test keyboard and mouse",
        "Test gamepad",
    };

    // Action the simulation tab writes for a local player or a bot every tick (A9 M4b and M5b, DA0109).
    enum class LocalPlayerAction : std::uint8_t
    {
        // The action the engine built from the input.
        Engine = 0,
        // Nothing pressed, no throttle, and the facing it had when picked.
        HoldStill,
        // Full throttle forward and the yaw turning one degree per tick.
        TestAction,
        // Hold still and keep pressing use. The interaction comes from the engine functions, for bots too (A9 M5d, DA0118).
        TestUse,
        // Hold still and hold use without releasing it (DA0121: the held bit appears at the hold threshold of the engine).
        HoldUse,

        Count
    };

    inline constexpr std::size_t k_LocalPlayerActionCount{ static_cast<std::size_t>(LocalPlayerAction::Count) };

    // Radio labels, in the order of LocalPlayerAction.
    inline constexpr std::array<const char*, k_LocalPlayerActionCount> k_LocalPlayerActionLabels
    {
        "Engine",
        "Hold still",
        "Test action",
        "Test use",
        "Hold use",
    };
}
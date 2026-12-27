export module DevTools.Viewer.Options.Type;

import std;

export namespace DevTools::Viewer::Options::Type
{
    // Section of the Viewer tab an option is drawn in (Director is the Director tab). The layers are drawn apart, one row each (Layer).
    enum class Group : std::uint8_t
    {
        Camera,
        Layers,
        Development,
        Director,

        Count
    };

    // Family of options that is switched together by a Level. The order must follow k_Layers.
    enum class Layer : std::uint8_t
    {
        Perception,
        Players,
        Objects,
        Fixtures,
        World,
        Health,
        Card,
        EngineInteraction,
        Recap,

        Count
    };

    // How much a layer shows: nothing, the set of checkboxes the user chose (Custom, saved), or everything. The value of Custom is 1, the one Minimal had.
    enum class Level : std::uint8_t
    {
        Off,
        Custom,
        Full
    };

    // On/off option. The order must follow k_Flags.
    enum class Flag : std::uint8_t
    {
        Labels,

        PlayerGamertag,
        PlayerTeamColor,
        PlayerDistance,
        PlayerVitality,
        PlayerWeaponEquipped,
        PlayerWeaponPrimary,
        PlayerWeaponSecondary,
        PlayerWeaponHeld,
        PlayerSelf,

        ObjectSelectedOnly,
        ObjectVehicles,
        ObjectBipeds,
        ObjectWeapons,
        ObjectEquipment,
        ObjectProjectiles,
        ObjectOther,
        ObjectTagName,
        ObjectRole,
        ObjectHandle,
        ObjectDistance,
        ObjectLinearVelocity,
        ObjectVelocityArrow,
        ObjectAngularVelocity,
        ObjectDamage,
        ObjectParent,

        VehicleSeatSummary,
        VehicleSeatMarkers,
        VehicleHijackerSlots,

        HealthBars,
        HealthSelectedOnly,
        HealthBarValue,
        HealthBarTags,
        HealthShieldSections,
        HealthIncludeCenter,
        HealthTintSpheres,
        AimSpheres,

        InteractionObject,
        InteractionMelee,
        InteractionAim,
        InteractionAimHitPoint,
        InteractionLink,
        InteractionAffordanceDetails,
        AffordanceAll,

        FixtureTeleportLabels,
        FixtureTeleportLinks,
        FixtureLiftLabels,
        FixtureLiftArrows,
        FixtureShieldLabels,
        FixtureShieldArrows,
        FixtureObjectives,
        FixtureSpawns,
        FixtureShieldTranslucent,

        LimitKillVolumes,
        LimitSafeVolumes,
        LimitSoftCeilings,

        OverlayWireframe,
        HideGameHud,
        HideFirstPerson,
        LocalStaysOut,
        WatchPov,
        FreeCameraStatic,
        PossessBot,
        DirectorAutoPlay,
        AgentStrip,
        RosterAgentsOnly,
        DrawOverlay,

        PlayerBodies,
        ObjectModels,
        ObjectLabels,
        FixtureZones,

        ViewNavigation,
        ViewProbes,
        ViewSight,
        ViewAimHit,
        ViewSeen,
        ViewUnknown,
        ViewObjectives,
        ViewSounds,
        ViewInteraction,
        ViewVitality,
        ViewVelocity,
        VitalitySelectedOnly,

        AgentRing,
        AgentGrenades,

        IconTestRow,

        RecapPlayers,
        RecapTrails,
        RecapCarrier,
        RecapFlags,
        RecapDeaths,
        RecapRoutes,
        RecapBoard,
        RecapTimeline,

        Count
    };

    // Numeric option with a range. The order must follow k_Scalars.
    enum class Scalar : std::uint8_t
    {
        LabelMaxDistance,
        LabelMaxCount,
        LabelTextScale,
        LabelBackgroundAlpha,

        ObjectArrowLength,

        HealthBarWidth,

        FixtureArrowLength,
        ShieldOpacity,

        LimitOpacity,

        SceneColorScale,
        DirectorDegreesPerSecond,
        LineWidth,
        ObsArrowLength,
        PolicyArrowLength,
        IconSize,
        VelocityArrowSeconds,
        AnnouncerVolume,

        RecapDim,
        RecapPlayerSize,
        RecapPlayersOpacity,
        RecapTrailSeconds,
        RecapTrailWidth,
        RecapTrailOpacity,
        RecapCarrierWidth,
        RecapCarrierOpacity,
        RecapFlagSize,
        TopDownFov,

        Count
    };

    // The block of the Perception layer that is shown at full strength while the others are dimmed, to explain one at a time. None dims nothing, ObsOnly dims
    // every block that is not part of the observation of the policy (k_ViewBlocks). Saved as its number by k_ViewFocusKey, so a value never changes: Objectives
    // is the number the block of the flags had. Vitality and Velocity (VW.26b) were added after ObsOnly so no saved number changes. The blocks follow the
    // order of the flags ViewNavigation..ViewVelocity, which is the order of k_ViewBlocks (ObsOnly is not a block).
    enum class ViewFocus : std::uint8_t
    {
        None,
        Navigation,
        Probes,
        Sight,
        AimHit,
        Seen,
        Unknown,
        Objectives,
        Sounds,
        Interaction,
        ObsOnly,
        Vitality,
        Velocity,

        Count
    };

    // How long the four arrows of the Objectives block are drawn (DA0409). Normalized: the flags as ObsArrowLength says and the stands always to the stand.
    // Policy: the four as long as the policy sees them, PolicyArrowLength * tanh(d / 15). Saved as its number by k_ObjectiveArrowsKey, so a value never changes.
    enum class ObjectiveArrows : std::uint8_t
    {
        Normalized,
        Policy,

        Count
    };

    // Key is the name saved in the preferences file (with the Viewer_ prefix), so it must not change.
    struct LayerInfo
    {
        Layer Id{};
        const char* Key{};
        const char* Label{};
        const char* Tooltip{};
        Level Default{ Level::Custom };
    };

    // Key is the name saved in the preferences file, so it must not change.
    // A flag with an Owner is not saved by its own key: it is derived from the level of its layer (IsFlagOn), and its value at the level Custom is
    // saved apart (Custom_<Key>, DefaultCustomOf). Default is the value it had before the layers, which the level Custom of every layer reproduces
    // by default. MinLevel is Custom when that default is on and Full when it is off.
    // IsInverted flags are on only at the level Custom (the selection-only flags: Full shows every object).
    // Owner is Layer::Count for a flag that belongs to no layer, which is saved by its own key.
    struct FlagInfo
    {
        Flag Id{};
        Group Group{};
        Layer Owner{ Layer::Count };
        Level MinLevel{ Level::Custom };
        const char* Key{};
        const char* Label{};
        const char* Tooltip{};
        bool Default{};
        bool IsInverted{};
    };

    // Key is the name saved in the preferences file, so it must not change.
    // Format is the printf format used to show the value.
    struct ScalarInfo
    {
        Scalar Id{};
        Group Group{};
        Layer Owner{ Layer::Count };   // the layer whose row shows it folded below, Layer::Count for none
        const char* Key{};
        const char* Label{};
        const char* Tooltip{};
        float Default{};
        float Min{};
        float Max{};
        const char* Format{};
        bool IsLogarithmic{};   // the slider is logarithmic and the value is saved with significant digits (a tiny value must not be saved as 0.000)
    };

    // Key of the focus of the View layer in the preferences file (after the prefix). A value out of range loads as ViewFocus::None.
    inline constexpr const char* k_ViewFocusKey{ "ViewFocus" };

    // Key of the length mode of the objective arrows in the preferences file (after the prefix). A value out of range loads as Normalized.
    inline constexpr const char* k_ObjectiveArrowsKey{ "ObjectiveArrows" };

    // One block of the Perception layer. Name is the key of its flag without the View prefix (and the name of the block in OBS_V2_VIEWER_BLOCKS of ctf.py).
    struct ViewBlock
    {
        ViewFocus Block{};
        const char* Name{};
        bool IsObs{};
    };

    // The one table that says which blocks of the Perception layer are part of the observation of the policy (v2): the panel marks them [obs] and the focus
    // ObsOnly dims the others (DA0405). One row per block, in the order of ViewFocus. A test compares it with OBS_V2_VIEWER_BLOCKS of ctf.py by parsing these
    // rows: keep the layout of a row, and change both together.
    inline constexpr std::size_t k_ViewBlockCount{ static_cast<std::size_t>(ViewFocus::Interaction) + 2 };

    inline constexpr std::array<ViewBlock, k_ViewBlockCount> k_ViewBlocks
    { {
        { ViewFocus::Navigation, "Navigation", true },
        { ViewFocus::Probes, "Probes", true },
        { ViewFocus::Sight, "Sight", false },
        { ViewFocus::AimHit, "AimHit", false },
        { ViewFocus::Seen, "Seen", false },
        { ViewFocus::Unknown, "Unknown", false },
        { ViewFocus::Objectives, "Objectives", true },
        { ViewFocus::Sounds, "Sounds", false },
        { ViewFocus::Interaction, "Interaction", true },
        { ViewFocus::Vitality, "Vitality", true },
        { ViewFocus::Velocity, "Velocity", true },
    } };

    inline constexpr std::size_t k_LayerCount{ static_cast<std::size_t>(Layer::Count) };
    inline constexpr std::size_t k_FlagCount{ static_cast<std::size_t>(Flag::Count) };
    inline constexpr std::size_t k_ScalarCount{ static_cast<std::size_t>(Scalar::Count) };

    inline constexpr std::array<LayerInfo, k_LayerCount> k_Layers
    { {
        { Layer::Perception, "LayerView", "Perception",
            "Everything the agent perceives, in blocks: its rays, probes, field of view, aim hit, the players it sees, the objectives (the arrows of its observation), sounds, interaction, and its shield, health and velocity. The blocks marked [obs] are part of the observation of the policy (v2), the others are only for the person watching." },
        { Layer::Players, "LayerPlayers", "Players",
            "Labels and markers of the players." },
        { Layer::Objects, "LayerObjects", "Objects",
            "Labels of the objects and the seats of the vehicles." },
        { Layer::Fixtures, "LayerFixtures", "Fixtures",
            "Teleporters, lifts, shields, objectives and spawn points." },
        { Layer::World, "LayerWorld", "World",
            "The collision wireframe and the volumes and surfaces that limit the map." },
        { Layer::Health, "LayerHealth", "Health",
            "Health bars over the damage sections." },
        { Layer::Card, "LayerCard", "Agent",
            "Marks of the agents that are not part of what the policy perceives: the ring on the floor around the selected player, and at Full the grenades each agent carries under its shield and health icons." },
        { Layer::EngineInteraction, "LayerEngineInteraction", "Engine interaction (local player)",
            "What the game engine offers the local player to interact with: the highlighted object, the melee and aim targets and the arrows to them. It is not what an agent perceives (that is the Agent interaction block of Perception).", Level::Off },
        { Layer::Recap, "LayerRecap", "Match recap",
            "The recap of a whole match over its film, from the file of the match: the players and their trails, the flags with the ways they were taken, the deaths, the scoreboard and the bar of the match. In 2D over the frame, so no roof hides a player, with whatever camera there is. Nothing is drawn until a match is loaded." },
    } };

    inline constexpr std::array<FlagInfo, k_FlagCount> k_Flags
    { {
        { Flag::Labels, Group::Layers, Layer::Count, Level::Custom, "Labels", "Show labels",
            "Master switch for every 3D label drawn over the map.", true },

        { Flag::PlayerGamertag, Group::Layers, Layer::Players, Level::Custom, "PlayerGamertag", "Gamertag",
            "Shows the gamertag above each player.", true },

        { Flag::PlayerTeamColor, Group::Layers, Layer::Players, Level::Custom, "PlayerTeamColor", "Team color",
            "Tints the player label with the team color.", true },

        { Flag::PlayerDistance, Group::Layers, Layer::Players, Level::Full, "PlayerDistance", "Distance to local player",
            "Shows the distance in world units from the local player to each player. Shows n/a while the local player is dead.", false },

        { Flag::PlayerVitality, Group::Layers, Layer::Players, Level::Full, "PlayerVitality", "Shield and health",
            "Shield (first shield section) and health (life section) of the player's biped, from 0 to 1.", false },

        { Flag::PlayerWeaponEquipped, Group::Layers, Layer::Players, Level::Custom, "PlayerWeaponEquipped", "Equipped weapon",
            "Tag of the weapon in the hands of the player's biped (loadout). None in a vehicle.", true },

        { Flag::PlayerWeaponPrimary, Group::Layers, Layer::Players, Level::Full, "PlayerWeaponPrimary", "Primary weapon",
            "Tag of the weapon in the primary slot of the loadout.", false },

        { Flag::PlayerWeaponSecondary, Group::Layers, Layer::Players, Level::Full, "PlayerWeaponSecondary", "Secondary weapon",
            "Tag of the weapon in the secondary slot of the loadout.", false },

        { Flag::PlayerWeaponHeld, Group::Layers, Layer::Players, Level::Full, "PlayerWeaponHeld", "Weapons carried by biped",
            "Tags of the weapon entities carried by the player's biped. Useful to compare against the loadout slots.", false },

        { Flag::PlayerSelf, Group::Layers, Layer::Players, Level::Full, "PlayerSelf", "Include local player",
            "Also labels the local player.", false },

        { Flag::ObjectSelectedOnly, Group::Layers, Layer::Objects, Level::Custom, "ObjectSelectedOnly", "Selected object only",
            "Only the selected object gets a label. Turn it off to label every enabled category.", true, true },

        { Flag::ObjectVehicles, Group::Layers, Layer::Objects, Level::Custom, "ObjectVehicles", "Category: vehicles",
            "Labels vehicles when not restricted to the selection.", true },

        { Flag::ObjectBipeds, Group::Layers, Layer::Objects, Level::Full, "ObjectBipeds", "Category: bipeds",
            "Labels bipeds when not restricted to the selection.", false },

        { Flag::ObjectWeapons, Group::Layers, Layer::Objects, Level::Full, "ObjectWeapons", "Category: weapon pickups",
            "Labels weapon and objective pickups on the ground.", false },

        { Flag::ObjectEquipment, Group::Layers, Layer::Objects, Level::Full, "ObjectEquipment", "Category: equipment pickups",
            "Labels armor abilities, grenades, ammo and powerups on the ground.", false },

        { Flag::ObjectProjectiles, Group::Layers, Layer::Objects, Level::Full, "ObjectProjectiles", "Category: projectiles",
            "Labels projectiles in flight.", false },

        { Flag::ObjectOther, Group::Layers, Layer::Objects, Level::Full, "ObjectOther", "Category: other",
            "Labels every remaining object role.", false },

        { Flag::ObjectTagName, Group::Layers, Layer::Objects, Level::Custom, "ObjectTagName", "Tag name",
            "Shows the short tag name of the object.", true },

        { Flag::ObjectRole, Group::Layers, Layer::Objects, Level::Full, "ObjectRole", "Function",
            "Shows the function, the subtype and the binding the classifier assigned.", false },

        { Flag::ObjectHandle, Group::Layers, Layer::Objects, Level::Full, "ObjectHandle", "Handle",
            "Shows the object handle in hexadecimal.", false },

        { Flag::ObjectDistance, Group::Layers, Layer::Objects, Level::Full, "ObjectDistance", "Distance to local player",
            "Shows the distance in world units from the local player. Shows n/a while the local player is dead.", false },

        { Flag::ObjectLinearVelocity, Group::Layers, Layer::Objects, Level::Custom, "ObjectLinearVelocity", "Linear velocity",
            "Shows the speed of the object in world units per second.", true },

        { Flag::ObjectVelocityArrow, Group::Layers, Layer::Objects, Level::Full, "ObjectVelocityArrow", "Velocity arrow",
            "Draws an arrow pointing where the object is moving, which can differ from where it faces. The arrow has a fixed length set by the slider.", false },

        { Flag::ObjectAngularVelocity, Group::Layers, Layer::Objects, Level::Full, "ObjectAngularVelocity", "Angular velocity",
            "Shows the magnitude of the angular velocity as stored by the engine.", false },

        { Flag::ObjectDamage, Group::Layers, Layer::Objects, Level::Full, "ObjectDamage", "Damage received",
            "Shows the accumulated damage value of the object.", false },

        { Flag::ObjectParent, Group::Layers, Layer::Objects, Level::Full, "ObjectParent", "Parent handle",
            "Shows the handle of the parent object, when there is one.", false },

        { Flag::VehicleSeatSummary, Group::Layers, Layer::Objects, Level::Custom, "VehicleSeatSummary", "Seat summary on vehicle label",
            "Adds one row per seat to the vehicle label with its state and occupant.", true },

        { Flag::VehicleSeatMarkers, Group::Layers, Layer::Objects, Level::Full, "VehicleSeatMarkers", "Seat markers",
            "Draws a label at the world position of each seat with state and distance to the local player.", false },

        { Flag::VehicleHijackerSlots, Group::Layers, Layer::Objects, Level::Full, "VehicleHijackerSlots", "Include hijacker slots",
            "Also lists the hijacker slots of each vehicle.", false },

        { Flag::HealthBars, Group::Layers, Layer::Health, Level::Custom, "HealthBars", "Section health bars",
            "Draws a bar over each damage section sphere showing its remaining vitality.", true },

        { Flag::HealthSelectedOnly, Group::Layers, Layer::Health, Level::Custom, "HealthSelectedOnly", "Selected object only",
            "Only the selected object gets health bars. Turn it off to draw bars for every object with health.", true, true },

        { Flag::HealthBarValue, Group::Layers, Layer::Health, Level::Full, "HealthBarValue", "Show value",
            "Writes the numeric vitality inside each bar.", false },

        { Flag::HealthBarTags, Group::Layers, Layer::Health, Level::Custom, "HealthBarTags", "Show section tags",
            "Marks sections: K kills the object, H headshot, D destroys it, S shield.", true },

        { Flag::HealthShieldSections, Group::Layers, Layer::Health, Level::Custom, "HealthShieldSections", "Include shield sections",
            "Also draws bars for shield sections.", true },

        { Flag::HealthIncludeCenter, Group::Layers, Layer::Health, Level::Full, "HealthIncludeCenter", "Include object-center anchors",
            "Also draws bars for sections that only have an imprecise object-center anchor.", false },

        { Flag::HealthTintSpheres, Group::Layers, Layer::Health, Level::Custom, "HealthTintSpheres", "Tint aim spheres by vitality",
            "Colors each aim sphere from red to green according to its vitality, instead of its anchor source.", true },

        { Flag::AimSpheres, Group::Layers, Layer::Players, Level::Custom, "AimSpheres", "Aim spheres",
            "Draws a sphere at each damage section of the objects.", true },

        { Flag::InteractionObject, Group::Layers, Layer::EngineInteraction, Level::Custom, "InteractionObject", "Engine: highlighted object (local player)",
            "Marks the object the game engine currently offers to interact with, with the interaction kind and detail.", true },

        { Flag::InteractionMelee, Group::Layers, Layer::EngineInteraction, Level::Custom, "InteractionMelee", "Engine: melee target (local player)",
            "Marks the target the engine reports as available for melee.", true },

        { Flag::InteractionAim, Group::Layers, Layer::EngineInteraction, Level::Custom, "InteractionAim", "Engine: aim target (local player)",
            "Marks the object the local player is aiming at, with the target slot and model part.", true },

        { Flag::InteractionAimHitPoint, Group::Layers, Layer::EngineInteraction, Level::Custom, "InteractionAimHitPoint", "Engine: aim hit point (local player)",
            "Marks where the local player's camera ray lands, with its distance.", true },

        { Flag::InteractionLink, Group::Layers, Layer::EngineInteraction, Level::Custom, "InteractionLink", "Engine: arrow to target (local player)",
            "Draws an arrow from the local player to each marked interaction target.", true },

        { Flag::InteractionAffordanceDetails, Group::Layers, Layer::EngineInteraction, Level::Custom, "InteractionAffordanceDetails", "Engine: affordance details on target (local player)",
            "Adds the behaviors and activation of the affordance matching the engine-highlighted object.", true },

        { Flag::AffordanceAll, Group::Layers, Layer::EngineInteraction, Level::Full, "AffordanceAll", "Engine: label every affordance (local player)",
            "Labels every object the local player can currently interact with, with role, behaviors, activation and distance.", false },

        { Flag::FixtureTeleportLabels, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureTeleportLabels", "Teleport labels",
            "Labels each teleporter with its kind (sender, receiver, two-way), channel, zone and what it lets through.", true },

        { Flag::FixtureTeleportLinks, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureTeleportLinks", "Teleport links",
            "Draws dashed arrows from each teleporter to its destinations.", true },

        { Flag::FixtureLiftLabels, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureLiftLabels", "Lift labels",
            "Labels each lift with its kind (vertical, curved, redirected) and tag.", true },

        { Flag::FixtureLiftArrows, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureLiftArrows", "Lift direction arrows",
            "Draws an arrow along the direction of the last stage of each lift.", true },

        { Flag::FixtureShieldLabels, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureShieldLabels", "Shield labels",
            "Labels each barrier with its kind (one-way, two-way, blocker, drop shield, portable) and tag.", true },

        { Flag::FixtureShieldArrows, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureShieldArrows", "Shield direction arrows",
            "Draws an arrow along the pass direction of one-way barriers.", true },

        { Flag::FixtureObjectives, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureObjectives", "Objectives",
            "Labels objectives (flags, bombs) and objective spawn zones with team and carrier.", true },

        { Flag::FixtureSpawns, Group::Layers, Layer::Fixtures, Level::Full, "FixtureSpawns", "Spawn points",
            "Labels player spawn points with kind and team.", false },

        { Flag::FixtureShieldTranslucent, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureShieldTranslucent", "Translucent shields",
            "Draws shield doors, walls and drop shields translucent so the geometry behind them stays visible.", true },

        { Flag::LimitKillVolumes, Group::Layers, Layer::World, Level::Custom, "LimitKillVolumes", "Kill volumes",
            "Draws the trigger volumes that the scenario uses as kill triggers, translucent with an outline. Red kills at once and orange kills after a countdown.", true },

        { Flag::LimitSafeVolumes, Group::Layers, Layer::World, Level::Custom, "LimitSafeVolumes", "Safe zone volumes",
            "Draws the trigger volumes that the scenario uses as safe zone triggers.", true },

        { Flag::LimitSoftCeilings, Group::Layers, Layer::World, Level::Custom, "LimitSoftCeilings", "Soft ceilings",
            "Draws the soft ceiling surfaces of the structure design: blue pushes back, yellow kills softly and purple makes slip. Translucent, without outline.", true },

        { Flag::OverlayWireframe, Group::Layers, Layer::World, Level::Custom, "OverlayWireframe", "Overlay: collision wireframe",
            "Also draws the map collision as a visible wireframe over the game frame, to check that it lines up with the walls of the game frame.", true },

        { Flag::HideGameHud, Group::Camera, Layer::Count, Level::Full, "HideGameHud", "Hide game HUD",
            "Skips the game's HUD passes. For clean captures.", false },

        { Flag::HideFirstPerson, Group::Camera, Layer::Count, Level::Full, "HideFirstPerson", "Hide first person",
            "Skips the game's first person arms and weapon. With the free camera they are always hidden and the game draws the player's body.", false },

        { Flag::LocalStaysOut, Group::Camera, Layer::Count, Level::Full, "LocalStaysOut", "Local player stays out (never spawns)",
            "The local player never gets a body: he waits as a dead spectator, so he takes no spawn and leaves no shadow, and the Viewer and the director work as usual. Holds from his next spawn: it does not kill a live player. Multiplayer only: in the campaign or firefight he spawns as usual.", false },

        { Flag::WatchPov, Group::Camera, Layer::Count, Level::Full, "WatchPov", "Watch POV",
            "The game shows the selected player in first person, with its HUD (engine player mapping, DA0340).", false },

        { Flag::FreeCameraStatic, Group::Camera, Layer::Count, Level::Full, "FreeCameraStatic", "Free camera static",
            "The Free camera stays still where it is, instead of flying with the input of the game (the debug camera of the engine, DA0399).", false },

        { Flag::PossessBot, Group::Camera, Layer::Count, Level::Full, "PossessBot", "Auto-possess bot",
            "With the Game camera, the Artemis bot you select plays with your mouse and keyboard (your settings). Your own player stands still. TAB to the Free camera, selecting a human or turning this off gives the bot back. Pair it with Watch POV to see through the bot.", false },

        { Flag::DirectorAutoPlay, Group::Director, Layer::Count, Level::Full, "DirectorAutoPlay", "Auto-play on match start",
            "When a match starts the Viewer becomes active and the director plays the active sequence from the first frame it can, before the game shows the camera of the local player.", false },

        { Flag::AgentStrip, Group::Camera, Layer::Count, Level::Full, "AgentStrip", "Agent strip",
            "Draws the strip with the previous, current and next player at the top of the frame. Off: nothing is drawn, for clean frames.", true },

        { Flag::RosterAgentsOnly, Group::Camera, Layer::Count, Level::Full, "RosterAgentsOnly", "Roster: agents only",
            "The roster that the strip, the right and left arrows and the director's POV pick walk keeps only the Artemis bots. A selected human is then not in the roster.", false },

        { Flag::DrawOverlay, Group::Camera, Layer::Count, Level::Full, "DrawOverlay", "Draw overlay",
            "Master switch of everything the Viewer draws over the game: off, no 3D pass and no 3D label is drawn, no layer (the perception included) and no GPU state is touched. On: each layer draws at its own level. The camera, the director and the selection keep working. The card, the strip and the F3 HUD have their own switches.", true },

        { Flag::PlayerBodies, Group::Layers, Layer::Players, Level::Custom, "PlayerBodies", "Player bodies",
            "Collision meshes of the bodies of the players (the selected one in the selection color).", true },

        { Flag::ObjectModels, Group::Layers, Layer::Objects, Level::Custom, "ObjectModels", "Object models",
            "Collision meshes of the live objects of the object table (vehicles, weapons, equipment, projectiles and the rest, not the bodies of the players).", true },

        { Flag::ObjectLabels, Group::Layers, Layer::Objects, Level::Custom, "ObjectLabels", "Object labels",
            "Labels of the live objects, with the seat markers of the vehicles. Show labels is still the master of every label.", true },

        { Flag::FixtureZones, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureZones", "Zones",
            "Translucent solids of the zones of the teleporters and of the objective spawns.", true },

        { Flag::ViewNavigation, Group::Layers, Layer::Perception, Level::Custom, "ViewNavigation", "Navigation rays",
            "The 14 rays of the body of the watched player (8 horizontal, 4 diagonal down, one down and one up), from its eye or the center of its biped.", true },

        { Flag::ViewProbes, Group::Layers, Layer::Perception, Level::Custom, "ViewProbes", "Jump and crouch probes",
            "The two probes forward at the height of a jump and of a crouch.", true },

        { Flag::ViewSight, Group::Layers, Layer::Perception, Level::Custom, "ViewSight", "Field of view",
            "The cone of sight of the watched player (none in Full mode, which sees every living player without one).", true },

        { Flag::ViewAimHit, Group::Layers, Layer::Perception, Level::Custom, "ViewAimHit", "Agent aim hit",
            "The ray along the aim of the watched player and where it lands, as the View of that agent has it (not the engine highlight of the local player).", true },

        { Flag::ViewSeen, Group::Layers, Layer::Perception, Level::Custom, "ViewSeen", "Seen players",
            "A line and a marker for each player the watched player sees, in the color of its relation (enemy, ally, none).", true },

        { Flag::ViewUnknown, Group::Layers, Layer::Perception, Level::Custom, "ViewUnknown", "Unknown players",
            "In grey, the players the View does not contain.", true },

        { Flag::ViewObjectives, Group::Layers, Layer::Perception, Level::Custom, "ViewObjectives", "Objectives",
            "The four arrows of the observation of each Artemis agent: to the enemy flag, the own stand, the own flag and the enemy stand, in the color of the team. The Full level adds the distance of each arrow near its tip.", true },

        { Flag::ViewSounds, Group::Layers, Layer::Perception, Level::Custom, "ViewSounds", "Sounds",
            "An arrow toward each sound the watched player hears.", true },

        { Flag::ViewInteraction, Group::Layers, Layer::Perception, Level::Custom, "ViewInteraction", "Agent interaction",
            "What the engine would have each Artemis agent use (the interaction of its View): a line to the target and the kind.", true },

        { Flag::ViewVitality, Group::Layers, Layer::Perception, Level::Custom, "ViewVitality", "Shield and health",
            "Two icons over the head of every agent, the shield (the color of the AI) and the health (green), filled from the bottom by what it has left. They face the camera and have a fixed size on screen (Icon size).", true },

        { Flag::ViewVelocity, Group::Layers, Layer::Perception, Level::Custom, "ViewVelocity", "Velocity",
            "An arrow on the floor from the feet of the agent along its horizontal velocity, as long as where it will be in Velocity arrow (s) seconds. Nothing while it moves slower than 0.1 wu/s.", true },

        { Flag::VitalitySelectedOnly, Group::Layers, Layer::Perception, Level::Full, "VitalitySelectedOnly", "Shield and health: selected only",
            "Draws the shield and health icons only over the selected agent, not over all of them.", false, true },

        { Flag::AgentRing, Group::Layers, Layer::Card, Level::Custom, "AgentRing", "Selected ring",
            "A ring on the floor around the feet of the selected player. Not for the player the POV watches.", true },

        { Flag::AgentGrenades, Group::Layers, Layer::Card, Level::Full, "AgentGrenades", "Grenades",
            "Under the shield and health icons, one small diamond per grenade the agent carries: a row of frags (bone) and a row of plasmas (muted). It follows the same agents as those icons.", false },

        { Flag::IconTestRow, Group::Development, Layer::Count, Level::Full, "IconTestRow", "Icon test row",
            "Draws every icon of the Viewer in a row 3 world units in front of the camera, at the Icon size, with the shield and the health cycling from empty to full. It needs no agent, no Views and no Perception level, only the master Draw overlay. To check that the icon pass draws.", false },

        { Flag::RecapPlayers, Group::Layers, Layer::Recap, Level::Custom, "RecapPlayers", "Players",
            "An arrow in the color of the team on each living player, that points where it looks. Who is in a vehicle is not drawn: the vehicle has one icon, whoever is in it.", true },

        { Flag::RecapTrails, Group::Layers, Layer::Recap, Level::Custom, "RecapTrails", "Trails",
            "A thin line behind each player that fades with time. It is cut at a teleport, a death and a respawn.", true },

        { Flag::RecapCarrier, Group::Layers, Layer::Recap, Level::Custom, "RecapCarrier", "Flag carrier",
            "The player with a flag is bigger and has a thicker trail. Off, it is one more player.", true },

        { Flag::RecapFlags, Group::Layers, Layer::Recap, Level::Custom, "RecapFlags", "Flags",
            "Each flag in a hexagon in the color of its team. Away from its stand it is bigger and stands over its place.", true },

        { Flag::RecapDeaths, Group::Layers, Layer::Recap, Level::Custom, "RecapDeaths", "Deaths",
            "A thin cross where somebody dies, that shrinks in less than a second of video, and a small dot that stays, in the color of who died.", true },

        { Flag::RecapRoutes, Group::Layers, Layer::Recap, Level::Custom, "RecapRoutes", "Routes of the flag",
            "The way of each run with a flag once it is over, in the color of who ran: a faint line, or a dashed one that shines at first when it ended in a capture.", true },

        { Flag::RecapBoard, Group::Layers, Layer::Recap, Level::Custom, "RecapBoard", "Scoreboard",
            "At the top: the score, the kills and the deaths of each team, the clock of the match and how fast it goes. Kills of a team mate do not count, nor those of who is away from the keyboard.", true },

        { Flag::RecapTimeline, Group::Layers, Layer::Recap, Level::Custom, "RecapTimeline", "Bar of the match",
            "At the bottom: how much of the match has gone, with a dot at each of its best plays, and the name of the one that goes on.", true },
    } };

    inline constexpr std::array<ScalarInfo, k_ScalarCount> k_Scalars
    { {
        { Scalar::LabelMaxDistance, Group::Layers, Layer::Count, "LabelMaxDistance", "Max label distance",
            "Labels farther than this from the camera are hidden.", 150.0f, 5.0f, 1000.0f, "%.0f" },

        { Scalar::LabelMaxCount, Group::Layers, Layer::Count, "LabelMaxCount", "Max labels",
            "Upper bound of labels drawn per frame, nearest first.", 64.0f, 4.0f, 256.0f, "%.0f" },

        { Scalar::LabelTextScale, Group::Layers, Layer::Count, "LabelTextScale", "Text scale",
            "Multiplier applied to the label text size.", 1.0f, 0.5f, 2.0f, "%.2f" },

        { Scalar::LabelBackgroundAlpha, Group::Layers, Layer::Count, "LabelBackgroundAlpha", "Background opacity",
            "Opacity of the panel behind each label.", 0.45f, 0.0f, 1.0f, "%.2f" },

        { Scalar::ObjectArrowLength, Group::Layers, Layer::Objects, "ObjectArrowLength", "Velocity arrow length (wu)",
            "Length of the velocity arrow in world units. The arrow only shows the direction.", 1.5f, 0.25f, 10.0f, "%.2f" },

        { Scalar::HealthBarWidth, Group::Layers, Layer::Health, "HealthBarWidth", "Bar width (px)",
            "Width of each section health bar before text scaling.", 46.0f, 20.0f, 120.0f, "%.0f" },

        { Scalar::FixtureArrowLength, Group::Layers, Layer::Fixtures, "FixtureArrowLength", "Fixture arrow length (wu)",
            "Length of lift and shield direction arrows in world units.", 3.0f, 0.5f, 15.0f, "%.1f" },

        { Scalar::ShieldOpacity, Group::Layers, Layer::Fixtures, "ShieldOpacity", "Shield opacity",
            "Opacity of translucent shields. Lower values are more see-through.", 0.30f, 0.05f, 1.0f, "%.2f" },

        { Scalar::LimitOpacity, Group::Layers, Layer::World, "LimitOpacity", "Volume opacity",
            "Opacity of the kill and safe zone volumes and the soft ceilings. Lower values are more see-through.", 0.20f, 0.02f, 1.0f, "%.2f" },

        { Scalar::SceneColorScale, Group::Development, Layer::Count, "SceneColorScale", "Scene color scale",
            "Multiplies the overlay colors, from 2^-12 to 2^4 (logarithmic). The default 2^-5 matches the HDR target of the game (DA0335). Double click to go back to the default.", 0.03125f, 0.000244140625f, 16.0f, "%.4g", true },

        { Scalar::DirectorDegreesPerSecond, Group::Director, Layer::Count, "DirectorDegreesPerSecond", "Orbit speed (deg/s)",
            "Turn speed of the orbit shots added from now on. 6 is one turn per minute, negative turns the other way.", 6.0f, -60.0f, 60.0f, "%.1f" },

        { Scalar::LineWidth, Group::Layers, Layer::Count, "LineWidth", "Line width",
            "Width in pixels of every line the Viewer draws (arrows, rays, View, fixtures, limits, aim spheres), at 1080 of height. It scales with the height of the frame, so a video at another resolution looks the same.", 3.0f, 1.0f, 10.0f, "%.0f" },

        { Scalar::ObsArrowLength, Group::Layers, Layer::Perception, "ObsArrowLength", "Obs arrow length",
            "Length in world units of the flag arrows in the Normalized mode of Objective arrows. 0 draws each flag arrow to its flag. Over 0 it is that long along the direction of the flag (shorter if it is nearer). The stand lines always reach their stand. The Full label shows the real distance at the tip of the drawn arrow.", 0.0f, 0.0f, 20.0f, "%.1f" },

        { Scalar::PolicyArrowLength, Group::Layers, Layer::Perception, "PolicyArrowLength", "Policy arrow length",
            "Length in world units of an objective arrow that reaches the saturation of what the policy receives (a target far away). In the Policy mode of Objective arrows an arrow is this long times tanh(d / 15), d being its distance to the target in world units.", 30.0f, 5.0f, 60.0f, "%.0f" },

        { Scalar::IconSize, Group::Layers, Layer::Perception, "IconSize", "Icon size (px)",
            "Side in pixels, at 1080 of frame height, of every icon the Viewer draws over the game (the kind of an interaction). It scales with the height of the frame.", 48.0f, 10.0f, 64.0f, "%.0f" },

        { Scalar::VelocityArrowSeconds, Group::Layers, Layer::Perception, "VelocityArrowSeconds", "Velocity arrow (s)",
            "The velocity arrow of an agent is as long as the distance it covers in this many seconds at its horizontal speed: its tip is where it will be.", 0.5f, 0.1f, 2.0f, "%.2f" },

        { Scalar::AnnouncerVolume, Group::Camera, Layer::Count, "AnnouncerVolume", "Announcer volume",
            "Volume of the announcer of the match (\"Flag stolen\", \"Capture the flag\", the start of the round), from 0 to 100. It does not change the other effects. At 100 the game is left untouched.", 100.0f, 0.0f, 100.0f, "%.0f%%" },

        { Scalar::RecapDim, Group::Layers, Layer::Recap, "RecapDim", "Background dimming",
            "How much the picture of the game goes to a dark grey under the recap. 0 leaves it as it is.", 0.5f, 0.0f, 0.9f, "%.2f" },

        { Scalar::RecapPlayerSize, Group::Layers, Layer::Recap, "RecapPlayerSize", "Player size (px)",
            "Length of the arrow of a player, in pixels at 1080 of frame height. It does not depend on how far the camera is. The one of the flag carrier is a quarter bigger.", 22.0f, 6.0f, 88.0f, "%.0f" },

        { Scalar::RecapPlayersOpacity, Group::Layers, Layer::Recap, "RecapPlayersOpacity", "Player opacity",
            "Opacity of the players and the vehicles.", 1.0f, 0.0f, 1.0f, "%.2f" },

        { Scalar::RecapTrailSeconds, Group::Layers, Layer::Recap, "RecapTrailLeastSeconds", "Least trail length (s)",
            "How many seconds of the match a trail goes back at least, the one of the flag carrier too. When the match plays faster they are longer, up to 14 seconds, so they look the same. 0 draws none.", 2.5f, 0.0f, 120.0f, "%.1f" },

        { Scalar::RecapTrailWidth, Group::Layers, Layer::Recap, "RecapTrailThickness", "Trail width (px)",
            "Width of the trail of a player where it is newest, in pixels at 1080 of frame height. It gets thinner to its end.", 6.0f, 0.5f, 16.0f, "%.1f" },

        { Scalar::RecapTrailOpacity, Group::Layers, Layer::Recap, "RecapTrailStrength", "Trail opacity",
            "Opacity of the trails of the players. They fade to their end by themselves.", 0.85f, 0.0f, 1.0f, "%.2f" },

        { Scalar::RecapCarrierWidth, Group::Layers, Layer::Recap, "RecapCarrierThickness", "Carrier trail width (px)",
            "Width of the trail of the flag carrier where it is newest, in pixels at 1080 of frame height.", 11.0f, 0.5f, 32.0f, "%.1f" },

        { Scalar::RecapCarrierOpacity, Group::Layers, Layer::Recap, "RecapCarrierOpacity", "Carrier opacity",
            "Opacity of the flag carrier and of its trail.", 1.0f, 0.0f, 1.0f, "%.2f" },

        { Scalar::RecapFlagSize, Group::Layers, Layer::Recap, "RecapFlagSize", "Flag size (px)",
            "Height of the hexagon of a flag, in pixels at 1080 of frame height. At its stand it is a little smaller, and away from it a little bigger.", 34.0f, 10.0f, 120.0f, "%.0f" },

        { Scalar::TopDownFov, Group::Director, Layer::Count, "TopDownFieldOfView", "Top-down field of view (deg)",
            "Vertical field of view of the shot Add top-down makes. The camera does not move: a wider one shows more ground and smaller. With 48 every place where somebody was in the films tried is in the picture.", 48.0f, 30.0f, 90.0f, "%.0f" },
    } };

    // return: Whether the flag is on when its layer is at the given level: Off none, Full all (the inverted flags off), Custom the value the user chose
    // (customValue). A flag without a layer is not derived from a level: false.
    constexpr auto IsFlagOn(const FlagInfo& info, Level level, bool customValue) -> bool
    {
        if (info.Owner == Layer::Count) return false;
        if (level == Level::Off) return false;
        if (level == Level::Full) return !info.IsInverted;
        return customValue;
    }

    // return: The position of a block in k_ViewBlocks (the order of the flags ViewNavigation..ViewVelocity), or k_ViewBlockCount when the value is not a block
    // (None, ObsOnly). Vitality and Velocity come after ObsOnly in the enum but right after Interaction in the table.
    constexpr auto ViewBlockIndexOf(ViewFocus focus) -> std::size_t
    {
        if (focus >= ViewFocus::Navigation && focus <= ViewFocus::Interaction) return static_cast<std::size_t>(focus) - 1;
        if (focus == ViewFocus::Vitality) return static_cast<std::size_t>(ViewFocus::Interaction);
        if (focus == ViewFocus::Velocity) return static_cast<std::size_t>(ViewFocus::Interaction) + 1;

        return k_ViewBlockCount;
    }

    // return: The flag that draws the block a focus names, or Flag::Count for a value that is not a block (None, ObsOnly).
    constexpr auto FlagOfViewFocus(ViewFocus focus) -> Flag
    {
        const std::size_t index{ ViewBlockIndexOf(focus) };
        if (index >= k_ViewBlockCount) return Flag::Count;

        return static_cast<Flag>(static_cast<std::size_t>(Flag::ViewNavigation) + index);
    }

    // return: The block a flag draws, or ViewFocus::None when the flag is not the checkbox of a block of the Perception layer.
    constexpr auto ViewBlockOfFlag(Flag flag) -> ViewFocus
    {
        if (flag < Flag::ViewNavigation || flag > Flag::ViewVelocity) return ViewFocus::None;

        return k_ViewBlocks[static_cast<std::size_t>(flag) - static_cast<std::size_t>(Flag::ViewNavigation)].Block;
    }

    // return: Whether the block is part of the observation of the policy (v2), from k_ViewBlocks. False for None and ObsOnly, which are not blocks.
    constexpr auto IsViewBlockInObs(ViewFocus block) -> bool
    {
        const std::size_t index{ ViewBlockIndexOf(block) };
        if (index >= k_ViewBlockCount) return false;

        return k_ViewBlocks[index].IsObs;
    }

    // return: The opacity factor of a block of the Perception layer under a focus: 1 when nothing is in focus or the block is the one in focus, else dimmed.
    // ObsOnly keeps at 1 the blocks of the observation of the policy and dims the rest.
    constexpr auto ViewBlockFactorOf(ViewFocus focus, ViewFocus block, float dimmed) -> float
    {
        if (focus == ViewFocus::ObsOnly) return IsViewBlockInObs(block) ? 1.0f : dimmed;

        return focus == ViewFocus::None || focus == block ? 1.0f : dimmed;
    }

    // return: The value of the flag at the level Custom before the user chooses: what the old base level showed (the inverted flags are on).
    constexpr auto DefaultCustomOf(const FlagInfo& info) -> bool
    {
        return info.MinLevel == Level::Custom;
    }

    // return: True if every table has its entries in the order of its enum, so the enum values can index them.
    consteval auto AreTablesOrdered() -> bool
    {
        for (std::size_t i = 0; i < k_FlagCount; ++i)
        {
            if (static_cast<std::size_t>(k_Flags[i].Id) != i) return false;
        }

        for (std::size_t i = 0; i < k_ScalarCount; ++i)
        {
            if (static_cast<std::size_t>(k_Scalars[i].Id) != i) return false;
        }

        for (std::size_t i = 0; i < k_LayerCount; ++i)
        {
            if (static_cast<std::size_t>(k_Layers[i].Id) != i) return false;
        }

        for (std::size_t i = 0; i < k_ViewBlockCount; ++i)
        {
            if (ViewBlockIndexOf(k_ViewBlocks[i].Block) != i) return false;
        }

        return true;
    }

    // Which 3D passes of the scene point run in a frame, and what they need.
    struct ScenePasses
    {
        // The master switch is on: the passes and the labels run, each one by the level of its layer. Off, nothing is drawn and no GPU state is touched.
        bool DrawScene{};

        // The game must keep the depth copies of the first person mask, so the arms and the weapon stay over what is drawn.
        bool NeedMask{};
    };

    // return: The passes of a frame from the master switch (DA0387). Off, nothing runs: no pass, no label, no GPU state touched, no mask. On, everything runs
    // by its layer. The depth of the map is always drawn then (invisible without the wireframe), so the walls hide the arrows even with the World layer Off.
    constexpr auto DecideScenePasses(bool isMasterOn) -> ScenePasses
    {
        return ScenePasses{ .DrawScene = isMasterOn, .NeedMask = isMasterOn };
    }

    // How DynamicPass treats the collision mesh of an object (DA0387).
    enum class CollidableDraw : std::uint8_t
    {
        None,
        DepthOnly,
        Visible
    };

    // return: How DynamicPass draws the collision mesh of an object. A shield of the Fixtures layer (translucent) is Visible whatever the other flags say. Else
    // the body of a player follows the Players layer (Player bodies) and every other object the Objects layer (Object models): Visible when its flag is on.
    // One that is not shown still hides the lines behind it, like the invisible depth of the map, when some layer draws lines (isLineLayerOn): DepthOnly. Else None.
    // note: An object the game hides (the unit seen in first person) never gets here: the pass drops it before, so it does not hide anything either.
    constexpr auto DecideCollidableDraw(bool isShield, bool isPlayerBody, bool showObjects, bool showBodies, bool isLineLayerOn) -> CollidableDraw
    {
        if (isShield) return CollidableDraw::Visible;
        if (isPlayerBody ? showBodies : showObjects) return CollidableDraw::Visible;

        return isLineLayerOn ? CollidableDraw::DepthOnly : CollidableDraw::None;
    }

    // return: Whether some layer that draws lines or 3D overlay is not Off: the Perception (rays, cone, objective arrows), the engine interaction, the
    // fixtures, the world limits and the players (aim spheres). They are the ones the depth of the live objects must occlude.
    constexpr auto IsAnyLineLayerOn(Level perception, Level engineInteraction, Level fixtures, Level world, Level players) -> bool
    {
        return perception != Level::Off || engineInteraction != Level::Off || fixtures != Level::Off || world != Level::Off || players != Level::Off;
    }

    // return: Whether the Viewer asks the AI thread for the Views of every player (VW.17a, DA0385): it is active, nothing is in focus (no selected player) and
    // the Perception layer is not Off, so it draws every agent.
    constexpr auto DecideAllViewsWanted(bool isViewerActive, bool hasFocus, Level perceptionLevel) -> bool
    {
        return isViewerActive && !hasFocus && perceptionLevel != Level::Off;
    }

    // return: True if, with every layer at its default level (Custom, Off for the engine interaction), each flag of a layer gives the value it had before the layers.
    consteval auto DoLayersKeepTheOldDefaults() -> bool
    {
        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner == Layer::Count) continue;
            if (info.MinLevel == Level::Off) return false;
            if (IsFlagOn(info, Level::Custom, DefaultCustomOf(info)) != info.Default) return false;
        }

        // note: Only the engine interaction layer may start off (DA0410): it is the old interaction of the local player, which an agent view does not need.
        for (const LayerInfo& info : k_Layers)
        {
            if (info.Default != Level::Custom && !(info.Id == Layer::EngineInteraction && info.Default == Level::Off)) return false;
        }

        return true;
    }

    static_assert(AreTablesOrdered(), "Viewer option tables must follow enum order.");
    static_assert(DoLayersKeepTheOldDefaults(), "Every layer at Custom must give the defaults the flags had before the layers.");
}
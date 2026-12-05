export module DevTools.Viewer.Options.Type;

import std;

export namespace DevTools::Viewer::Options::Type
{
    // Section of the Viewer tab an option is drawn in. The layers are drawn apart, one row each (Layer).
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
        View,
        Players,
        Objects,
        Fixtures,
        World,
        Health,
        Card,
        Obs,

        Count
    };

    // How much a layer shows: nothing, the set of checkboxes the user chose (Custom, saved), or everything. The value of Custom is 1, the one Minimal had.
    enum class Level : std::uint8_t
    {
        Off,
        Custom,
        Full
    };

    // Where the checkboxes of a layer are drawn inside its header: the main ones, then the ones that tune what the engine offers (a subtitle apart).
    enum class Section : std::uint8_t
    {
        Main,
        Engine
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
        ViewFlags,
        ViewSounds,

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
        AnnouncerVolume,

        Count
    };

    // The block of the View layer that is shown at full strength while the others are dimmed, to explain one at a time. None dims nothing. Saved as its number
    // by k_ViewFocusKey. Blocks follow the order of the flags ViewNavigation..ViewSounds.
    enum class ViewFocus : std::uint8_t
    {
        None,
        Navigation,
        Probes,
        Sight,
        AimHit,
        Seen,
        Unknown,
        Flags,
        Sounds,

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
        Section Section{};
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

    inline constexpr std::size_t k_LayerCount{ static_cast<std::size_t>(Layer::Count) };
    inline constexpr std::size_t k_FlagCount{ static_cast<std::size_t>(Flag::Count) };
    inline constexpr std::size_t k_ScalarCount{ static_cast<std::size_t>(Scalar::Count) };

    inline constexpr std::array<LayerInfo, k_LayerCount> k_Layers
    { {
        { Layer::View, "LayerView", "View",
            "What the watched player knows and what the engine offers to interact with." },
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
        { Layer::Card, "LayerCard", "Agent card",
            "Card of the selected player at the bottom left of the frame, with no flags of its own.\nCustom: name, health and shield bars, weapon in the hands.\nFull adds: other weapon, grenades, armor ability and energy, powerup, flag, zoom." },
        { Layer::Obs, "LayerObs", "Agent observation",
            "The two arrows that the policy of each Artemis agent receives in its observation, over the game, with no flags of its own.\nCustom: from its feet to the enemy flag (in the color of the rival team) and to its own stand (in the color of its team).\nFull adds: the distance of each arrow in world units, near its tip.", Level::Off },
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

        { Flag::InteractionObject, Group::Layers, Layer::View, Level::Custom, "InteractionObject", "Engine: highlighted object (local player)",
            "Marks the object the game engine currently offers to interact with, with the interaction kind and detail.", true, false, Section::Engine },

        { Flag::InteractionMelee, Group::Layers, Layer::View, Level::Custom, "InteractionMelee", "Engine: melee target (local player)",
            "Marks the target the engine reports as available for melee.", true, false, Section::Engine },

        { Flag::InteractionAim, Group::Layers, Layer::View, Level::Custom, "InteractionAim", "Engine: aim target (local player)",
            "Marks the object the local player is aiming at, with the target slot and model part.", true, false, Section::Engine },

        { Flag::InteractionAimHitPoint, Group::Layers, Layer::View, Level::Custom, "InteractionAimHitPoint", "Engine: aim hit point (local player)",
            "Marks where the local player's camera ray lands, with its distance.", true, false, Section::Engine },

        { Flag::InteractionLink, Group::Layers, Layer::View, Level::Custom, "InteractionLink", "Engine: arrow to target (local player)",
            "Draws an arrow from the local player to each marked interaction target.", true, false, Section::Engine },

        { Flag::InteractionAffordanceDetails, Group::Layers, Layer::View, Level::Custom, "InteractionAffordanceDetails", "Engine: affordance details on target (local player)",
            "Adds the behaviors and activation of the affordance matching the engine-highlighted object.", true, false, Section::Engine },

        { Flag::AffordanceAll, Group::Layers, Layer::View, Level::Full, "AffordanceAll", "Engine: label every affordance (local player)",
            "Labels every object the local player can currently interact with, with role, behaviors, activation and distance.", false, false, Section::Engine },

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
            "The game shows the selected player in first person, with its HUD (engine player mapping, D340).", false },

        { Flag::FreeCameraStatic, Group::Camera, Layer::Count, Level::Full, "FreeCameraStatic", "Free camera static",
            "The Free camera stays still where it is, instead of flying with the input of the game (the debug camera of the engine, D399).", false },

        { Flag::PossessBot, Group::Camera, Layer::Count, Level::Full, "PossessBot", "Auto-possess bot",
            "With the Game camera, the Artemis bot you select plays with your mouse and keyboard (your settings). Your own player stands still. TAB to the Free camera, selecting a human or turning this off gives the bot back. Pair it with Watch POV to see through the bot.", false },

        { Flag::DirectorAutoPlay, Group::Director, Layer::Count, Level::Full, "DirectorAutoPlay", "Auto-play on match start",
            "When a match starts the Viewer becomes active and the director plays the active sequence from the first frame it can, before the game shows the camera of the local player.", false },

        { Flag::AgentStrip, Group::Camera, Layer::Count, Level::Full, "AgentStrip", "Agent strip",
            "Draws the strip with the previous, current and next player at the top of the frame. Off: nothing is drawn, for clean frames.", true },

        { Flag::RosterAgentsOnly, Group::Camera, Layer::Count, Level::Full, "RosterAgentsOnly", "Roster: agents only",
            "The roster that the strip, the right and left arrows and the director's POV pick walk keeps only the Artemis bots. A selected human is then not in the roster.", false },

        { Flag::DrawOverlay, Group::Camera, Layer::Count, Level::Full, "DrawOverlay", "Draw overlay",
            "Master switch of everything the Viewer draws over the game: off, no 3D pass and no 3D label is drawn, no layer (the agent observation included) and no GPU state is touched. On: each layer draws at its own level. The camera, the director and the selection keep working. The card, the strip and the F3 HUD have their own switches.", true },

        { Flag::PlayerBodies, Group::Layers, Layer::Players, Level::Custom, "PlayerBodies", "Player bodies",
            "Collision meshes of the bodies of the players (the selected one in the selection color).", true },

        { Flag::ObjectModels, Group::Layers, Layer::Objects, Level::Custom, "ObjectModels", "Object models",
            "Collision meshes of the live objects of the object table (vehicles, weapons, equipment, projectiles and the rest, not the bodies of the players).", true },

        { Flag::ObjectLabels, Group::Layers, Layer::Objects, Level::Custom, "ObjectLabels", "Object labels",
            "Labels of the live objects, with the seat markers of the vehicles. Show labels is still the master of every label.", true },

        { Flag::FixtureZones, Group::Layers, Layer::Fixtures, Level::Custom, "FixtureZones", "Zones",
            "Translucent solids of the zones of the teleporters and of the objective spawns.", true },

        { Flag::ViewNavigation, Group::Layers, Layer::View, Level::Custom, "ViewNavigation", "Navigation rays",
            "The 14 rays of the body of the watched player (8 horizontal, 4 diagonal down, one down and one up), from its eye or the center of its biped.", true },

        { Flag::ViewProbes, Group::Layers, Layer::View, Level::Custom, "ViewProbes", "Jump and crouch probes",
            "The two probes forward at the height of a jump and of a crouch.", true },

        { Flag::ViewSight, Group::Layers, Layer::View, Level::Custom, "ViewSight", "Field of view",
            "The cone of sight of the watched player (none in Full mode, which sees every living player without one).", true },

        { Flag::ViewAimHit, Group::Layers, Layer::View, Level::Custom, "ViewAimHit", "Agent aim hit",
            "The ray along the aim of the watched player and where it lands, as the View of that agent has it (not the engine highlight of the local player).", true },

        { Flag::ViewSeen, Group::Layers, Layer::View, Level::Custom, "ViewSeen", "Seen players",
            "A line and a marker for each player the watched player sees, in the color of its relation (enemy, ally, none).", true },

        { Flag::ViewUnknown, Group::Layers, Layer::View, Level::Custom, "ViewUnknown", "Unknown players",
            "In grey, the players the View does not contain.", true },

        { Flag::ViewFlags, Group::Layers, Layer::View, Level::Custom, "ViewFlags", "Flags",
            "The two flags as the View knows them: a line to the stand when away, the carrier ringed.", true },

        { Flag::ViewSounds, Group::Layers, Layer::View, Level::Custom, "ViewSounds", "Sounds",
            "An arrow toward each sound the watched player hears.", true },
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
            "Multiplies the overlay colors, from 2^-12 to 2^4 (logarithmic). The default 2^-5 matches the HDR target of the game (D335). Double click to go back to the default.", 0.03125f, 0.000244140625f, 16.0f, "%.4g", true },

        { Scalar::DirectorDegreesPerSecond, Group::Director, Layer::Count, "DirectorDegreesPerSecond", "Orbit speed (deg/s)",
            "Turn speed of the orbit shots added from now on. 6 is one turn per minute, negative turns the other way.", 6.0f, -60.0f, 60.0f, "%.1f" },

        { Scalar::LineWidth, Group::Layers, Layer::Count, "LineWidth", "Line width",
            "Width in pixels of every line the Viewer draws (arrows, rays, View, fixtures, limits, aim spheres), at 1080 of height. It scales with the height of the frame, so a video at another resolution looks the same.", 3.0f, 1.0f, 10.0f, "%.0f" },

        { Scalar::ObsArrowLength, Group::Layers, Layer::Obs, "ObsArrowLength", "Obs arrow length",
            "Length in world units of the observation arrows. 0 draws each arrow to its target. Over 0 it is that long along the direction of the target (shorter if the target is nearer). The Full label shows the real distance at the tip of the drawn arrow.", 0.0f, 0.0f, 20.0f, "%.1f" },

        { Scalar::AnnouncerVolume, Group::Camera, Layer::Count, "AnnouncerVolume", "Announcer volume",
            "Volume of the announcer of the match (\"Flag stolen\", \"Capture the flag\", the start of the round), from 0 to 100. It does not change the other effects. At 100 the game is left untouched.", 100.0f, 0.0f, 100.0f, "%.0f%%" },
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

    // return: The flag that draws the block a focus names. Not for ViewFocus::None.
    constexpr auto FlagOfViewFocus(ViewFocus focus) -> Flag
    {
        return static_cast<Flag>(static_cast<std::size_t>(Flag::ViewNavigation) + static_cast<std::size_t>(focus) - 1);
    }

    // return: The opacity factor of a block of the View layer under a focus: 1 when nothing is in focus or the block is the one in focus, else dimmed.
    constexpr auto ViewBlockFactorOf(ViewFocus focus, ViewFocus block, float dimmed) -> float
    {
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

    // return: The passes of a frame from the master switch (D387). Off, nothing runs: no pass, no label, no GPU state touched, no mask. On, everything runs
    // by its layer. The depth of the map is always drawn then (invisible without the wireframe), so the walls hide the arrows even with the World layer Off.
    constexpr auto DecideScenePasses(bool isMasterOn) -> ScenePasses
    {
        return ScenePasses{ .DrawScene = isMasterOn, .NeedMask = isMasterOn };
    }

    // How DynamicPass treats the collision mesh of an object (D387).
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

    // return: Whether some layer that draws lines or 3D overlay is not Off: the View (rays, cone), the observation arrows, the fixtures, the world limits and
    // the players (aim spheres). They are the ones the depth of the live objects must occlude.
    constexpr auto IsAnyLineLayerOn(Level view, Level obs, Level fixtures, Level world, Level players) -> bool
    {
        return view != Level::Off || obs != Level::Off || fixtures != Level::Off || world != Level::Off || players != Level::Off;
    }

    // return: Whether the Viewer asks the AI thread for the Views of every player (VW.17a, D385): it is active, nothing is in focus (no selected player) and
    // the View layer or the observation layer is not Off, so each of them draws every agent.
    constexpr auto DecideAllViewsWanted(bool isViewerActive, bool hasFocus, Level viewLevel, Level obsLevel) -> bool
    {
        return isViewerActive && !hasFocus && (viewLevel != Level::Off || obsLevel != Level::Off);
    }

    // return: True if, with every layer at its default level (Custom, Off for Obs), each flag of a layer gives the value it had before the layers.
    consteval auto DoLayersKeepTheOldDefaults() -> bool
    {
        for (const FlagInfo& info : k_Flags)
        {
            if (info.Owner == Layer::Count) continue;
            if (info.MinLevel == Level::Off) return false;
            if (IsFlagOn(info, Level::Custom, DefaultCustomOf(info)) != info.Default) return false;
        }

        // note: Only the observation layer may start off (VW.17): it changes the look of the frame for whoever has not asked for it.
        for (const LayerInfo& info : k_Layers)
        {
            if (info.Default != Level::Custom && !(info.Id == Layer::Obs && info.Default == Level::Off)) return false;
        }

        return true;
    }

    static_assert(AreTablesOrdered(), "Viewer option tables must follow enum order.");
    static_assert(DoLayersKeepTheOldDefaults(), "Every layer at Custom must give the defaults the flags had before the layers.");
}
# Data

Sources of truth of Artemis: hand-edited XML, committed, with nothing executable next to them. The scripts that read and write them live in `Tools/` (generators in `Tools/TagTranspiler/`, seeds in `Tools/`).

`Datum/` holds the runtime ("dynamic") layouts of the objects living in Halo Reach MCC's object table, as opposed to the static tag layouts stored in the `.map` files. Same XML dialect as Assembly plugins, so they can be read, edited and shared the same way.

## Layout

- `Datum/obje.xml`: the base object component, datum `0x000..0x1A8`.
- `Datum/unit.xml`: the unit component (bipd, vehi, gint), datum `0x1B8..0x9D8`.
- `Datum/mvar.xml`: one placement of the map variant (Forge settings of a placed object, Physics included), `0x4C` bytes. Not part of the datum: the object points to it with obje `0x1C`.
- `../Tools/seed_datum.py`: brings automatic discoveries into the XML (see below).
- `Tags/ObjectTags.xml`: catalog of object tags with their semantic Function and Subtype (see "Tag catalog").
- `../Tools/seed_tags.py`: builds and merges the tag catalog.
- `Semantic/Semantic.xml`: single source of the semantic ids (functions, subtypes, groups, states, capabilities, events). See "Semantic ids".
- `Presets/Catalog.xml` and `Presets/<name>.xml`: the writable fields of the game variant and the gametype presets. See "Presets".
- `Training/Maps.json` and `Training/<name>.json`: the catalog of the training maps and the training lists. See "Training".
- `Skeletons/spartan_reach.json`: the 82 nodes of the spartan by name (index, parent, role) and its humanoid map. See "Skeletons".
- `Skeletons/humanoid_names.json`: the names other tools give to the joints of a body, for importing `.bvh` files. See "Skeletons".
- `Animations/<name>.gclip`: animation clips of a whole body. See "Animations".
- `Icons/<name>.svg`: the Viewer's own icons (ICN.1, DA0412): flat, one color, 24x24 grid, only horizontal, vertical and 45 degree edges, polygons filled even-odd (no curves, no strokes) so `GenerateIcons.py` can triangulate them. Hand-edited; the color comes from the Viewer.

## Format

Root: `<plugin game runtime="true" component start baseSize>`. `start` is the first datum byte of the component, `baseSize` its end. Field offsets are **absolute datum offsets**.

Per field: `name`, `offset`, `tooltip`, plus these extra attributes (ignored by Assembly):

| attribute | meaning |
|---|---|
| `confidence` | `high` (measured, or decompiled and verified), `medium`, `low`, `unknown` (only access statistics) |
| `default` | value the engine writes at creation (when known) |
| `exposed` | `true` if Artemis reads it every tick |

Fields named `Unknown XXX` come from the automatic analysis; their tooltip lists reads (R), writes (W), initial values and writer functions. Rename them as you identify them, fix the type if needed and **change `confidence` away from `unknown`**: that is what protects the field from the script.

**The XML is the source of truth.** Edit it by hand and commit it.

## Workflow

1. Extract (needs Ghidra and the game's DLL, lives outside the repo in `Ignore/Ghidra/`):
   `ExportObjectTemplates.java` (Ghidra script) -> `analyze_templates.py` -> `Ignore/Ghidra/templates/fields_<comp>.txt`.
2. Bring the discoveries into the XML:

       python Tools/seed_datum.py [obje unit bipd ...] [--dry-run]

   - No XML yet for the component: creates it with every candidate as `Unknown XXX`.
   - XML exists: **merges**. Adds candidates that do not overlap an existing field and refreshes the type guess and tooltip of fields still `confidence="unknown"`. Anything else is never touched or deleted. Run it as often as the analysis improves.
   - Component ranges (start, end) are in the `RANGES` table of the script; the XML wins if they differ.
3. Label what you measured or decompiled (edit the XML).
4. Generate the C++:

       python Tools/TagTranspiler/GenerateDatum.py [Data/Datum/unit.xml]

   Writes under `Artemis/2_Blam/Layout/Datum/Type/`:
   `<Prefix>/Datum<Prefix>Offset.ixx` (absolute offsets), `<Prefix>/Datum<Prefix>Structure.ixx` (packed struct relative to `start`, `static_assert` on the size) and the aggregate `Blam.Layout.Object.Type.<Prefix>.ixx`, module `Blam.Layout.Object.Type`. The `Datum` prefix in the file names avoids clashes with the `Map*` files of layer 1 (same `.ixx` name twice in a project).

## Notes

- XML comments are lost when the script rewrites a file; put notes in `tooltip`.
- `Old name:` in a tooltip points to the name the field had in `ObjectOffset.ixx`.

## Inheritance

Every object type is built by stacking components in the datum; each component always occupies the same range. `obje` (0x0..0x1A8) is in all of them.

| type | components | fixed size |
|---|---|---|
| biped | obje + anim + unit + bipd | 0xE00 |
| vehicle | obje + anim + unit + vehi | 0xDE8 |
| weapon | obje + item + weap | 0x338 |
| equipment | obje + item + eqip | 0x210 |
| terminal | obje + devi + term | 0x2C8 |
| projectile | obje + proj | 0x258 |
| scenery | obje + scen | 0x1E4 |
| machine | obje + devi + mach | 0x2D4 |
| control | obje + devi + ctrl | 0x2CC |
| sound scenery | obje + ssce | 0x1DC |
| crate | obje + bloc | 0x1B0 |
| creature | obje + anim + crea | 0x294 |
| giant | obje + anim + unit + gint | 0x3BE0 |
| effect scenery | obje + efsc | 0x1AC |

A field labeled in a component applies to every type that includes it.

## Tag catalog

`Tags/ObjectTags.xml` gives every object tag its semantic `function` and `subtype` (design in `Ignore/Semantizacion/05`, section 3: catalog > multiplayer object kind of the tag > kind default). **It is the source of truth for those two fields.**

Per tag: `name`, `group` (fourcc), `kind` (ObjectKind), `mp` (multiplayer object kinds of the tag), `function`, `subtype`, `confidence`, `maps`.

1. Load a map in the game and press **Dump object tag catalog of this map** in the Definitions Inspector (UI, section "Dump for field-usage report"). Artemis writes `%LOCALAPPDATA%\Artemis\TagCatalog\<map>.xml` with group, kind and multiplayer object kinds of **every object tag of the map file** (bipd, bloc, ctrl, eqip, mach, proj, scen, vehi, weap; not only the objects alive in the object table). Needs "Enable Local Storage (AppData)" in Settings; the folder is not configurable. The file is named after the scenario tag of the map. Every Reach map was already dumped and merged (2026-10-12); repeat only if a map changes.
2. Merge the dumps:

       python Tools/seed_tags.py "%LOCALAPPDATA%\Artemis\TagCatalog" [--dry-run]

   - `group`, `kind` and `mp` come from the engine and are always refreshed. A change between maps is reported.
   - `function`, `subtype` and `confidence` are only written while `confidence` is `unknown` or `seed`. `seed` comes from the old hardcoded lists of `Common.Tag.Type`.
   - Nothing is deleted. `maps` accumulates every map where the tag was seen.
   - A tag is identified by `group` + `name`: the same name can exist in several groups (campaign maps have scenery copies of weapons).
   - `python Tools/seed_tags.py --seed-only` applies only the seed.
3. Label by hand: set `function`/`subtype` and change `confidence` to `high`, `medium` or `low`. That protects the tag from the script.

## Semantic ids

`Semantic/Semantic.xml` declares every semantic enum of Artemis with an explicit id: `Group`, `Function` (with its `group` and its `subtype` list), `Lifecycle`, `Binding`, `Physics`, `Relation`, `Event` and the `Capability` bits. **Ids are stable: only append, never renumber or reuse** (the export to Python and the recordings depend on them).

    python Tools/TagTranspiler/GenerateSemantic.py

Writes the module `Common.Semantic.Type` (primary in `Artemis/1_Shared/Common/Semantic/`, partitions under `Type/`): the enums (`:Enum`), one subtype enum per function (`:Subtype`) and the catalog labels with confidence `high`, `medium` or `low` (`:Catalog`, sorted, with `FindTagLabel`). It fails without writing anything when the catalog uses a function or subtype that `Semantic.xml` does not declare. Run it after editing `Semantic.xml` or labeling the catalog.

## View rays and sight

`Views/Rays.xml` is the pattern of the perception rays of a View (DA0311): one `<ray yaw pitch range [height]>` per ray, in the frame of the aim of the agent (heading of the aim on the ground plane, world up, degrees, positive yaw to the left, positive pitch up, range in world units), at most 16. The optional `height` (world units above the feet of the agent, `Self.Feet`) starts the ray at feet + height along the world up, else it starts at `View.RayOrigin`; the generated `PatternRay` has `HasHeight` and `Height`. The 16 rows are those of DA0395 (8 horizontal, 4 down diagonals, down, up, jump and crouch probes), provisional, and their order is the order of the observation.

    python Tools/TagTranspiler/GenerateViews.py

`Views/Sight.xml` holds the constants of the sight of an agent (DA0310): one `<constant name value unit doc>` each, `k_SightHalfAngle` (degrees, the half angle of the cone around the aim) and `k_SightRange` (world units). The `doc` becomes the comment of the constant.

Also writes `Agent/artemis/ray_pattern.py` (`RAY_COUNT`, `RAY_RANGES`: the range of each row, in order, for the observation of the agent, which divides the distance of each ray by it). Writes the partitions `Views.Raycast.Type:Pattern` (`Artemis/3_Domain/Views/Raycast/Type/RaycastPattern.ixx`) and `Views.Raycast.Type:Sight` (`RaycastSightConstant.ixx`, namespace `Views::Raycast::Type::Sight`). `--check` compares both with the repo and writes nothing. It fails on more than 16 rows, a range that is not positive, or a sight constant with a name that is not `k_Pascal`, repeated, without doc or not positive.

## Presets

`Presets/` holds the gametype presets (Q97, DA0264, DA0265): sets of values that Artemis writes into the game variant `V` (the one the engine reads: respawn time, traits, rounds, loadouts...) at load and between rounds. The XML is the source of truth, hand-edited and committed. The DLL does not read XML: `Tools/presets.py` compiles it into text files and editing a preset needs no rebuild.

- `Catalog.xml`: every writable field once. `<enum>` (names and values of ReachVariantTool, such as `75%` or `rocket_launcher`), one `<traits>` block (the 0x2C bytes of player traits with their subfields, used by every group with `traits="true"`) and `<group>` elements. A group has an `offset` (from the start of `V`, the offsets of its fields are relative to it), a default `when` and optional `<index name count stride>` for repeated blocks (`team` 8 x 0x58, `loadout` palette 6 x 30 and index 5 x 6, `trait_set` 16 x 0x30). A `<field>` has `name`, `offset`, `type` (`u8 s8 u16 s16 u32 s32 bit`), `enum`, `unit`, `doc`, `when` and, for `bit`, `bit` and `width`. `when` says when the engine reads the field: `tick`, `spawn`, `pickup`, `round_start`, `round_end` or `load` (only at load, a request between rounds that would change it is rejected). Fields not measured yet are `load` (A19 section 5.1).
- `<name>.xml`: one preset per file. The name is the file name (`[a-z0-9_]`, up to 31 characters).

      <preset base="artemis_ctf_base" doc="...">
        <general round_limit="3" time_limit_minutes="2" />
        <base_traits gravity="75%" movement_speed="110%" jump_height="100" />
        <trait_set index="0" movement_speed="90%" />
        <team index="1" primary_color="0x00FF00" />
      </preset>

  One element per group or block, one attribute per field. Only the fields written are set, the rest keeps the value of the gametype (DA0265 b). `base` is another preset: the child overrides the parent field by field, and chains are allowed (no cycles). A value is the name of the enum or a number (`0x` for hex) inside the range of the type; a `bit` takes `0`, `1`, `true` or `false`. An error is reported as `file:line` with what was expected and invalidates the whole preset.
- `artemis_ctf_base.xml` is the Artemis CTF as measured in Forge `artemis_ctf_fast.xml` a child for short training rounds and `artemis_ctf_colors.xml` a child that sets the colors of teams 0 and 1 (a field that is only read at load: a request between rounds is rejected). The bench makes a preset active with the match key `preset <name>` (or `preset none`) and checks it with `preset_applied [<name>]`.

      python Tools/presets.py compile [--out DIR]   writes <name>.txt and _catalog.txt (default build/game/presets)
      python Tools/presets.py --check [--out DIR]   exit 1 when the compiled files differ from the XML
      python Tools/presets.py list

`game.py deploy` and `game.py run` compile first, and the game watcher copies the files to `%LOCALAPPDATA%\Artemis\Presets`. A compiled preset is one line per write (`write <offset hex> <when> <bytes hex> <mask hex>`, inheritance resolved, only the bits of the mask are written) plus `preset`, `source` (hash of the XML and its bases) and `check megalo_trait_set <i>` lines. `_catalog.txt` lists every field (`field <offset hex> <size> <mask hex> <when>`): the fields Artemis saves at load and restores when the preset changes. The parse and the application of these files is `Blam.Layout.Game.Type:VariantPreset`; `Artemis/7_Tests/Tests/Blam/Fixtures/presets` is the fixture both sides test against (regenerate it as `test_presets.py` says).

## Map variants

A map variant (Q98, DA0266) is the Forge layout of the same `.map`: the objects Forge placed, their spawns and the labels the gametype searches for. Artemis can put one in at load, so a match trains on another layout without the lobby. It lives in the recorded match configurations, not in `Data/`: there is nothing to compile.
- The name of a map variant is the name of a recorded configuration (`%LOCALAPPDATA%\Artemis\MatchConfigs\<name>.bin`, DA0123) and the map variant is the 0xD9BC-byte block of that configuration at +0x1D308. To add a map, record a configuration from the lobby once, with that map variant selected.
- The bench makes one active with the match key `map <config name>` (or `map none`, which removes it; no key leaves the active one) and checks it with `map_applied [<config name>]`. In a scenario JSON the key is `"map"` (`null` = none). It is persistent like the preset and independent of it: any preset goes with any map variant.
- At load the block goes into the copy of the start configuration after the transplant, in the same step as the preset (the setup, DA0286, writes the preset and then the map variant and puts everything back if one fails). It is written only if it fits the one the copy carries: same map id, version 0x20 and same number of quotas. If it does not, the log has a WARNING and the start keeps the map variant of its configuration (`map_applied` fails and the Workbench line says `rejected`).

## Bot rosters

A roster (LS.1, DA0284) is how many bots each team has plus how many go to the team of the local player 0 (`auto`). The local players are not part of it.
- The bench takes it with the match key `roster <t0> ... <t7> auto <n>`, which is the roster field of the setup of the match at load (LS.2, DA0286: the `preset`, `map` and `roster` keys of a match are one setup, applied whole or not at all), and one `round_setup roster=...` line per next round (`round_setup preset=<name|none>; map=<config|none>; roster=<counts>` sets any of the three; the old `round_roster` key is gone). In a scenario JSON: `"roster": {"0": 7, "1": 8, "auto": 0}`, `"rosters": [r1, r2, ...]` (a shortcut that game.py turns into `"setups": [{"roster": r1}, ...]`) and `"setups": [{"preset": ..., "map": ..., "roster": ...}, ...]`, one setup per next round with the fields it changes; `setups` together with `rosters` is an error. `"bots": [0, 1, "auto"]` is a shortcut that game.py turns into a roster (a count per team); a match with `roster` and `bots` is an error, and the one of the match replaces the one of the defaults. A match without any has no bots: the roster of the previous match is cleared. `rosters` need a roster at load.
- The roster of the match is applied at the first tick. `r_k` (or setup k) is asked for while round k - 1 runs and applied at the end of that round, so it is the roster of round k. The plan keeps the bots a team has up to what it wants, moves the extra ones to the teams that miss some, removes the rest and adds what is still missing. A roster that does not fit the 16 player slots is refused whole.
- The check `setup_ok` compares, at the start of every round in play, the preset, the map variant and the bots per team with the accumulated setup of that round (a field a setup leaves out keeps the earlier value) and asks that a requested setup ended `AtLoad` or `Applied`; `roster_ok` is the same rows looking only at the bots. A roster that fails halfway leaves the result `Applied` (or `AtLoad`) with the reason `partial: roster k of n operations done`: Rejected always means nothing was applied. The check `roster_ok` compares, at the start of every round in play, the bots per team of the Tick with the roster of that round. The report lists round, expected and seen.

## Skeletons

- `Skeletons/spartan_reach.json` (AN.0, DA0551): the skeleton of `objects\characters\spartans\spartans`, read from forge_halo on 2026-12-24 and checked on m10 and ff20_courtyard (same names, order and parents; `fp_body` has the same nodes). `nodes` lists `index`, `name`, `parent` and `role`; `roles` says what each role means (`deform`, `twist` for the `_fixup` helpers, `jiggle`, `armor`, `attachment` for the grips, `engine_control` for the pedestal and the aim nodes). `humanoid` maps the usual humanoid slots (`hips`, `left_upper_arm`, `left_index_proximal`...) to node names, for retargeting clips (AN.2, AN.3).
- `Skeletons/humanoid_names.json` (AN.3): `conventions`, each one with its `name` (`mixamo`, `cmu`, `biped`, `poser`), the `prefixes` its files may put before a name and `joints`, from the name of a joint to a humanoid slot. Names are compared without capitals, spaces or signs. The importer takes the convention that names the most joints of the body in the file. `rest_frame`, optional, is the frame its files add with the performer in a T pose: it is taken as the rest and left out of the clip. Hand-edited.
- Names, never string ids: the string id of a name changes from map to map, so code resolves the name of a node with the string id table of the loaded map (`Blam.Map` `StringIdService`). Hand-edited, nothing generates it yet.

## Animations

`game.py deploy` has the game watcher copy the clips and `Skeletons/spartan_reach.json` to `%LOCALAPPDATA%\Artemis\Animator` (`Clips` and `Skeletons`), where the Animator reads them again whenever one changes, with the game open. A file edited there is never written over: `deployed.json` keeps the hash of each one as it was last copied.

A `.gclip` is a JSON file (AN.2, DA0468) that `Artemis.Animation` reads. It names the nodes of `Skeletons/spartan_reach.json`, and a node without a track stays at rest (an A pose, the arms down at the sides). A clip of three poses by hand:

    {
        "version": 1,
        "name": "nod",
        "skeleton": "spartan_reach",
        "loop": true,
        "duration": 2.0,
        "curve": "smooth",
        "bones": {
            "b_head": { "keys": [
                { "t": 0.0, "r": [0, 0, 0] },
                { "t": 0.5, "r": [0, 20, 0] },
                { "t": 1.0, "r": [0, 0, 0] } ] }
        },
        "hips": { "keys": [ { "t": 0.0, "p": [0, 0, 0] } ] }
    }

- `r` is the turn of the bone from its rest, relative to its parent, in degrees about the axes of the model: `[x, y, z]`, x first, then y, then z. **z** positive turns to the left, **y** positive leans forward (looks down, takes a hanging arm or leg back), **x** positive leans to the right (lifts the left arm away from the body, lowers the right one). The axes are the ones of the model at rest and they go with the parent: a child turns on top of its parent. `q` is the same as a quaternion `[x, y, z, w]`, in place of `r`.
- `t` is in seconds, each key after the one before. `curve` is `linear`, `smooth` (stops at every key, the default) or `cubic` (goes through the keys without stopping), for the clip or for one track.
- `loop`: after the last key the track goes back to the first one, which is reached again at `duration`. So the last pose is not repeated: a key at `duration` is refused. Without a loop the ends are held. The hips of a loop have to end where they start: one that travels jumps back.
- `hips` is how far the hips move from their rest, in world units (1 = 3.048 m, so 0.01 is 3 cm): forward, left, up.
- Imported clips have `fps` and `samples` (one `[x, y, z, w]`, or `[x, y, z]` in the hips, per frame) in place of `duration` and `keys`.
- A field that is not known, a key out of order or another version is refused with its place. A bone the model does not have is reported and the others play.
- `idle` (6 s loop: two breaths, the weight from one leg to the other) is the loop of the presenter, and `look_side` (3.6 s: the head to its left and back), `explain` (4 s: the right hand marks two points), `arms_crossed` (6.6 s: crosses the arms, breathes with them so and opens them), `point` (3.2 s: the right index at something ahead and to its right) and `get_a_load` (4.8 s: the head turns slowly to a camera at its left, and the right hand suddenly points forward with the thumb) are its gestures. They start and end with the arms and the fingers the same way, relaxed at the sides, so one goes into another.
- `sit_back` (6 s loop) sits on the floor, leaning back on the left hand, and `sit_get_a_load` is the gesture over it: a bone without a track goes to its rest, so the standing one would put the arms in the floor. It leans with the pelvis, which a gesture from the waist up does not move.
- `sit_chair` (6 s loop) and `sit_chair_get_a_load` are the same on a stool whose seat is 0.20 world units (61 cm) over the floor. The origin of the actor is the floor under the seat. For another height, `python Tools/clip.py seat Data/Animations/sit_chair.gclip --raise 0.02`, and the same for the gesture.
- All of them are made by hand. `AnimationClipLibraryTests` checks every clip of the folder: a seated or a sudden one has to be named there.
- Shapes of the right hand to copy, `r` of the three nodes of each finger (`b_r_thumb1`, `b_r_thumb2`, `b_r_thumb3`...). For the left hand change the sign of x and z. `python Tools/clip.py draw FILE --near right_hand` draws it near.

  | shape | thumb | index | middle | ring | pinky |
  |---|---|---|---|---|---|
  | relaxed | [-1, 5, 2] [0, 6, 2] [0, 10, 3] | [7, 1, 8] [12, 0, 13] [7, 0, 7] | [10, 1, 9] [17, 0, 14] [10, 1, 8] | [14, 1, 9] [21, 0, 14] [13, 1, 8] | [17, 1, 7] [20, 1, 9] [13, 1, 6] |
  | fist | [18, 26, 46] [-18, -22, -36] [-14, -15, -26] | [39, -7, 47] [54, -22, 59] [36, -8, 39] | [48, -9, 42] [65, -24, 52] [43, -8, 36] | [56, -10, 34] [75, -22, 43] [50, -7, 31] | [65, -7, 23] [85, -15, 31] [55, -4, 23] |
  | thumb up | [27, -55, -16] [5, -13, 3] [0, 0, 0] | [39, -7, 47] [54, -22, 59] [36, -8, 39] | [48, -9, 42] [65, -24, 52] [43, -8, 36] | [56, -10, 34] [75, -22, 43] [50, -7, 31] | [65, -7, 23] [85, -15, 31] [55, -4, 23] |
  | index that points | [27, 41, 58] [-18, -23, -36] [-15, -16, -27] | [-4, -1, -4] [-9, -2, -10] [-7, -1, -7] | [48, -9, 42] [65, -24, 52] [43, -8, 36] | [56, -10, 34] [75, -22, 43] [50, -7, 31] | [65, -7, 23] [85, -15, 31] [55, -4, 23] |

- `python Tools/clip.py draw FILE` draws a clip with the armor of the spartan without the game (`--under` puts it over another clip, as a gesture), with what goes more than 1 cm into another part in red. `python Tools/clip.py check FILE` lists it: the seconds, the parts and the centimeters. The mesh is read from the maps of the game each time and is not in the repo.
- `python Tools/clip.py convert FILE.bvh` makes one from a `.bvh` (`--feet` holds the feet that slide, `--in-place` takes out the travel of a walk so it can loop). No clip made by others goes in the repo without its licence written here.

## Training

The training lists (LS.2, DA0282, DA0285, DA0286) say which match setups an agent trains on, round after round. They are read by Python (`Agent/artemis/training`), not by the DLL: each round the next setup of the list goes to the bridge as one `request_setup` (preset, map and roster applied whole or not at all).
- `Training/Maps.json`: the catalog of the training maps, one object per map: `{"config": "Map CTF 1v1 First", "name": "CTF (1v1) First", "size": "1v1", "stage": "First"}`. `config` is the exact name (capitals included) of the match config the user recorded in the lobby with the gametype Artemis CTF and that map (`<storage>/MatchConfigs/`, see "Map variants"); `name` is what screens show; `size` is `NvN`; `stage` is `First` (no weapons or vehicles) or `Final` (everything). 26 maps, all Forge World, so any of them is switched between rounds without a reload. To add a map, record its config and add a line.
- `Training/<name>.json`: a list. `order` is `sequence` (every entry in order, each for its `rounds` rounds, then from the start again) or `weighted` (an entry is drawn by `weight` with the seed of the run and played for its `rounds` rounds).

      { "name": "...", "order": "sequence", "entries": [
          { "map": "Map CTF 1v1 First", "preset": "artemis_ctf_rounds", "roster": {"auto": 0, "rival": 1}, "rounds": 3, "weight": 1.0 } ],
        "presets": { "artemis_ctf_rounds": { "source": "<hash>", "lines": [ "..." ] } } }

  `map` is a `config` of the catalog. `preset` is `null` (no change), `""` (the base values) or the name of a preset of `Data/Presets`. `roster` is written relative to the local player 0 (DA0287), which is a passive rival and does not count in NvM: `{"auto": a, "rival": r}`, `auto` = bots on the team of the local player, `rival` = bots on the other CTF team; or `null` (no change). `rival` is at least 1 (the team of the local player always has the local player), `auto` + `rival` + the local players fit in 16, and there are no other keys (team numbers are for the bench only). Python resolves it from the Tick (the team of local player 0, 0 or 1) right before the request, into the engine roster `{"<local team>": a, "<other team>": r}`. Sizes: 1v0 = `{"rival": 1}` (the agent bot against the idle local, as in stage 0), 1v1 = `{"auto": 1, "rival": 1}`, 2v2 = `{"auto": 2, "rival": 2}`, NvN likewise. `rounds` is at least 1 and `weight` above 0. Nothing that belongs to Reach is outside the preset.
- `presets` is the compiled text of every preset the list uses, as `Tools/presets.py` compiled it when the list was saved. `load_list` compiles them again and, if one differs, raises `lista desactualizada: preset <name>`: save the list again (`save_list`). A change of a preset therefore never reaches a training unseen.
- `Training/ctf_curriculo_inicial.json` is the example: 1v0 and 1v1 on CTF 1v1 First and 2v2 on CTF 2v2 Final (the sizes above), with `artemis_ctf_rounds`, three rounds each.
- Use: `python Tools/game.py py Agent/scripts/train_stage0.py --list Data/Training/ctf_curriculo_inicial.json [--seed 0]` and the same `--list` in `env_check.py`. An episode is a round (DA0146), so every episode starts with `reset(setup=list.next_setup())`; the PPO does not change. `save_list(path, name, order, entries)` writes the format (the list builder of LS.3 uses it).
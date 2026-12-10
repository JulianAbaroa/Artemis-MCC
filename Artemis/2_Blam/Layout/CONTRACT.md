# Artemis.Blam.Layout

Group `2_Blam` - pure static library (mostly generated) - the shape of the engine's memory, as data.

## Responsibility
Describes the runtime memory of Halo Reach without reading it: the datum layout of every object type (generated from
`Data/Datum/*.xml`), the offsets of the player, interaction and game structures, the per-tick player action, and the `Snapshot`
type: every live object (`RawObject`) and every memory region (`RegionId`) copied at the start of a tick. It also owns the
`.sdump` format that records a stream of Snapshots, the `.gpose` format that records the pose of the objects that matter of every tick (D429), and the flags and result of the engine ray test (`Collision`).

## Does not
- Read memory or know any address: `Engine.Capture` fills the Snapshot.
- Interpret what was copied: that is `Blam.Runtime`.

## Input and output
Types, offsets, the `.sdump` writer and reader and the `.gpose` writer and reader. A Snapshot is immutable once published (its `RawObject` views point into the arena of its table: a table that is copied, cleared or added to rebases or drops them, so they are not kept across changes); every read from it is bounds-checked
and returns zeros (or nothing) when the region or the value is missing.

## Public interface
Other projects may import only these modules; everything else in the project is internal.

| Module | What it gives |
|---|---|
| `Blam.Layout.Object.Type` | Datum layouts per object type (`Obje`, `Unit`, `Bipd`, `Weap`, `Vehi`...), generated. Also the `BoneMatrix` of a node (`:BoneMatrix`, 0x34 bytes, scale, rotation and translation), which `Blam.Runtime` and the engine projects share. Also the constants of the map variant (`k_MapVariantSize`, its place in the match configuration and in the game globals, header offsets) and the pure logic of map variants (`:MapVariant`, namespace `MapVariant`, Q98, D266): `Read` the header of a block (version, quotas, map id, placements in use), `CheckCompatible` (nothing if the new variant can replace the current one, else the reason: version, map id or quotas) `RemapLabels` (the new block with its labels in the order the match already has them: the labels of the current block keep their index and string, the ones it lacks go after them by exact string compare, the string area, offsets and count are rebuilt and every placement in use is pointed to its label through the old to new index, and one whose index the incoming table lacks gets `k_NoLabel`; an error, nothing written, when the table is not valid or the merged one has more than 256 labels or 4096 string bytes; the label table constants `k_MapVariantLabel*`, `k_MaxLabels` and `k_NoLabel` are in `:Constant`) and `ComposeRuntime` (the new block with the world bounds of the current one). It works on bytes it is given. |
| `Blam.Layout.MapVariantFile.Type` | Pure reading of the `.mvar` files of Forge (`:Parse`, namespace `MapVariantFile::Type::Parse`, Q106, D291): `Read` walks the big endian chunks of a BLF file (`_blf`, `chdr`, `mvar`, `_eof`, any other tag skipped by its size) and gives the name and description of the content header (UTF-16, up to 128 characters) and the place and size of the map variant chunk, or the reason it is not a map variant file (no `_blf`, no byte order mark, a chunk smaller than its header or cut short, no `chdr`); the first `k_CatalogBytes` of a file are enough for the name. `Diff` compares two blocks byte by byte and gives the count and the runs of differing bytes. It works on bytes it is given. |
| `Blam.Layout.Player.Type` | Offsets and sizes of the player table and its mapping, and the block of player traits (`PlayerTraits`, its enums and the raw-index tables, `Decode` of the 0x2C bytes at player +0x328, D262), and the custom powerup (`ActivePowerup`: the rule of the engine from the three pickup game times at player +0x300, the game time and the durations of the variant, D263). |
| `Blam.Layout.Interaction.Type` | Offsets of the interaction table. |
| `Blam.Layout.Collision.Type` | What the raycast oracle needs of the engine function `collision_test_vector` (R3, D272): the flag bits of its `u64` (`k_Static`, `k_StaticAndObjects`, with every surface and both faces), the size and offsets of its 0x70-byte result, and `CollisionResult` with `Decode` of those bytes. |
| `Blam.Layout.Game.Type` | Offsets of the game globals (phase, round, round clock, team mapping and scores, game variant with its type, score to win, respawn, round and powerup settings, Megalo trait sets), the format of an engine timer (`TimerTicks`, `TimerTicksCeil`, `IsTimerRunning`), the megalo object elements and the event ring. Also the pure logic of the gametype presets (`:VariantPreset`, namespace `VariantPreset`, Q97, D264, D265): `ParseCatalog` and `ParsePreset` read the compiled files of `Tools/presets.py` (a wrong line invalidates the whole preset), `SaveBase` keeps the value of every field of the catalog, `Compose` gives the final value of each field (preset or saved base), `Plan` decides a request (rejected, with a reason and nothing to write, when the variant is not Megalo, a trait set does not exist, or between rounds a `Load` field would change) and returns the writes that change the variant, `Apply` writes them with their masks and `Verify` reads them back. It works on bytes it is given: the engine writes nothing here. |
| `Blam.Layout.Action.Type` | Layout of the 0xA8-byte player action of a tick and its button bits (also the seated weapon switch button 44). |
| `Blam.Layout.Snapshot.Type` | `Snapshot`, `RawObjectTable` (the live objects of a Snapshot, D276: the datums one after the other in one arena, an index by engine slot, iteration in the order they were added, `Find` checks the whole handle salt included), `RawObject` (a view of one datum inside that arena: `Read`, `ReadRaw`, `FindBlock` and `ReadBlock` are bounds-checked and give zero when the value does not fit), `RegionId`, `Region` and the `.sdump` records. The last region, `PlayerActions` (D371), is the mask (u32) and the 16 actions of 0xA8 bytes the simulation applied in the tick, in the order of the update queue (`k_AppliedMaskOffset`, `k_AppliedActionsOffset` of `Blam.Layout.Action.Type`, 2692 bytes, not light): it is not game memory, `Engine.Capture` copies it from the owner of the applied actions and it is empty without one and in recordings made before it existed. A light Snapshot (`IsLight`, Q101) holds only the objects of kind `k_LightKindId` (the weapons, which include the flags) and the regions `IsLightRegion` says (`TimeGlobals`, `GameEngineGlobals`, `MegaloObjects`): it is never written to a `.sdump` and the full pipeline never runs on it. |
| `Blam.Layout.Pose.Type` | The `.gpose` types (GRAB.1, D429): `PoseFrame` (the tick, the MatchId and the MapId of the scnr, and its `PoseObject`s: handle, owner player, parent, `PoseRole` Biped / Child / Parent / World, team, definition tag index, the `BoneMatrix` of every node in world space and, optionally, the `PoseAppearance`: the bytes of the blocks at +0x188 and +0x17C of the datum), `QuantizedPoseFrame` (the same with every number as the format keeps it, comparable with `==`), the file structs (`PoseFileHeader`, `PoseBlockHeader`, `PoseBlockInfo`, `PoseFooter`), `PoseFileInfo`, `PoseWriterOptions`, and the states of the writer (`PoseWriterState`) and the reader (`PoseReaderState`) that the caller owns. |
| `Blam.Layout.Pose.System` | `Quantize` / `Dequantize` (pure, so the game thread can quantize and another thread write): a rotation as smallest-three (2 bits for the largest component of the quaternion and 15 bits for each of the other three, at most 2e-4 rad of error, the scale of the matrix left out), a position in steps of 1 / 2048 wu (at most 1 / 4096 wu of error), a scale kept only when it is not 1. `WriteFileHeader`, `WriteFrame`, `Flush`, `WriteFooter` write a `.gpose` file: blocks of frames that are independent, each one closed when its raw bytes pass the limit of the options or the MatchId or the MapId changes, with a key frame first and then each frame as the difference with the previous one (objects matched by handle: new, gone and reordered ones are written as such), the fields of all the frames grouped in streams and the block compressed with zstd (level of the options, content checksum on). Same frames and options give the same bytes. `OpenReader` reads the header and the index of the footer, or walks the blocks of a file without footer (cut by a crash) and reports it as `IsCut`. `FindBlock` gives the block of a MatchId and a tick, `ReadBlock` reads one block alone, and a corrupt one gives its reason (zstd, checksum, sizes out of range) and does not stop the next. |
| `Blam.Layout.Snapshot.System` | Write and read `.sdump` files (delta against the previous record, byte by byte), and `MakeLight`: the light Snapshot of a full one with the same content `CaptureService::CaptureLight` copies from the game (the offline mode of the sparse tests). The `.sdump` is version 4 (D371: ten region sizes, a header of 168 bytes with an explicit zero `Reserved` tail, so the files are deterministic): `OpenReader` still reads version 3 (nine regions, 160 bytes, the nine golden films), where `PlayerActions` stays empty in every record (a block of region 9 in such a file is refused as corrupt: the region ids are checked against the regions of the file), and the writer always writes version 4. |

## Depends on
`Common`. It compiles zstd (`External/zstd`, without the dictionary builder, the legacy formats and the assembly) and no other project includes `zstd.h`: the compression stays inside the `.gpose` format.

## State between ticks
None. The `.sdump` writer keeps the previous Snapshot in a `SnapshotWriterState` the caller owns.

## Threads
Types only; a published Snapshot can be read from any thread.

## Errors
Reads outside a region, a datum or a block return zero-initialized values or `nullopt`, never undefined memory. A `.sdump` with
other region sizes is refused; a file without footer is reported as cut. A `.gpose` of another version is refused, one without footer is read up to its last complete block (`IsCut`), and a block that does not decompress or does not fit its index gives a reason.

## Requirements
- Generated files are never edited by hand: change the XML and run `GenerateDatum.py` (`--check` compares byte for byte).
- The fixed size of the nine concrete types the engine allocates (Bipd 0xE00, Vehi 0xDE8, Weap 0x338, Eqip 0x210, Proj 0x258, Scen 0x1E4, Bloc 0x1B0, Mach 0x2D4, Ctrl 0x2CC) is a table in `GenerateDatum.py` (`EXPECTED_END`), and the generated Offset partition `static_assert`s `k_ComponentEnd` against it.
- No pointer or address is used to read: `Region::OriginalAddress` is only for tools and logs.
- Each region is the whole block the engine allocates for it (or the whole array), so a field read later is already in older
  recordings. A new region or a new size raises the `.sdump` version.

## Tests
`LayoutTests` (snapshot reads, bounds), `SnapshotRecordTests` (`.sdump` round trip), `PoseQuantizeTests` and `PoseFileTests` (the quantization error, the `.gpose` round trip, blocks, cut and corrupt files) in `Artemis.Tests`, and `DISABLED_PoseBench` (sizes, errors and cost over the golden recordings); the offsets are
`static_assert`ed against the generated structs.

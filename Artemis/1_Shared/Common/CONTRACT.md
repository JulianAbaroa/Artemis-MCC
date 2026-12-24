# Artemis.Common

Group `1_Shared` - pure static library - the vocabulary every other project shares.

## Responsibility
Small, game-agnostic building blocks: vectors and matrices (also the packed engine vectors inside the generated structs), geometry,
reflection, teams, zone shapes, text, hashing, byte streams, the published value (`Store`/`Snapshot`), the log port, the generic
engine sentinels (null handle, ticks per second) and the semantic ids generated from `Data/Semantic/Semantic.xml`.

## Does not
- Know anything of Blam memory or `.map` files: that is the `Blam.*` projects.
- Write files or decide where logs go: it only declares `LogSink`; the sink of the DLL is in `Services`.
- Call the operating system: it builds in the test executable without `windows.h`.

## Input and output
Types, constants and free functions. No global state.

## Public interface
Other projects may import only these modules; everything else in the project is internal.

| Module | What it gives |
|---|---|
| `Common.Engine.Type` | Sentinels and limits shared with the engine: `k_NoHandle`, `k_NoTick`, `k_NoInputUser` and `k_NoLocalIndex` (the input user and local index of a player that has none, an agent of Artemis), handle masks, `k_MaxPlayers`, `k_MaxLocalUsers`, `k_PrimaryLocalUser` (the local player the Viewer shows, whose interaction the Tick carries and who always gets a View), `k_MaxObjects`, `k_TicksPerSecond`. |
| `Common.Math.Type`, `Common.Math.System` | `Vec2/3/4`, `Matrix`, `Triangle` (fixed layout, used inside generated structs) and vector math (including the rotation of a vector by a quaternion, the move of a point by a 3x4 instance matrix and `IsFinite`, whether a vector has no NaN or infinite component). Also the pose of an object between two ticks (VW.5e, DA0330): `Pose` (position, forward, up), `PoseSource` (None, Exact, Extrapolated), `BlendPose` (blends or extrapolates, axes made unit and orthogonal again), `ResolveRenderPose` (the pose to draw: between T - 1 and T, else on from T - 2, else T - 1 as is, nothing past the snap distance or with a fraction outside 0 to 1), `MovePose3x4` (the rigid 3x4 matrix between two poses) and `MoveRowMajor3x4` (applies that move to a row-major `[R | t]` mesh instance matrix; the two layouts differ, VW.5e). `SolveTwoBones` is the two bone inverse kinematics of the whole repo: the poses of the ghosts and `Animation.Limb` use it. Rotations as quaternions, in double: `QuaternionOfRotation` (the unit quaternion of the three basis vectors of a `BoneMatrix` rotation, each made unit first, the identity when it cannot be normalized), `RotationOfQuaternion` (back to that layout) and `Slerp` (along the shorter arc, blended in a line and normalized when the two are closer than a cosine of 0.9995), and for the clips of the Animator (AN.2) `MultiplyQuaternions` (a after b), `InverseQuaternion`, `QuaternionAbout` (axis and angle), `Turn` (a vector) and `QuaternionBetween` (the smallest turn between two directions). The `.gpose` codec (`Blam.Layout`) and the player of the theater (`Blam.Runtime`) use them. |
| `Common.Geometry.System` | Ray against triangle (a distance that is not a number is out of range), and `AppendCollisionSurface` (the polygon of one surface of a collision bsp as triangles with its flags and material, shared by the model collision and the structure collision). |
| `Common.State.Type` | `Store<T>`: publish an immutable value, readers acquire a `Snapshot` without locks. `SnapshotHistory<T, Capacity, KeyOf>`: the last Capacity published values, each with a key (a tick), picked by `PickByKey` (exact, nearest before, else newest) and awaited with `WaitForKey` (always with a timeout; Publish and Cleanup wake it). `ByteBoundedQueue<T>`: queue between two threads capped in bytes (the producer waits for room; an entry alone above the cap still goes in). `BoundedQueue<T>`: queue between one producer and one consumer capped in entries (the producer waits for room up to a timeout and then gives the entry up; closing it wakes the producer; `Clear` empties it). |
| `Common.Log.Type`, `Common.Log.System` | `LogSink` port, `Log` front end (`Message(fmt, args...)`), parsing of `"[Tag] LEVEL: text"`. |
| `Common.Reflect.Type`, `Common.Reflect.System` | Field reflection and flattening to rows (inspectors). |
| `Common.Semantic.Type` | Semantic ids (kind, function, group, capabilities, events...). Generated; never edited by hand. |
| `Common.Tag.Type` | Tag names of the playable bipeds, armor abilities, pickups and powerups. |
| `Common.Team.Type`, `Common.ZoneShape.Type` | Team and zone shape enums with the game's values. |
| `Common.ZoneShape.System` | `Contains`: whether a point is inside a cylinder or box zone, with the convention of the viewer. |
| `Common.Text.System` | `WideToUtf8`, JSON escaping, text copies. |
| `Common.Dxbc.Type`, `Common.Dxbc.System` | The DXBC container of the compiled shaders of Direct3D (IN.1, DA0427, back for the instanced ghosts of R2a): `ReadDxbc` (header and table of chunks, every size checked, an error says which), `ComputeDxbcChecksum` (the modified MD5 of the format, own implementation), `DescribeDxbcError`, `FormatFourCc`. `PatchInstancing(bytes, slot, step, isOneBone)` patches a vertex shader of the format (vs_4_0 or vs_5_0, input signature `ISGN`) so that it reads the constant buffer of the slot at the offset `SV_InstanceID * step` float4: new input register with `dcl_input_sgv instance_id` (and its entry in the signature), one more temporary (or a `dcl_temps 1`), the buffer declared `CB[4096], dynamicIndexed`, `imul null, t.x, v.x, l(step)` at the start, immediate indices made relative to `t.x` and relative indices rewritten through an `iadd` before their instruction (up to 3 per instruction), or with `isOneBone` (a test of what the bones cost) kept to their immediate part and the offset, so every vertex of an instance reads its first bone; every length, the offsets of the chunks, the total size and the checksum are rewritten. It refuses (a `DxbcPatchError`, the bytes untouched) what it does not know: not a container, no shader or signature chunk (also `ISG1`), not a vertex shader, SV_InstanceID already read, no buffer at the slot, an index that is not immediate or relative, more than 3 relative palette reads in one instruction, an instruction that would pass 127 tokens, no input register left. `ValidateDxbc` checks a container the way the device would (sizes, checksum, length token, instruction lengths and operands). Data of other chunks is not interpreted. Tested against shaders compiled in the test (`DxbcTests`). |
| `Common.Json.Type`, `Common.Json.System` | Reads a JSON text (AN.2): `ReadJson` gives a tree of `JsonNode`, or the problem with its line and nothing else, and `FindItem` a value of an object by name. Writing is `JsonEscape` of `Common.Text.System`. |
| `Common.Hash.System` | CRC-32 (same as zlib) of bytes and files, and FNV-1a 64 of bytes (RE-G2d, the hash of the CPU shadow of the constant buffers of the draw capture). |
| `Common.Stream.System` | Raw reads and writes of values and rows on a stream. |
| `Common.Time.System` | Local time for file names and log lines. |

## Depends on
Nothing but the standard library.

## State between ticks
None.

## Threads
Everything is safe to call from any thread, or says otherwise in its comment. `Store` publishes and acquires without blocking.

## Errors
No exceptions. Functions that may have no result return `std::optional` or `false`.

## Requirements
- No operating system headers.
- `Vec2/3/4` keep their packed layout: generated datum and tag structs embed them.

## Tests
`MathTypeTests`, `SnapshotTests` (the `Store`), `LogTests`, `LogParseTests`, `TextTests` (against `WideCharToMultiByte`) and
`HashTests`, `JsonTests`, `DxbcTests` (the container and its checksum against shaders compiled in the test, skipped without d3dcompiler_47.dll) and `PoseInterpolationTests` (the pose between ticks), in `Artemis.Tests`.

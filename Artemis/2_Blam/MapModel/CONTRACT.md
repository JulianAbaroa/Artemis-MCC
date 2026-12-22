# Artemis.Blam.MapModel

Group `2_Blam` - pure static library - what Artemis needs from a map, built once per map and frozen.

## Responsibility
From the raw tag catalog of `Blam.Map`, builds the static model of the loaded map: the definitions (the gate to tag fields: a field
enters when someone reads it), the world (object to model to collision, region states, model links, the hierarchy rays are cast
against), the vitality layout of every model with damage sections, and the resolver of the game's tag handles.

## Does not
- Read game memory or know live objects: that is `Blam.Runtime`.
- Read the file: that is `Blam.Map`. Nothing outside this project reads raw tag structs.

## Input and output
- Input: a loaded `Blam::Map::Layer`.
- Output: the stores of `Blam::MapModel::Layer` (`DefinitionsStore`, `WorldStore`, `VitalityStore`), frozen once built, and
  `TagResolverService`.

## Public interface
Other projects may import only these modules; everything else in the project is internal.

| Module | What it gives |
|---|---|
| `Blam.MapModel.Layer` | The facade: stores, builders and the tag resolver; `Cleanup()` forgets the map. |
| `Blam.MapModel.Definitions.Type`, `Blam.MapModel.Definitions.State` | `DefinitionsStore::GetMapId` is the `MapId` of the scnr of the loaded map (0 without one). Resolved definitions by tag group (object, model, damage, level...). The instant responses of a model name their damage effect and the damage effect carries its radius (DA0259). `DefinitionsStore::ModelOf` gives the model tag of a crate or a scenery. A structure bsp carries its render triangles and its collision triangles in world space (`Sbsp::CollisionGeometry`: structure and placed instanced geometry, with the surface flags and the global material index of each triangle, DA0272). The phantom types of a physics model carry the `k_PhantomIgnores*` bits of their flags (DA0098). The biped definition also gives the camera height standing and crouched and the node of the head (F4.B). |
| `Blam.MapModel.Definitions.Reflect` | Reflection of the definitions, for the inspector. |
| `Blam.MapModel.World.Type`, `Blam.MapModel.World.State`, `Blam.MapModel.World.System` | Links of the world and the raycaster, which casts against the collision of the structure bsps (DA0272). The hit carries the surface flags and the global material. `BuildBoundsBvh` builds the same hierarchy over any boxes, `RefitBoundsBvh` fits its boxes to moved boxes of the same primitives keeping the topology and `BoundsBvhArea` measures its quality (DA0298, DA0302). `RayEntersNode` (inline, SSE, over a `RayLanes`) is the box test of every traversal (DA0306). `Raycaster::Cast` rejects a ray whose origin, direction or range is NaN or infinite before it looks at the hierarchy (RV.1). |
| `Blam.MapModel.Vitality.Type`, `Blam.MapModel.Vitality.State` | Vitality layouts by model. |
| `Blam.MapModel.Tag.System` | `TagResolverService`: handle to name and group, `HasColl`/`HasHlmt`/`HasMode`. |

## Depends on
`Common`, `Blam.Map`.

## State between ticks
None: rebuilt for every map, read-only in between.

## Threads
Built on the AI thread when the map loads; afterwards read from any thread without locks (the stores assert they are frozen).

## Errors
A missing or inconsistent tag leaves its field empty with a WARNING; a map is never aborted as a whole. The resolver returns an
invalid `TagInfo` when no map is loaded or the salt does not match.

## Requirements
The only door to raw tags for the rest of the system.

## Tests
`MapModelTests` (forge_halo and shared: load lines, known definitions, every handle of the index, `ScnrBuilder` copies the `MapId` of the scnr), `TagResolverTests` (hand-made
index, no `.map`) and `ObjectKindTests`, in `Artemis.Tests`.

# Artemis.Animation

Group `3_Domain` - pure static library - animation clips for the actors of the Animator: reads them, plays them on a skeleton, gives node matrices and imports `.bvh` files.

## Responsibility
- Skeleton: reads `Data/Skeletons/*.json` and joins it to a model by the names of its nodes (a `Rig`).
- Clip: the `.gclip` files (JSON, DA0468), read with the place of every mistake and written back.
- Bvh: the `.bvh` files other tools write, read whole with the line of every mistake.
- Retarget: the clip that moves the model as a `.bvh` moves its performer, by the humanoid slots both have.
- Feet: holds the standing feet of an imported clip in their place, bending the legs.
- Limb: the two bone inverse kinematics of an arm or a leg in a pose, for Feet, for Edit and for the contacts of Correction.
- Edit: what the editor of poses of the Animator does to a pose.
- Correction: what is changed of a clip without writing it, kept in a file of its own and put on after the clip is sampled.
- Contact: says how far a part of the body goes into another in a pose, with the mesh of the model.
- Player: the time of a clip (loop, speed), its pose at a time, the blend of two poses with a mask per node, and the node matrices in world space.

The turn of a bone is relative to its parent and to its rest pose, and it is written in the axes of the model at rest (x forward, y left, z up), not in the axes
of the bone. That is what makes a clip readable, the same for every model with that skeleton, and what the importer produces.

## Does not
- Read files, the game or a clock: the caller passes the text, the rest pose of the model and the seconds.
- Know the engine: no tag, string id or object handle. The caller resolves the names of the nodes.
- Choose which actor plays what, or draw.
- Correct a pose whose parts touch: it says so, and a person decides.

## Input and output
- Input: the text of a skeleton and of a clip, the names, parents and rest pose (`BoneMatrix` in model space) of the nodes of a model, and seconds.
- Output: a `BoneMatrix` per node in world space, the same as `GhostObject::Nodes` carries.

## Public interface
Other projects may import only these modules; everything else in the project is internal.

| Module | What it gives |
|---|---|
| `Animation.Skeleton.Type` | `SkeletonDefinition` (the file), `Rig` (a model joined to it: names, parents, rest, roles, humanoid slots, twist nodes, the nodes it misses), `NodeRole`, `k_NoNode`. |
| `Animation.Skeleton.System` | `ParseSkeleton`, `BindSkeleton` (once per model), `FindNode` (by name), `FindSlot` (by humanoid slot). |
| `Animation.Clip.Type` | `AnimationClip`, its `ClipTrack` of keys or samples with a `TrackCurve` (linear, smooth, cubic), `k_ClipVersion`. |
| `Animation.Clip.System` | `ParseClip`, `FormatClip`, `TurnOfDegrees`. |
| `Animation.Player.Type` | `ClipBinding` (the nodes of the tracks in a rig), `NodePose` (the turn of each node and the offset of the hips), `BodyPart`. |
| `Animation.Player.System` | `BindClip` (once per clip and model), then per frame `ClipTime`, `SampleClip`, `BlendPoses` with `MakeMask` (whole body or waist up) and `ComposePose`. `MakeRestPose` is the rest. |
| `Animation.Limb.Type`, `Animation.Limb.System` | A pose in the space of the model (`MeasurePose`) and one limb of it (`FindLimb`, `LimbOf`, `LimbFrame`): `ReachLimb` takes its end to a place, `SwingLimb` turns the elbow or the knee with both ends still, and `LocalTurnsOf` gives the turns of a `NodePose` back. |
| `Animation.Edit.Type` | `EditBone` and `k_EditBones` (the bones the editor offers, no twist nor armor), `BoneAxes`, `BoneAngles`. `BodySide`, `LimbKind`, `Finger`, `FingerBend` and `k_HandShapes`, the table of the shapes of a hand of `Data/README.md`. |
| `Animation.Edit.System` | `AxesOf`, `AnglesOf`, `TurnOf`: the turn of a bone as forward, sideways and twist, which read back the same and never jump under half a turn. `MakePoseClip`: a pose as a loop with one key per bone, which any player of clips can hold. `PoseHistory`: undo and redo. `EndOfLimb`, `MoveLimb` and `SwingElbow`: a hand or a foot by its place. `BendOf`, `BendFinger` and `ShapeHand`: the fingers. `CopySide` and `MirrorPose`. |
| `Animation.Correction.Type` | `CorrectionList` (the file): `ClipCorrection` with its kind (`Add` turns some more, `Replace` takes the place of the clip, `Contact` holds a hand or a foot at a place of the model), its `CorrectionSpan` in seconds of the clip and its keys. `BoundCorrections`: the list joined to a model. |
| `Animation.Correction.System` | `ParseCorrections`, `FormatCorrections`, `BindCorrections` (once per list and model), `CorrectPose` (after `SampleClip`, every frame), `AddCorrection` and `AddKey`, which make the clip have a pose at a second exactly, `PlaceOf` for a contact and `FindMiss`, how far it stays from its place. |
| `Animation.Bvh.Type` | `BvhMotion` (joints, channels in any order, frames), `BvhPose` (places and turns of the joints in a frame). |
| `Animation.Bvh.System` | `ParseBvh`, `OffsetPose` (the pose of the offsets, usually a T pose), `FramePose`. |
| `Animation.Retarget.Type` | `NameConvention`, `RetargetOptions` (name, loop, up axis, rest frame, part of the file), `RetargetResult` with what was not mapped. |
| `Animation.Retarget.System` | `ParseNames` (`Data/Skeletons/humanoid_names.json`), `Retarget`, `RemoveTravel` (a walk in its place) and `CloseLoop` (the end of a loop goes on in its beginning). Only for tools: the player never needs them. |
| `Animation.Feet.Type` | `PlantOptions` (when a foot is standing), `PlantResult`. |
| `Animation.Feet.System` | `PlantFeet`: the same sampled clip with the feet still while they stand and never under the floor. Only for tools, once per import. |
| `Animation.Contact.Type` | `SolidPart`, `SkinVertex`, `ContactBody` (a mesh ready to look for contacts), `ContactReading`: a `PartContact` per pair of parts and how deep each triangle is. |
| `Animation.Contact.System` | `MakeContactBody` (once per model, tenths of a second), then per pose `FindContacts`. `SkinMesh` gives the vertices of a pose, `PartOf` and `PartName` the part of a node. |

## Depends on
`Common`, `Blam.Layout` (only the `BoneMatrix` and the limit of nodes of a pose).

## State between ticks
None: the caller keeps the clip, its binding and the time of each actor.

## Threads
Pure functions, safe from any thread. `SampleClip`, `BlendPoses` and `ComposePose` allocate one vector per call or two.

## Errors
No exceptions. A text that cannot be read gives nothing but its problem (never half a clip). A bone the model does not have goes to `ClipBinding::Missing` and the
other tracks play. `ComposePose` gives false and writes nothing when the rig is not valid or the sizes do not match.

## Requirements
- The rest pose of a rig is the one of the render model the actor is drawn with.
- A new field of the `.gclip` raises `k_ClipVersion`: a field that is not known is refused. The same goes for the corrections and `k_CorrectionVersion`.
- A new family of joint names is a new convention in `Data/Skeletons/humanoid_names.json`, not code.
- Test `.bvh` files are written by the tests: no animation of others is in the repo.

## Tests
`AnimationSkeletonTests`, `AnimationClipTests`, `AnimationPlayerTests`, `AnimationBvhTests`, `AnimationRetargetTests`, `AnimationFeetTests`, `AnimationEditTests`, `AnimationCorrectionTests` and `AnimationContactTests` in
`Artemis.Tests`, on a small body made by hand and on the 82 nodes of the spartan, whose rest pose comes from `forge_halo.map` (skipped without it).
`AnimationClipLibraryTests` plays every clip of `Data/Animations`. `Tools/clip.py` draws clips, checks their contacts and imports `.bvh` files with `DISABLED_ClipTool` of the same exe.
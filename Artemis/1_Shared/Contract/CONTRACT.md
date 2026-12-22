# Artemis.Contract

Group `1_Shared` - pure static library, generated - the layout C++ and Python share over the bridge.

## Responsibility
The binary contract of the bridge with the Python client: the POD structs of the `BridgeTick` (players, entities, the match with
its round, team scores, round time, round limit and score to win, the flags `BridgeObjective` and the stands `BridgeStand` of a capture game, the weapons `BridgeWeapon`, the projectiles `BridgeProjectile` the explosives `BridgeExplosive`, the lifts `BridgeLift` and the views `BridgeView` of the agents, the events with both
sequences) and the `BridgeAction` (v2, VW.9c.3 D, DA0365: `PlayerHandle`, `DecisionTick` and one `BridgeAgentInput`: the move axes, the look of the window in radians, and `Level` and `Edge`, one bit per control, in the order of `AgentControl`; the buttons, lanes, absolute yaw and pitch, throttle and requests of v1 are gone, with no compatibility), their constants, a `static_assert` per offset, the layout as JSON and its hash (`k_BridgeLayoutHash`), which Python compares with its own. `BridgeTickHeader` carries the imitation block (DA0364): `PossessedPlayer` (handle of the bot the user possesses, `NoHandle` when none) and `PossessedInput`, a `BridgeAgentInput` reduced from the last closed window of what the user did with it (zero without possession). `RequestTurnLimit` of the control block is the most radians per tick and per axis the look of each agent may ask. The control block carries the requests of the client that Artemis answers with a sequence and a result: end of round, and the match setup (LS.2, DA0286): one request, `RequestSetup` (counter) with `RequestSetupFields` (mask `k_BridgeSetupPreset`, `k_BridgeSetupMap`, `k_BridgeSetupRoster`), `RequestSetupPreset`, `RequestSetupMap` and `RequestSetupRoster` (a `BridgeRoster`: bots of each team and the auto ones), echoed in `SetupSequence` (written last) with `SetupResult` (`BridgeSetupResult`), `SetupRound`, `SetupReason` (64 bytes ASCII, no end zero when full), `ActivePreset`, `ActiveMap`, `ActiveRoster` and `ActiveHasRoster`. The one result is the one of the preset, the map and the roster together: nothing of a rejected request was applied.

The `BridgeTickHeader` also carries the timeline of a decision (P.3 C, DA0373): QPC marks (`CaptureQpc`, `AiStartQpc`, `AiEndQpc`, `FlattenStartQpc`, after `PublishQpc`) and the Need block (`NeedDecision`, `NeedQpc`, `NeedEndQpc`, `NeedFlags` of `BridgeNeedFlag`), all 0 in a `.tdump`. `PossessedPlayer` and `PossessedInput` stay the last two fields.

## Does not
- Flatten a tick or decode an action: that is `Bridge.Codec`.
- Open shared memory or talk to the client: that is `Bridge.Transport`.
- Get edited by hand: `Tools/TagTranspiler/GenerateBridge.py` writes it from `Data/Bridge/Bridge.xml`, together with
  `Agent/artemis/bridge_layout.py` (numpy dtypes with the same offsets).

## Input and output
Types and constants.

## Public interface
Other projects may import only these modules; everything else in the project is internal.

| Module | What it gives |
|---|---|
| `Contract.Bridge.Type` | Bridge structs, enums and constants, `k_BridgeLayoutVersion`, `k_BridgeLayoutHash`, `k_BridgeLayoutJson`. |

## Depends on
`Common`.

## State between ticks
None.

## Threads
Not applicable (types only).

## Errors
A client built for another layout sees a different hash and refuses to connect.

## Requirements
- One source: only `GenerateBridge.py` writes this project and the Python module.
- The layout changes only on purpose: every `.tdump` embeds the JSON of the layout it was written with.
- Flags and stands are two structs and not one block with a kind: a stand has three fields and a flag ten. Both arrays hold
  `k_BridgeMaxObjectives` (8) rows, the team arrays of the match `k_MaxTeams` (8), and the header carries the counts in use.
- Weapons and projectiles hold `k_BridgeMaxWeapons` and `k_BridgeMaxProjectiles` (256) rows each, after the events; the header carries
  `WeaponCount` and `ProjectileCount` and the flags `WeaponsTruncated` and `ProjectilesTruncated` tell when rows were cut.
- Explosives hold `k_BridgeMaxExplosives` (64) rows after the projectiles (DA0259): radius and damage of the explosion of the tags; the
  header carries `ExplosiveCount` after `MapId` and the flag `ExplosivesTruncated` tells when rows were cut.
- Lifts hold `k_BridgeMaxLifts` (64) rows after the explosives (DA0261): up to `k_BridgeMaxLiftStages` (3) stages of the tag (`BridgeLiftStage`: marker
  position and direction in the world, the push along it and toward its axis, who it affects) and the measured exit of the last biped
  (`HasExit`, `ExitTick`, `ExitBiped`, `ExitVelocity`). The header carries `LiftCount` after `ExplosiveCount`, in the padding it already had, and the
  flag `LiftsTruncated` tells when rows were cut.
- Views hold `k_MaxPlayers` (16, `MaxPlayers` of Bridge.xml) `BridgeView` rows after the lifts (F4.7, DA0307, DA0369): `Views[i]` is the View of `Players[i]`, same rows and same order, and the rows
  from `PlayerCount` on are zero (padding included, as the determinism requirement asks). `BridgeView` copies `Views::View::Type::View` field by field, with the same names
  and the same order: `Head`, `Self` (with `Weapons[k_BridgeViewWeaponSlots]`), `AimHit`, `RayOrigin`, `ProbeYaw`, `Rays[k_BridgeViewRayCount]`, `Others[k_MaxPlayers]`,
  `Flags[k_BridgeViewFlags]`, `SoundCount`, `Sounds[k_BridgeViewSounds]`, `NoticeCount` and `Notices[k_BridgeViewNotices]`, in world space and world units.
  `Vec3` is `BridgeVec3`, `BridgeView.Interaction` (F5.1 A, DA0371) is the `BridgeViewInteraction` {`Kind` (`BridgeInteractionKind`), `Detail`, `TargetHandle`, `TargetFunction`, `TargetSubtype`} right after `Self` (`BridgeView` 1652 -> 1664 bytes, layout hash `0x3BBCD83EA7ACD91E`), `bool` is `u8` (`BridgeViewFlag.HasFlag`, right after `CarrierRow`: the flag exists in this tick, false while the engine recreates it and only `StandPosition` is filled, DA0370), and the enums are `BridgeViewMode` (note that `Full` is 0 and `HumanLike` 1), `BridgeViewRelation`, `BridgeViewSoundKind`,
  `BridgeViewFlagSide`, `BridgeHitKind` and the flags `BridgeViewChannel` (the field `Channels` keeps the raw integer), with the values of the types of `Views`
  (`Bridge.Codec.Flat.System` asserts every value and every constant, because Contract cannot depend on Views). `None` is reserved in Python, so the members that are `None`
  in Views are `NoRelation`, `NoSide` and `Miss`. The ground, the powerup, the team, the function, the flag state and the event kind reuse `BridgeGround`, `BridgePowerup`
  and the `semantic=` ids of `Semantic.xml`. `Vitality` and `Shield` of `Self` and `Others` pass as they are, NaN included. `Radar` of `Channels`, `Elevation`, `Sounds` and
  `Notices` are zero until F4.6, F4.5 and F4.6 fill them. The header carries `ViewCount` (equal to `PlayerCount`) and `ViewMask` (bit i is `Views[i].Head.IsComputed`, i being
  the ROW of `Players`, not the player table index, so Python does not translate). `BridgeView` is 1652 bytes (about 12% padding, kept so the fields follow the type of Views)
  and `BridgeTick` grows from 245888 to 273408 bytes. `BridgeEvent` ends with `Position` (`BridgeVec3`, world) and `Amount` (`f32`), zero until F4.5 (DA0314-DA0316): 36 to 52 bytes.
  `BridgeClientControl.RequestViewMode` (u8, 0 = HumanLike, 1 = Full) takes padding that was there, and Artemis ignores it until F4.8 (DA0321).
- The header also carries the `MapId` of the scnr of the loaded map (engine id, 0 while no map).
- Each player row carries `RespawnTicks` (ticks left until it respawns, 0 while alive), right after `BipedHandle`: it takes the 2 bytes of padding
  the u8 block already had, so the layout adds 4 bytes per player and no new padding.
- Each player row carries `Traits` (`BridgePlayerTraits`, 72 bytes, DA0262): the traits the engine applies to the player in that tick, decoded (multipliers as
  floats, `RadarRange` in meters, bools as 0/1, the enums of Bridge.xml, raw grenade counts, camo and weapon/ability indices). It sits right before
  `AppliedDecision` and fills no padding: the row grows from 136 to 208 bytes. It is valid also when `HasBody` is 0. `BridgeMatch` adds the respawn, round
  and powerup settings of the game variant (`RespawnTimeTicks`, `SuddenDeathTicks`, `GracePeriodTicks`, `PowerupDurationTicks[3]`, `LivesPerRound`,
  `TeamLivesPerRound`, `RoundsToWin`), all 0 without a usable variant.
- Each player row carries the active custom powerup (DA0263): `Powerup` (`BridgePowerup`: 0 `NoPowerup`, 1 red, 2 blue, 3 yellow, named so because `None` is reserved in Python) after `IsAlive` and `PowerupTicks`
  (ticks left counting the current one, 0 without powerup) after `RespawnTicks`. Both are valid when `HasBody` is 0. `BridgePlayer` grows from 208 to 216 bytes
  (2 bytes of padding before `CameraPosition` and 4 before `AppliedDecision`, the 5 new bytes cannot fill the old 3).
- Each player row carries the ground and the crouch of its body (DA0260): `Ground` (`BridgeGround`), `IsGrounded` and `IsCrouching` after `IsAbilityActive`
  (13 u8 and 3 bytes of padding), and `AirborneTicks`, `GroundObject`, `CrouchFraction` and `OwnVelocity` after `TicksSinceDamage`. They fill the
  4 bytes of padding that sat before `AppliedDecision`, so the row grows 24 bytes. All of them are 0 without a body.

## Tests
The `static_assert` of every offset (at compile time). `Tools/Tests/test_generators.py` and `test_components.py` check that the
generator writes this project. `ReplayTests.Recordings` compares the flattened output byte for byte.

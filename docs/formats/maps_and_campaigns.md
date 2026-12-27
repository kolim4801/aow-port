# Age of Wonders (1999) Maps, Campaigns, and Savegames Format Specification

See [storage_stream.md](storage_stream.md), [ruleset_pfs_hss.md](ruleset_pfs_hss.md), and [audio.md](audio.md). All multi-byte integers are little-endian.

## 1. File Types, Outer Framing, and Auxiliary Sub-Streams

Scenario (`.HSM`), campaign scenario (`.CSM`), tactical arena (`TCMaps/*.HSM`), and savegame (`.SAV`) files use an outer CFS zlib container: `CFS\0`, a compression-level byte, and a zlib payload. See [storage_stream.md](storage_stream.md).

The decompressed stream begins with a 16-byte outer header:

| Offset | Type | Meaning |
|---|---|---|
| `0x00` | `u32` | Header size, 16 |
| `0x04` | 4 bytes | Magic `HSM\0` |
| `0x08` | `u32` | Reserved, zero |
| `0x0C` | `u32` | Map class: `0x00020011` (`TAoWHSMap`) for strategic maps, campaign scenarios, and savegames; `0x00220100` (`TAoWCombatMap`) for tactical arenas |

At `header_size`, the three-byte storage-stream root wrapper `01 00 00` precedes the root object's `TPropertyTable`. Savegames use the same container and `TAoWHSMap` schema as `.HSM` and `.CSM` files. `TAoWHSMap` property 31 (`0x1F`) is 1 for editor-only saves, which omit viewport coordinates, turn timers, event logs, army destinations, and sign read masks; it is 0 for active runtime or scenario state.

`TSaveGameTE` (`0x00021114`) property 15 is an `rwString` save filename. PBEM `TEmailGame` (`0x00021700`) has properties 20 and 23 as strings and 21, 22, and 24 as `i32` values.

Campaign files (`.CAM`) are uncompressed, unframed raw `TEStorageStream` data: the three-byte `01 00 00` wrapper, a `u32` class ID `0x00225000` identifying an application subclass of `TAoWCampaign`, and the root `TPropertyTable` at offset 7. Active campaign saves embed a complete CFS-compressed `.HSM` savegame: `TAoWCampaign` property 5 is its `i32 byte_len`, and property 6 is `rwData(byte_len)`. Unstarted `.CAM` templates omit both properties.

Auxiliary `rwStreamProc` sub-streams use these encodings:

| Type | Encoding |
|---|---|
| `TByteList` | Read a `u8 rle_marker` and `i32 total_count`. Until `total_count` bytes have been emitted, read `u8 b`: if it equals the marker, read `u8 run_len` and append that many copies of the marker; otherwise append `b`. |
| `TBitList` | Read `u8 default_or_flags`, `i32 bit_count`, then `(bit_count + 7) >> 3` packed bitfield bytes. |

## 2. Hex Grid Architecture

`THSMap` (`0x00010200`) is the base of `TAoWHSMap` and `TAoWCombatMap`.

| Property | Encoding and meaning |
|---|---|
| 1 | `rwChildren`; child key 6 is `TMapContainer` (`0x00010103`). |
| 2 | `rwString` ruleset path, for example `RELEASE\RELEASE.HSS`; skipped in mode `0x04`. |
| 3 | `rwByte`, sign-extended to `i32`: viewed layer, 0 surface, 1 underground, 2 deep caverns. |
| 4–6 | `i32` viewport X, Y, and Z/level camera position; zeroed when property 31 is 1. |

`TMapContainer` (`0x00010103`) properties 3 and 4 are `u8` width and height, and property 5 is `u8` level count, 1–3. Property 1 is `rwChildren`, with levels keyed from 0 through `LevelCount - 1`. A level can be `TMapLevel` (`0x00010102`), `TAoWMapLevel` (`0x00020013`), or `TAoWCombatMapLevel` (`0x00220102`).

Each level has `u8` width, height, and level index in properties 3, 4, and 5 respectively. Level indices 0, 1, and 2 designate surface, underground, and deep caverns. Property 6 opens a property stream containing a sequential `rwEObjectStream` array of exactly `Width * Height` cells in row-major order: Y varies in the outer loop, X in the inner loop, and the linear index is `y * Width + x`. Each cell begins with a `u32 cell_size` followed by that many bytes containing its `TPropertyTable`.

`TMapField` (`0x00010101`) and `TAoWMapField` (`0x00020012`) contain stacked map objects in properties 50 (`0x32`), 51, 52, and onward, each encoded with `rwCreateEObject`. `TAoWMapField` additionally has property 4, an `rwWord` (`u16`) carrying per-hex flags and the player explored-visibility bitmask.

## 3. Map Object Hierarchy

`TMapObject` (`0x00010156`) property 1 is an `i32 ResourceID` matching `TEResource` property 1 in `Release.hss` container 5 or `comb_res.pfs`. Resource-driven tiles have no `ReadWrite` override beyond `TMapObject` or `TMultiHexMO`. Terrain type, road and river connectivity, elevation, and bridge orientation derive from `ResourceID`.

| Resource-driven class | Class ID | Notes |
|---|---|---|
| `THexagon` | `0x00020152` | |
| `TBorderHexagon` | `0x00020557` | |
| `TAoWWaterHexagon` | `0x0002073D` | |
| `TIsometricHexagon` | `0x0002016D` | |
| `TUpperIsometricHexagon` | `0x00020170` | Underground solid rock |
| `TLowerIsometricHexagon` | `0x00020172` | |
| `TRoad` | `0x00020164` | |
| `TBridge` | `0x00020174` | |
| `THexagonBridge` | `0x0002087A` | |
| `TTerrainMO` | `0x00020166` | |
| `THillMO` / `TMountainMO` | `0x00020168` | |
| `TRaisedMountain` | `0x0002016A` | |

| `TOverlayObject` | `0x0002009C` | |
| `TPad` | `0x00020106` | |
| `TCrop` | `0x0002036A` | |
| `TFire` | `0x0002077E` | |
| Tactical tiles | `0x00220500`, `0x00220502`, `0x00220136`, `0x00220166`, `0x00220504`, `0x00220506`, `0x00220512`, `0x00220528` | |

Visual inspection of `Images/Mountain/MOUNTAIN.ILB` identifies 30 slots in six
groups of five: desert (0–4), grass (5–9), snow (10–14), plains (15–19),
wasteland (20–24), and underground rock (25–29). Within each group, the
first three images depict hills and the last two depict mountain peaks.

`TMultiHexMO` inherits `TMapObject` and adds `u8` anchor X and Y in properties 3 and 4. `TStructure` (`0x0002034A`) inherits `TMultiHexMO`; its property 0 is `u8` state, property 98 (`0x62`) is an `i32` structure ID or variant, and property 99 (`0x63`) is `rwByteEx(default=0xFF)`. `TPlayerStructure` (`0x0002034C`) adds property 5, a `u8` owning player index from 0 to 11, with 0 independent; property 6, a per-player visited/seen `TBitList`; and property 7, a `u8` sub-status.

`TCity` (`0x00020108`) inherits `TPlayerStructure`:

| Property | Encoding and meaning |
|---|---|
| 12 | `rwString` city name |
| 13 | `u8` race index 0–11, default `0xFF` |
| 15 | `rwData(1)` `TWallType`: 0 none, 1 wood, 2 stone |
| 16 | `u8` upgrade/size level, default 1 |
| 18 | `rwEObject` `TProductionControl` |
| 22 | `rwData(1)` state flags: bit 0 razed, bit 3 rebellion/independent override |
| 27 | `rwData(1)` `TDefendersGenerateMode`, 0–4, default 3 |
| 29 | `rwEObject` `TCityEnchantment` list; each `TCityEnchantment` (`0x000202EC`) adds property 20, `rwData(1)` `TCityEnchantmentID` 0–3, and property 21, `i32` |

`TProductionControl`, used in `TCity` property 18 and `TProductionPlace` property 8, stores `rwEObject` production settings, queue, and available `TUnitProduction` entries in properties 20–22. Property 23 is `rwData(1)` `TProductionControlStatus` 0–2, and property 24 is `rwBool`. `TProductionSettings` has `i32` properties 10–11, `u8` properties 12–14, `i32` properties 15–16, property 17 as an `rwCreateEObject` active `TProductionItem` with `i32` properties 20–22, and `i32` properties 18–19. `TUnitProduction` (`0x00020299`) has an `i32` unit resource ID at property 20 and an `rwBool` enabled value at property 21.

| Structure or event | Class ID | Properties |
|---|---|---|
| `TProductionPlace` | `0x000203BA` | 8: `TProductionControl`; 9: `TProductionPlaceDefendersMode` 0–4; 10: `TProductionPlaceMode` 0–1. |
| `TExplorationSite` | `0x000203C1` | 5: defender units, `rwEObject`; 6: `TDefendersMode` 0–4. |
| `TItemExplorationSite` | `0x000203F3` | 8: reward `TItem` list, `rwEObject`; 9: `TItemGenerateMode` 0–4. |
| `TDungeon` | `0x0002032A` | 8: prisoner units, `rwEObject`; 9: `TPrisonersMode` 0–4. |
| `TCave` | `0x0002037E` | 6: `TCaveEntrance` 0–2. |
| `TSign` | `0x00020102` | 7: `rwStrings` text; 8: per-player read-mask `TBitList`, omitted in editor mode. |
| `TTeleport` | `0x00020104` | 7–9: `u8` destination X, Y, and level; 10: `rwData(1)` mode. |
| `TFlagEvent` | — | 30: `i32` event ID; 31: `TFlagEventTriggerMode` 0–1. |
| `TFlagMessageEvent` | `0x0002056D` | Adds 40: `rwStrings` body; 41: `rwString` title. |
| `TTutorialMessageEvent` | `0x0002056B` | Adds 40: `rwStrings` body. |
| `TMoveOnEvent` | — | 30: `i32` event ID; 31: `u8` trigger flags. |
| `TChangeSongMoveOnEvent` | `0x0002054B` | 40: `rwString` `.IT` path. |
| `TPlaySampleMoveOnEvent` | `0x0002055D` | 40: `rwString` `.WAV` path. |
| `TShowMessageMoveOnEvent` | `0x0002054D` | 40: `rwStrings` text. |
| `TItemHS` | `0x00020271` | 4: `rwEObject` `TItem`; 5: `rwData(1)`. |

## 4. Armies, Units, Heroes, and Leaders

`TUnitHS` (`0x00020214`) property 9 is a `u8` facing direction; when it is 0 outside bit-`0x20` mode, it defaults to 3. `TArmyHS` (`0x00020217`) is placed in a `TAoWMapField` at property 50 or later, inherits `TUnitHS`, and stores an `rwEObject` `TArmy` at property 10.

`TArmy` (`0x00020216`) has these properties:

| Property | Encoding and meaning |
|---|---|
| 1 | `rwChildren`, up to eight `TUnit` (`0x00020213`), `THero` (`0x00020230`), or `TLeader` (`0x00020232`) children |
| 4 | `u8` owning player index |
| 5–7 | `u8` hex X, Y, and level, default `0xFF` |
| 8–10 | `u8` destination X, Y, and level; omitted in editor mode |
| 11 | `rwData(1)` status/behavior |
| 12 | `rwData(1)` flags; bit 2 is cleared on load |
| 13 | `rwData(1)` move/AI flag; omitted in editor mode |

`TAbstractUnit` inherits `TAbilityOwner` properties 2, 3, 49, and `50 + id`. Its property 4 is `i32` state, 5 is `rwIntegerEx(-1)` unique unit ID, 6 is `u8` remaining move points, 47 (`0x2F`) is `u8` owning player index, and 48 (`0x30`) is an `rwCreateEObject` legacy AI/group controller.

`TUnit` (`0x00020213`) inherits `TAbstractUnit`. Properties 7, 8, and 9 are `u8` current HP, XP/medal progress, and morale/status. Property 10 is an `rwWord` signed `i16` `UnitResourceIndex` into `Unitres.pfs`, or -1 if null.

`THero` (`0x00020230`) inherits `TAbstractUnit`:

| Property | Meaning or encoding |
|---|---|
| 7 | Face index |
| 8 | `HeroResourceIndex` |
| 9 | Legacy XP |
| 10 | Name |
| 11 | Nickname |
| 12 | Race |
| 13 | Casting points |
| 14 | `i32` |
| 15 | `TUnitGender` |
| 16–21 | Upgraded attack, defense, damage, HP, moves, and resistance deltas, respectively |
| 22 | Level |
| 23 | `rwBool` |
| 24 | Experience |
| 25 | `rwData(1)` |
| 26 | `i32` |
| 27 | `u8` |
| 29–30 | `u8` |
| 31 | `i32` |
| 33 | `rwBool` |
| 34 | `i32` |
| 35 | `rwIntegerEx(-1)` library hero ID |
| 36 | Equipped `TItemArray` |
| 37 | Backpack `TItemArray` |
| 38 | Library name |
| 39 | Spent skill-point offset |

`TLeader` (`0x00020232`) inherits `THero` and adds property 45 (`0x2D`), `rwByteEx(default=5)`, and property 46 (`0x2E`), a `TByteList` of magic sphere picks/levels.

## 5. Strategic Map Root (`TAoWHSMap`), Players (`TPlayer`), Races (`TRace`), Diplomacy, Magic, and Setup

`TAoWHSMap` (`0x00020011`) inherits `THSMap` properties `1..6`.

| Property | Encoding and meaning |
|---|---|
| 7 | `rwString` map title |
| 11 (`0x0B`) | `rwStrings` scenario description |
| 12 (`0x0C`) | `rwStrings` notes/victory description |
| 13 (`0x0D`) | `rwData(1)` `TIndependentAIMode` 0..3 |
| 16 (`0x10`) | `u8` active/seated player index |
| 17 (`0x11`) | `rwData(1)` `TVictoryCondition` 0..3 |
| 18 (`0x12`) | `TByteList` victory target flags |
| 19 (`0x13`) | `i32` victory target value |
| 20 (`0x14`) | `rwString` custom text/song |
| 21 (`0x15`) | `rwEObject` `TPlayerList`: `TPlayer` `0x00020020` children keyed `0` for Independent and `1..N` for factions |
| 22 (`0x16`) | `rwEObject` `TRaceList`: 12 `TRace` `0x00020202` children |
| 23 (`0x17`) | `rwBool` |
| 24 (`0x18`) | `rwEObject` `THeroControl`, skipped when `mode & 0x08` |
| 25 (`0x19`) | `rwString` author/scenario metadata |
| 26 (`0x1A`) | `rwBool` |
| 27 (`0x1B`) | `u8` day/turn parameter |
| 28 (`0x1C`) | `i32` PRNG seed / unique map ID |
| 29 (`0x1D`) | `rwEObject` `TSetupSettings`, skipped in modes `0x04`, `0x08`, and `0x40` |
| 30 (`0x1E`) | `rwEObject` `TItemControl`; unowned items are stored at sequential properties `10, 11, ...` via `rwCreateEObject` |
| 31 (`0x1F`) | `rwData(1)` editor-save flag `0`/`1` |
| 34 | `rwData(1)` `TGameType` 0..2 |
| 35 | `rwData(1)` `TPlayMode` 0..2 |
| 36 | `i32` |
| 37 | `rwData(1)` `TTacticalCombatAvailability` 0..2 |
| 38 (`0x26`) | `rwEObject` `TUnitControl`; property `10` is the `i32` next unique unit ID, at least 1 |
| 39 | `rwData(1)` `TTurnOrderMode` 0..2 |
| 40 (`0x28`) | `rwEObject` `TGlobalMagicControl`: property `10` active enchantments `rwEObject`, `11` `i32`, and `0` `rwData(36)` global sphere/effect counters |
| 41 | `rwIntegerEx(default=5)` |
| 42 (`0x2A`) | `rwEObject` `TTextControl` containing scenario-local `TTextControlItem` `0x0002029A` children |
| 43 (`0x2B`) | `rwEObject` `TAoWMapCampaignSettings`: property `20` `i32` transfer point budget; `21..22` `i32` gold/mana transfer limits; `23` `i32` maximum hero level or `-1` for unlimited; `24` `rwBool` |
| 44 (`0x2C`) | `rwEObject` `THeroControl`; property `20` is `THeroLibrary` |
| 45 | `rwData(1)` |
| 46..47 | `i32` victory gold/mana thresholds, observed 5000 |
| 48..49 | `rwBool` |
| 50 | `rwEObject` AI/combat control |
| 51..52 | `i32` turn timer limits |
| 53 | `rwBool` |
| 54 | `rwEObject` `TStructureControl`, properties `20, 21` `i32` |
| 55 | `i32` turn time left, omitted when property `31 == 1` |
| 56 | `rwEObject` event/dialog manager |
| 58 | `i32`, omitted when property `31 == 1` |
| 59 | `rwBool` |
| 60 | `rwEObject` runtime event log, omitted when property `31 == 1` |
| 61..62 | `rwBool` |
| 63 | `rwData(1)` |

`TPlayer` (`0x00020020`) properties:

| Property | Encoding and meaning |
|---|---|
| 2 | `u8` race index |
| 3 | `rwData(1)` `TPlayerType` 0..7; forced to `4` for player `0` Independent |
| 4 | `rwBool` flag |
| 5 | `i32` gold, default `250` |
| 6 | `i32` mana, default `0` |
| 10 | `rwData(1)` `TPlayerStatus` 0..2. Campaign maps can use 1 for active players. Map initialization treats 0 and 1 as alive and values of 2 or higher as defeated. Cleanroom save v3 exports defeated players as 2; legacy v2 saves used 1 for defeated players. |
| 11 | `rwString`, skipped in mode `0x04` |
| 12 | `rwString` leader/player display name |
| 16 | `i32` |
| 18 | `u8` player index `0..11`, default `0xFF` |
| 19 | `rwCreateEObject` active `TLeader` |
| 20..22 | `u8` saved camera X, Y, level |
| 23 | `rwEObject` `TEventLogbook` |
| 24 | `rwString` |
| 25 | `rwData(1)` alignment/behavior |
| 26 | `TByteList` diplomacy/visibility bytes, default `3` |
| 27 | `u8` |
| 28 | `rwEObject` AI behavior/budget |
| 29 | `rwData(1)` |
| 30 | `rwEObject` `TLeader` template/clone for player != 0 |
| 31 | `rwEObject` `TPlayerMagicControl` |
| 32..33 | `TIntegerList` seen-turn / stats arrays |
| 34 | `i32` |
| 35 | `rwEObject` `TPlayerDiplomaticRelations` |
| 36..39 | `i32` upkeep/income/score stats |
| 40 | `rwStrings` player notes |
| 41 | `TByteList` |
| 50 | `i32` |
| 51..52 | `rwEObject` AI controllers |
| 53 | `TBitList` |
| 54 | `rwEObject` |
| 56 | `rwBool` |
| 57 | `i32`, omitted in editor mode |
| 58 | `rwEObject` |

`TPlayerMagicControl` (player property `31`):

| Property | Encoding and meaning |
|---|---|
| 20 | `i32` mana/power pool |
| 21 | `rwIntegerEx(50)` casting rate/limit |
| 22 | `TIntegerList` researched spell IDs |
| 23 | `i32` currently researching spell ID |
| 24 | `i32` research progress |
| 25 | `rwEObject` active enchantments |
| 26 | `rwData(1)` |
| 27..28 | `i32` |
| 29 | `rwBool` |
| 30 | `i32` |

`TPlayerDiplomaticRelations` (player property `35`) has property `20`, a `TByteList` of per-player `TDiplomaticRelation` values (`0` Peace, `1` War, `2` Alliance, `3` Unknown), and property `21`, an `rwEObject` `TDiplomaticRelationHistoryList` containing `TDiplomaticRelationHistoryItem` (`0x0002011A`) objects with property `20` `i32` day and property `21` `rwData(1)` relation.

`TRace` (`0x00020202`, 12 per map) has property `2` `u8` race index `0..11`, property `3` `TIntegerList` per-player race relations, property `4` `rwBool` race enabled on map, and property `5` `TByteList` per-player disposition/status.

`TSetupSettings` (`0x00020260`) and `TPlayerSetupSettings` (`0x00020263`) properties:

| Object | Property | Encoding |
|---|---|---|
| `TSetupSettings` | 10 | `rwString` |
| | 11 | `rwData(1)` |
| | 12 | `rwBool` |
| | 13 | `rwString` |
| | 14..15 | `rwData(1)` |
| | 16 | `rwBool` |
| | 17 | `i32` |
| | 18 | `rwBool` |
| | 19..20 | `i32` |
| | 21 | `rwEObject` `TPlayerSetupSettings` list |
| | 22..23 | `i32` |
| | 24 | `rwBool` |
| | 25 | `rwData(1)` |
| | 26 | `i32` |
| `TPlayerSetupSettings` | 10 | `u8` |
| | 11 | `rwData(8)` |
| | 12 | `u8` |
| | 13 | `rwData(1)` |
| | 14 | `rwEObject` |
| | 15 | `rwData(1)` |
| | 16 | `rwData(8)` |

## 6. Campaign Format (`.CAM`: `TAoWCampaign`, `TAoWCampaignScenario`, `TAoWCampaignTransferSettings`)

`TAoWCampaign` (`0x00225000`) is an application subclass of the base `TAoWCampaign`.

| Property | Encoding and meaning |
|---|---|
| 5 | `i32`, skipped in mode `0x04`: embedded CFS `.HSM` savegame byte length, omitted when 0 |
| 6 | `rwData(prop5)`: raw embedded CFS `.HSM` savegame stream |
| 7 | `rwEObject` `TAoWCampaignTransferSettings`: properties `20..22` `rwEObject` transferred heroes, units, items containers; `23` `TIntegerList` transferred spell/ability IDs; `24` `i32` transfer gold; `25` `i32` transfer mana; `26` `i32` transfer points; `27` `rwCreateEObject` transferred `TLeader` |
| 10 (`0x0A`) | `rwEObject` `TAoWCampaignScenarioList`; property `1` `rwChildren` holds all scenario nodes, 42 in each retail campaign |
| 12 (`0x0C`) | `rwString` campaign title |
| 13 (`0x0D`) | `i32` current active scenario ID, default `-1` |
| 14 (`0x0E`) | `TIntegerList` completed/visited scenario ID history |
| 15 (`0x0F`) | `rwBool` campaign started/finished flag |
| 16 (`0x10`) | `TByteList` per-scenario outcome/status bytes |
| 17 (`0x11`) | `rwData(1)` `TCampaignDifficultyLevel`, default `2`: `0=cdlEasy`, `1=cdlNormal`, `2=cdlHard` |
| 19 (`0x13`) | `rwData(1)` campaign mode/flag, default `1` |
| 30 (`0x1E`) | `i32` subclass campaign faction/side index: `0` omitted for the first retail campaign, `1` for the second |

`TAoWCampaignScenario` (`0x00225001`) is an application subclass of base `0x00020204`.

| Property | Encoding and meaning |
|---|---|
| 9 | `i32` unique scenario node ID `1..42` |
| 10 | `rwString` internal editor node identifier, skipped in mode `0x04` |
| 11 | `rwString` `.CSM` map filename relative to `Scenario/Campaign/`, skipped in mode `0x04` and omitted on start and rival counter-move nodes |
| 12 (`0x0C`) | `rwString` campaign briefing `.IT` music filename, skipped in mode `0x04` |
| 13 (`0x0D`) | `rwString` scenario display title |
| 14 (`0x0E`) | `rwString` rival-faction status subtitle |
| 15 (`0x0F`) | `rwBool` flag |
| 16, 17 (`0x10`, `0x11`) | `i32` campaign world-map marker X, Y coordinates |
| 19, 20 (`0x13`, `0x14`) | `rwEObject` intro briefing and victory epilogue story-book objects |
| 21 (`0x15`) | up to four i32 directed graph edges [next_branch_0, next_branch_1, next_branch_2, alternate_or_defeat_node_id] (variable length 1..4; on playable nodes slot 3 links to the alternate/defeat/rival-counter terminal entry; -1 denotes an unused slot; terminal/ending nodes may store 1–4 entries) |
| 22 (`0x16`) | `rwData(1)` campaign act/stage index `0` or `1` |

## 7. Verified Map and Campaign Enums

| Enum | Values |
|---|---|
| `TVictoryCondition` | `0=vcNone`, `1=vcCaptureLocations`, `2=vcAccumulateGold`, `3=vcAccumulateMana` |
| `TDiplomaticRelation` | `0=drPeace`, `1=drWar`, `2=drAlliance`, `3=drUnknown` |
| `TDiplomaticActionType` | `0=daDeclareWar`, `1=daOfferPeace`, `2=daProposeAlliance`, `3=daSendMessage`, `4=daThreatenToAttack`, `5=daMakeTribute`, `6=daBreakAlliance`, `7=daSendMessageAsY`, `8=daBreakAllianceWithY`, `9=daDeclareWarToY` |
| `TWallType` | `0=wtNone`, `1=wtWood`, `2=wtStone` |
| `TCampaignDifficultyLevel` | `0=cdlEasy`, `1=cdlNormal`, `2=cdlHard` |
| `TIndependentAIMode` | `0=iaOff`, `1=iaPassive`, `2=iaNormal`, `3=iaAggressive` |
| `TTacticalCombatAvailability` | `0=tcaNever`, `1=tcaBetweenHumans`, `2=tcaAlways` |
| `TTurnOrderMode` | `0=toFixed`, `1=toRandom`, `2=toChanging` |

## 8. Empirical Validation Summary & C11 L1 Loader Checklist

The supplied validation reports exact parsing with zero trailing bytes (`trailing = 0`) across six decompressed maps and two campaigns:

| Sample | Raw bytes | Root class | Observations |
|---|---:|---|---|
| `Tutorial.hsm` | 109,553 | `0x00020011` | 48x48x2 levels; 2,304 cells/level; 3 players; 12 races; 21 scenario text items |
| `Elf1.csm` | 281,541 | `0x00020011` | 96x96x1 level; 9,216 cells; 3 players; 42 armies; 38 cities |
| `Reign of Chaos.hsm` | 443,530 | `0x00020011` | 96x96x2 levels; 9,216 cells/level; 7 players |
| `Mine All Mine.hsm` | 169,268 | `0x00020011` | 48x48x3 levels (Surface, Underground, Deep); 2,304 cells/level; 4 players |
| `TCMaps/Blank000.HSM` | 69,101 | `0x00220100` | 65x59x1; 3,835 cells |
| `TCMaps/CiyW1.HSM` | 85,812 | `0x00220100` | 65x59x1; 3,835 cells; 31 walls; 2 wall doors |
| `Keepers.CAM` | 68,636 | `0x00225000` | 42 scenario nodes |
| `Storm.CAM` | 65,994 | `0x00225000` | 42 scenario nodes; faction property `30 = 1` |

C11 L1 loader checklist:

1. Inflate CFS streams with checked input and output limits.
2. Validate the 16-byte header before decoding objects.
3. Parse row-major `Width * Height` `rwEObjectStream` cells for each level.
4. Resolve `ResourceID` references against loaded `Release.hss` and `comb_res.pfs` resources.
5. Validate `.CAM` graph edges against scenario IDs and the unused-slot sentinel.
6. Bound all decoding, allocations, counts, lengths, and nested objects.

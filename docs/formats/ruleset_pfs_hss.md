# Ruleset PFS and HSS formats

This document records the verified GOG v1.36.0053 ruleset inventory and serialization facts. See [storage_stream.md](storage_stream.md) for object and property framing and [ilb.md](ilb.md) for image libraries. Integers are little-endian. Property omissions follow the defaults of the corresponding serializer; do not infer a field's presence from its default.

## Release inventory

| File | Bytes | Framing and contents |
|---|---:|---|
| `Release.hss` | 1,060,096 | 52-byte header, `TAoWHSSet`, trailing IEEE CRC-32 `0x623760F1`; 439 map-object resources in 56 classes, 12 races, 71 visual-effect sequences, editor settings and plug-ins |
| `Ability.pfs` | 27,855 | Double CRC; `TAbilityControl`, 147 inline `TAbility` objects at root property `10 + ability_id`, IDs 0..169 |
| `Spells.pfs` | 78,583 | Double CRC; `TSpellControl`, 108 inline `TSpell` objects at root property `10 + spell_id`, IDs 1..130 |
| `Unitres.pfs` | 106,931 | Double CRC; `TUnitResourceList`, 142 `TUnitResource` (`0x00020212`), keys 0..261 |
| `Unitgfx.pfs` | 450,705 | Double CRC; `TUnitGFXResourceList`, 182 `TUnitGFXResource` (`0x00020210`), keys 0..261 |
| `HERORES.PFS` | 3,595 | Double CRC; `THeroResourceList`, 36 `THeroResource` (`0x00020231`), keys 0..47 |
| `ITEMGFX.PFS` | 7,049 | Double CRC; `TItemGFXList`, 123 `TItemGFX` (`0x00020269`), keys 0..319 |
| `FACERES.PFS` | 4,885 | Double CRC; `TFaceResourceList`, 89 `TFaceResource` (`0x00020270`), keys 0..397 |
| `comb_res.pfs` | 220,410 | Double CRC; `TMapObjectResourceList`, 581 tactical-combat resources in 14 `0x0022xxxx` classes |
| `TEXT.pfs` | 25,751 | Double CRC; `TTextControl`, 91 `TTextControlItem` (`0x0002029A`), keys 0..90 |
| `HEROES.PFS` | 6,528 | Raw; `THeroLibrary`, 50 `THero` (`0x00020230`), keys 0..49; property 21 next ID 53 |
| `ITEMS.PFS` | 6,654 | Raw; `TItemLibrary`, 83 `TItem` (`0x00020268`), keys 0..82; property 21 next ID 155 |
| `General.pfs` | 5 | Raw empty stub: five zero bytes |
| `High Level.ahl` | 20 | Raw `THeroLibrary`, no children |
| `Special.ahl` | 17 | Raw `THeroLibrary`, no children |

A double-CRC file has a trailing IEEE CRC-32 of `[4, N-4)` and a leading CRC-32 of `[4, N)`, which includes that trailing CRC. Consequently every valid such file begins with the little-endian IEEE CRC-32 residue `0x2144DF1C`, bytes `1C DF 44 21`. Verify both checksums; the leading residue alone does not establish integrity. `TAoWHSSet` loads the nine sibling double-CRC PFS files from the HSS directory, or uses inline properties `0x6F..0x77` when stream mode has bit `0x04` set.

## Shared binary sub-streams

* `TIntegerList`: signed 32-bit RLE marker and signed 32-bit total count, followed by signed 32-bit values until the declared count has been emitted. A value equal to the marker is followed by a signed 32-bit run length and emits that many copies of the marker; any other value emits itself. `TXYLList` uses the same wire format for packed `(X,Y,Level)` coordinates. Two-dimensional unit-table wrappers store a fixed-stride `TIntegerList` with `-1` for an empty slot.
* `TTerrainList`: `u32 count`, followed by `count` unsigned 16-bit values.
* `TImageSequenceList`: `u32 count`, followed per slot by `u8 is_null`; zero means a `TImageSequence` follows, and any nonzero value means null.
* `TImageSequence`: `u32 path_len`, that many ASCII bytes of relative `.ILB` path, `u8 flags`, `u8 frame_delay`, `u8 seq_mode`, `i32 frame_or_count`, `i32 offset_x`, `i32 offset_y`, an optional frame table, then `u8 has_overlay` and, if nonzero, a recursively chained sequence. Each frame lasts `frame_delay + 1` ticks. Mode 0 is a static frame, 1 and 2 are sequential/looped, and 4 and 5 use an explicit `TFrameTableList`. That table is `i32 param`, `u32 table_count`, and `table_count` signed 32-bit indices.
* `TSampleList`: inline `rwEObject`; the empty encoding is `01 01 00 00`. Otherwise its `rwChildren` contains sample items referencing `SFX\*.WAV`.
* `TCustomAbilityList` and `TAbilityOwner`: property 2 is an `rwInteger` bit count; property 3 is `rwData((bit_count+7)>>3)`, an LSB-first bitfield whose bit `id` represents ability `id`. Property 49 (`0x31`) is an `rwStreamProc` `TIntegerList` of IDs carrying `TAbilityData`. For each such ID, property `50 + id` is an `rwCreateEObject` typed data object, for example `0x22001 TMultiLevelAbilityData` or `0x22002 TDurationAbilityData`.

## HSS header and root

| Offset | Field |
|---:|---|
| `0x00` | `u32 header_size`, 52 |
| `0x04` | `ShortString[4]` magic: length byte 4 and ASCII `HSS` plus NUL |
| `0x09` | `ShortString[40]` set name: one-byte length and ASCII; the remainder after `1 + len` is uninitialized padding |
| `0x32` | Two padding bytes |

The header is followed by wrapper bytes `01 00 00`, the `TAoWHSSet` (`0x00020010`) property table, and a four-byte IEEE CRC-32 over `[0, N-4)`.

| Root property | Encoding and meaning |
|---:|---|
| 2 | `u8`, `0x05` |
| 4 | `rwString` set name |
| 5 | `rwEObject` `TMapObjectResourceList`: 439 children, 56 classes |
| 6 | `rwEObject` `TEResourceEditSettings`; property 3 is `rwStringsEx` editor categories |
| 7 | `rwEObject` `TPlugInControl`; property 1 is `rwStrings` required plug-ins |
| 10 | `rwEObject` `TRaceResourceList`, 12 `TRaceResource` children |
| 11, 17 | Empty `rwEObject` |
| 18 | `rwStreamProc` `TImageSequenceList`, 71 effect animations |
| 1 | Empty `rwChildren` |

## Resource hierarchy

`TEResource` properties 1, 2 and 3 are `rwInteger` unique ID, category/group ID and ordered index respectively; property 3 is omitted when zero. Container root property 2 is a byte: `0x0B` for AoW lists, `0x05` for `THSSet`, and `0x03` for `comb_res.pfs`. Root property 1 is `rwChildren`.

| Class | Added properties |
|---|---|
| `TMapObjectResource` (`0x10154`) | 1..3 inherited; 4 `rwInteger` placement/render flags; 5 `rwByte` draw priority/layer, default 26; 6 `rwString` label; 7 `TTerrainList`; 8 primary `TImageSequenceList`; 9 `rwBool` has secondary sequence; 10 secondary `TImageSequenceList` when 9 is set |
| `TMultiHexMOR` (`0x10155`) | 12 and 13 `i32` X/Y offsets; 14 and 15 `i32` `dXmainP`/`dYmainP` |
| `TTerrainMOR` (`0x20167`) | 17 `u8` category 1..12; 18 `u8` sub-variant 1..4; AoW property 20 `i32` terrain class 1..13 |
| `TOverlayObjectResource` (`0x2009D`) | 40 `i32` |
| `TStructureResource` (`0x2034B`) | 20 `rwBool`; 21 `rwString` name; 22 `rwStrings` description; 23 `i32` pad/variant index; 28 `TIntegerList` 2D unit/garrison table |
| `TProductionPlaceResource` (`0x203BB`) and Node/Guild/Shipyard | 18 `TIntegerList` producible unit IDs |
| `TExplorationSiteResource` (`0x203C2`) | 25 `TIntegerList` 2D guard/reward unit table |
| `TDungeonResource` (`0x2032B`) | 30 `TIntegerList` 2D prisoner unit table |
| `TCombatTerrainResource` (`0x220167`) | 20 `rwByte` 1..50; 21 `rwByte` 20..100; 22 `rwByte`; 23 `rwBool` |

## Gameplay property schemas

All resource subclasses inherit properties 1..3 as described above. Ranges describe observed values, not necessarily valid-format limits.

| Class | Properties |
|---|---|
| `TRaceResource` (`0x20201`) | 5 singular; 6 plural; 7 adjective; 8 race `.ILB` path; 9 `rwData(1)` base alignment score 67..120; 10 `TIntegerList` 12-race affinity vector; 11 `TIntegerList` four race parameters; 12 `i32`; 13 `rwStrings` |
| `TUnitResource` (`0x20212`) | 8 `UnitGFXResourceIndex`; 10 base name; 11 race prefix, prepended with a space; 12 `TAlignment`; 13 `u8` race index 0..11 or `0xFF` neutral; 14 Attack 1..8; 15 Defense 1..10; 16 Damage 1..8; 17 HitPoints 4..30; 18 Movement 20..44; 19 Resistance 2..10; 20 tier 1..4, upkeep `(tier+1)*2`; 21 `TUnitType`; 22 `rwData(1)` rank/behaviour; 23 `TUnitGender`; 24 `u8` TransportCapacity 5..7; 25 base `TAbilityOwner`; 26 `rwStrings` description; 27 `i32` ObtainValue gold cost 11..235; 28 `TUnitSize`; 29 `rwData(1)` flag 0..1; 30 Silver and 31 Gold `TAbilityOwner` |
| `TUnitGFXResource` (`0x20210`) | 5 `TImageSequenceList` animations; 6 portrait `.ILB` path; 7 internal name; 8 `i32` portrait image index 1..90; 10 `TBloodType`; 15..19 five `TSampleList` action SFX groups |
| `TAbility` | Inline at root property `10 + id`; 5 `rwStrings` description; 6 `i32` SkillPoints cost 5..30; 7 `TSampleList`; 8 `TImageSequenceList`; 9 `rwData(2)` little-endian `u16` `TAbilitySelectionTypes` bitmask, bits 0..9 |
| `TSpell` | Inline at root property `10 + id`; 10 `rwStrings` description; 11 `TSampleList`; 12 `TImageSequenceList`; 13 `i32` mana cost 3..380; 14 `i32` mana upkeep 2..55; 15 `i32` research cost 38..600, default 1; 16 `TMagicSphere` 0..7; 17 `u8` level 1..4 |
| `THeroResource` (`0x20231`) | 8 `UnitGFXResourceIndex`; 10 archetype name; 11 race index 0..11; 12 `THeroType`; 13 `TAlignment`, clamped to 3 if greater than 6; 14 `rwBool`; 15..20 `u8` base Attack/Defense/Damage/HP/Moves/Resistance; 29 `TAbilityOwner`; 30 `i32` cost 30..330 |
| `THeroLibrary` / `THero` (`0x20230`) | Library root: 20 `rwString` library name; 21 `rwInteger` next library ID = 53; 1 `rwChildren`. Each `THero` inherits `TAbilityOwner` (2, 3, 49, `50 + id`) and `TAbstractUnit`, plus: 7 `i32` face index; 8 `i32` `HeroResourceIndex`; 10 `rwString` name; 11 `rwString` nickname; 12 `u8` race index 0..11; 13 `u8` casting points; 14 `i32`; 15 `rwData(1)` `TUnitGender`; 16..21 `u8` upgraded Attack/Defense/Damage/HitPoints/Moves/Resistance bonuses; 22 `u8` level/upgrade counter; 23 `rwBool`; 24 `i32` experience; 25 `rwData(1)`; 26 `i32`; 27 `u8`; 29..30 `u8`; 31 `i32`; 33 `rwBool`; 34 `i32`; 35 `rwIntegerEx(-1)` library hero ID; 36 `rwEObject` equipped `TItemArray`; 37 `rwEObject` backpack `TItemArray`; 38 `rwString` library name; 39 `i32` spent skill points adjustment. See [maps_and_campaigns.md](maps_and_campaigns.md) for live in-map hero state. |
| `TItemLibrary` / `TItem` (`0x20268`) | Library property 21 is the next ID. Item properties 2, 3, 49 and `50 + id` encode ability ownership; 7 ItemGFXIndex; 8 name; 9 secondary string; 10 `TItemAvailability`; 11..14 Attack/Defense/Damage/Resistance bonuses 1..3; 15 `TItemType`; 16 `rwBool`; 17 `i32` parameter; 18 description; 19 ObtainValue minimum 10; 20 `i32`; 21 `rwIntegerEx(-1)` library ID; 22 library name |
| `TItemGFX` (`0x20269`) | 1..3 `TEResource`; 6 `rwString` `.ILB` path; 7 `i32` image index 1..56; 8 `rwData(1)` `TItemType` 0..6; 9 `rwBool` |
| `TFaceResource` (`0x20270`) | 1..3 `TEResource`; 5 `rwString` `.ILB` path; 6 `i32` image index 1..395; 7 `rwBool` |
| `TTextControlItem` (`0x2029A`) | 9 `i32` text ID 10..507; 10 `rwStrings` body text; 11 `rwString` title/key |

## Verified enum observations

`TAbilitySelectionType` values are bit indices in the `TAbility` property 9 `u16` bitmask.

| Enum | Value | Name |
|---|---:|---|
| `TAlignment` | 0 | `alPureGood` |
| `TAlignment` | 1 | `alGood` |
| `TAlignment` | 2 | `alPureNeutral` |
| `TAlignment` | 3 | `alNeutral` |
| `TAlignment` | 4 | `alEvil` |
| `TAlignment` | 5 | `alPureEvil` |
| `TAlignment` | 6 | `alNone` |
| `TUnitType` | 0 | `utHumanoid` |
| `TUnitType` | 1 | `utCreature` |
| `TUnitType` | 2 | `utMachine` |
| `TUnitGender` | 0 | `ugMale` |
| `TUnitGender` | 1 | `ugFemale` |
| `TUnitGender` | 2 | `ugNeutral` |
| `TUnitSize` | 0 | `usSmall` |
| `TUnitSize` | 1 | `usMedium` |
| `TUnitSize` | 2 | `usLarge` |
| `TUnitSize` | 3 | `usExtraLarge` |
| `TUnitRank` | 0 | `urNone` |
| `TUnitRank` | 1 | `urSilver` |
| `TUnitRank` | 2 | `urGold` |
| `TBloodType` | 0 | `btNone` |
| `TBloodType` | 1 | `btRed` |
| `TBloodType` | 2 | `btBlue` |
| `TBloodType` | 3 | `btGreen` |
| `THeroType` | 0 | `htHero` |
| `THeroType` | 1 | `htLeader` |
| `THeroType` | 2 | `htHeroLeader` |
| `THeroType` | 3 | `htMerchant` |
| `TItemType` | 0 | `itHead` |
| `TItemType` | 1 | `itTorso` |
| `TItemType` | 2 | `itAttack` |
| `TItemType` | 3 | `itDefense` |
| `TItemType` | 4 | `itRing` |
| `TItemType` | 5 | `itScroll` |
| `TItemType` | 6 | `itUse` |
| `TItemAvailability` | 0 | `iaExceptional` |
| `TItemAvailability` | 1 | `iaRare` |
| `TItemAvailability` | 2 | `iaCommon` |
| `TItemAvailability` | 3 | `iaFrequent` |
| `TMagicSphere` | 0 | `msCosmos` |
| `TMagicSphere` | 1 | `msLife` |
| `TMagicSphere` | 2 | `msDeath` |
| `TMagicSphere` | 3 | `msEarth` |
| `TMagicSphere` | 4 | `msAir` |
| `TMagicSphere` | 5 | `msFire` |
| `TMagicSphere` | 6 | `msWater` |
| `TMagicSphere` | 7 | `msSecret` |
| `TMagicSphere` | 8 | `msNone` |
| `TSpellType` | 0 | `stCombat` |
| `TSpellType` | 1 | `stUnit` |
| `TSpellType` | 2 | `stGlobal` |
| `TAbilityType` | 0 | `atEnhancement` |
| `TAbilityType` | 1 | `atHandicap` |
| `TAbilityType` | 2 | `atMovement` |
| `TAbilityType` | 3 | `atCombat` |
| `TAbilityType` | 4 | `atEnchantment` |
| `TAbilitySelectionType` | 0 | `astUnit` |
| `TAbilitySelectionType` | 1 | `astHeadItem` |
| `TAbilitySelectionType` | 2 | `astTorsoItem` |
| `TAbilitySelectionType` | 3 | `astAttackItem` |
| `TAbilitySelectionType` | 4 | `astDefenseItem` |
| `TAbilitySelectionType` | 5 | `astRingItem` |
| `TAbilitySelectionType` | 6 | `astUseItem` |
| `TAbilitySelectionType` | 7 | `astCustomizeLeader` |
| `TAbilitySelectionType` | 8 | `astHeroUpgrade` |
| `TAbilitySelectionType` | 9 | `astEditor` |
| `TAoWTerrainType` | 0 | `ttWater` |
| `TAoWTerrainType` | 1 | `ttGrass` |
| `TAoWTerrainType` | 2 | `ttDesert` |
| `TAoWTerrainType` | 3 | `ttSnow` |
| `TAoWTerrainType` | 4 | `ttSteppe` |
| `TAoWTerrainType` | 5 | `ttWasteland` |
| `TAoWTerrainType` | 6 | `ttIce` |
| `TAoWTerrainType` | 7 | `ttEarth` |
| `TAoWTerrainType` | 8 | `ttRock` |
| `TAoWTerrainType` | 9 | `ttLava` |
| `TAoWTerrainType` | 10 | `ttUndergroundWater` |
| `TAoWTerrainType` | 11 | `ttReserved` |
| `TAoWTerrainType` | 12 | `ttDirt` |
| `TAoWTerrainType` | 13 | `ttUndergroundIce` |
| `TAoWTerrainType` | 14 | `ttCoast` |
| `TAoWTerrainType` | 15 | `ttBorder` |

## Map-object and tactical-combat resource ClassIDs

### `comb_res.pfs`

| ClassID | Class Name | Count | Key Range |
|---|---|---:|---|
| `0x00220501` | TCombatHexagonResource | 9 | 0..380 |
| `0x00220503` | TCombatRoadResource | 6 | 1..364 |
| `0x00220167` | TCombatTerrainResource | 314 | 2..554 |
| `0x00220505` | TCityWallResource | 8 | 75..82 |
| `0x00220507` | TCityWallDoorResource / TCombatStructureResource | 2 | 83..84 |
| `0x00220529` | TFleeLocationResource | 8 | 85..92 |
| `0x0022051F` | TSingleCombatHexagonResource | 30 | 93..505 |
| `0x0022052B` | TCombatObstacleResource | 130 | 103..578 |
| `0x00220513` | THouseResource | 13 | 134..343 |
| `0x00220137` | TCombatILTerrainResource | 49 | 306..558 |
| `0x0022050B` | TIsometricCombatHexagonResource | 1 | 362..362 |
| `0x0022051D` | TMainStructureResource | 8 | 377..580 |
| `0x00221529` | TCenterViewLocationResource | 1 | 561..561 |
| `0x00220598` | TWaterCombatHexagonResource | 2 | 569..570 |

### `Release.hss` container 5

| ClassID | Class Name | Count | Key Range |
|---|---|---:|---|
| `0x00020153` | THexagonResource | 121 | 0..420 |
| `0x00020558` | TBorderHexagonResource | 12 | 109..121 |
| `0x00020165` | TRoadResource | 5 | 122..235 |
| `0x00020175` | TBridgeResource | 4 | 126..236 |
| `0x00020109` | TCityResource | 8 | 129..267 |
| `0x00020167` | TTerrainMOR | 178 | 130..339 |
| `0x000203AF` | TGemsResource | 2 | 216..324 |
| `0x0002036B` | TCropResource | 1 | 237..237 |
| `0x00020169` | THillMOR / TMountainMOR | 17 | 238..352 |
| `0x00020171` | TUpperIsometricHexagonResource | 2 | 258..259 |
| `0x00020107` | TPadResource | 4 | 260..263 |
| `0x0002087B` | THexagonBridgeResource | 5 | 272..276 |
| `0x0002037B` | TMineResource | 2 | 353..378 |
| `0x0002036F` | TFarmResource | 1 | 354..354 |
| `0x0002019B` | TPowerNodeResource | 2 | 355..377 |
| `0x0002037F` | TCaveResource | 2 | 356..376 |
| `0x00020372` | TLifeNodeResource | 2 | 357..431 |
| `0x000204AF` | TDeathNodeResource | 2 | 358..406 |
| `0x0002092F` | TBuildersGuildResource | 2 | 359..412 |
| `0x000204BF` | TShipyardResource | 2 | 360..413 |
| `0x00020105` | TTeleportResource | 2 | 361..379 |
| `0x0002039B` | TRuinResource | 2 | 362..408 |
| `0x0002038F` | TPyramidResource | 1 | 363..363 |
| `0x0002032B` | TDungeonResource | 2 | 364..409 |
| `0x0002032F` | TMonsterlairResource | 2 | 365..410 |
| `0x0002030B` | TCryptResource | 2 | 366..411 |
| `0x00020101` | TSpringOfLifeResource | 2 | 367..395 |
| `0x00020131` | TBloodShrineResource | 2 | 368..396 |
| `0x0002043F` | TTowerResource | 2 | 369..414 |
| `0x00020234` | TAltarOfLifeResource | 1 | 370..370 |
| `0x0002030D` | TAltarOfPestilenceResource | 1 | 371..371 |
| `0x0002023E` | TAltarOfLightningResource | 1 | 372..372 |
| `0x00020236` | TAltarOfDeathResource | 1 | 373..373 |
| `0x0002023B` | TAltarOfFireResource | 1 | 374..374 |
| `0x0002024C` | TAltarOfIceResource | 1 | 375..375 |
| `0x00021240` | TPoisonCloudResource | 1 | 380..380 |
| `0x0002077F` | TFireResource | 4 | 381..389 |
| `0x00020103` | TSignResource | 2 | 383..387 |
| `0x0002039F` | TPoisonPlantResource | 2 | 384..425 |
| `0x00020394` | THolyGroundResource | 2 | 385..426 |
| `0x00020392` | TUnHolyGroundResource | 2 | 386..427 |
| `0x000203BF` | TManaCrystalsResource | 2 | 390..391 |
| `0x0002089D` | TArenaResource | 2 | 392..397 |
| `0x0002063F` | TReflectingPoolResource | 2 | 393..399 |
| `0x0002089B` | TMagicSanctuaryResource | 2 | 394..398 |
| `0x000203DF` | TFireNodeResource | 2 | 400..404 |
| `0x000204B4` | TWaterNodeResource | 2 | 401..407 |
| `0x000204CF` | TEarthNodeResource | 2 | 402..405 |
| `0x0002094F` | TAirNodeResource | 2 | 403..430 |
| `0x0002073E` | TAoWWaterHexagonResource | 2 | 421..422 |
| `0x0002089F` | TWizardsTowerResource | 2 | 423..424 |
| `0x0002056C` | TTutorialMessageEventResource | 2 | 428..429 |
| `0x0002009D` | TOverlayObjectResource | 3 | 432..434 |
| `0x00021243` | TSmokeCloudResource | 1 | 435..435 |
| `0x0002016B` | TRaisedMountainResource | 1 | 436..436 |
| `0x0002056E` | TFlagMessageEventResource | 2 | 437..438 |

## C11 L1 loader checklist

- [ ] Read bounded little-endian fields with checked arithmetic; validate lengths, counts, recursion depth, RLE progress and output size before allocating or advancing.
- [ ] Distinguish HSS, double-CRC PFS and raw streams by the expected inventory entry; verify both PFS CRCs and the HSS trailing CRC before parsing.
- [ ] Decode the HSS short strings without interpreting padding as text; validate wrapper, root type and object/property boundaries.
- [ ] Load sibling files relative to the HSS directory, or inline properties in stream mode `0x04`; preserve sparse IDs and reject duplicate keys where uniqueness is required.
- [ ] Decode shared integer, terrain, image sequence, sample and ability-owner streams; check references and paths against the user's verified data copy.
- [ ] Preserve defaults for omitted properties and unknown fields according to the storage-stream rules; report unsupported types and malformed input without reading out of bounds.
- [ ] Exercise synthetic empty, sparse, malformed, CRC-failure, RLE and nested-sequence fixtures, and verify deterministic results.

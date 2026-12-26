# Strategic rules: GOG 1.36.0053

This document records verified behavior for a clean-room implementation. Constants described as engine-hardcoded are distinguished from data-driven definitions. Unresolved details must be verified before relying on them.

## 1. Hex grid coordinate system and multi-layer gateways

The engine-hardcoded column-parity offset tables list the origin followed by N, NE, SE, S, SW, NW:

| Block | Origin | N | NE | SE | S | SW | NW |
|---|---|---|---|---|---|---|---|
| 0 | (0, 0) | (0, -1) | (+1, -1) | (+1, 0) | (0, +1) | (-1, 0) | (-1, -1) |
| 1 | (0, 0) | (0, -1) | (+1, 0) | (+1, +1) | (0, +1) | (-1, +1) | (-1, 0) |

Confirm which block corresponds to even or odd columns from the caller when implementing rendering.

For offset coordinates `(x, y)` and axial coordinates `(H, V)`, using mathematical floor and ceiling even for negative values:

```
H = floor((x - 2*y) / 2)     V = y + ceil(x / 2)
x = H + V                     y = floor((V - H) / 2)
```

Spiral hex number (HN) ring 0 is `{0}`. Ring `r >= 1` starts at `1 + 3*r*(r - 1)` and contains `6*r` hexes on six sides. The engine uses a lookup table for `HN < 37` and analytic side division above that range.

A Down cave gateway changes `level` to `level + 1`; an Up gateway changes it to `level - 1`. Both preserve `(x, y)`, supporting Surface, Underground, and Deep Caves stacks. Gateway placement is data-driven.

## 2. Strategic movement costs and capabilities

The 16 terrain types, in order, are Water, Grass, Desert, Snow, Steppe, Wasteland, Ice, Earth, Rock, Lava, UndergroundWater, Reserved, Dirt, UndergroundIce, Coast, and Border. The eight engine-hardcoded capability bits are Walking `0x01`, Flying `0x02`, Swimming `0x04`, Forestry `0x08`, CaveCrawling `0x10`, Mountaineering `0x20`, LavaCrossing `0x40`, and Tunneling `0x80`. Unit capabilities are data-driven.

For each 8-bit capability mask, the engine precomputes a 256-entry table indexed by 16 terrain types and 16 overlays. It initializes cells to impassable (`0xFF`) and combines active capabilities using the minimum passable cost for each cell. Overlay columns 13–15 are always impassable. The following summarize verified engine-hardcoded base costs; terrain and overlay combinations not described here should not be inferred from this summary:

| Capability | Base costs and effects |
|---|---|
| Walking | Open land 4; forest 6; hill 6; road 3; bridge 3; heavy obstacle/rough 8. Mountain, water, lava, earth, and rock are impassable, except bridges over water or lava cost 3. |
| Flying | Open, forest, hill, water, lava, road, and bridge 4; mountain 8; earth and rock impassable. |
| Swimming | Water, UndergroundWater, and Coast 4; dense water obstacle 8; land impassable. |
| Forestry | Forest reduced from 6 to 4. |
| CaveCrawling | Underground Dirt open reduced from 4 to 3 and rough from 6 to 4. |
| Mountaineering | Mountain becomes passable at 8; hill reduced from 6 to 4. |
| LavaCrossing | Lava becomes passable at 4, including underground open transitions. |
| Tunneling | Underground Earth becomes passable at 10. |

Dynamic modifiers to a unit table are:

- Enchanted Roads sets every passable road cell, overlay column 5, to 2.
- For Flying or Wind-Walking units, an enemy Air Mastery counter doubles passable positive costs (`0 < cost < 0xFF`), clamped below `0xFF`, leaving `0xFF` impassable; own Air Mastery reduces passable costs `cost > 2 && cost != 0xFF` to `floor((cost + 1) / 2)`.
- Free Movement / Pathfinding reduces passable costs `cost > 2 && cost != 0xFF` by 1, with minimum 2.
- Slow adds 2 to every passable positive cost (`0 < cost < 0xFF`), clamped below `0xFF`, leaving impassable (`0xFF`) cells unchanged.

Modifier ordering and interactions beyond these verified rules remain to be confirmed. An embarked army uses its Transporter's movement table; otherwise selected units' tables are merged. The precise merge rule remains to be verified.

## 3. Vision, scouting, concealment, and fog/shroud

Unit main vision is engine-hardcoded as `base = 4 + 2 * VisionAbilityLevel`, with default 4. When the underground/darkness condition applies without Dark Vision, or a darkness penalty applies, vision is `floor((base + 1) / 2)`. The secondary underground/detection radius equals main vision with the underground/true-vision capability and is otherwise 1. An army stores the maximum main and maximum secondary radius across its units. Ability levels and possession are data-driven.

City visibility radius is 6 hexes, reduced to 3 underground or under a darkness penalty.

Each player has a separate Explored bitfield for shroud, while each hex has an active Fog visibility counter. Fog redraw occurs when that counter crosses zero. Moving or updating an army removes its old radius contribution before revealing its new radius.

Permanent Invisibility conceals everywhere; smoke/cloud terrain conceals any occupant; Underground Concealment conceals on levels other than 0. Forest Concealment and Concealment Enchantment conceal on forest overlays. Terrain-specific abilities match Water, Grass, Desert, Snow, Steppe/Wasteland, and Rock/Dirt. Ability assignment and terrain placement are data-driven; further detection interactions remain unresolved.

## 4. Economy, structures, and cities

City income uses engine-hardcoded constants: `base = 2 * CropCount + 5 * CitySize`, or zero while Migrating, Razed, or disrupted by Anarchy. Idle or Trade adds `round(0.25 * base)`; Gold Rush doubles the resulting total. Crop count and city size are state/data-driven; the precise tie-breaking convention for `round` remains to be verified.

Intact Mines yield 10 gold per turn and intact Power Nodes yield 10 power per turn. Farms, Builders' Guilds, Wizard's Towers, Shipyards, and Exploration Sites provide data-driven crops, production, spells, or rewards as applicable. Farms can be razed.

City actions are None, Trade, Upgrade, Fortify, Migrate, Loot, Raze, Research, and Produce. City enchantments are Fountain of Life, Gold Rush, Anti-Magic Shell, and Warmonger. Upgrade and Fortify use size-indexed cost tables; the verified Fortify wall-tier base values across sizes are 20, 40, 60, and 80. Population growth rate and domain radius remain data-driven or unresolved in the engine wrappers; exact upgrade costs require separate verification.

Migration duration is `-1` if disallowed and `0` for the same race. Otherwise, when a same-race city exists within distance 20, it is `floor(distance / 10) + 3` turns, in the range 3–5; with none within 20 it is 5 turns. Selection among multiple qualifying cities remains to be confirmed.

Civil Status combines a race-relation base offset of -25, 0, +15, or +25; +5 per fortification/wall level and garrison/structure tier; ±10 alignment/race modifiers; and unit-garrison weighting into signed score `S`. Exact weighting and modifier conditions require further verification.

| Score | Status |
|---|---|
| `S < -30` | Unruly |
| `-30 <= S <= -11` | Unrest |
| `-10 <= S <= 9` | Stable |
| `10 <= S <= 29` | Oppressed if base relation tier `< 2`; otherwise Content |
| `S >= 30` | Slavery if base relation tier `< 2`; otherwise Cheerful |

Each turn, owned active cities in Unruly or Unrest are checked for rebellion. Unruly triggers when `Random(100) <= 50`, approximately 50%; Unrest triggers when `Random(100) <= 10`, approximately 10%. Stable or higher has zero chance. The exact probabilities depend on the random function's range. Rebellion spawns rebel units, adjusts city state, and emits a rebellion event.

## 5. Heroes and leaders

The engine-hardcoded maximum level is 30, subject to scenario/campaign override above 30. Hero XP increments are 15 per level from 1 to 10, 20 from 10 to 20, and 25 from 20 to 30:

| Level | XP | Level | XP | Level | XP |
|---:|---:|---:|---:|---:|---:|
| 1 | 0 | 11 | 155 | 21 | 360 |
| 2 | 15 | 12 | 175 | 22 | 385 |
| 3 | 30 | 13 | 195 | 23 | 410 |
| 4 | 45 | 14 | 215 | 24 | 435 |
| 5 | 60 | 15 | 235 | 25 | 460 |
| 6 | 75 | 16 | 255 | 26 | 485 |
| 7 | 90 | 17 | 275 | 27 | 510 |
| 8 | 105 | 18 | 295 | 28 | 535 |
| 9 | 120 | 19 | 315 | 29 | 560 |
| 10 | 135 | 20 | 335 | 30 | 585 |

Maximum skill/upgrade points are `10 * Level + 15 - initial_offset`, increasing by 10 per level. Stat upgrade costs and resulting clamps are engine-hardcoded:

| Stat | Points per +1 | Clamp |
|---|---:|---|
| Attack | 5 | 1–10 |
| Defense | 5 | 1–10 |
| Damage | 10 | 1–10 |
| Resistance | 5 | 1–10 |
| Hit Points | 5 | 1–30 |
| Movement Points | 2 | 1–50 |

Abilities and Spell Spheres deduct their data-driven definition cost minus innate baseline skills.

Equipment has six slots: Attack, Head, Defense, Left Ring, Torso, Right Ring. There are eight backpack slots, Inventory 1–8, plus Ground and None positions. Item categories are Head, Torso, Attack, Defense, Ring, Scroll, and Use; item definitions are data-driven.

Leader power generation is `5 * SpellcastingLevel + 5` when Spellcasting is present, otherwise 0. Roles are Hero, Leader, HeroLeader, and Merchant. Leader death/defeat and resurrection rules require separate verification.

## 6. Magic system

Spheres are Cosmos, Life, Death, Earth, Air, Fire, Water, Secret, and None. Spell types are Combat, Unit, and Global. Global Enchantments are Hatred, Harmony, Power Leak, Flood, Fire Mastery, and Spell Ward. Player Enchantments are Enchanted Roads and Air, Water, Life, Death, Fire, and Earth Mastery. Spell definitions, costs, and upkeep are data-driven.

Under Power Leak, `NetPower = trunc((Power + 1) / 2)`; otherwise net power is Power. Research allocation is `round(NetPower * ResearchPercent * 0.01)`. Remaining `NetPower - Research` converts to mana with engine-hardcoded multipliers of 1.00 for humans and CPU1, 1.25 for CPU2, 1.50 for CPU3, 1.75 for CPU4, and 2.00 for CPU5. Rounding conventions for allocation and conversion need further verification.

Each turn research allocation is subtracted from remaining spell cost. At `<= 0` the spell completes and surplus carries forward, or enters the pool when no spell is selected.

Mana upkeep sums active enchantment and unit upkeep. On shortfall, the engine repeatedly cancels the lowest-upkeep active enchantment, breaking ties by highest index, until solvent; any remaining deficit passes to unit-enchantment/summon removal. Details of the latter removal order require verification.

Disjunction mana cost is `round(target_casting_cost * 0.02 * desired_chance_percent)`, or 2% of target cost per percentage point of desired chance. It succeeds when `Random(100) < desired_chance_percent`; rounding and random range should be confirmed for exact boundary behavior.

## 7. Diplomacy and alignment

The seven alignment tiers are Pure Good, Good, Pure Neutral, Neutral, Evil, Pure Evil, and None. An engine lookup maps each pair in a 7×7 alignment-to-status table to one of five attitudes: Hostile, Wary, Neutral, Polite, or Friendly. Individual lookup entries remain to be verified.

Diplomatic relations are Peace, War, Alliance, and Unknown, with per-turn relation history logging. The ten actions are Declare War, Offer Peace, Propose Alliance, Send Message, Threaten to Attack, Make Tribute, Break Alliance, Send Message as Y, Break Alliance with Y, and Declare War to Y. Reactions are None, Accept, Reject, and Ignore. Negotiations support Bribe and Force Offer against Hero, City, and Army. Participants and current relations are state-driven.

## 8. Clean-room 1.36 bugfix parity specifications

The default implementation applies these fixes. `--vanilla-rules` opts out of each fix for observed vanilla behavior. Any parity implementation must still respect the host language's memory safety requirements.

### MapViewer.ShowScene crash

Vanilla checks only the map for null before using the destination surface/canvas and viewport/layer object, calls an optional callback without validating its target, and computes rectangle endpoints without overflow or empty-clip checks. If the optional callback pointer is NULL, skip it and proceed with ordinary rendering; when non-NULL, validate its target before invoking it. By default validate the live viewer, map, surface, and layer; require positive dimensions; and compute an overflow-safe clipped intersection. An empty intersection is a no-op. `--vanilla-rules` reproduces the vanilla failure outcome by returning a safe vanilla-fault diagnostic instead of silently clipping or no-oping, while preserving C memory safety, pointer validation, and overflow-safe bounds checks.

### AI blocked-gate turn freeze

Vanilla tactical AI pathing can evaluate a closed or blocked city gate as impassable (`CanMoveOn` returns -1) without guaranteeing termination when a siege target behind it is unreachable. By default, require concrete physical progress on each step: a changed position `(x, y, level)` or strictly decreasing remaining movement points. Track `replanned` (initially false) and a visited set of post-action `(x, y, level, movement)` states across the unit's turn, plus a finite per-unit action cap. When no legal action exists or the action cap is reached, mark the unit done. When a step produces zero progress and `replanned` is false, invalidate the failed attempt, set `replanned = true`, and allow exactly one replan (never terminating early due to the visited set before that single replan has been executed). After `replanned` is true, mark the unit done if the replan still yields zero progress (even if `target_id` or `action_id` alternates) or if the post-action state `(x, y, level, movement)` already appears in the visited set. Record each post-action state in the visited set only after evaluating that step. `--vanilla-rules` opts out of the proactive replan-and-skip safeguard, while the host runtime still enforces a finite safety action cap and emits a diagnostic on exhaustion so the process cannot hang indefinitely.

### Simultaneous-turn combat spell targeting desync

Vanilla remote/simultaneous spell-token execution skips pre-application validation and directly processes the action, allowing stale, moved, dead, or wrong-combat targets to execute out of sync. By default ordered spell actions include deterministic combat-instance, target ID, and expected target position (x, y, level) for location-dependent actions; immediately before application, validate target presence, liveness, location/position (for location-dependent actions), and combat scope against authoritative state. Reject invalid or stale targets cleanly and scope combat-flow locks per combat instance. `--vanilla-rules` opts out of these additional validation and locking rules.

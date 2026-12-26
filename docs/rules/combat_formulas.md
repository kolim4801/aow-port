# Combat formulas and verified limits

This document records observations for GOG 1.36.0053. Unit, ability, spell and terrain definitions provide their parameters; constants explicitly described below are engine behavior. Several attractive interpretations remain unverified and are identified as such.

## 1. Hit chance and damage

For damage parameter `D` and difference `a = Attack - DefenseOrResistance`, set `t = 10 - 2*a`. Assuming the random function's usual uniform `0..19` contract, draw `r` from that range. If `D <= 0`, return zero without drawing. Otherwise apply these tests in order:

1. `r <= 1`: zero; `r >= 18`: `D`.
2. If `t > r` or `t >= 18`, zero.
3. Otherwise return `1 + trunc(((D-1)*(r-t) + floor((18-t)/2))/(18-t))`.

Thus the forced-miss (r <= 1) and forced-max (r >= 18) roll bands each contribute a baseline 10% probability under the assumed random contract; additional rolls can also resolve to zero when t > r or t >= 18 (e.g. 90% zero at a = -4) or round to D when a is high (e.g. 15% full damage at a = 5, D = 10). The following illustrative table uses `D = 10`; the damage sequence lists outcomes for `r = 0..19` in order. A positive outcome counts as a hit.

| Attack − defense | Hit probability | Damage by roll, 0 through 19 |
|---:|---:|---|
| -4 | 10% | 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 10, 10 |
| -3 | 20% | 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 6, 10, 10 |
| -2 | 30% | 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 6, 8, 10, 10 |
| -1 | 40% | 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 3, 4, 6, 7, 9, 10, 10 |
| 0 | 50% | 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 6, 7, 8, 9, 10, 10 |
| 1 | 60% | 0, 0, 0, 0, 0, 0, 0, 0, 1, 2, 3, 4, 5, 6, 6, 7, 8, 9, 10, 10 |
| 2 | 70% | 0, 0, 0, 0, 0, 0, 1, 2, 3, 3, 4, 5, 6, 6, 7, 8, 9, 9, 10, 10 |
| 3 | 80% | 0, 0, 0, 0, 1, 2, 2, 3, 4, 4, 5, 6, 6, 7, 7, 8, 9, 9, 10, 10 |
| 4 | 90% | 0, 0, 1, 2, 2, 3, 3, 4, 4, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10 |
| 5 | 90% | 0, 0, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 10 |

The deterministic `DMDCtoDV(n,a)` conversion is separately verified; its relationship to the sum of rounded individual rolls and its input units are not established. It is not safe to substitute `5 * sum(roll damage)` for it. For ordinary nonnegative intermediate values, let `c = 10 - 2*a`, `d = 18-c`:

- `n <= 0`: `0`.
- `c > 18`: `5*n`.
- `0 <= c <= 18`: `5*(n + d + floor(((n-1)*d+1)/2) + (c != 0))`.
- `c < 0`: with `k = -c`, `5*(n + d + floor(((n-1)*d+1)/2) - k - floor(trunc(((n-1)*k*k + k+19)/(k+19))/2))`.

The observed implementation uses fixed-width arithmetic and logical shifts; overflow or negative intermediate values require corresponding machine-width semantics. Its role as an expected-value calculation is not independently established.

## 2. Damage types and hit points

| Type | Mask | Type | Mask |
|---|---:|---|---:|
| Fire | `0x001` | Cold | `0x002` |
| Lightning | `0x004` | Magic | `0x008` |
| Poison | `0x010` | Death | `0x020` |
| Holy | `0x040` | Physical | `0x080` |
| Wall | `0x100` | None | `0x200` |

Let `S = AttackTypes & ~TargetImmunities`. If `S == 0`, damage is zero. Otherwise roll once; when `(S & ~TargetProtections) == 0`, replace damage with `trunc((damage+1)/2)`. A qualifying physical strike starts with Physical and ORs the Fire, Cold, Lightning, Poison, Death, Holy and Magic enhancement bits as applicable. This is one combined mask, not a separate roll per type.

Damage application accepts `0..49`, applies `min(damage, current_HP)`, and subtracts it from HP. If applied damage is nonzero and the resulting HP is zero, the death callback runs.

## 3. Melee, ranks and abilities

Eligible sides alternate their entries. Each receives two strikes; Extra Strike adds one to the initiator's quota. The defender acts first only when eligible, having First Strike while the initiator lacks it. Charge adds 2 damage to the initiator's first strike; defending Parry subtracts 2 attack from that strike. Dragon Slaying adds 3 attack and 3 damage against the corresponding target condition; its identification as dragons needs the target predicate verified. Two further conditions add 2 attack and 2 damage against alignment categories, but their association with Holy and Unholy Champion is not verified. The examined calculation establishes no separate directional backstab or flanking bonus; other layers were not exhaustively ruled out.

On-hit flags include a one-HP heal when nonzero damage is dealt to a qualifying non-machine target. Two other flags dispatch status effects, but their identification as Cause Fear and Entangle Strike requires further tracing.

Rank uses a definition-supplied base: experience `< 2*base` gives None; otherwise `< 6*base` gives Silver; otherwise Gold. The literal comparison also applies at edge cases.

| Rank | Attack | Defense | Damage | Resistance | HP |
|---|---:|---:|---:|---:|---:|
| None | 0 | 0 | 0 | 0 | 0 |
| Silver | +1 | +1 | 0 | 0 | +1 |
| Gold | +1 | +1 | +1 | +1 | +2 |

Attack, Defense, Damage and Resistance getters clamp to `1..10`; this does not establish an HP clamp.

Registered families include elemental strike enhancements; archery, boulders, stones, javelins, darts, cannon and bolts; fire, cold, black, divine and gas breaths; possession, web, entangle, turn undead, invoke death, healing, dispel, command, wall crushing, round attack and self destruct. Passive and enchantment families include marksmanship, pass wall, haste, blessings, curses and protections. Registration alone does not establish every effect, identifier, or activation rule.

## 4. Ranged attacks and trajectory

Range categories are Touch, Short, Medium and Long. A selection path maps three category values to limits 4, 8 and 12, and one spell-like path uses a positive data-defined limit or 100; mapping those categories to the named ranges is not established. A selection gate compares a unit property with its current budget, consistent with a full-movement requirement, but the property is not independently identified.

A data-driven ranged repeat count determines how many actions are generated. An optional level-indexed modifier adds the following to the base values; its association with Marksmanship is not independently established:

| Level | Attack | Damage |
|---:|---:|---:|
| 1 | +1 | +0 |
| 2 | +1 | +1 |
| 3 | +2 | +1 |
| 4 | +2 | +2 |

For trajectory endpoints, sampling uses `N = max(2, trunc(100*(abs(dx)+abs(dy))/step))`, with samples `i=0..N` and each horizontal coordinate `start + trunc((end-start)*i/N)`. Height is zero for one parameter setting; otherwise a square-root expression uses distance to the nearest end and subtracts `trunc(10*N/parameter)`. Exact height conversion and assignment to projectile classes are unresolved. Intermediate endpoint tiles are excluded from obstacle examination; full line-of-sight penalties remain unresolved.

In fast combat, wall situation value 2 produces a penalty of 2 to the first ranged action parameter, inferred to be Attack; the meaning of that wall situation is not independently established. Other values produce no such penalty.

## 5. Siege and terrain

Two indexed wall maximum HP values are 7 and 13; their mapping to wood and stone is not verified. Wall HP is clamped at zero. A wall returns a signed defense delta of `-2`; certain wall damage paths subtract that delta, increasing their defense argument by 2. A terrain defense query retains the maximum of its existing value and the data-defined terrain modifier. A bonus for a unit standing behind or on a wall is not established by these observations.

Wall Crushing's damage-value calculation uses Attack 6, Damage 6, and Fire plus Wall (`0x101`). Intact and destroyed walls use different movement paths. Walls and gates have distinct passability checks and several ability and movement flags participate; exact Flying, Pass Wall, Wall Climbing and owner-gate semantics remain unresolved.

## 6. Resistance and combat magic

The unified damage roll has a selector that chooses the defender's Defense or Resistance, with the same immunity and protection mask handling. The individual roll modes and parameters for spells and status abilities including Turn Undead, Web, Possess and Invoke Death have not been traced through their indirect calls. Their action execution consumes stored results; damage-action generation stores a generated result before execution. This supports separating generation from execution, but complete replay serialization and every ability's roll mode remain to be verified.

## 7. Morale

| Tier | Value | Reverse value range | Defense and Resistance |
|---|---:|---|---:|
| Terrible | 10 | `<=20` | -2 |
| Poor | 30 | `21..40` | -1 |
| OK | 50 | `41..60` | 0 |
| Good | 70 | `61..80` | 0 |
| High | 90 | `>80` | 0 |

The morale calculation returns 50 in three special cases, including a disabled flag and a unit-type condition; machine identification is inferred. Otherwise it starts with a helper-provided baseline, conditionally applies terrain-indexed `-10` and `+10`, and applies `-40` and `-80` for two ability conditions, then clamps to `0..100`. The corresponding terrain and fear labels are not fully verified. Attack and Damage getters do not use the morale table directly.

## 8. Battlefield geometry and deployment

The shape table has 65 columns and 58 rows; these dimensions do not independently establish the full underlying map dimensions or sector semantics. Deployment indexes two coordinate tables with `(direction_index-1)*8 + unit_slot`, six groups of eight. A separate flagged branch applies group offsets `(0,+2), (-2,+1), (-2,-1), (0,-2), (+2,-1), (+2,+1)`. Their exact attacker, defender and adjacent-stack meanings remain unresolved.

Breath evaluation uses a direction-indexed table of six groups of twelve hex numbers and a separate twelve-entry hit table. The precise direction mapping, hit order and cone geometry remain unresolved.


Decoded `DefPos` coordinates, indexed by direction and unit slot, are `(X, Y)`:

| Direction | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 |
|---|---|---|---|---|---|---|---|---|
| 1 | (32, 26) | (30, 27) | (34, 27) | (32, 28) | (28, 28) | (36, 28) | (30, 29) | (34, 29) |
| 2 | (34, 27) | (36, 28) | (32, 26) | (38, 29) | (30, 27) | (36, 30) | (32, 28) | (34, 29) |
| 3 | (36, 30) | (34, 31) | (38, 29) | (32, 32) | (36, 28) | (30, 31) | (34, 29) | (32, 30) |
| 4 | (32, 32) | (34, 31) | (30, 31) | (32, 30) | (36, 30) | (28, 30) | (34, 29) | (30, 29) |
| 5 | (30, 31) | (28, 30) | (32, 32) | (26, 29) | (34, 31) | (28, 28) | (32, 30) | (30, 29) |
| 6 | (28, 28) | (30, 27) | (26, 29) | (32, 26) | (28, 30) | (34, 27) | (30, 29) | (32, 28) |

`BreathHit`, indexed from 0 to 11:

| Index | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Value | 0 | 1 | 4 | 7 | 8 | 2 | 5 | 9 | 10 | 3 | 6 | 11 |

`BreathHN` spiral hex-number indices, indexed by direction and entry:

| Direction | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 1 | 1 | 18 | 7 | 8 | 36 | 19 | 20 | 59 | 60 | 37 | 38 | 39 |
| 2 | 2 | 8 | 9 | 10 | 21 | 22 | 23 | 39 | 40 | 41 | 42 | 43 |
| 3 | 3 | 10 | 11 | 12 | 24 | 25 | 26 | 43 | 44 | 45 | 46 | 47 |
| 4 | 4 | 12 | 13 | 14 | 27 | 28 | 29 | 47 | 48 | 49 | 50 | 51 |
| 5 | 5 | 14 | 15 | 16 | 30 | 31 | 32 | 51 | 52 | 53 | 54 | 55 |
| 6 | 6 | 16 | 17 | 18 | 33 | 34 | 35 | 55 | 56 | 57 | 58 | 59 |

## 9. Turns and termination

A new-turn path conditionally refreshes a unit budget from a getter; movement subtracts a cost and clamps at zero. Melee, touch and ranged wrappers check availability and queue commands, with path-count conditions for melee and touch. The precise movement-point meaning, full refresh rules, action costs, turn alternation and flee locations remain unresolved.

Combat result values are Idle 0, Busy 1, CannotInflictDamage 2, Victory 3, Defeat 4, BothDefeated 5, NoDefenders 6, Undecided 7, CannotBreachWall 8 and Fled 9. The general termination check stops when either side's checked count becomes zero or another unresolved stop condition is set. Exact result selection requires further tracing.

## 10. Fast combat

Execution checks wall breaching and undestroyed conquer objects, then repeats wall validation, combat-round execution or termination, followed by a termination check. Round distance is `2*(round-1)`, plus 1 when a current-player property is zero; identifying that property as a defender offset remains unverified. Touch, Short, Medium and Long add `0, 1, 2, 4` respectively to a helper value for the fast-combat reachability comparison; these are not established tactical hex ranges.

Each round iterates players in list order and makes priority passes 0, 1 and 2 over eligible units in reverse order. A sorted command is executed when its priority is at most the current pass. If no command exists, a particular eligibility test succeeds, and the attacker cannot crush walls, command generation is retried with a temporary flag only when attacker ballistic combat value exceeds `1.5 * defender ballistic combat value`. The flag's tactical interpretation is unresolved. If nothing acted and the round exceeds `GetRoundDistanceMax`, combat terminates. The maximum is computed over eligible objects' distance values.

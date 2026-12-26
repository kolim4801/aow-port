# AI, campaigns, and multiplayer

## Classic 1.36 strategic AI and tactical AI

### Strategic player controller

`TAIPlayerControl` uses `TAIPlayerProcessPhase` values `None`, `Main`, and `Loop`; the latter two are active processing phases. `SetupProcessPhase` clears the active action queue, walks registered `TAIPlayerAction` subclasses that support the requested phase, constructs and sets up eligible actions, and stores the phase. In `Main`, player-level setup and one-shot actions run sequentially: each is activated and processed, then freed when `Process` returns false. When the list drains, control transitions to `Loop`, which cycles round-robin through persistent group and sub-controller actions under per-slice time and cycle budgets.

Engine interfaces expose resource and savings budgets (`TAIBudget`, `TAISavingsBudget`, `TAITransporterBudget`, and city-specific Upgrade, Research, and Fortify budgets), army groups (`TAIGroup`), skirmish group updates, diplomatic execution (`ExecuteAI`, `UpdateAIDiplomaticActionsLog`), and production, recruitment, and cooperation controls.

### Budget allocation

`TAIBudget.UpdateDayRequirements` computes the remaining requirement as target minus accumulated resources for each of two resource tracks. If remaining turns are positive, it decrements the countdown to a minimum of 1 and divides each remainder evenly by the remaining turns. If the countdown is 0, it caps each remainder against its per-turn ceiling. Expense modes are `Budget`, `BudgetThenPool`, and `PoolThenBudget`.

### Army groups and behavior

| Group family | Modes |
| --- | --- |
| Main groups (`MainAG`) | `Passive`, `Fortify`, `Suicidal`, `Transport` |
| Player behavior groups (`BehaviorAG`) | `Normal`, `Aggressor`, `Defender`, `Expander`, `Scorcher`, `Skirmish` |
| Independent groups (`IndependentAG`) | `Guard`, `GuardArea`, `Patrol`, `Raid`, `Refuge`, `Scout` |

`TPlayerBehavior` provides `Normal`, `Aggressor`, `Defender`, `Expander`, `Scorcher`, and `Random`. Independent groups are governed by `TIndependentAIMode`: `Off`, `Passive`, `Normal`, and `Aggressive`.

Target modes are `Attack`, `Raid`, `Recruit`, `Produce`, `Hunt`, `Fortify`, `Defend`, `GuardArea`, and `AttackArmies`; target types are `Attack` and `Negotiate`. Cooperation modes are `None`, `AutoCooperate`, and `CompleteCooperateOnly`; recruitment modes are `None`, `AutoRecruit`, `CompleteRecruitOnly`, and `ForceRecruit`; production modes are `None`, `AutoProduce`, and `CompleteProduceOnly`.

A movement executer progresses from `Idle` to `Busy`, then to `Done`, `OutOfMovePoints`, `Failed`, or `Invalidated`. Transport progresses through `Idle`, `Boarding`, `Transporting`, `Arriving`, `Guarding`, `Dumping`, `Dumped`, and `Done`.

The behavior group's `ProcessStates` is a 12-state indexed controller (0–11) dispatching subordinate target selectors, recruitment and production coordinators, and movement executers. `Normal` configures target preference weight constants 1.5, 0.9, 0.7, 1.3, and 2.0. `GetRandomGroupBehavior` samples a 10-entry weighted behavior table indexed 0–9. `TGuardAreaAGC` prioritizes qualifying target categories with `score = base * 100 - distance * 5 + bonus`.

### AI difficulty scaling

The gold formula applies to the income value computed by `UpdateIncome`; mana scaling applies to `GetNetPowerToMana` after research allocation.

| Player tier | Gold income | Mana conversion |
| --- | --- | --- |
| Human | baseline | 1.00 × baseline |
| `ptCPU1` | 1.0 × income | 1.00 × baseline |
| `ptCPU2` | 1.0 × income | 1.25 × baseline |
| `ptCPU3` | 2.0 × income | 1.50 × baseline |
| `ptCPU4` | 2.5 × income + 50 | 1.75 × baseline |
| `ptCPU5` | 3.0 × income + 100 | 2.00 × baseline |

City production heuristics, spellcasting selection weights, and diplomacy acceptance formulas require deeper tracing.

### Tactical combat AI

`TCAI` has statuses `Idle`, `Busy`, and `Done`; its eight move types are `Move`, `Touch`, `Melee`, `Ranged`, `Fake`, `MoveRanged`, `WallTouch`, and `WallRanged`. Pathfinding flags include `mmaiMove` and `mmaiWall`.

Both `BeginTurn` and `ContinueTurn` invoke `EvalBattle`, a multi-phase evaluator dispatching states 0–5 across active units and move candidates through `EvalAll`, `EvalHex`, `EvalArea`, `EvalPath`, `EvalBreath`, `MakeTerrainPath`, `CheckUnit`, and `CreateMove`.

`UnitSafe` initializes a base unit value of `20 * value * weight / denom`, halved for a secondary unit category. It scans hostile threats at distances below 15 hexes and subtracts `(15 - distance) * threat_value` for each, then scans friendly and secondary units. `ChargeFromPos` scans the six cyclic adjacent hex slots, numbered 1–6, for open-slot adjacency and multiple gaps. `EvalBreath` evaluates all six directions and 12 cone hexes per direction using `BreathHN` and `BreathHit` to score multi-target placement.

## Campaign branching and carryover

### Data structure and node graphs

`Keepers.CAM` and `Storm.CAM` each contain 42 scenario-list entries. `IndexOfID` searches the stored scenario ID, which is distinct from the zero-based list index. Non-terminal playable entries contain a four-slot link vector `[slot0, slot1, slot2, slot3]`, with `-1` for unused slots; terminal victory and defeat entries use shorter terminal records. In both campaigns slot 2 is unused; slots 0 and optional 1 may lead to playable successor scenarios or terminal victory endings (nodes 31–33 for Keepers; 26, 41, and 42 for Cult of Storms), while slot 3 leads to a terminal or defeat entry. The slot-3 defeat-only semantics and runtime handling of property 21 edge lists are inferred from the shipped `.CAM` graph topology and observed naming, pending direct tracing of the original campaign-advance reader.

#### Keepers

There are 25 playable nodes, candidate splits at 3, 9, 14, and 18, victory endings 31–33, and 14 defeat or terminal entries: 2, 4, 6, 8, 10, 34–42. Every winning path spans 12 scenarios; defeat links exit early. The summary table and Mermaid flowchart show the 25-node winning progression plus the five early-split defeat links (2, 4, 6, 8, 10). The `Defeat` destinations are not player-selectable routes. The remaining nine defeat/terminal entries (34–42) are data-driven at runtime directly from this shipped `.CAM` file's `TAoWCampaignScenario` property 21 edge lists, rather than hardcoded in the summary diagram.

| Node or chain | Next | Defeat |
| --- | --- | --- |
| 1 | 3 | 2 |
| 3 | 5 or 7 | 4 |
| 5 | 9 | 8 |
| 7 | 9 | 6 |
| 9 | 11 or 15 | 10 |
| 11 → 12 → 13 → 14 | 19 or 23 | see .CAM |
| 15 → 16 → 17 → 18 | 23 or 27 | see .CAM |
| 19 → 20 → 21 → 22 | 31 | see .CAM |
| 23 → 24 → 25 → 26 | 32 | see .CAM |
| 27 → 28 → 29 → 30 | 33 | see .CAM |

```mermaid
flowchart LR
  1 --> 3
  1 -. defeat .-> 2
  3 --> 5 & 7
  3 -. defeat .-> 4
  5 --> 9
  5 -. defeat .-> 8
  7 --> 9
  7 -. defeat .-> 6
  9 --> 11 & 15
  9 -. defeat .-> 10
  11 --> 12 --> 13 --> 14
  14 --> 19 & 23
  15 --> 16 --> 17 --> 18
  18 --> 23 & 27
  19 --> 20 --> 21 --> 22 --> 31
  23 --> 24 --> 25 --> 26 --> 32
  27 --> 28 --> 29 --> 30 --> 33
```

#### Cult of Storms

There are 25 playable nodes, candidate splits at 2, 5, 9, and 13, victory endings 26, 41, and 42, and 14 defeat or terminal entries 27–40. Every winning path spans 12 scenarios; defeat links exit early. The summary table and Mermaid flowchart show the 25-node winning progression plus the five early-split defeat links (27–31). The `Defeat` destinations are not player-selectable routes. The remaining nine defeat/terminal entries (32–40) are data-driven at runtime directly from this shipped `.CAM` file's `TAoWCampaignScenario` property 21 edge lists, rather than hardcoded in the summary diagram.

| Node or chain | Next | Defeat |
| --- | --- | --- |
| 1 | 2 | 27 |
| 2 | 3 or 4 | 28 |
| 3 | 5 | 30 |
| 4 | 5 | 29 |
| 5 | 6 or 10 | 31 |
| 6 → 7 → 8 → 9 | 22 or 18 | see .CAM |
| 10 → 11 → 12 → 13 | 18 or 14 | see .CAM |
| 14 → 15 → 16 → 17 | 26 | see .CAM |
| 18 → 19 → 20 → 21 | 41 | see .CAM |
| 22 → 23 → 24 → 25 | 42 | see .CAM |

```mermaid
flowchart LR
  1 --> 2
  1 -. defeat .-> 27
  2 --> 3 & 4
  2 -. defeat .-> 28
  3 --> 5
  3 -. defeat .-> 30
  4 --> 5
  4 -. defeat .-> 29
  5 --> 6 & 10
  5 -. defeat .-> 31
  6 --> 7 --> 8 --> 9
  9 --> 22 & 18
  10 --> 11 --> 12 --> 13
  13 --> 18 & 14
  14 --> 15 --> 16 --> 17 --> 26
  18 --> 19 --> 20 --> 21 --> 41
  22 --> 23 --> 24 --> 25 --> 42
```

### Scenario completion and carryover

On `FinishScenario`, the campaign calls transfer retrieval (`Retrieve`) and writes a campaign autosave (`casScenarioFinished`). The transfer pool retrieves the player's Leader record and both item collections, clearing those collections on the copied record to avoid duplication, and collects candidate Heroes, Items, and Units.

`AddHero`, `AddItem`, and `AutoSelect` select against a shared transfer-point budget, rather than a single fixed slot count. Each candidate Hero, Item, or Unit has a point cost. Duplicate selections and selections exceeding the remaining balance are rejected; accepted selections deduct their cost. Exact candidate cost formulas, default scenario transfer budgets, and spell and sphere carryover rules remain to be traced fully.

## Multiplayer turn models and network synchronization

### Play modes and ordering

`TPlayMode` offers `None`, `Turn` (classic sequential), and `Simultaneous`. `TTurnOrderMode` offers `Fixed`, `Random`, and `Changing`. `TPlayerConnectionType` offers `Local`, `Network`, and `Email`; the network layer's `TPlayerConnectionMode` offers `Local`, `Remote`, `Global`, and `Free`.

### Sequential and simultaneous turns

`TTurnPlayerControl` iterates the turn-order list. `EndTurn` locates the active player, advances and wraps the index, performs end-of-day or round-wrap processing when returning to index 0, skips ineligible or terminated players, and calls `NewTurn` for the next active player.

Under `TSimultaniousPlayerControl`, eligible players submit actions concurrently during the same day. `EndTurn` marks the submitting player ready and returns while another eligible active player has not ended their turn. Once all eligible players are ready, it performs per-player end-of-turn processing and triggers the shared day transition. `TEndTurnMode` provides `EndTurn` and `CancelEndTurn`; `memSimultaneous` flags simultaneous movement or combat events. `TCombatFlowControlTE` controls auto-switching, AI-executer locking and unlocking, tactical combat activation, and turn-timer enabling and disabling. Same-hex simultaneous collision tie-breaking requires further tracing.

### Hotseat and play-by-email

Hotseat handover uses `THotSeatMode` states `Waiting`, `ShowNextLog`, `ShowingLog`, and `Idle`. Tactical combat uses `TCombatMoveMode` states `Moving`, `RequestingCombatType`, `SetupReady`, `CombatExecuted`, `CancelCombat`, `SetupHotseat`, and `RestoringHotseat` to support presentation of queued per-player turn and combat event logs before control passes to the next local human player.

For play-by-email, `TPBEMPlayerControl` and `TEmailGame` verify player state at `EndTurn`, package the turn save through `EndTurnGameSavedCallBack`, and support `TEmailSendMode` values `Automated`, `Manual`, and `Cancel` for dispatching the packaged turn file before turn handoff completes.

### LAN token execution and synchronization

The session lobby progresses through `TSetupPhase` states `Idle`, `SetupPlayers`, `CustomizeLeaders`, `SendMap`, `LoadMap`, `Synchronize`, and `SetupMap`. `TMapValidationInfo` reports `Unknown`, `Invalid`, `InvalidMap`, or `Valid`.

The deterministic lockstep token queue uses `TTokenExecuter`, `TTokenControl`, `TTokenPackage`, `TTokenEvent`, `TTokenEventList`, and `TPassTokenTE`. `TTokenExecuterMode` supports `AutoSwitch` and `ManualSwitch`; prefetching reports `Wait` or `Done`. The queue handles system events, counts events, executes queued token events with `Executing`, `Done`, or `Failed` status, and hands off the token when a player's queue drains.

`TSyncTE` compares the executor's local state hash or sync value from `GetSyncValue` with the transmitted event's stored sync value, invoking the `pcfOutOfSync` callback on mismatch. `TPlayerConnectionFailure` categorizes failures as `None`, `TimeOut`, `Disconnected`, or `OutOfSync`.

The `aowDPlay.dpl` transport abstraction wraps session creation and joining, player roster management, message, chat, and ping transmission, file transfer of map and save chunks with progress and completion events, and receive polling. `Network.dpl` supplies the associated network execution and synchronization interfaces.

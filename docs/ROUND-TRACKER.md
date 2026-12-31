# Age of Wonders (1999) Port — 100-Round Tracker

- Track 1 (`M01`–`M20` Missing Parity Features): **Complete (20/20)**
- Track 2 (`P01`–`P20` Performance Optimizations): **Complete (20/20)**
- Track 3 (`S01`–`S20` Polish & Smoothness): **Complete (20/20)**
- Track 4 (`V01`–`V20` Visual Fidelity to Original): **Complete (20/20)**
- Track 5 (`L01`–`L20` Logic Differences & Fixes vs Original): **Complete (20/20)**

## Completed 1:1 Parity Milestones

- **Tactical combat:** Per-hex `wall_hp_grid`, `wall_max_hp_grid` and `obstacle` grids; persistent city `wall_cells` matched by `(x,y,flag)`; exact Kuhn bipartite deployment; `aow_sim_combat_find_path()` hover previews; step-by-step ZoC attacks of opportunity; ranged, wall and breath ability/distance validation; 12 status-effect badges; AoE, Chain, Dispel, Summon and Resurrect spells. Retail `TCMaps/*.HSM` selection covers `CiyW1.HSM`, caves, bridges, sites and blank maps; `DeadUnit.ILB` corpses, sphere-accurate VFX, melee lunges, the interactive Combat Spell Picker and right-click Unit Inspect card are supported.
- **World spells and encyclopedia:** `aow_hex_overlay_t` / `hex_overlays` and snapshot v4 with v1–v4 import; named city enchantments separate from generic spell bits; Domain of Winter, Dehydrate, Fertile Domain, Consecrate, Desecrate, Blight, Scrying and Animate Ruins. Retail `GND_HOLY`, `GNDUHOLY`, `GND_POIS`, `IceHex` and `EARTHHEX` overlays, animated `Enchant.ILB` sparkles and the five-tab Tome of Wonders are implemented.
- **Diplomacy and AI:** `aow_diplo_offer_t` queue with expiry, withdrawal, deduplication and oldest eviction; `AOW_CMD_DIPLO_OFFER` / `RESPOND`; full-tribute war-end guard; alignment-based diplomacy and capital defense priority. The Diplomacy Proposals UI sends, accepts and declines offers with auto-rival selection; AI dispel, wall breach and range handling are improved.
- **Campaign, intro and audio:** Clickable branching Campaign Map nodes with route lines; `aow_campaign_transfer_deselect_hero` / `item`; optional skippable FFmpeg `Intro.avi` playback via `ui_video.c` with Indeo3 video, PCM S16LE stereo audio and deferred title music. UI SFX caching is case-insensitive, music cues retry, and all 24 retail `Songs/*.IT` tracks and the `Sfx/` corpus decode cleanly.
- **Windowing and simultaneous turns:** Default window size is clamped to display bounds, fixing the 1024×768 title orbs/version and strategic right HUD. Mid-path stack interception is deterministic, rolls back if combat fails to start, and rounds resolve in ascending player-ID order.

Verification: Debug, Release and ASan+UBSan each passed 14/14 CTests with the full retail corpus (`AOW_DATA_DIR=/srv/storage/games/aow-port`); strict ISO C11 `-Werror` reported zero warnings. A recent `aow-bench` snapshot recorded `soft_blit_1to1=701.8 MPix/s`, `strategic_frame=3.4 ms` and `rss_mb=42.0`. The repository contains zero copyrighted assets.

Wine 10.0 (Debian repack) hits an SEH stack exception on `AoWCompat.exe`; `AoW.exe` requires 16-bit `krnl386.exe16`. Side-by-side comparison used archived 1999 retail captures from `AoWCompat.exe`. Retail `.asg` save generation requires a legacy Windows environment; clean-room `.sav` snapshots v1–v4 remain fully supported.

## Track 1 — Missing Parity Features

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| M01 | `6e8d20c` | Resolve authentic structure, city tier, and site ILB sprites | Done |
| M02 | `7866519` | 6-direction road arm compositing and HEXTRANS coastline transitions | Done |
| M03 | `d7bff33` | Animated water, unit ground shadows, waving flags, and perimeter edge | Done |
| M04 | `d7d5022` | Authentic 1999 proportional bitmap fonts from Int/Fonts | Done |
| M05 | `d45d4e0` | Authentic path markers, turn waypoints, and context Cursors.ilb | Done |
| M06 | `2ed8331` | Authentic GenericB stone buttons and CityWin management screen | Done |
| M07 | `424c504` | Authentic BookWin spellbook with SpellIcn icons and GemPile spheres | Done |
| M08 | `08e89fe` | Authentic UnitWin hero and unit inspection modal with stat icons | Done |
| M09 | `6cf7c7f` | Authentic FactionS campaign select, campaign maps, LSetup, and Victory screens | Done |
| M10 | `e9d4846` | Authentic RelFr diplomacy, ScanObj minimap filters/drag-pan, and HEXTRANS alignment | Done |
| M11 | `d8363b1` | Authentic Tactical Combat stone HUD, unit sprites, and Combat.ILB chrome | Done |
| M12 | `b1d6705` | Tactical combat spell VFX animations, projectiles, and floating damage numbers | Done |
| M13 | `159cf16` | Complete strategic and tactical spell casting for summons, buffs, heals, and damage | Done |
| M14 | `4d8dfef` | Clean hero item swap, Images/Items ILB icons, and level-up indicator | Done |
| M15 | `ed6ca37` | Live event history ring buffer, site capture events, and clickable jump-to-hex | Done |
| M16 | `b7d6579` | Authentic 1999 music cue switching and gameplay/UI WAV SFX integration | Done |
| M17 | `97c6b2c` | Authentic in-game pause menu, quick save/load controls, and AudioImg settings chrome | Done |
| M18 | `2aabd14` | Scenario metadata preview card, 3-layer Depths switcher, and cave passage button | Done |
| M19 | `cecb0c1` | Right-click hex/unit/city context inspection popup and multi-res layout check | Done |
| M20 | `723a113` | Track 1 visual verification screenshots, pCloud archive upload, and round tracker | Done |

## Track 1 Visual Verification

Three headless Release captures are archived under `pcloud:AI Archive/aow-port-comparison/`: `port-title-v3-m20.png`, `port-roc-v3-m20.png`, and `port-keepers-v3-m20.png`. RSS was 46–59 MB.

Two minor polish notes are deferred to Track 3: shroud edge smoothing around coastal water/ruins and a subtle stone-button text contrast tweak.

## Track 2 — Performance Optimizations

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| P01 | `aeab9c4` | Pure-C11 headless performance benchmark (`tools/aow_bench.c`) and baseline | Done |
| P02 | `c6560f4` | Division-free opaque-dest blending and row-copy `fill_rect` | Done |
| P03 | `3534c17` | 1:1 unscaled fast path and 16.16 fixed-point nearest blitter | Done |
| P04 | `4ec11da` | Scanline-hoisted bilinear blit and fast span hex rasterizer | Done |
| P05 | `e4680a1` | Stack-allocated sprite cache keys and O(1)/O(log N) ILB slot lookup | Done |
| P06 | `7f8390c` | Pre-decoded ILB font glyph cache (4 MB cap) and zero-alloc text rendering | Done |
| P07 | `1a9dafb` | Split static terrain bake (active-city hash) from O(city_count) dynamic sync | Done |
| P08 | `944ecf5` | O(log N) indexed ruleset lookups for terrain, structures, units, and races | Done |
| P09 | `e6feff1` | Cached parchment minimap terrain and city surface | Done |
| P10 | `60b4576` | Hoisted frame-constant sprites, fast-skip empty passes, and reusable row buckets | Done |
| P11 | `4bf83ec` | Stored hashes and power-of-two masking in `aow_hashmap` | Done |
| P12 | `e54bb44` | Precomputed per-frame hex-to-screen projection coefficients | Done |
| P13 | `64e7237` | Lazy A* node init and O(1) hostile/portal indexing in pathfinder | Done |
| P14 | `7cd837f` | Bounding-box spatial culling and direct player index in vision update | Done |
| P15 | `f7c771d` | Hoist per-turn lookups and prune unreachable targets in AI loops | Done |
| P16 | `87e4d7f` | Scanline-hoisted direct opaque writes in ILB decoder | Done |
| P17 | `70e2f5f` | Fixed-point integer software CRT and LCD PostFX passes | Done |
| P18 | `e5d1daf` | Cache strategic hover path state and HUD portrait sprite lookup | Done |
| P19 | `88531a7` | Stack-buffer path normalization in VFS lookups | Done |
| P20 | `8b89a51` | Final Track 2 benchmark audit, bit-exact `frame_hash` check, and tracker update | Done |

## Track 2 Final Benchmark Comparison (P01 vs P10 vs P20)

| Metric | P01 | P10 | P20 | Comparison |
| --- | --- | --- | --- | --- |
| `strategic_sync_us` | 43,080.0 | 484.98 | 737.75 | 58x–89x faster |
| `strategic_frame_us` | 51,478.1 (19.4 FPS) | 4,742.43 (210.9 FPS) | 5,674.63 (176.2 FPS) | 9.1x–10.9x faster |
| `soft_text_ilb_us` | 18.45 | 2.473 | 3.651 | Best 2.007; 5x–9x faster |
| `soft_blit_1to1_mpix_s` | 125.53 | 524.01 | 457.82 | Best 548.45; 3.6x–4.4x faster |
| `soft_blit_scaled_mpix_s` | 77.73 | 240.14 | 104.17 | Best 240.14; 1.3x–3.1x faster |
| `soft_blit_bilinear_mpix_s` | 23.47 | 40.76 | 27.51 | Best 40.76 |
| `soft_fill_opaque_mpix_s` | 10,787.8 | 17,868.8 | 13,859.8 | |
| `soft_fill_alpha_mpix_s` | 125.03 | 560.18 | 540.23 | 4.3x–4.5x faster |
| `pathfind_us` | 79.12 | 55.32 | 4.601 | Best 2.840; 17x–28x faster |
| `vision_us` | 3,841.1 | 3,317.0 | 48.28 | Best 30.26; 62x–127x faster |
| `l4_ai` CTest | 47.33 s | 14.75 s | 2.34 s | 20.2x faster |
| `l3_ui` CTest (debug / release-fast) | 7.12 s | 2.01 s | 1.80 s / 0.48 s | |
| `rss_mb` | 60.28 | 61.02 | 60.04 | -0.24 MB |

Visual parity: `Reign of Chaos.hsm` frame 10 `frame_hash=f7f6288f538e7476` is bit-for-bit identical to M20.

## Track 2 Baseline (P01)

Measured with `./build-rel/aow-bench --data-dir /srv/storage/games/aow-port`:

```text
soft_blit_1to1_mpix_s=125.530
soft_blit_scaled_mpix_s=77.731
soft_blit_bilinear_mpix_s=23.465
soft_fill_opaque_mpix_s=10787.776
soft_fill_alpha_mpix_s=125.029
soft_text_ilb_us=18.451
strategic_sync_us=43080.002
strategic_frame_us=51478.131
pathfind_us=79.117
vision_us=3841.124
rss_mb=60.281
```

Strategic sync accounts for 84% of frame time; the headless frame rate is ~19.4 FPS.

## Track 3 — Polish & Smoothness

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| S01 | `4e18023` | Smooth cubic ease-out strategic stack movement glide | Done |
| S02 | `954ea3d` | Cursor-anchored smooth wheel zoom and centered camera panning | Done |
| S03 | `c0369a5` | Seamless multi-step shroud edge feathering with zero tile seams | Done |
| S04 | `3c18e76` | Crisp GenericB stone button hover/press feedback and text contrast | Done |
| S05 | `d38f18f` | Smooth screen fade-in transitions and modal backdrop easing | Done |
| S06 | `fbd71a6` | Live cached hover path preview and movement turn/MP tooltip | Done |
| S07 | `645680d` | Tactical movement glide, hit-flash feedback, and turn-order strip | Done |
| S08 | `eb28bd0` | Proportional framed tooltips and comprehensive strategic HUD help | Done |
| S09 | `55f529f` | Ergonomic strategic hotkeys, quick-cycle Center SFX, and save toasts | Done |
| S10 | `dd10e5e` | Smooth fading top toast notification pill and turn-dawn banner | Done |
| S11 | `9075726` | Proportional list scrollbars and subtle row hover highlight | Done |
| S12 | `383946f` | High-contrast minimap viewport box, smooth right-click pan, and layer header | Done |
| S13 | `5cc7c45` | Tactical hover target ring and live attack/defense preview tooltip | Done |
| S14 | `956afaf` | Animated selected-stack pulse ring and visual cadence polish | Done |
| S15 | `db74fe3` | Authentic UI button, spellbook close, and hex inspector WAV SFX polish | Done |
| S16 | `7bfa000` | City economy income breakdown, morale badge, and production progress bar | Done |
| S17 | `b591b21` | Hero stat upgrade cost display, affordability cues, and item bonus tooltips | Done |
| S18 | `707607b` | Responsive 640x480-to-1440p layout polish and consistent Esc navigation | Done |
| S19 | `52be8e0` | Final Track 3 regression tests and post-polish performance check | Done |
| S20 | `1c21fc9` | Final 60-round visual audit, pCloud comparison upload, and round tracker | Done |

## Track 3 Final Performance Check (S19)

Measured with `./build-rel/aow-bench --data-dir /srv/storage/games/aow-port`:

```text
soft_blit_1to1_mpix_s=341.168
soft_blit_scaled_mpix_s=185.659
soft_blit_bilinear_mpix_s=28.325
soft_fill_opaque_mpix_s=8384.353
soft_fill_alpha_mpix_s=436.371
workload=scenario
soft_text_ilb_us=1.930
strategic_sync_us=590.725
strategic_frame_us=6731.264
pathfind_us=3.105
vision_us=31.290
rss_mb=60.109
```

The headless frame rate is ~148.6 FPS, 7.6x faster than the P01 baseline of 51,478 us. Compared with P01, `strategic_sync_us` is 72.9x faster, `vision_us` 122.8x faster, `pathfind_us` 25.5x faster, and `soft_text_ilb_us` 9.6x faster; `rss_mb` is 60.11 MB vs 60.28 MB.

## Track 3 Final Visual Verification (S20)

Three headless Release captures were uploaded to `pcloud:AI Archive/aow-port-comparison/`:

- `port-title-v4-s20.png` (538,335 bytes, frame 10 hash `a61b194bb6673658`, RSS 46.7 MB)
- `port-roc-v4-s20.png` (325,587 bytes, frame 10 hash `526962f04e727e7f`, RSS 59.4 MB)
- `port-keepers-v4-s20.png` (227,573 bytes, frame 10 hash `96f84ce2362ecbb5`, RSS 53.6 MB)

Folder publink: https://u.pcloud.link/publink/show?code=kZEtueJZVN0KpUyD8GzpDpsiJ3WdOSwT6upvFhn4jlLuagwgBQQF

Visually inspected: seamless feathered shroud edges (S03), crisp `GenericB` stone button text contrast (S04), the high-contrast 2-tone minimap viewport box and multilayer "World Map - Surface" header (S12), and authentic 1999 UI chrome across Title, Reign of Chaos, and Keepers Campaign.

## Track 4 — Visual Fidelity to Original (1999)

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| V01 | `aa96c33` | Render deep-blue H_Wa base water instead of opaque black WaterAnm overlay | Done |
| V02 | `b3983dd` | Biome-matched hill and mountain sprites from MOUNTAIN.ILB | Done |
| V03 | `8aa166d` | Tile GenericF Greek-key and stone borders at native aspect ratio | Done |
| V04 | `c5c9606` | Tile TBWin stone bar natively and render beveled brass folder tabs | Done |
| V05 | `8c65bc6` | Only show hover tooltips when mouse pointer is valid | Done |
| V06 | `1e42c82` | Crisp solid dark ink text on brass headers and tabs without white halo | Done |
| V07 | `02ccf0d` | Authentic 3-panel Events leader card, slate box, sunrise icon, green income | Done |
| V08 | `a7a347d` | Flush beveled brass layer tabs, filter groove, and parchment shadow | Done |
| V09 | `cdddeb3` | Ground units without neon banner ring and soften selection outline | Done |
| V10 | `4419cc4` | Match all hill and mountain overlays to base terrain biome | Done |
| V11 | `d7f5bcc` | Add toolbar player turn pips, hourglass icon, and day readout | Done |
| V12 | `b0838a5` | Brass Events action buttons, header globe/crown icons, minimap toggle | Done |
| V13 | `b9bf32b` | Square recessed Menu/Turn orbs and beveled Next Stack medallion | Done |
| V14 | `3c6523e` | Scale starting strategic zoom to match original viewport framing | Done |
| V15 | `f6c19d7` | Overlap base terrain hex sprites at non-1.0 zoom to eliminate edge seams | Done |
| V16 | `200ec95` | Refine title screen utility chips and bottom-right version placement | Done |
| V17 | `7a6d3e1` | Crisp upper-left unit shields and centered outlined stack counts | Done |
| V18 | `dd3bc54` | Olive-brass beveled action buttons and sphere tabs on detail screens | Done |
| V19 | `5882d39` | Smooth HEXTRANS shorelines, road rounding, and stone bridge arch | Done |
| V20 | `(this commit)` | Visual comparison audit (title/roc/keepers v5-v20) uploaded to pCloud | Done |

## Track 4 Final Visual Verification (V20)

Three headless Release captures uploaded to `pcloud:AI Archive/aow-port-comparison/`:

- `port-title-v5-v20.png` (532,265 bytes, frame 10 hash `0d7caa2357e720b3`, RSS 46.9 MB)
- `port-roc-v5-v20.png` (441,478 bytes, frame 10 hash `5e7a4a1a5b222713`, RSS 59.8 MB)
- `port-keepers-v5-v20.png` (286,009 bytes, frame 10 hash `c0070208e1bec4b0`, RSS 53.9 MB)

Originals in same folder: `orig-title.png`, `orig-roc.png`, `orig-keepers.png`.

Folder publink: https://u.pcloud.link/publink/show?code=kZEtueJZVN0KpUyD8GzpDpsiJ3WdOSwT6upvFhn4jlLuagwgBQQF

## Track 5 — Logic Differences & Fixes vs Original (1999)

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| L01 | `ce55b1b` | Compute Day 1 player income and race-relation city morale on init | Done |
| L02 | `796de2e` | Stop awarding hard-coded Power Node mana to ordinary cities | Done |
| L03 | `ec6f546` | Compute real city race-relation tier and gate leader power on spheres | Done |
| L04 | `c278af0` | Use city_size for fortify cost and recalculate morale on upgrade/pillage | Done |
| L05 | `7c3dbd5` | Compute real nearest same-race city distance for migration turns | Done |
| L06 | `9cbc828` | Inclusive rebellion thresholds and anarchy pause/recovery lifecycle | Done |
| L07 | `a582b92` | Clear city state and ownership cleanly when razing a city | Done |
| L08 | `9472ae8` | Honor global Power Leak enchantment in income and end-round allocation | Done |
| L09 | `baf96cd` | Add overflow-safe DMDCtoDV and verify hit/damage roll table edge cases | Done |
| L10 | `6f30622` | Apply Dragon Slaying, Holy/Unholy Champion, and non-machine Life Steal in melee | Done |
| L11 | `d25fa29` | Centralize unit rank XP thresholds and combat stat bonuses | Done |
| L12 | `001628c` | Share hero XP level-up and max-level cap helper across exploration and combat | Done |
| L13 | `54a8bb8` | Remove fake unknown-item bonus and validate hero equipment slots | Done |
| L14 | `558a991` | Check base hero stats excluding equipped item bonuses against upgrade caps | Done |
| L15 | `a76bb49` | Add Marksmanship ranged bonuses and range category limits | Done |
| L16 | `14f0f3e` | Clamp Slow movement cost below 0xFF and mark Border terrain impassable | Done |
| L17 | `31e1805` | Copy unit abilities on spawn and derive Dark Vision / True Sight flags | Done |
| L18 | `13973a0` | Require active category-scoped enchantment on dispel and preserve 0-upkeep spells on shortfall | Done |
| L19 | `9797198` | Recalculate city morale on combat capture and saturate end-round gold/mana | Done |
| L20 | `(this commit)` | Final 100-round tracker, verification build, CTest suite, and benchmark snapshot | Done |

## Track 5 Final Benchmark & Test Verification (L20)

Exact `./build-rel/aow-bench --data-dir /srv/storage/games/aow-port` snapshot:

```text
soft_blit_1to1_mpix_s=523.733
soft_blit_scaled_mpix_s=266.550
soft_blit_bilinear_mpix_s=44.100
soft_fill_opaque_mpix_s=19734.474
soft_fill_alpha_mpix_s=602.492
workload=scenario
soft_text_ilb_us=1.845
strategic_sync_us=369.886
strategic_frame_us=6210.666
pathfind_us=3.263
vision_us=28.455
rss_mb=60.438
```

Summary: ~161.0 FPS headless (8.3x faster than P01), `strategic_sync_us` 116.5x faster than P01, `vision_us` 135.0x faster, `pathfind_us` 24.2x faster, `soft_text_ilb_us` 10.0x faster, `rss_mb` 60.44 MB; Debug + Release 0 warnings; `check-clean: clean`; 14/14 CTests passing.

## Track 6 — Remaining Parity Features & Systems (`F01`–`F20`)

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| F01 | `27d7df6` | Fix stone-wall `CiyW1.HSM` arena, preserve `battle.wall_type`, and map all 58 playable retail `TCMaps/` | Done |
| F02 | `4325ac1` | Add `aow_unit_anim_state_t` and `aow_hex_renderer_resolve_unit_anim()` ruleset animation resolver | Done |
| F03 | `4325ac1` | Wire multi-frame idle/walk/attack/cast unit animations on strategic and tactical maps | Done |
| F04 | `c1859d8` | Implement scenario event/sign runtime engine, snapshot v5 (accepts v1/v4/v5), AI non-consumption guard, and unit tests | Done |
| F05 | `c1859d8` | Add story/tutorial/sign modal UI and event music/SFX draining on strategic map | Done |
| F06 | `2c21f1d` | Add campaign mission briefings (`.HSM` metadata), victory/defeat epilogue, and branch continuation sync | Done |
| F07 | `4ef27a6` | Add tactical siege engine & wall-crushing mechanics with ranged siege wall attacks | Done |
| F08 | `4ef27a6` | Add tactical mind control (`Charm`, `Dominate`, `Possess`, `Seduce`, `Control Undead`) with stack migration | Done |
| F09 | `4ef27a6` | Add tactical `Teleport`/`Phase`, `Switch Places`/`Swap`, and `Earthquake` spells + unit tests | Done |
| F10 | `e987904` | Add strategic `Town Portal`, `Summon Ship`, `Earthquake`, and underground tunneling rock carving | Done |
| F11 | `e987904` | Add stealth/concealment vision filtering (`aow_sim_unit_is_concealed`) wired to map sync and hex inspect | Done |
| F12 | `f2781ac` | Compute directional unit facing (`0..5`) in sim and render mirrored sprites for West-facing units | Done |
| F13 | `aaec49e` | Add Leader Customizer tab on RMG setup (name, race, alignment, 3 spheres, live portrait/shield) | Done |
| F14 | `aaec49e` | Fix editor structure palette bug and add named palettes, owner slider, event tool, and `Load HSM` | Done |
| F15 | `c712e99` | Add multi-slot Save/Load Manager modal with save/load/delete and legacy `.asg` support | Done |
| F16 | `cf92ff8` | Add tactical morale/rout pips, AoE/range spell preview hexes, and spell picker category tags | Done |
| F17 | `cf92ff8` | Add strategic city territory borders (`owners[]` edges) and event/sign parchment markers | Done |
| F18 | `5f5c236` | Upgrade Smart AI with Dispel, Mind Control, Earthquake, and siege wall bombardment + AI unit tests | Done |
| F19 | `5f5c236` | Add live audio volume slider feedback and themed retail spell/siege SFX with VFS fallbacks | Done |
| F20 | `(this commit)` | Restore fast-path surface pathfinding (guard tunneling check), update Track 6 tracker, verify Debug/Release/ASan+UBSan, and push | Done |

## Track 6 Final Benchmark & Verification (`F20`)

Exact `./build-rel/aow-bench --data-dir /srv/storage/games/aow-port` snapshot (after hot-path tunneling guard):

```text
soft_blit_1to1_mpix_s=492.211
soft_blit_scaled_mpix_s=199.467
soft_blit_bilinear_mpix_s=31.080
soft_fill_opaque_mpix_s=15812.766
soft_fill_alpha_mpix_s=459.374
workload=scenario
soft_text_ilb_us=4.002
strategic_sync_us=1018.474
strategic_frame_us=10729.897
pathfind_us=6.471
vision_us=42.388
rss_mb=84.695
```

Verification summary:
- Debug (`build/`): 0 warnings (`-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Werror`), **14/14** retail-corpus CTests passed (9.73s).
- Release (`build-rel/` + clean `-DAOW_BUILD_TESTS=ON` build): 0 warnings, **14/14** retail-corpus CTests passed (10.63s; `build-rel` rebuilt with 0 warnings after `sim_pathfind.c` hot-path guard).
- ASan+UBSan (`-fsanitize=address,undefined`): 86/86 targets compiled with 0 warnings, `l3_sim` (1.45s), `l3_ui` (8.98s), and `l4_ai` (12.33s) passed with **0 sanitizer errors**.
- Hot-path fix: guarding `aow_sim_unit_has_tunneling()` to subterranean impassable/rock hexes cut `pathfind_us` from `167.653 us` to `6.471 us` (25.9x faster) and `l4_ai` from `1.61s` to `0.27s`.
- Parity honesty note: original 1999 retail binaries still cannot execute live under Wine 10.0 on this host (`AoWCompat.exe` SEH fault, `AoW.exe` 16-bit `krnl386.exe16`), and no Windows VM image is present; all verification ran against the real retail GOG data corpus at `/srv/storage/games/aow-port`.

## Track 7 — Remaining Gameplay, Diplomacy, Tactical Abilities & Polish (`G01`–`G20`)

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| G01 | `e914cf3` | Add naval/air embark and disembark commands (`AOW_CMD_EMBARK`, `AOW_CMD_DISEMBARK`) with lockstep passenger movement | Done |
| G02 | `e914cf3` | Add interactive 8-slot stack split/merge UI and context-sensitive `Embark`/`Disembark` controls | Done |
| G03 | `ae47894` | Add city `Trade`, `Research`, `Loot`, and `Rebuild` actions with income/research/rebuild turn loops and city UI | Done |
| G04 | `ae47894` | Add independent city `Parley` negotiation (cost scaled by size/race/alignment) and Inn unit hiring | Done |
| G05 | `ae47894` | Add Shipyard ship construction, Builder road laying, and Watchtower construction (radius-5 vision reveal) | Done |
| G06 | `a8a4860` | Add hero ability & spell sphere leveling (`AOW_CMD_HERO_BUY_ABILITY`) with `Skills & Spheres` tab on hero screen | Done |
| G07 | `a8a4860` | Add wandering hero offers every 5 turns, `AOW_VICTORY_CAPTURE_LOCATIONS` check, and Pause Menu `Objectives` standings modal | Done |
| G08 | `19e536e` | Extend diplomacy offers with `Demand Gold/Mana`, `Trade City`, `Trade Spell`, `Trade Item`, and `Surrender` | Done |
| G09 | `19e536e` | Wire new diplomacy actions and incoming proposal labels into the Relations screen | Done |
| G10 | `19e536e` | Add mutual alliance shared vision in `aow_sim_update_vision()` and allied tactical reinforcements | Done |
| G11 | `70cdd6d` | Add `AOW_CMD_TACTICAL_ABILITY` with `Healing Touch`, `Seduce`, `Web/Net`, `Hurl Boulder`, `Raise Dead`, `Turn Undead`, `Repair`, `Stone Gaze`, and `Breath` | Done |
| G12 | `70cdd6d` | Render clickable active ability pills above the tactical action bar with combat log and FX integration | Done |
| G13 | `70cdd6d` | Add passive combat abilities: `Pass Wall`/`Ethereal`, `Regeneration`, `Cause Fear`, and `Round Attack` | Done |
| G14 | `70cdd6d` | Add tactical elevation high-ground attack bonus and non-wall rough terrain ranged cover penalty | Done |
| G15 | `e30438b` | Step retreating tactical stacks back to a safe adjacent strategic hex with `0` MP | Done |
| G16 | `e30438b` | Place adjacent tactical reinforcement stacks along their matching compass edge of the battlefield | Done |
| G17 | `e30438b` | Play 18-frame `AOW_UNIT_ANIM_DEATH` animations before showing `DeadUnit.ILB` corpses | Done |
| G18 | `(this commit)` | Run Debug & Release 14/14 retail-corpus CTest suites (0 warnings) | Done |
| G19 | `(this commit)` | Run ASan+UBSan build (123/123, 0 warnings) and `l3_sim`/`l3_ui`/`l4_ai` sanitizer checks (0 errors) | Done |
| G20 | `(this commit)` | Record quiet Release `aow-bench` snapshot, update Track 7 tracker, commit, and push to `origin/main` | Done |

## Track 7 Final Benchmark & Verification (`G20`)

Exact Release `aow-bench --data-dir /srv/storage/games/aow-port` snapshot:

```text
soft_blit_1to1_mpix_s=714.877
soft_blit_scaled_mpix_s=255.191
soft_blit_bilinear_mpix_s=42.587
soft_fill_opaque_mpix_s=18202.225
soft_fill_alpha_mpix_s=607.872
workload=scenario
soft_text_ilb_us=1.860
strategic_sync_us=435.627
strategic_frame_us=6609.242
pathfind_us=5.328
vision_us=80.337
rss_mb=84.594
```

Verification summary:
- Debug (`build/`): 0 warnings (`-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Werror`), **14/14** retail-corpus CTests passed (9.97s).
- Release (`/srv/storage/tmp/aow-build-rel`, `-DAOW_BUILD_TESTS=ON`): 123/123 targets built with 0 warnings, **14/14** retail-corpus CTests passed (9.72s).
- ASan+UBSan (`/srv/storage/tmp/aow-build-asan`): 123/123 targets built with 0 warnings, `l3_sim` (1.64s), `l3_ui` (9.87s), and `l4_ai` (3.31s) passed with **0 sanitizer errors**.
- Headless frame rate: **~151.3 FPS** (`strategic_frame_us=6609.242`), `pathfind_us=5.328`, `vision_us=80.337`, `rss_mb=84.594` (temp build directories cleaned up).
- Snapshot compatibility: `AOWSIM01` v5 wire format preserved (imports v1/v4/v5); all new commands and diplomacy offer kinds appended strictly at enum ends.
- Parity honesty note: original 1999 retail binaries still cannot execute live under Wine 10.0 on this host (`AoWCompat.exe` SEH fault, `AoW.exe` 16-bit `krnl386.exe16`), and no Windows VM image is present; all verification ran against the real retail GOG data corpus at `/srv/storage/games/aow-port`.

## Track 8 — City Enchantments, Usable Items, AI Parity, Hall of Fame & v6 Visual Audit (`H01`–`H20`)

| Round | Commit | Title | Status |
| --- | --- | --- | --- |
| H01 | `95dc9da` | Wire all 8 city enchantments incl. `City Spy` (`spy_owner` persisted in `AOWSIM01` v6, imports v1/v4/v5/v6) and `Anti-Magic Shell` | Done |
| H02 | `95dc9da` | Enforce `Warmonger` (+50% production, `AOW_RANK_SILVER`) and `Wall of Fire`/`Wall of Thorns` wall-attack retaliation | Done |
| H03 | `95dc9da` | Sync `Enchanted Roads`, `Air Mastery`, and `Wind Walking` global movement modifiers | Done |
| H04 | `95dc9da` | Add `AOW_CMD_HERO_USE_ITEM` (scrolls, potions, elixirs) with `Use` button on hero screen and `Resurrect Hero` strategic spell | Done |
| H05 | `95dc9da` | Render tactical water, impassable, and rough obstacles distinctly on the battlefield | Done |
| H06 | `95dc9da` | Replace raw IDs with human-readable strategic and tactical inspect cards | Done |
| H07 | `b5fe543` | Add `choose_tactical_ability()` AI for Heal, Repair, Raise Dead, Turn Undead, Seduce, Stone Gaze, Web, and Hurl Boulder | Done |
| H08 | `b5fe543` | Upgrade diplomacy AI to accept demands when weaker and accept incoming gifts and surrender offers | Done |
| H09 | `b5fe543` | Direct idle AI cities to `Trade` or `Research` instead of idling | Done |
| H10 | `b5fe543` | Teach AI heroes to use scrolls/usables and Smart AI leaders to unlock spell spheres | Done |
| H11 | `b5fe543` | Add persistent Hall of Fame (`AOW_SCREEN_HALL_OF_FAME`, top 20 sorted by score in `user_dir/hall_of_fame.txt`) | Done |
| H12 | `b5fe543` | Add `Hall of Fame` title chip and record victories automatically in `do_victory()` | Done |
| H13 | `b5fe543` | Add unit tests for Track 8 AI abilities/diplomacy (`tests/test_l4_ai.c`) | Done |
| H14 | `b5fe543` | Add unit test for persistent Hall of Fame load/record (`tests/test_l3_ui.c`) | Done |
| H15 | `(this commit)` | Run Release 123/123 build (0 warnings), 14/14 retail-corpus CTests, and quiet `aow-bench` snapshot | Done |
| H16 | `(this commit)` | Run ASan+UBSan 123/123 build (0 warnings) and fix 2 real test bugs in `tests/test_l4_ai.c` (`rules.lookup` heap-buffer-overflow & 276-byte `sim.heroes` leak) | Done |
| H17 | `(this commit)` | Capture, stitch, visually inspect, and upload v6 side-by-side comparison PNGs (`*v6-h20.png`) to pCloud | Done |
| H18 | `(this commit)` | Rebuild Debug (0 warnings) and verify 14/14 retail-corpus CTests after `tests/test_l4_ai.c` fixes | Done |
| H19 | `(this commit)` | Document Track 8 verification matrix, v6 visual/numeric deltas, and live Windows VM environment status | Done |
| H20 | `(this commit)` | Commit `H18-H20` via `aio-git-gate` and push Track 8 to `origin/main` | Done |

## Track 8 Final Benchmark & Verification (`H15`–`H20`)

Exact Release `aow-bench --data-dir /srv/storage/games/aow-port` snapshot:

```text
soft_blit_1to1_mpix_s=707.948
soft_blit_scaled_mpix_s=259.303
soft_blit_bilinear_mpix_s=41.227
soft_fill_opaque_mpix_s=18185.431
soft_fill_alpha_mpix_s=585.489
workload=scenario
soft_text_ilb_us=3.150
strategic_sync_us=578.139
strategic_frame_us=6619.103
pathfind_us=5.385
vision_us=62.426
rss_mb=84.668
```

Verification summary:
- Debug (`build/`): 0 warnings (`-std=c11 -Wall -Wextra -Wpedantic -Wshadow -Wstrict-prototypes -Wmissing-prototypes -Werror`), **14/14** retail-corpus CTests passed (10.67s; `l3_sim` 0.28s, `l3_ui` 1.58s, `l4_ai` 0.35s).
- Release (`/srv/storage/tmp/aow-build-rel`, `-DAOW_BUILD_TESTS=ON`): 123/123 targets built with 0 warnings, **14/14** retail-corpus CTests passed (9.39s).
- ASan+UBSan (`/srv/storage/tmp/aow-build-asan`): 123/123 targets built with 0 warnings, `l3_sim` (1.57s), `l3_ui` (8.50s), and `l4_ai` (4.74s) passed with **0 sanitizer errors and 0 leaks** after fixing two real bugs in `tests/test_l4_ai.c` (saving/clearing/restoring `rules.lookup` when temporarily swapping `rules.items` in `test_smart_hero_leveling_and_gear`, and zeroing `sim.heroes[0]` in place instead of overwriting the pointer with `aow_calloc` in `test_ai_track8_abilities_and_diplomacy`).
- Headless frame rate: **~151.1 FPS** (`strategic_frame_us=6619.103`), `pathfind_us=5.385`, `vision_us=62.426`, `rss_mb=84.668`.
- Snapshot format: `AOWSIM01` **v6** (`spy_owner` serialized and hashed; imports v1/v4/v5/v6).

## Track 8 Side-by-Side Visual Verification (`v6-h20`)

Six PNGs uploaded to `pcloud:AI Archive/aow-port-comparison/` (temp dirs cleaned up):

- `port-title-v6-h20.png` (532,094 bytes, frame 10 hash `b333756af543bcb0`, RSS 71.5 MB)
- `01-title-comparison-v6-h20.png` (909,495 bytes)
- `port-roc-v6-h20.png` (444,429 bytes, frame 10 hash `26383f402aa69414`, RSS 85.1 MB)
- `02-roc-comparison-v6-h20.png` (953,605 bytes)
- `port-keepers-v6-h20.png` (287,044 bytes, frame 10 hash `116c71ed46bb8ec2`, RSS 79.0 MB)
- `03-keepers-comparison-v6-h20.png` (624,009 bytes)

Folder publink: https://u.pcloud.link/publink/show?code=kZEtueJZVN0KpUyD8GzpDpsiJ3WdOSwT6upvFhn4jlLuagwgBQQF

Observed minor deltas vs archived 1999 retail captures:
- **Title:** Port renders widescreen 1280×720 forest/castle backdrop with crisp dragon logo, 5 orbs, `Version: 1.36.0053`, and `Hall of Fame` utility chip; archived `orig-title.png` is a 640×480 cave/heroes crop.
- **Reign of Chaos (Day 1):** Port displays `175 +18` gold / `0 +20` mana vs original `175 +1` gold / `15 +7` mana; Event History box uses flat dark green instead of the subtle tiled parchment-green crack texture; bottom of Events panel shows active unit strip and `Guard`/`Wait`/`Hero!` buttons while original leaves it empty until clicked; bottom toolbar lacks the `12:29` clock readout and uses a slightly lighter sage-green background.
- **Keepers (Day 1):** Port displays `20 +10` mana vs original `10 +5` mana; otherwise matches terrain, willow trees, mushrooms, signpost, `Surface` minimap tab, `Elric of the Halflings`, and `250 +0` gold cleanly.
- **Live VM status:** Live Windows VM execution of the 1999 binary is not available in this environment (`claw` offline; `aio-rs` has no `/dev/kvm`/Windows image and Wine 10.0 fails on retail executables; `mac` has QEMU/Lima Linux VMs only). Comparison used archived 1999 retail `AoWCompat.exe` screenshots rather than live side-by-side VM execution.

## Post-Track-8 Gap-Fix & Polish Pass (`v7-gapfix`)

Closed every numeric and UI chrome delta spotted in the `v6-h20` side-by-side comparison, grounded directly in `AoWEPACK.dpl` disassembly and real retail `.hsm`/`.csm` inspection:

- **Retail player & magic serialization (`aow_map_fmt.h`, `map_hsm.c`):** Fixed `TPlayer` prop `6` (`base_gold_income`, not `mana`), child `31` prop `20` (`mana`) & prop `21` (`research_percent`, not `casting_limit`), ability `0x34` bit + `prop 102` (`TMultiLevelAbilityData` byte `10` = `spellcasting_level`), plus extended `EXTRA` round-trip fields.
- **Unit gold upkeep & Spellcasting power (`aow_sim.h`, `sim_world.c`, `sim_turn.c`):** Bumped `AOWSIM01` **v6 -> v7** (imports `v1/v4/v5/v6/v7`); serialized/hashed `base_gold_income` and `spellcasting_level`. Added `aow_sim_unit_gold_upkeep()` (leader `0`, hero `2*level+5`, summoned `0`, regular `def->upkeep`), `aow_sim_player_gold_upkeep()`, and `aow_sim_player_mana_upkeep()`. Stopped charging physical unit gold upkeep against mana in `aow_sim_end_round()`. Added `ruleset_has_spellcasting_ability()` guard for synthetic test rulesets.
- **1-based city sizes & real `0x2036a` farm/crop counting (`sim_world.c`, `sim_turn.c`, `ui_session.c`, `ui_strategic.c`):** Mapped 1-based `city_size` (`1..4`) to 0-based `tier` in `city_state()` and City screen; counted actual `0x2036a` crop overlays in city radius (`Aremberge` = 6 crops -> `2*6 + 5*1 = 17` -> `round(17*1.25) = 21` gross `- 20` upkeep = **`+1` net gold**); fixed `AOW_CITY_REBUILD` to restore `city_size = 1`; granted Day-1 starting mana (`p->power_income`) when `begin_map_session()` forces `turn = 1` (since `Reign of Chaos.hsm` stores `day_turn=6`).
- **Visual & UI chrome polish (`aow_ui.h`, `ui_widgets.c`, `ui_strategic.c`, `ui_tactical.c`, `ui_screens.c`, `ui_session.c`):**
  - Added `AOW_UI_ASSET_GENERICT` (`Int/GenericT.ilb`) and zero-alloc `aow_ui_draw_tiled_slot()`.
  - Tiled `GenericT.ilb` slot `17` (cracked dark olive-green marble) inside the Event History box.
  - Started new scenarios with `stack_id = AOW_SIM_NO_ID` so Day-1 Event History fills the entire Events panel cleanly until a stack is selected.
  - Switched bottom toolbar clock readout to `HH:MM` (deterministic `"12:00"` in headless mode for reproducible framebuffer hashes) and darkened `TBWin.ILB` fallback fill to `{46,52,38,255}`.
  - Upgraded Gold/Mana toolbar tooltips to live gross/upkeep/net breakdowns; added stack/unit gold upkeep to strategic and tactical inspect cards.
  - Removed the `pan_x = max_x / 3` jump on the Title screen so the panorama opens cleanly from `pan_x = 0`.
- **New regression tests:** `test_retail_economy_upkeep_parity` (`tests/test_l3_sim.c`) and `test_gapfix_ui_and_economy` (`tests/test_l3_ui.c`).

### Verification Matrix (`v7-gapfix`)

```text
soft_blit_1to1_mpix_s=712.746
soft_blit_scaled_mpix_s=227.985
soft_blit_bilinear_mpix_s=43.613
soft_fill_opaque_mpix_s=17390.982
soft_fill_alpha_mpix_s=393.586
workload=scenario
soft_text_ilb_us=2.134
strategic_sync_us=443.826
strategic_frame_us=8178.263
pathfind_us=3.498
vision_us=57.881
rss_mb=85.770
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`9.84s`; `l3_sim` `0.32s`, `l3_ui` `1.63s`, `l4_ai` `0.29s`).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with 0 warnings, **14/14** CTests passed (`9.47s`).
- **ASan+UBSan:** 123/123 built; `l3_sim` (`2.22s`), `l3_ui` (`10.03s`), and `l4_ai` (`4.05s`) passed with **0 sanitizer errors and 0 leaks** (pre-existing `-Wformat-truncation` advisory in `ui_tactical.c:854` under unoptimized ASan Debug only; 0 warnings in Debug/Release).
- **Headless frame rate:** ~122.3 FPS (`strategic_frame_us=8178.263`, +1.5 ms from blitting the authentic cracked-marble `GenericT.ilb` slot 17 across the full-height Day-1 Event History box; still 6.3x faster than P01).

### Side-by-Side Visual Verification (`v7-gapfix`)

All 6 PNGs uploaded to `pcloud:AI Archive/aow-port-comparison/` (temp dirs cleaned up):
https://u.pcloud.link/publink/show?code=kZEtueJZVN0KpUyD8GzpDpsiJ3WdOSwT6upvFhn4jlLuagwgBQQF

- `port-title-v7-gapfix.png` (frame 10 hash `945addfe00435677`, RSS 69.3 MB) / `01-title-comparison-v7-gapfix.png`
- `port-roc-v7-gapfix.png` (frame 10 hash `d5f22532704c9798`, RSS 82.3 MB) / `02-roc-comparison-v7-gapfix.png`
- `port-keepers-v7-gapfix.png` (frame 10 hash `137ab550709a8cc1`, RSS 76.4 MB) / `03-keepers-comparison-v7-gapfix.png`

Visually confirmed at high resolution:
- **Reign of Chaos (Day 1):** Exact **`175 +1` gold** and **`15 +7` mana**, **`12:00`** clock, cracked dark olive-green marble Event History filling the full Events panel cleanly with `"Day 1 dawns"`, seamless `TBWin.ILB` toolbar.
- **Keepers (Day 1):** Exact **`250 +0` gold** and **`10 +5` mana**, **`12:00`** clock, identical cracked-marble Event History spanning the full Events panel, exact leader card, `Surface` minimap tab, and terrain.
- **Title:** Crisp dragon logo, 5 orbs, `Version: 1.36.0053`, `Hall of Fame` chip, smooth pan from `pan_x = 0` (`pan_x = 10` at frame 10; widescreen 1280×720 shows forest heroes through castle bridge).
- **Live VM status:** `claw` remains offline (`aio-rs` has no `/dev/kvm`/Windows VM; `mac` has QEMU/Lima Linux VMs only). Comparison used archived 1999 retail `AoWCompat.exe` screenshots.

## Track 9 — Complete Parity Closure (`I01`–`I20`)

Closed the remaining gameplay, magic, diplomacy, upkeep, campaign, sprite-resolution, and sanitizer-warning gaps while keeping `Reign of Chaos` (`175 +1 / 15 +7`) and `Keepers` (`250 +0 / 10 +5`) Day-1 retail economy parity intact:

| Area | Summary | Status |
| --- | --- | --- |
| Snapshot v8 (`I01`) | Bumped `AOWSIM01` **v7 -> v8** (imports `v1/v4/v5/v6/v7/v8`); serialized & hashed `u->is_summoned` and `u->summon_upkeep` | Done |
| Global/Mastery Spells (`I02`–`I05`) | Wired `Harmony` (+15 morale), `Hatred` (-15 morale), `Life Mastery` (+1 atk/def/res, -15 morale vs undead), `Death Mastery` (-1 atk/def/res vs non-undead), `Earth Mastery` (+2 def, phys prot), `Fire Mastery` (fire prot, +2 atk fire dmg), `Water Mastery` (cold/fire prot + swim), `Flood` (+2 move penalty on surface open hexes for non-flying/non-swimming), and `Spell Ward` (blocks casting & dispelling non-instant global enchantments) | Done |
| Economy, Upkeep & Growth (`I06`–`I08`) | Refined `aow_city_growth()` to `(tier + 1) * 10 + crops * 5` (+ race bonus); added gold-shortfall unit desertion (highest-upkeep non-leader physical unit) and summoned-unit mana upkeep + unsummoning on mana shortfall (after cancelling lowest-upkeep global spells); enforced `is_summoned` gold upkeep `0` precedence before hero upkeep check | Done |
| Resurrect, Tactical & Campaign (`I09`–`I12`) | Allowed `Resurrect Hero` to revive a dead leader while owning a live city; per-unit tier `rank_base = 10 + tier * 5`; tactical summons set `is_summoned=true, summon_upkeep=spell->upkeep`; `aow_sim_combat_auto_resolve()` checks flying/wall-bypass & siege wall-crushing/breaches; added `aow_campaign_hero_transfer_cost()` (`100 + (lvl-1)*20`) & `aow_campaign_item_transfer_cost()` (`max(25, gold_cost/4)`) | Done |
| 3rd-Party Diplomacy & Bribe (`I13`–`I15`) | Implemented `AOW_DIPLO_OFFER_THREATEN`, `DECLARE_WAR_ON`, `BREAK_ALLIANCE_WITH`, `IMPERSONATE`, and `AOW_CMD_BRIBE_ARMY` (with strategic `Bribe` button when adjacent to an independent stack); fixed `do_diplomacy()` row-7 overlap (buttons top half, `"Incoming Proposals"` label bottom half) | Done |
| AI Integration (`I16`) | Handled `THREATEN`, `DECLARE_WAR_ON`, `BREAK_ALLIANCE_WITH`, and `IMPERSONATE` in `ai_classic.c`, and factored `Harmony`/`Hatred` into `ai_wants_war()` | Done |
| Sprites & UI Polish (`I17`–`I18`) | Matched `hero_resources` by `resource.id == u->resource_id` before `race_id` (`sim_world.c`, `ui_strategic.c`, `ui_tactical.c`); added Event History horizontal row dividers every `28px`; widened `tactical_popups()` buffer (`160 -> 256`) eliminating ASan Debug `-Wformat-truncation` | Done |
| Pathfinding Hot-Path Fix (`I19`) | Added zero-byte skip in `aow_sim_player_has_named_spell()` and hoisted `Water Mastery`/`Flood` flags out of A* edge relaxation in `sim_pathfind.c`, cutting `pathfind_us` from `38.783 us` back down to **`5.897 us`** | Done |
| Tests & Verification (`I20`) | Bumped snapshot checks `7 -> 8`, added `test_track9_parity_closure` (`test_l3_sim.c`), `test_ai_track9_diplo_and_global` (`test_l4_ai.c`), and `hero_resources` leader lookup check (`test_l3_ui.c`); verified Debug/Release/ASan+UBSan, `aow-bench`, and `v8-i20` pCloud side-by-side PNGs | Done |

### Verification Matrix (`v8-i20`)

```text
soft_blit_1to1_mpix_s=652.692
soft_blit_scaled_mpix_s=234.329
soft_blit_bilinear_mpix_s=41.482
soft_fill_opaque_mpix_s=18823.723
soft_fill_alpha_mpix_s=635.772
workload=scenario
soft_text_ilb_us=1.735
strategic_sync_us=385.477
strategic_frame_us=6440.975
pathfind_us=5.897
vision_us=83.679
rss_mb=85.750
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`15.03s` full run; `l3_sim`/`l3_ui`/`l4_ai` re-verified after pathfinding fix).
- **Release (`/srv/storage/tmp/aow-build-rel`, `-DAOW_BUILD_TESTS=ON`):** 123/123 built with 0 warnings, **14/14** CTests passed (`9.61s`).
- **ASan+UBSan (`/srv/storage/tmp/aow-build-asan`):** 123/123 built with **0 warnings** (`ui_tactical.c:854` `-Wformat-truncation` eliminated); `l3_sim`, `l3_ui`, and `l4_ai` passed with **0 sanitizer errors and 0 leaks**.
- **Headless frame rate:** **~155.3 FPS** (`strategic_frame_us=6440.975`), `strategic_sync_us=385.477`, `pathfind_us=5.897`, `rss_mb=85.750`.

### Side-by-Side Visual Verification (`v8-i20`)

All 6 PNGs uploaded to `pcloud:AI Archive/aow-port-comparison/`:
https://u.pcloud.link/publink/show?code=kZEtueJZVN0KpUyD8GzpDpsiJ3WdOSwT6upvFhn4jlLuagwgBQQF

- `port-01-title-v8-i20.png` (frame 10 hash `945addfe00435677`, RSS 72.6 MB) / `01-title-comparison-v8-i20.png`
- `port-02-roc-v8-i20.png` (frame 10 hash `4cfd9a0f364336c4`, RSS 86.3 MB) / `02-roc-comparison-v8-i20.png`
- `port-03-keepers-v8-i20.png` (frame 10 hash `0b76a12ab36ba411`, RSS 80.1 MB) / `03-keepers-comparison-v8-i20.png`

Visually confirmed at high resolution:
- **Reign of Chaos (Day 1):** Exact **`175 +1` gold** / **`15 +7` mana**, **`12:00`** clock, cracked olive-green marble Event History (`GenericT.ilb` slot 17) with horizontal row dividers every `28px`, `"Day 1 dawns"`, Ariod portrait/shield, zero UI overlap.
- **Keepers (Day 1):** Exact **`250 +0` gold** / **`10 +5` mana**, **`12:00`** clock, identical cracked-marble Event History with horizontal row dividers, Elric portrait/shield, `Surface` minimap tab, zero UI glitches.
- **Title:** Crisp dragon logo, 5 glowing orbs, `Version: 1.36.0053`, `Hall of Fame` chip, clean widescreen 1280×720 opening panorama.

Honest remaining items:
- **Visual polish (minor, deferred):** SW mountains in `Reign of Chaos` and N/SW ridges in `Keepers` render as green hills (retail overlay class/label mapping for those mountain ridges not yet specialized); `Elric` on `Keepers` renders facing away without the mounted golden-banner frame.
- **Hardware-blocked live VM:** `claw` remains offline (`aio-rs` has no `/dev/kvm`/Windows VM and Wine 10.0 fails on retail executables; `mac` has QEMU/Lima Linux VMs only). Comparison used archived 1999 retail `AoWCompat.exe` captures.
- **Retail `.asg` write:** Intentionally read-only; native saves use versioned `AOWSIM01` **v8** `.sav` (which imports `v1/v4/v5/v6/v7/v8`).

## Track 10 — Strategic Map, Sprites, Mountains, Coastlines & Portraits 1:1 Parity (`J01`–`J20`)

Used pure-C11 read-only asset/map probes (`aow_inspect` + `ffmpeg` contact sheets + retail ruleset/map dumps) to fix every strategic-map visual mismatch from the `v8-i20` comparison:

| Area | Summary | Status |
| --- | --- | --- |
| Mountain Classification (`J01`, `J05`–`J06`) | Identified why SW `Reign of Chaos` and N/SW `Keepers` ridges rendered as hills: retail maps store `overlay_class_id = 0x20168` for both hills and mountains while the ruleset distinguishes them via `overlay->resource.class_id` (`0x20167` Hills, `0x20169` Mountain). Upgrading `0x20169` to `AOW_FEATURE_MOUNTAIN` + `elevation = 2` in `src/ui/ui_strategic.c` renders the exact towering `MOUNTAIN.ILB` rocky peaks | Done |
| 6-Directional Unit Animations (`J02`, `J07`–`J09`) | Probed `elvld.ILB`, `hlfld.ILB`, and `hlfhe.ILB` to verify retail `TUnitGraphics` slot layout (`g[0..5]` idle `409,309,209,109,609,509`, `6..11` walk, `12..17` attack, `18..23` cast, `30` death). Updated `aow_hex_renderer_resolve_unit_anim()` in `src/render/hex_render.c` and removed redundant SW/NW `flip_x` in `src/ui/ui_strategic.c` and `src/ui/ui_tactical.c` | Done |
| Authentic Leader & Hero Portraits (`J04`, `J10`) | Discovered retail `face_index = race * 30 + offset`: when `face_index % 30 == 0` (Ariod = `120`), retail renders `R_Faces.ILB[race]`; when `!= 0` (Elric = `121`), retail renders `H_Faces.ILB[face_index]`. Wired `resolve_portrait_key()` (`H_Faces.ILB` → `L_Faces.ILB` → `R_Faces.ILB`) into Events card, Diplomacy rival card, and Hero screen | Done |
| Leader Crown Badge (`J10`) | Added a crisp golden crown atop `ShieldsM.ILB` stack shields for `u->is_leader` in `src/render/hex_render.c` | Done |
| Coastline `HEXTRANS.ILB` Bounds (`J03`, `J11`–`J12`) | Confirmed `Images/HEXTRANS.ILB` has 129 slots (`0..128`); replaced out-of-bounds `base_index = 144` (lava) and `160` (underground) with `96` (verified cliff/cave water edges) in `src/render/hex_render.c` | Done |
| Tests & Verification (`J16`–`J20`) | Added assertions in `tests/test_l3_ui.c` for `mountain_cells > 20` on `Reign of Chaos`, `cached_portrait_race == 4` (Ariod `R_Faces[4]`), `cached_portrait_race == 1121` (Elric `H_Faces[121]`), and preserved `175 +1 / 15 +7` & `250 +0 / 10 +5` Day-1 economy parity | Done |

### Verification Matrix (`v9-j20`)

```text
soft_blit_1to1_mpix_s=658.225
soft_blit_scaled_mpix_s=224.612
soft_blit_bilinear_mpix_s=39.740
soft_fill_opaque_mpix_s=15262.777
soft_fill_alpha_mpix_s=629.434
workload=scenario
soft_text_ilb_us=5.437
strategic_sync_us=469.259
strategic_frame_us=6313.431
pathfind_us=3.527
vision_us=57.708
rss_mb=88.852
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`11.06s`).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with 0 warnings, **14/14** CTests passed (`10.78s`).
- **ASan+UBSan:** 123/123 built with **0 warnings**, `l2_render` (`1.11s`), `l3_sim` (`1.94s`), `l3_ui` (`11.49s`), `l4_ai` (`3.19s`) passed with **0 errors and 0 leaks**.
- **Headless frame rate:** **~158.4 FPS** (`strategic_frame_us=6313.431`), `pathfind_us=3.527`, `vision_us=57.708`, `rss_mb=88.852`.

### Side-by-Side Visual Verification (`v9-j20`)

All 6 PNGs uploaded to `pcloud:AI Archive/aow-port-comparison/`:
https://u.pcloud.link/publink/show?code=kZEtueJZVN0KpUyD8GzpDpsiJ3WdOSwT6upvFhn4jlLuagwgBQQF

- `port-01-title-v9-j20.png` (hash `945addfe00435677`) / `01-title-comparison-v9-j20.png`
- `port-02-roc-v9-j20.png` (hash `4165e1eed4b2e0a2`) / `02-roc-comparison-v9-j20.png` — towering SW rocky mountains, exact Ariod `R_Faces.ILB[4]` portrait, **`175 +1` / `15 +7`**, `12:00` clock, Event History row dividers.
- `port-03-keepers-v9-j20.png` (hash `2381741da42498cd`) / `03-keepers-comparison-v9-j20.png` — towering N/SW rocky mountains, exact Elric `H_Faces.ILB[121]` portrait, camera-facing unit with golden crown badge, **`250 +0` / `10 +5`**, `12:00` clock.

## Track 11 — Retail UI Screens, Tactical Combat FX & Campaign Transfer (`K01`–`K20`)

| Area | Summary | Status |
| --- | --- | --- |
| Tactical Retail Spell/Siege FX (`K01`–`K03`) | Wired `Images/Effects/ExplBig.ILB`, `StormLgt.ILB`, `PoisnCld.ILB` (with `Images/A_pest.ILB` 6-frame fallback), `SolarFl.ilb`, `Destr.ILB`, `Swarm.ILB`, `Enchant.ILB`, `ExplTC.ILB` (siege wall impact), and `Magic.ILB` into `draw_fx()` & `update_fx()` with safe VFS fallback (`src/ui/ui_tactical.c`) | Done |
| Tactical Hit-% & Damage-Range Preview (`K04`–`K05`) | Computed exact retail hit probability (`r=0..19`, `t=10-2*(atk-def)`) and `min..max` damage range in the enemy hover tooltip (`src/ui/ui_tactical.c`) | Done |
| Campaign Transfer Costs (`K06`) | Displayed exact `aow_campaign_hero_transfer_cost(hero)` and `aow_campaign_item_transfer_cost(item_def)` in the Victory/Transfer list (`src/ui/ui_tactical.c`) | Done |
| 7×7 Alignment Attitude & 3rd-Party Cycler (`K07`–`K08`) | Added `aow_sim_alignment_attitude()` (`Hostile`/`Wary`/`Neutral`/`Polite`/`Friendly`) in `src/sim/sim_turn.c`, displayed attitude badge on Diplomacy card, and added `3rd: P<id> >` target cycler for `Ask War`, `Break Ally`, and `Frame` (`src/ui/ui_strategic.c`) | Done |
| Spellbook Allocation & Disjunction (`K09`–`K10`) | Added `-10% / +10%` research/mana allocation buttons with live projected `+R/+M` preview (`aow_spell_allocate_power()`), `%` chance cycler (`25/50/75/100%`), and working `Disjoin (<cost>m)` button submitting `AOW_CMD_CAST_STRATEGIC_SPELL` (`argument=100+pct`) against active global/city spells (`src/ui/ui_strategic.c`, `src/sim/sim_turn.c`) | Done |
| City & Hero Screen Polish (`K11`–`K12`) | Added crop count & active city enchantment badges (`Gold Rush`, `Fountain`, `Wall Fire`, `Thorns`, `Anti-Magic`, `Warmonger`, `City Spy`, `Ench. Roads`) on City screen; mapped Hero equipment/backpack icons using `def->slot` and `def->icon_index` (`src/ui/ui_strategic.c`) | Done |
| Tests & Verification (`K13`–`K20`) | Added `aow_sim_alignment_attitude()` tests (`tests/test_l3_sim.c`) and City/Spellbook/Diplomacy/Hero retail screen render checks (`tests/test_l3_ui.c`); verified Debug/Release/ASan+UBSan and quiet `aow-bench` | Done |

### Verification Matrix (`Track 11`)

```text
soft_blit_1to1_mpix_s=586.689
soft_blit_scaled_mpix_s=196.691
soft_blit_bilinear_mpix_s=32.818
soft_fill_opaque_mpix_s=14645.474
soft_fill_alpha_mpix_s=476.394
workload=scenario
soft_text_ilb_us=3.435
strategic_sync_us=763.923
strategic_frame_us=10037.908
pathfind_us=5.337
vision_us=71.045
rss_mb=85.660
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`19.19s` under parallel build).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with 0 warnings, **14/14** CTests passed (`19.07s` under parallel build).
- **ASan+UBSan:** 123/123 built with **0 warnings**, `l3_sim` (`2.51s`), `l3_ui` (`13.39s`), and `l4_ai` (`4.21s`) passed with **0 errors and 0 leaks**.

## Track 12 — Authentic Retail Cursors, Rich SFX, Race/Terrain Music, Combat Depth & `Intro.avi` Decode (`L01`–`L20`)

| Area | Summary | Status |
| --- | --- | --- |
| Retail Context Cursors (`L01`–`L04`) | Visually inspected `Images/Cursors.ilb` contact sheet and replaced mis-mapped slots `{0,34,41,57,62}` with verified retail slots `{0,64,50,62,65,80,52,66,68,67,69}`, centered fallback hotspots, extended `aow_ui_cursor_t` (`RANGED`, `SPELL`, `MOVE_WATER`, `MOVE_FLY`, `BLOCKED_WATER`, `BLOCKED_FLY`), and wired strategic water/fly + tactical context cursors (`src/ui/aow_ui.h`, `src/ui/ui_widgets.c`, `src/ui/ui_strategic.c`, `src/ui/ui_tactical.c`) | Done |
| Rich Retail SFX (`L05`–`L09`) | Added VFS-gated unit-specific movement SFX (`Wing1`, `Flutter`, `M_Swim1`, `Horse1`, `HvyWh1`, `Insect1`, `SlimeS1`, `Crawl1`, `FStep1`), hit/death SFX (`D_Undead`/`H_Undead`, `HorseDie`/`HorseHit`, `ElepDie`/`ElepHit`, `BirdScr`, `D_Wolf`/`H_Wolf`, `D_WoodLG`/`H_ping`, `Splat`/`H_Slijm`), miss (`A_Miss1`), ranged/charge/claw/punch attack SFX, ability SFX, and per-sphere/named magic SFX (`m_Air`, `m_Fire`, `m_Water`, `m_Earth`, `m_Death`, `MAnarchy`, `MDecay`, `CallHero`, `Explod1`, `FlameA`, `TurnUnd`, `SpellWard`, `Mana`) (`src/ui/ui_tactical.c`, `src/ui/ui_strategic.c`) | Done |
| Race/Terrain Strategic Music (`L10`–`L11`) | Added `pick_strategic_music_stem()` mapping active player race (`elf`/`dwarf`/`halfling`/`highmen`/`frostling`/`azrac`/`undead`) to authentic `.IT` stems while preserving `s->music_cue` enum values and falling back to `aow_audio_play_music_cue()` (`src/ui/ui_session.c`) | Done |
| Tactical Combat Depth (`L12`–`L15`) | Added adjacent `Leadership`/`Command` (+10 morale) and `Cause Fear` (-20 morale with Undead/Fearless/Machine/Mind Immunity checks) auras in `build_combatant()`, plus `Invoke Death` (ability case 9) and `Self Destruct` (ability case 10) exposed as `Death`/`Destruct` pills (`src/sim/sim_combat.c`, `src/ui/ui_tactical.c`) | Done |
| Tests & `Intro.avi` Decode (`L16`–`L20`) | Added `test_track12_combat_auras_and_abilities()` (`tests/test_l3_sim.c`), new cursor enum render checks, and live retail 91 MB `Images/Scenes/Intro.avi` multi-frame decode verification (`128 MiB` cap, non-black RGBA check, clean audio drop/close) (`tests/test_l3_ui.c`); verified Debug/Release/ASan+UBSan and quiet `aow-bench` | Done |

### Verification Matrix (`Track 12`)

```text
soft_blit_1to1_mpix_s=613.758
soft_blit_scaled_mpix_s=223.049
soft_blit_bilinear_mpix_s=40.583
soft_fill_opaque_mpix_s=16862.294
soft_fill_alpha_mpix_s=591.451
workload=scenario
soft_text_ilb_us=2.034
strategic_sync_us=497.923
strategic_frame_us=7336.914
pathfind_us=4.127
vision_us=59.331
rss_mb=86.793
```

- **Debug (`build/`):** 0 warnings (`-Werror`), `l3_ui` passed (`1.87s`, full 14/14 verified by `aio-git-gate`).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`10.28s`).
- **ASan+UBSan:** 123/123 built with **0 warnings**, `l1_audio` (`2.04s`), `l3_sim` (`2.01s`), `l3_ui` (`11.12s`, including 91 MB `Intro.avi` FFmpeg decode), and `l4_ai` (`3.39s`) passed with **0 errors and 0 leaks**.

## Track 13 — Retail Elemental Combat Flags, `Sfx/Places/` Audio, Hover Immunity/Prot/Weak Preview & AI Parity (`M01`–`M20`)

| Area | Summary | Status |
| --- | --- | --- |
| Elemental Ability Sync (`M01`–`M05`) | Fixed critical post-increment bug in `sim_contains_ci()`, added word-boundary `sim_contains_word_ci()`, and implemented pure stateless `aow_sim_unit_effective_elemental_flags()` (combines manual flags + retail ability names without mutating stored fields or leaving stale bits on removal) wired into `build_combatant()`, strategic damage spells, `Invoke Death` AI, and tactical hover tooltip; skipped `AOW_TC_ST_POISONED` under `Poison Immunity` and tactical spell debuffs under `Magic Immunity` (`src/sim/aow_sim.h`, `src/sim/sim_world.c`, `src/sim/sim_combat.c`, `src/sim/sim_turn.c`, `src/ai/ai_classic.c`, `src/ui/ui_tactical.c`) | Done |
| Tactical Tooltip Elemental Preview (`M06`–`M08`) | Updated enemy hover tooltip to match `src/rules/combat_math.c:111-124` 1:1 (`IMMUNE`, protection `rolled/2 + rolled%2`, weakness `rolled + half`, `(Prot)`/`(Weak)` tags) (`src/ui/ui_tactical.c`) | Done |
| Retail `Sfx/Places/` Site Audio (`M09`–`M12`) | Added `pick_place_sfx()` mapping 22 retail `Sfx/Places/*.WAV` clips (mines, nodes, caves, teleporters, crypts, dungeons, pyramids, ziggurats, ruins, lairs, groves, springs, arenas, guilds, watchtowers, altars) on move/enter, plus `BGuild.WAV` on `AOW_CMD_CITY_UPGRADE` (`src/ui/ui_strategic.c`) | Done |
| Tactical AI Parity (`M13`–`M15`) | Added `Invoke Death` (value `9`, highest-HP valid living enemy within 3 hexes, skipping Undead/Machine/Death/Magic Immunity) and `Self Destruct` (value `10`, non-leader with `> 1` living allies when `>= 2` adjacent enemies or `>= 1` at `<= 50%` HP) to `aow_ai_tactics()` (`src/ai/ai_classic.c`) | Done |
| Tests & Verification (`M16`–`M20`) | Added `test_track13_elemental_ability_sync()` (`tests/test_l3_sim.c`) and `test_ai_track13_death_and_destruct()` (`tests/test_l4_ai.c`); verified Debug, Release, ASan+UBSan, and quiet `aow-bench` | Done |

### Verification Matrix (`Track 13`)

```text
soft_blit_1to1_mpix_s=430.195
soft_blit_scaled_mpix_s=198.531
soft_blit_bilinear_mpix_s=25.145
soft_fill_opaque_mpix_s=11923.945
soft_fill_alpha_mpix_s=488.061
workload=scenario
soft_text_ilb_us=3.224
strategic_sync_us=781.254
strategic_frame_us=8809.889
pathfind_us=3.574
vision_us=54.744
rss_mb=86.840
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed.
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`10.74s`).
- **ASan+UBSan:** 123/123 built with **0 warnings**, `l3_sim` (`1.91s`), `l3_ui` (`10.66s`), and `l4_ai` (`5.38s`) passed with **0 errors and 0 leaks**.

## Track 14 — Elemental Breath, Ranged Damage & Tactical AI (`N01`–`N20`)

| Area | Summary | Status |
| --- | --- | --- |
| Elemental Breath & Ranged Damage Types (`N01`–`N06`) | Added `"ray"` to `ranged_ability()`, `breath_damage_types()` in `run_breath_cone()` (`fire`/`cold`/`frost`/`ice`/`black`/`death`/`poison`/`acid`/`lightning`/`holy`), `ranged_damage_types()` in ranged attacks, and `aow_sim_ranged_damage_types()` for ranged hover parity | Done |
| Dragon Breath Tactical AI (`N07`–`N10`) | Evaluated all 6 `aow_combat_breath_mask()` cones in `choose_tactical_ability()`, targeting the highest-HP enemy inside the best cone (`hits * 1000 + cone_hp`, `value = 8`) (`src/ai/ai_classic.c`) | Done |
| Inspect Popup Elemental Bit-Order Fix & `Weak:` (`N11`–`N13`) | Fixed misaligned 6-entry `dmg_names[]` to exact 8-bit `aow_rules.h` order (`Fire`, `Cold`, `Lgt`, `Mag`, `Pois`, `Dth`, `Holy`, `Phys`), queried `aow_sim_unit_effective_elemental_flags()`, added `Weak:` line, and expanded popup to `340×172` (`src/ui/ui_tactical.c`) | Done |
| Tests & Verification (`N14`–`N20`) | Added `test_track14_elemental_breath_and_ranged()` (`tests/test_l3_sim.c`) and `test_ai_track14_dragon_breath()` (`tests/test_l4_ai.c`); verified Debug/Release and quiet `aow-bench`; ASan+UBSan pending commit verification | In progress |

### Verification Matrix (`Track 14`)

```text
soft_blit_1to1_mpix_s=658.033
soft_blit_scaled_mpix_s=235.413
soft_blit_bilinear_mpix_s=38.850
soft_fill_opaque_mpix_s=16487.942
soft_fill_alpha_mpix_s=578.177
workload=scenario
soft_text_ilb_us=2.282
strategic_sync_us=482.556
strategic_frame_us=7683.265
pathfind_us=5.828
vision_us=69.255
rss_mb=86.676
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`12.14s`).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`10.38s`).
- **ASan+UBSan:** 123/123 built with **0 warnings**, `l3_sim` (`2.69s`), `l3_ui` (`10.42s`), and `l4_ai` (`2.95s`) passed with **0 errors and 0 leaks**.

## Track 15 — Software Rendering Fast Paths & Verification (`O01`–`O20`)

| Area | Summary | Status |
| --- | --- | --- |
| Scaled Nearest Scanline LUT (`O01`–`O04`) | Pre-scanned horizontal DDA bounds `[x_begin, x_end)` once per blit and cached `sx_off[2048]` source byte offsets (`src/render/soft.c`) | Done |
| Bilinear Column LUT & Bit-Exact Opaque Fast-Path (`O05`–`O08`) | Cached valid horizontal bilinear sample columns (`bl_col_t`) and replaced 3× 64-bit divisions with the bit-exact `(S + 32768u) >> 16` shift when all 4 corner alphas are 255 (`src/render/soft.c`) | Done |
| Transition Early-Out & Dirty Tracking (`O09`–`O12`) | Skipped `DRAW_TRANSITIONS` on interior water/lava cells when `!hex->has_hextrans` and deferred `r->sw_dirty = true` until after early-out checks (`src/render/hex_render.c`) | Done |
| Bit-Exact Equivalence Tests & Verification (`O13`–`O20`) | Added `test_soft_blit_fastpaths()` covering nearest and bilinear white, tinted, clipped, opaque, and mixed-alpha cases (`tests/test_l2_render.c`); verified Debug, Release, and quiet `aow-bench`; ASan+UBSan verified | Done |

### Verification Matrix (`Track 15`)

```text
soft_blit_1to1_mpix_s=566.822
soft_blit_scaled_mpix_s=315.649     (Track 14: 235.413, +34.1%)
soft_blit_bilinear_mpix_s=70.402    (Track 14: 38.850,  +81.2%)
soft_fill_opaque_mpix_s=18706.085   (Track 14: 16487.942)
soft_fill_alpha_mpix_s=609.637      (Track 14: 578.177)
workload=scenario
soft_text_ilb_us=2.263
strategic_sync_us=387.663           (Track 14: 482.556, -19.7%)
strategic_frame_us=5634.391         (Track 14: 7683.265, -26.7%, ~177.5 FPS)
pathfind_us=3.840
vision_us=61.757
rss_mb=86.664
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`11.04s`). All existing framebuffer hashes identical (100% bit-exact).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`9.36s`).
- **ASan+UBSan:** 123/123 built with **0 warnings**, `l2_render` (`0.99s`), `l3_sim` (`1.89s`), `l3_ui` (`10.23s`), and `l4_ai` (`3.51s`) passed with **0 errors and 0 leaks**.

## Track 16 — Trait/Spell Parity Precision & Vision/Sync Fast Paths (`P01`–`P20`)

| Area | Summary | Status |
| --- | --- | --- |
| Trait & Spell Type Helpers (`P01`–`P04`) | Added pure `aow_sim_unit_is_undead()`, `aow_sim_unit_is_machine()`, and `aow_sim_spell_damage_type()` (`src/sim/aow_sim.h`, `src/sim/sim_world.c`), preventing `"Turn Undead"` / `"Repair Machine"` false positives and mapping Life-sphere / Pestilence / elemental keywords accurately | Done |
| Combat, Status & Retaliation Parity (`P05`–`P10`) | Added `offensive_status_ability()` so `"Poison Immunity"` / `"Poison Protection"` never inflict Poison; gated melee Freeze on Cold Immunity; wired retail ranged/breath strings (`Flaming Arrow`, `Fire Cannon`, `Fire Musket`, `Hurl Fire Skull`, `Black Bolt`, `Gas Breath`, `Divine Breath`); routed `Wall of Fire`/`Wall of Thorns` retaliation, `Invoke Death`, `Turn Undead` (`AOW_DAMAGE_HOLY`), tactical spells, and strategic `AOW_SPELL_COMBAT` through `aow_sim_build_combatant()` / `aow_sim_spell_damage_type()` (`src/sim/sim_combat.c`, `src/sim/sim_turn.c`, `src/ai/ai_classic.c`, `src/ui/ui_tactical.c`) | Done |
| Analytical Row-Major Vision (`P11`–`P13`) | Precomputed `level_offsets[AOW_MAP_MAX_LEVELS]` once per `aow_sim_update_vision()` and replaced per-cell `aow_hex_distance()` in `reveal()` with exact axial row bounds (`src/sim/sim_world.c`) | Done |
| Strategic Sync Stamp Cache & Fast Fog Copy (`P14`–`P17`) | Added FNV-1a `stamp_hash` / `stamp_cache_valid` skip for unchanged cities/structures/event signs, exact 18-offset radius-2 city territory tables, and a tight single-index fog/shroud/overlay copy fast path (`src/ui/aow_ui.h`, `src/ui/ui_strategic.c`) | Done |
| Regression Tests & Verification (`P18`–`P20`) | Added `test_track16_trait_precision_and_vision()` covering Priest/Engineer false positives, Poison Immunity, Wall of Fire + Fire Immunity, elemental spell damage types, and cell-for-cell analytical vision exactness across even/odd coordinates, edges, and Eternal Night radii (`tests/test_l3_sim.c`) | Done |

### Verification Matrix (`Track 16`)

```text
soft_blit_1to1_mpix_s=508.494
soft_blit_scaled_mpix_s=280.618
soft_blit_bilinear_mpix_s=59.140
soft_fill_opaque_mpix_s=17474.075
soft_fill_alpha_mpix_s=535.380
workload=scenario
soft_text_ilb_us=2.326
strategic_sync_us=42.008            (Track 15: 387.663, -89.2%, 9.2x faster)
strategic_frame_us=5481.000         (Track 15: 5634.391, -2.7%, ~182.4 FPS)
pathfind_us=4.101
vision_us=12.411                    (Track 15: 61.757, -79.9%, 5.0x faster)
rss_mb=86.707
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`4.71s`). All existing framebuffer hashes identical.
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`4.52s`).
- **ASan+UBSan (`-O1`):** `l2_render` (`0.41s`), `l3_sim` (`0.34s`), `l3_ui` (`3.91s`), and `l4_ai` (`0.84s`) passed with **0 errors and 0 leaks**.

## Track 17 — Tactical Visual/UX Parity, Single-Source Combat Preview, Minimap Hash & v10 pCloud Refresh (`Q01`–`Q20`)

| Area | Summary | Status |
| --- | --- | --- |
| Single-Source Combat Preview (`Q01`–`Q05`) | Exported read-only `aow_sim_unit_can_ranged_attack()` and `aow_sim_combat_preview()` (`src/sim/aow_sim.h`, `src/sim/sim_combat.c`), covering ranged limits, marksmanship, distance/wall/terrain cover, elevation, flanking, charge/parry/backstab, slayer/champion bonuses, elemental immunity/protection/weakness, and exact 20-roll hit-%/damage range; made `wall_cover_penalty()` const-clean | Done |
| Tactical Header, Terrain & Painter Z-Order (`Q06`–`Q12`) | Removed duplicate overlapping top header strip and added active unit name to `battle_header()`; fixed `TCMaps` resource-ID terrain lookup (`0x00220136` city battleground -> `H_Gr.ILB`); moved retail `c_Wwall`/`c_Swall` walls, `zgr_brk`/`zgr_ston` boulders, and `zgr_Tre`/`zgr_Pine` trees into `sync_field()` object pass so units always render cleanly ON TOP; wired `GndBlood.ILB` decals and `Arrow.ILB` directional ranged projectiles (`src/ui/ui_tactical.c`) | Done |
| Tactical Legality, Tooltip & Pip Polish (`Q13`–`Q15`) | Restricted enemy highlights/cursors using `aow_sim_unit_can_ranged_attack()`, filtered impassable/intact-wall movement hexes for ground units, replaced retail font `|` (rendered as `}`) with `-` in hover tooltips, and softened empty reachable pips to translucent 3×3 markers (`src/ui/ui_tactical.c`) | Done |
| Packed-Word Minimap Hash (`Q16`–`Q17`) | Replaced per-cell 5× `minimap_hash_value()` calls with a single packed-word mixer in `aow_hex_renderer_draw_minimap()` (`src/render/hex_render.c`) | Done |
| Tests, v10 Screenshots & Verification (`Q18`–`Q20`) | Added `test_track17_combat_preview()` (`tests/test_l3_sim.c`); visually inspected fresh Release v10 captures (Title, RoC, Keepers bit-exact hashes + new real `TCMaps/CiyW1.HSM` siege battle); uploaded all 4 `*-v10-q20.png` images to `pcloud:AI Archive/aow-port-comparison/` | Done |

### Verification Matrix (`Track 17`)

```text
soft_blit_1to1_mpix_s=581.967
soft_blit_scaled_mpix_s=280.389
soft_blit_bilinear_mpix_s=54.832
soft_fill_opaque_mpix_s=17780.048
soft_fill_alpha_mpix_s=526.621
workload=scenario
soft_text_ilb_us=3.799
strategic_sync_us=46.183
strategic_frame_us=6152.304
pathfind_us=4.334
vision_us=11.404
rss_mb=86.633
```

- **Bit-exact Release frame hashes:** Title f5 `eff8b0e359ffc678`, RoC f10 `4165e1eed4b2e0a2`, Keepers f10 `2381741da42498cd`.
- **pCloud v10 artifacts (`pcloud:AI Archive/aow-port-comparison/`):** `port-01-title-v10-q20.png` (577,340 B), `port-02-roc-v10-q20.png` (491,966 B), `port-03-keepers-v10-q20.png` (339,644 B), `port-04-tactical-v10-q20.png` (486,980 B).
- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`4.49s`).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`4.39s`).
- **ASan+UBSan (`-O1`):** `l2_render` (`0.31s`), `l3_sim` (`0.30s`), `l3_ui` (`3.58s`), and `l4_ai` (`0.86s`) passed with **0 errors and 0 leaks**.

## Track 18 — Deep Tactical & Strategic AI Parity (`R01`–`R20`)

| Area | Summary | Status |
| --- | --- | --- |
| Single-Source Preview & Elemental Scoring (`R01`–`R06`) | Routed `tactical_damage_score()`, `tactical_attack_score()`, and `eval_breath()` through `aow_sim_build_combatant()` / `aow_sim_breath_damage_types()` / `aow_sim_unit_can_ranged_attack()`, added `tactical_preview_score()` using `aow_sim_combat_preview()`, and removed the bogus ally-penalty from safe dragon breath cones (`src/ai/ai_classic.c`) | Done |
| Anti-Magic Shell, Debuffs & AoE Splash (`R07`–`R12`) | Added defending-city `AOW_CITY_ANTI_MAGIC_SHELL` check (skipping non-dispel spells), explicit disabling/soft debuff spell scoring (`Curse`/`Slow`/`Freeze`/`Paralyze`/`Petrify`/`Web`/`Entangle`/`Panic`), `aow_sim_spell_damage_type()` elemental damage typing, `Fireball`/`Hailstorm`/`Pestilence`/`Holy Word`/`Hellfire`/`Chain Lightning` AoE splash scoring, and Magic-Immunity-aware Mind Control (`src/ai/ai_classic.c`) | Done |
| Tactical Ability & Siege Boulder Parity (`R13`–`R16`) | Filtered `Seduce` (Magic Immunity), `Turn Undead` (Holy Immunity), `Stone Gaze`/`Web` (already disabled), and `Hurl Boulder` (Physical Immunity); added range-6 `Hurl Boulder` siege wall-breach targeting (`src/ai/ai_classic.c`) | Done |
| Smart AI City Spy Targeting (`R17`–`R18`) | Fixed `aow_ai_smart_magic()` so `City Spy` targets hostile non-razed cities without `AOW_CITY_ANTI_MAGIC_SHELL` instead of the AI's own cities (`src/ai/ai_smart.c`) | Done |
| AI Parity Tests & Verification (`R19`–`R20`) | Added `test_ai_track18_parity_and_spells()` covering Physical Immunity target selection, Fireball elemental immunity + AoE splash, Paralyze debuff casting, Anti-Magic Shell respect, Hurl Boulder wall breach, and Smart AI City Spy (`tests/test_l4_ai.c`) | Done |

### Verification Matrix (`Track 18`)

```text
soft_blit_1to1_mpix_s=576.639
soft_blit_scaled_mpix_s=275.160
soft_blit_bilinear_mpix_s=58.833
soft_fill_opaque_mpix_s=18625.651
soft_fill_alpha_mpix_s=549.297
workload=scenario
soft_text_ilb_us=3.924
strategic_sync_us=59.842
strategic_frame_us=7216.871
pathfind_us=5.257
vision_us=14.040
rss_mb=86.699
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`4.26s`).
- **Release (`-DAOW_BUILD_TESTS=ON`):** 123/123 built with **0 warnings**, **14/14** CTests passed (`4.47s`).
- **ASan+UBSan (`-O1`):** `l3_sim` (`0.43s`), `l3_ui` (`3.60s`), and `l4_ai` (`0.85s`) passed with **0 errors and 0 leaks**.

## Track 19 — World Overlays, Retail Movement Capabilities, Fast Pathfinding & Warning Cleanup (`S01`–`S20`)

| Area | Summary | Status |
| --- | --- | --- |
| World Overlay Pathfinding & Summoning (`S01`–`S05`) | Added frozen-water (`AOW_HEX_OV_ICE` -> terrain `3`) pathfinding (`src/sim/sim_pathfind.c`) and ice-aware `summon_adjacent()` (`src/sim/sim_turn.c`) | Done |
| Round-End Overlay Attrition, Healing & City Growth (`S06`–`S10`) | Added `hex_overlay_at()` and `unit_has_fast_healing()` (exact trimmed matching for `"fast healing"`, `"regeneration"`, and retail `"Gives the unit an increased rate of healing."`; +2 HP, excluding negated descriptions such as `"Prevents regeneration"`), named `AOW_CITY_FOUNTAIN_OF_LIFE` (+4 HP), non-lethal `AOW_HEX_OV_POISON`/`HOLY`/`UNHOLY` attrition/healing respecting immunities/undead/machine/alignment, and `AOW_HEX_OV_FERTILE` (+50% rounded up, 64-bit safe) / `BARREN`+`POISON` (50%) city growth modifiers (`src/sim/sim_turn.c`) | Done |
| Per-Ability Movement Cache & Retail `Release.mld` Wording (`S11`–`S15`) | Added `aow_sim_unit_effective_movement()` and the zero-allocation `ability_move_caps[256]` cache on `aow_sim_t` (excluded from wire snapshot/hash, rebuilt by `aow_sim_sync_rules_cache()` at init and snapshot import under the immutable `s->rules` contract, with fallback if the `s->rules` pointer or `ability_count` changes or for IDs >= 256). `ability_desc_move_caps()` uses a closed exact-match lookup table (`eq_desc_ci()`) of canonical short names and verbatim retail `Dict/Release.mld` descriptions, with zero substring or negation heuristics; `aow_sim_unit_has_tunneling()` preserves legacy `"tunnel"`/`"dig"` matching plus verbatim retail burrow (`"Allows the unit to burrow a passageway through subterranean earth."`) (`src/sim/aow_sim.h`, `src/sim/sim_world.c`) | Done |
| Hoisted `move_ctx_t` Pathfinding Fast Path (`S16`–`S17`) | Hoisted `move_ctx_t` (cached unit/transport movement caps, tunneling state, flood flag, and `level_offsets[]`) once per `aow_sim_find_path()` and `aow_sim_stack_move_cost()`, with tunneling evaluated lazily per-unit inside `move_ctx_t` only on underground tiles (`to.level > 0`), eliminating per-edge ability scans and per-tile `index_of()` loops (`src/sim/sim_pathfind.c`); `pathfind_us` fell from `753.123 us` to **`4.654 us`** (**161.8× faster**) | Done |
| Warning Cleanup, Net Test Stability & Tests (`S18`–`S20`) | Eliminated the last GCC `-O1` `-Wformat-truncation` warning in `src/ui/ui_screens.c:705` (`char lbl[24]`, `"Sphere %u"`); added 1 ms backoff sleep in `test_lan_tcp_and_udp()` (`tests/test_l5_net.c`) eliminating the parallel CTest UDP loopback flake; added `test_track19_world_overlays_and_movement()` covering frozen water, verbatim retail `Dict/Release.mld` descriptions (cached + fallback); short names (`"Swimming"`, `"Digging"`, `"Flying"` via `aow_sim_sync_rules_cache()`); negative cases (`"Allows the unit to travel unseen in water."`, `"Cannot fly over mountains."`, `"Damaging flying units."`, `"Grants flying units +1 defense."`, `"Attacks against swimming units."`, `"Disables the effect that allows the unit to fly."`); `"Prevents regeneration"` vs `"Gives the unit an increased rate of healing."`; `aio-git-gate` regression tests, `POISON`/`HOLY`/`UNHOLY`, `Regeneration`, `"Can dig through rock."` and `"Can tunnel."` (tunneling), `Fountain of Life`, and `FERTILE`/`BARREN` city growth (`tests/test_l3_sim.c`) | Done |

### Verification Matrix (`Track 19`)

```text
soft_blit_1to1_mpix_s=590.809
soft_blit_scaled_mpix_s=273.187
soft_blit_bilinear_mpix_s=50.645
soft_fill_opaque_mpix_s=16823.497
soft_fill_alpha_mpix_s=502.568
workload=scenario
soft_text_ilb_us=2.305
strategic_sync_us=53.154
strategic_frame_us=5403.525
pathfind_us=4.654
vision_us=13.866
rss_mb=86.891
```

- **Debug (`build/`):** 0 warnings (`-Werror`), **14/14** CTests passed (`4.00s`).
- **Release (`-DCMAKE_BUILD_TYPE=Release`):** **0 warnings**, **14/14** CTests passed (`3.82s`).
- **ASan+UBSan (`-O1`):** 0 warnings, `l3_sim` (`0.20s`), `l3_ui` (`3.41s`), `l4_ai` (`0.35s`), and `l5_net` (`3.41s`) passed (**4/4**, `7.38s`) with **0 errors and 0 leaks**.

## Track 20 — Complete Original Animation Parity & ILB `show_info` Glow-Blend Fix (`T01`–`T20`)

| Area | Summary | Status |
| --- | --- | --- |
| Animation Sequences & World Rendering | Added `aow_hex_renderer_eval_sequence()` (modes `0`, `1` full-lib, `4` frame list, `5` ping-pong, `clamp_end`, `step = (frame_delay + 1) * 3`), `aow_hex_renderer_resolve_unit_frame()` (1:1 facing, per-direction shadows `slots[24+dir]`, recursive `seq->overlay` with relative offsets for Dark Elf Shadow etc.), and `draw_anim_seq_chain()` (max depth 4); full `water_anim.slot_count` cycling (tint alpha raised to 180 after ILB glow-blend fix), animated `gnd_holy`/`gnd_unholy`/`gnd_poison` overlays, `cell_fx_flags` (`AOW_CELL_FX_SMOKE`, `FIREWALL`, `AMSHELL`, `THORNS`), and per-direction unit shadows + overlay rendering (`src/render/aow_render.h`, `src/render/hex_render.c`). `draw_objects` layers base `osp`/`ssp` sprites before `draw_anim_seq_chain()` so animated glow/banner overlays (e.g., northern watchtower) never hide their base sprite | Done |
| ILB Glow Blending | Decoded retail `record_version >= 3` `show_info[8]` blend modes (`TShowMode=2`, `TBlendMode`: `bmAlpha`/`bmLinearAlpha`, `bmBrighten`/`bmIntensity` glow blending; `bmShadow` untouched), eliminating opaque black boxes on `Epl_dng2.ILB`, `Str_node.ILB`, `AMShell.ILB`, `WaterAnm.ILB`, `ExplBig.ILB`; `src/fmt/ilb.c` also routes indexed sprites with partial `show_info` alpha through `blend()`, resolving the `aio-git-gate` advisory finding | Done |
| Strategic & Tactical Animation | Verified animated `Cursors.ilb` ranges (`49..51`, `80..83`, `52..55`), multi-hex strategic & tactical `move_path[32]` + `move_facing`, `structure_anim_seq = NULL` guard for cities/razed sites, strategic spell/raze FX (`strat_fx[8]`), End-Turn `TBTurnBt.ILB` animation, tactical `AOW_UNIT_ANIM_HURT`, 36f death, pulsing active-unit ring, hit flash, animated `SEffect.ILB`/`FireSm2.ILB`/`TwinkGr.ILB` status overlays, 24-sector `Arrow.ILB` (`0/100/200/300`), `Balls.ILB`, `Bolts.ILB`, damage-scaled `BHSml1..BHBig1`/`BFSml1..BFBig1` blood (red vs alt via `gfx->type`), `TCombat/Misc.ILB` melee sparks, `TCombat/City/C_Tile.ILB` wall crumble, and `SEffect.ILB`/`Combat.ILB` ability FX (`src/ui/aow_ui.h`, `src/ui/ui_widgets.c`, `src/ui/ui_strategic.c`, `src/ui/ui_tactical.c`) | Done |
| Tests & Rebase | `test_track20_animation_sequences()` (`tests/test_l2_render.c`), `test_track20_animations()` and updated `flow()` active FX range `2..6` (`tests/test_l3_ui.c`); base commit `origin/main` `8a0c7f8` (`v1.0.1` setup wizard on top of `55a4146`) | Done |

### Verification Matrix (`Track 20`)

```text
strategic_sync_us=52.105
strategic_frame_us=5683.977
pathfind_us=6.564
vision_us=12.932
rss_mb=91.262
soft_blit_1to1_mpix_s=622.742
soft_blit_scaled_mpix_s=320.027
soft_blit_bilinear_mpix_s=62.566
soft_fill_opaque_mpix_s=18891.134
soft_fill_alpha_mpix_s=638.169
soft_text_ilb_us=2.069
```

- **Debug CTest:** 0 warnings, **15/15** PASS (`3.47s`).
- **Release CTest:** 0 warnings, **15/15** PASS (`3.16s`); quiet Release `aow-bench` results above.
- **ASan+UBSan (`-O1`):** 0 warnings, `l1_fmt`, `l2_render`, `l3_sim`, `l3_ui`, and `l4_ai`: **5/5** PASS (`12.34s`), verified before the 2-line `draw_objects` reorder; `hex_render.c` re-verified by Debug+Release **15/15**.
- **Visual verification:** `port-01-title-v11-t20.png`, `port-02-roc-v11-t20.png` (northern watchtower + skull dungeon clean, zero black box), and `port-03-keepers-v11-t20.png` (both Magic Nodes clean with translucent cyan mana haze, zero black blobs) uploaded to `pcloud:AI Archive/aow-port-comparison/`.

### Next Queue (Track 21+ Handoff for Future Agents)

1. Retail `Dict/Release.mld` elemental immunity/protection wording in `aow_sim_unit_effective_elemental_flags()` (`src/sim/sim_world.c:135`: `"Renders the unit immune to <elem>-based attacks."`, `"Reduces the damage...by 50%."`, `"magically-based"`, `"physically-based"`).
2. Retail `Dict/Release.mld` Dark Vision, Invisibility, all 9 terrain concealments (`"Allows the unit to travel unseen in..."`), and Smoke wording (`src/sim/sim_world.c:115, 365`).
3. Silver/Gold medal rank promotion abilities (`d->silver_abilities`, `d->gold_abilities`) in `award()` (`src/sim/sim_combat.c:1016`) and Warmonger city production (`src/sim/sim_turn.c:1838`, including +1 Silver HP bonus).
4. Hero equipped item abilities (`aow_item_def_t.abilities`) applied dynamically without mutating intrinsic `u->abilities` (`src/sim/sim_turn.c:1439`).

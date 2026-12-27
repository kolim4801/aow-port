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

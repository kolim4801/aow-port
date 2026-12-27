# Age of Wonders (1999) Port — 60-Round Tracker

- Track 1 (`M01`–`M20` Missing Parity Features): **Complete (20/20)**
- Track 2 (`P01`–`P20` Performance Optimizations): **In progress (1/20)**
- Track 3 (`S01`–`S20` Polish & Smoothness): **Pending (0/20)**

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
| M20 | `(this commit)` | Track 1 visual verification screenshots, pCloud archive upload, and round tracker | Done |

## Track 1 Visual Verification

Three headless Release captures are archived under `pcloud:AI Archive/aow-port-comparison/`: `port-title-v3-m20.png`, `port-roc-v3-m20.png`, and `port-keepers-v3-m20.png`. RSS was 46–59 MB.

Two minor polish notes are deferred to Track 3: shroud edge smoothing around coastal water/ruins and a subtle stone-button text contrast tweak.

## Track 2 — Performance Optimizations

- [x] P01 — Added pure-C11 headless benchmark `tools/aow_bench.c` to `CMakeLists.txt`.
- [ ] P02
- [ ] P03
- [ ] P04
- [ ] P05
- [ ] P06
- [ ] P07
- [ ] P08
- [ ] P09
- [ ] P10
- [ ] P11
- [ ] P12
- [ ] P13
- [ ] P14
- [ ] P15
- [ ] P16
- [ ] P17
- [ ] P18
- [ ] P19
- [ ] P20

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

- [ ] S01
- [ ] S02
- [ ] S03
- [ ] S04
- [ ] S05
- [ ] S06
- [ ] S07
- [ ] S08
- [ ] S09
- [ ] S10
- [ ] S11
- [ ] S12
- [ ] S13
- [ ] S14
- [ ] S15
- [ ] S16
- [ ] S17
- [ ] S18
- [ ] S19
- [ ] S20

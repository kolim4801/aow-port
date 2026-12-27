# Age of Wonders (1999) Port — 60-Round Tracker

- Track 1 (`M01`–`M20` Missing Parity Features): **Complete (20/20)**
- Track 2 (`P01`–`P20` Performance Optimizations): **Complete (20/20)**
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
| P20 | `(this commit)` | Final Track 2 benchmark audit, bit-exact `frame_hash` check, and tracker update | Done |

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

# aow-port — Age of Wonders Native Port

An independent, clean-room implementation of *Age of Wonders* (1999), targeting the English GOG Edition v1.36.0053. The engine is written in ISO C11 with SDL2.

## Clean-Room & Legal Notice

Source code is licensed under GPL-3.0-or-later and documentation under CC BY 4.0. The repository and releases contain zero copyrighted game assets, original executables, or disassembly. You must provide a legal copy of [*Age of Wonders* GOG Edition](https://www.gog.com/en/game/age_of_wonders) v1.36.0053. See [LEGAL.md](LEGAL.md).

[Website](https://goodoldgames.dev/en/page/age-of-wonders) · [Source Repository](https://github.com/kolim4801/aow-port) · [Good Old Games Dev Portal](https://goodoldgames.dev)

## Features

- 14 modules and 14 CTest suites; 100 parity, performance, polish, visual, and logic rounds.
- Strategic gameplay and tactical combat, Keepers and Storm campaigns, random map generation, New Game Plus, and a built-in editor.
- Tactical combat includes persistent per-hex walls, gates and rubble; exact bipartite deployment; path previews and stepwise zone-of-control attacks; validated ranged, wall and breath attacks; status badges and combat spells. Retail tactical maps, corpses, sphere VFX, melee lunges, a spell picker and unit inspection complete the interface.
- World spells and terrain overlays persist in backward-compatible v1–v4 snapshots; named city enchantments and a five-tab Tome of Wonders are supported.
- Diplomacy proposals, alignment-based diplomacy and capital defense, branching campaign maps and hero/item transfer controls are implemented.
- Optional skippable FFmpeg intro playback includes stereo audio; retail music and UI sound effects are supported. Window sizing respects display bounds, and simultaneous turns resolve deterministically with mid-path interception.
- LAN multiplayer over TCP/UDP and play-by-email (PBEM).
- A unified software framebuffer; a recent `aow-bench` snapshot recorded 701.8 MPix/s for `soft_blit_1to1`, 3.4 ms per strategic frame and 42.0 MB RSS.

Debug, Release and ASan+UBSan each passed 14/14 CTests with the full retail corpus (`AOW_DATA_DIR=/srv/storage/games/aow-port`); strict ISO C11 `-Werror` builds reported zero warnings. Wine 10.0 (Debian repack) hits an SEH stack exception on `AoWCompat.exe`, while `AoW.exe` requires 16-bit `krnl386.exe16`. Side-by-side visual comparison therefore used archived 1999 retail captures from `AoWCompat.exe`; generating retail `.asg` saves requires a legacy Windows environment. Clean-room `.sav` snapshots v1–v4 remain supported.

## Build, Test & Run

Install a C11 compiler, CMake, Ninja, and SDL2 and zlib development files. From the repository root:

```sh
export TMPDIR=/srv/storage/tmp
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

For a Debug build, use a separate directory and set `-DCMAKE_BUILD_TYPE=Debug`:

```sh
cmake -S . -B build-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build-debug
ctest --test-dir build-debug --output-on-failure
```

Point the port at your installed game data with `AOW_DATA_DIR` or `--data-dir`:

```sh
export AOW_DATA_DIR=/path/to/age-of-wonders
./build/aow-port
./build/aow-port --data-dir /path/to/age-of-wonders --scenario /path/to/scenario
./build/aow-port --campaign keepers     # or storm
./build/aow-port --rmg 12345 --smart-ai
./build/aow-port --editor
./build/aow-port --vanilla-rules
./build/aow-port --headless --screenshot-internal 1 --screenshot-out frame.png
```

Run `./build/aow-port --help` for all options.

## Benchmark

The earlier L20 `aow-bench` scenario snapshot at 1280×720, compared with the P01 baseline ([round tracker](docs/ROUND-TRACKER.md)):

| Metric | Result | Improvement |
| --- | ---: | ---: |
| `strategic_frame_us` | 6210.7 µs (~161.0 FPS) | 8.3× faster |
| `strategic_sync_us` | 369.9 µs | 116.5× faster |
| `vision_us` | 28.5 µs | 135.0× faster |
| `pathfind_us` | 3.26 µs | 24.2× faster |
| `soft_text_ilb_us` | 1.85 µs | 10.0× faster |
| `rss_mb` | 60.44 MB | — |

Run the benchmark with `./build/aow-bench --data-dir /path/to/age-of-wonders`. Results depend on the machine and workload.

See [PLAN.md](PLAN.md), [ROADMAP.md](ROADMAP.md), and [docs/ROUND-TRACKER.md](docs/ROUND-TRACKER.md) for scope and progress.

## v1.0.1 1-Click Setup

Provide your own legal GOG Age of Wonders game data when the wizard asks for it.

- **Windows x64:** run the setup executable and launch the wizard, or extract the ZIP and open `Setup.bat`. Use `Play.bat` afterward.
- **macOS Apple Silicon:** open `Age of Wonders Setup.app` from the DMG and follow the wizard.
- **Linux x86_64 or aarch64:** make the matching `.run` file executable and run it; use `--cli` for a terminal setup. A portable tarball is also available.

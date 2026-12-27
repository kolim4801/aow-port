# aow-port — Age of Wonders Native Port

An independent, clean-room implementation of *Age of Wonders* (1999), targeting the English GOG Edition v1.36.0053. The engine is written in ISO C11 with SDL2.

## Clean-Room & Legal Notice

Source code is licensed under GPL-3.0-or-later and documentation under CC BY 4.0. The repository and releases contain zero copyrighted game assets, original executables, or disassembly. You must provide a legal copy of [*Age of Wonders* GOG Edition](https://www.gog.com/en/game/age_of_wonders) v1.36.0053. See [LEGAL.md](LEGAL.md).

[Website](https://goodoldgames.dev/en/page/age-of-wonders) · [Source Repository](https://github.com/kolim4801/aow-port) · [Good Old Games Dev Portal](https://goodoldgames.dev)

## Features

- 14 modules and 14 CTest suites; 100 parity, performance, polish, visual, and logic rounds, plus fixes from live Wine side-by-side playtests.
- Strategic gameplay and tactical combat, Keepers and Storm campaigns, random map generation, New Game Plus, and a built-in editor.
- LAN multiplayer over TCP/UDP and play-by-email (PBEM).
- A unified software framebuffer: approximately 161 FPS headless at 1280×720 and 60.4 MB RSS in the recorded benchmark.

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

The recorded `aow-bench` scenario snapshot at 1280×720, compared with the P01 baseline ([round tracker](docs/ROUND-TRACKER.md)):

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

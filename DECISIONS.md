# Architectural decisions

## D-001 — C11 and build tooling

Use ISO C11 and SDL2 for the engine, setup tools, launcher, and editor. Build
with CMake 3.20+ and Ninja using GCC or Clang where supported. Keep C++ and
Python out of project code and tooling.

## D-002 — Clean-room format findings for GOG v1.36.0053

Use the English Windows GOG edition (installer 22161) as the compatibility
reference. Verify user-supplied input against the SHA-256 manifest. The format
findings below supersede the preliminary format assignments in `PLAN.md` and
`docs/MODS.md`.

| On-disk format | Role |
| --- | --- |
| `.ILB` | Image libraries |
| `.HSM`, `.CSM` | Map containers using CFS, zlib compression, and PFS data |
| `.HSS` | Rulesets |
| `.PFS` | Tables |
| `.MLD` | Dictionaries |
| `.CAM` | Campaigns |
| `.IT`, `.WAV` | Impulse Tracker music and WAV sound effects |
| Optional GOG MP3 soundtrack | User-owned alternate music source |
| `.DPL` | Borland Delphi 3 runtime DLLs, never executed or linked by project code or tools |

Document observed format and behavior facts in `docs/formats/`. Use prose notes
to guide independent implementations and generate synthetic inputs for tests.

## D-003 — Feature matrix

| Area | Planned scope |
| --- | --- |
| Input | Mouse and keyboard parity, full controller navigation, touch gestures, a contextual radial quick-orders wheel, and controller help overlay |
| Display | GLES2/OpenGL hardware and SDL software renderers, aspect-correct scaling or widescreen, continuous zoom, interpolated panning, UI scaling, CRT/LCD shaders, and PNG screenshots |
| Multiplayer | Up to 12 hotseat players, allied couch co-op, encrypted PBEM, peer-hosted TCP/UDP LAN with discovery and turn-sync checks, and classic or simultaneous turns |
| Replayability | Seeded three-layer random map generator (Surface, Underground, Deep Caves) and Endless Realm New Game+ |
| AI | Classic 1.36 AI by default and opt-in `--smart-ai` |
| Mods | Deterministic 16-layer read-only `Mods/` VFS, in-game mod manager, and saves isolated by active mod stack |
| Authoring | Built-in scenario, unit, and rules editor via `--editor` |
| Rules | Default 1.36 bugfix parity for map rendering, blocked-gate pathfinding, and spell-targeting sync, with `--vanilla-rules` for historical behavior |
| Setup | C11/SDL2 launcher and setup wizard, hash-verified game intake, and isolated campaign and mod profiles |
| Compatibility | Original map and save intake, rolling autosaves, deterministic headless replay and input scripts, and private parity comparisons |

## D-004 — Hardware budgets and platforms

The Khadas VIM1S acceptance target is under 128 MiB RSS, a static build under
10 MiB, and sustained 60 FPS at 1080p during a 60-minute thermal soak. Target
Linux x86_64 and ARM64, MSI Claw and comparable handheld PCs, native macOS
arm64, and Windows x64.

## D-005 — External libraries and media

SDL2 is required. Use zlib for CFS decompression and PNG support. For AES-256
and SHA-256, prefer an optional OpenSSL/libcrypto backend discovered through
`dlopen` where available or `pkg-config` at build time. A self-contained C11
implementation is an alternative if it meets the project's security,
portability, and size requirements. Keep PBEM's cryptographic design and
implementation subject to review before release.

Use an independent C11 Impulse Tracker mixer and WAV playback path. Support
optional MP3/OGG streaming for user-supplied tracks. Record size, license, and
portability implications in this file before adding dependencies.

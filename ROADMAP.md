# Milestone roadmap

The milestone scope comes from `PLAN.md`. For disk formats, follow the
observations recorded in `DECISIONS.md` D-002.

## L0 — Core foundation and VFS

- [x] Add project policies, licenses, and the GOG SHA-256 intake manifest.
- [x] Initialize the local `main` branch and install the organizer hooks.
- [x] Set up the C11 CMake/Ninja build, CTest, and ASan/UBSan runs.
- [x] Implement core memory/stream utilities, the SHA-256 manifest parser, and
  the deterministic 16-layer read-only VFS.
- [x] Parse the GOG manifest and mount a synthetic VFS tree under ASan/UBSan.

## L1 — File format decoders and media playback

- [x] Implement ILB image decoding and the CFS/zlib/PFS data path for HSM/CSM
  maps, plus HSS rules, PFS tables, MLD dictionaries, and CAM campaigns.
- [x] Render static map sprites and play IT music and WAV sound effects.
- [x] Run headless `aow-fmt-test` with C-generated fixtures and verify decoded
  output against SHA-256 baselines using the private, user-owned corpus.

## L2 — Map rendering and strategic camera

- [x] Render multilayer maps in GLES2 and software with smooth panning, 0.5x–4x
  zoom, UI scaling, and CRT/LCD shader options.
- [x] Measure 60 FPS at 1080p and under 128 MiB RSS on the Khadas VIM1S.

## L3 — Single-player simulation, rules, and AI parity

- [x] Implement deterministic turns, movement, city production, spells,
  tactical combat, classic 1.36 AI, and the `--vanilla-rules` switch.
- [x] Complete Campaign Scenario 1 headlessly through `--input-script` and
  verify the reference state hash.

## L4 — Native extensions

- [x] Implement seeded three-layer random maps, Endless Realm New Game+,
  opt-in `--smart-ai`, and the built-in `--editor`.
- [x] Generate and complete 100 seeded three-layer maps without crashes or
  desyncs.

## L5 — Multiplayer, setup wizard, and release polish

- [x] Complete hotseat and allied couch co-op, TCP/UDP LAN with classic and
  simultaneous turns, turn sync, and encrypted PBEM.
- [x] Complete the SDL2 setup wizard, hash-verified intake, and handheld input
  and display polish. Produce Linux x86_64/ARM64, macOS arm64, and Windows x64
  builds and verify MSI Claw support.
- [x] Pass a 60-minute VIM1S thermal soak and multi-node LAN desync checks.

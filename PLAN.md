# Age of Wonders (1999) Source Port (`aow-port`) — Execution & Engineering Plan

## 1. Overview & Clean-Room Policy (`LEGAL.md` / `DECISIONS.md`)

### Target Game Definition
- **Title:** *Age of Wonders* (1999), Developed by Triumph Studios / Epic Games.
- **Reference Distribution:** GOG Edition v1.36.0053 English (`setup_age_of_wonders_1.36.0053_(22161).exe`, 194,681,768 bytes).
- **Official GOG Extras:** `AoW_Soundtrack.zip` (MP3/FLAC high-quality music soundtrack) and `AoW_wallpaper.zip`.
- **Target Scope:** Re-implement the original 1999 Age of Wonders engine from scratch in portable, modern C11 while retaining exact gameplay rules, tile rendering mechanics, audio pipeline, campaign structures, scenario compatibility, and binary network protocol interoperability.

### Strict Clean-Room Rules & Licensing
- **Code License:** GPL-3.0-or-later for source code.
- **Documentation License:** Creative Commons Attribution 4.0 International (CC BY 4.0).
- **Zero Proprietary Assets:** ABSOLUTELY ZERO proprietary assets, binary executables (`AoW.exe`, DLLs), graphics (`.ILB`), audio (`.IT`/`.WAV`), levels (`.HSM`/`.CSM`/`.CAM`), rulesets (`.HSS`/`.PFS`), text strings, or third-party mod archives/binaries are stored in or committed to this source repository.
- **Pure Implementation Policy:** Written strictly in standard **C11** (C standard ISO/IEC 9899:2011) with C standard library and SDL2. Zero C++ or Python code exists in the runtime engine, installer, or setup wizards. Building uses standard CMake (3.20+) and Ninja.
- **Asset Extraction & Intake:** Intake occurs at setup time via non-destructive SHA-256 hash manifest verification against user-owned game copies, verified via `manifests/aow_v1.36.sha256.txt`.

### Target Platform Specifications & Hardware Budgets
1. **Linux `x86_64` & `ARM64`:** Primary desktop/mobile Linux target.
2. **Khadas VIM1S (Low-End Hardware Baseline):**
   - **CPU:** Amlogic S905Y4 (4x ARM Cortex-A35 @ 2.0 GHz).
   - **GPU:** ARM Mali-G31 MP2 (Panfrost driver, GLES2 + KMSDRM / Wayland).
   - **RAM Budget:** Strict < 128 MiB RSS runtime footprint.
   - **Binary Size Target:** < 10 MiB compiled statically.
   - **Performance Budget:** Locked 60 FPS @ 1080p without thermal throttling during 60-minute stress soak test.
3. **MSI Claw & Handheld PC Class:**
   - Intel Core Ultra / AMD Ryzen handhelds (`1920x1200@120Hz` native panel).
   - Full controller navigation, high-DPI UI scaling, extended battery longevity profile.
4. **macOS `arm64`:**
   - Native Apple Silicon build utilizing `sdl2-compat` and Metal/OpenGL ES backend via SDL2.
5. **Windows `x64`:**
   - Native `mingw-w64` target with Win32 symlink/reparse point validation and full portable path resolution.

---

## 2. Standard Good Old Games Dev Feature Matrix

### Input & Handheld UX
- **Mouse & Keyboard Parity:** Pixel-exact strategic map navigation, tactical battle controls, right-click context inspect, edge scrolling, and keyboard shortcuts.
- **Full Game Controller Support:** Seamless SDL_GameController mapping across tactical combat, strategic overworld, spellbook, diplomacy, city management, and main menus.
- **Smart Touch System:** Direct touch drag panning, tap-to-select, long-press right click context, double-tap move/attack, and dynamic pinch-to-zoom.
- **Radial Quick-Orders Menu:** Contextual radial wheel bound to Left Trigger / Middle Mouse for immediate unit commands (Guard, Wait, Cast Spell, Hero Abilities, End Turn).
- **Controller Cheat-Sheet Overlay:** Toggleable visual overlay (`Select` / `View` button) displaying context-sensitive controller layout per screen mode.

### Display & Rendering Pipeline
- **Dual Rendering Paths:** HW accelerated GLES2 / OpenGL 2.1 batch rendering with software fallback rendering (`SDL_Surface` blitters) for headless / legacy platforms.
- **Aspect-Correct Scaling:** Integer or smooth pillarbox/letterbox scaling preserving original 4:3 art aspect ratio or dynamic widescreen viewport expansion.
- **CRT / LCD Scanline Shaders:** Custom GLSL shaders for CRT aperture grille, composite warm glow, and subpixel LCD grid emulation.
- **Extended Smooth Zoom:** Continuous camera zoom range from `0.5x` (macro-strategic map view) to `4.0x` (close-up tactical view).
- **Smooth Camera Panning & Frame Interpolation:** 60 to 120+ FPS visual rendering interpolation decouple-driven from deterministic 20 Hz / 60 Hz simulation ticks.
- **Dynamic UI Scaling:** Continuous non-fractional and fractional UI scaling from `100%` to `150%` with high-resolution bitmap font re-sampling.
- **Screenshot Capture:** `F12` key instant raw PNG capture (`screenshots/YYYY-MM-DD_HH-MM-SS.png`) with metadata injection.

### Multiplayer Capabilities
- **Hotseat Multiplayer:** Up to 12 human or AI players on a single machine with turn-handover privacy screens and fog-of-war masking.
- **Allied Couch Co-op:** Shared tactical and strategic control for cooperative team play on a single screen or multi-controller system.
- **Encrypted PBEM (Play-By-Email):** Portable `.aowpbem` turn file export/import with AES-256 session encryption and passphrase verification (`--pbem-pass-file <path>`, `AOW_PBEM_PASS` environment variable, or interactive UI prompt).
- **Self-Hosted Peer LAN TCP/UDP:**
  - Zero reliance on external central servers.
  - Automatic Local Subnet UDP Broadcast Discovery (`port 2300-2400` range / custom).
  - Direct Connect via `--host <port>` and `--join <ip:port>`.
  - **Deterministic Turn-Sync Hash Verification:** Frame-by-frame SHA-256 state hashing across all clients; automatic desync detection and state snapshot auto-recovery.
  - **Simultaneous Turns + Classic Turns:** Toggleable simultaneous strategic movement phase with conflict locking alongside classic sequential turn modes.

### Pure-C11 SDL2 Setup Wizard & Launcher (`aow-setup-gui`, `aow-launcher`, `aow-install`)
- **Dependency-Free Build:** Built strictly in C11 using SDL2 and embedded font/rendering primitives.
- **Automatic Asset Intake:** Parses GOG setup executable `setup_age_of_wonders_1.36.0053_(22161).exe` or existing game installations.
- **SHA-256 Verification:** Hardened manifest validation checking every extracted `.ILB`, `.MLD`, `.HSS`, `.PFS`, `.HSM`, `.CSM`, `.CAM`, `.IT`, `.WAV` asset before system register.
- **Temp Cleanup:** Non-destructive temporary directory extraction with zero residual clutter.
- **Isolated Per-Campaign & Per-Mod Profiles:** Configurable user state directories (`~/.local/share/aow-port/` or `%APPDATA%\aow-port\`) containing isolated saves, mod stacks, and human-readable `options.toml`.

### Compatibility & Verification Suite
- **Original Save / Map Import:** 100% full binary loading compatibility for original 1999 `.HSM`/`.CSM` scenario/campaign map files, `.CAM` campaigns, and `.SAV` savegames.
- **Rolling AutoSave System:** 5-slot FIFO rolling auto-save triggered at turn boundaries, tactical combat entry, and scenario transitions.
- **Headless Deterministic Replay Engine:** Command line execution (`aow-port --replay <script.aowrep>`) verifying simulation parity frame-by-frame.
- **Input Script Automation:** `--input-script <file.txt>` for headless UI and gameplay macro testing.
- **Internal Screenshot Regression Verification:** `--screenshot-internal <frame>` for gold standard visual parity comparisons.
- **Black-Box Behavioral Parity Checks:** Automated comparison test harnesses verifying deterministic simulation, rules, and rendering parity against independently observed prose specifications of the original 1999 v1.36 release (per LEGAL.md).
- **Continuous Integration Sanity Suite:** CTest integration with AddressSanitizer (ASan), UndefinedBehaviorSanitizer (UBSan), LeakSanitizer (LSan), `gcc -fanalyzer`, and `clang --analyze`.

---

## 3. Replayability, Modability & Native Engine Additions

### Built-in Seeded Multi-Layer Random Map Generator (RMG)
- **Multi-Layer Topology:** Generates seamless multi-level maps featuring **Surface**, **Underground**, and **Deep Caves** (3-layer vertical depth linked via cave entrances/gateways).
- **Symmetric MP Options:** Optional 2 to 12 player symmetric starting landmasses and resource distribution for balanced competitive LAN/PBEM play.
- **Customizable Sliders:**
  - Climate Distribution (Temperate, Frozen, Desert, Tropical, Wasteland, Underground).
  - Race Starting Spawns (Human, High Elf, Wood Elf, Dwarf, Halfling, Gnome, Orc, Goblin, Undead, Dark Elf, Lizardman, Archon, Frostling).
  - Magic Node Density & Element Type Distribution (Life, Death, Fire, Water, Air, Earth).
  - Neutral Site & Structure Frequency (Ancient Ruins, Gold Mines, Mana Springs, Dungeons).
  - Hero & Item Density Sliders.

### Endless Realm / New Game+ Mode
- Carry your Leader hero, high-level veteran Heroes, unlocked spellbook spells, and legendary artifacts across procedural conquest realms.
- Escalating conquest realm modifiers (e.g., "World of Eternal Night", "Elemental Surge", "Corrupted Domains", "Hostile Magic Nodes").

### Opt-In Enhanced AI (`--smart-ai`)
- **Default Baseline:** 100% faithful replication of original 1999 AoW v1.36 AI behaviors and tactical logic.
- **Smart AI Extensions (`--smart-ai` opt-in):**
  - **Spell Synergy:** Intelligent domain casting, buff sequencing, and battlefield dismount/dispelling.
  - **Logistics & Infrastructure:** Strategic road-building prioritization, border watchtower expansion, and optimal domain growth.
  - **Siege Coordination:** Multi-stack coordinated siege assaults and battering ram/wall-climbing prioritization.
  - **Hero Leveling & Gear Optimization:** Optimal skill tree selection and artifact equipping based on hero class archetype.
  - **Defensive Garrisoning:** Dynamic threat evaluation and backline city defense allocation.

### 16-Layer Read-Only `Mods/` VFS Overlay & In-Game Mod Manager
- **16 Read-Only Layer Stack:** Deterministic mount priority order (`Mods/00_Base`, `Mods/10_CommunityPatch`, ..., `Mods/90_CustomMod`).
- **In-Game Mod Manager GUI:** Interactive UI to enable/disable mods, adjust load orders, and inspect compatibility metadata.
- **Isolated Mod Save States:** Automated save-game path separation per active mod stack hash (`saves/mods/<modstack_hash>/`).

### Built-In Clean-Room Scenario & Unit Rules Editor (`--editor`)
- **Graphical Map Editor:** Native C11/SDL2 map builder supporting multi-layer terrain painting, structure placement, event/trigger scripting, and custom scenario objectives.
- **Unit & Rules Editor:** Edit race stats, unit attributes, hero ability progressions, spell costs, and combat formulas.
- **Clean Export:** Export standalone `.hsm` scenario maps or VFS overlay mod packages (`.aowmod`).

### Clean-Room 1.36 Bugfix Parity (`--vanilla-rules` Opt-Out)
- Default-on engine rules fix original 1999 game bugs cleanly without requiring patched third-party executables:
  - Fixes the infamous `MapViewer.ShowScene` crash during late-game strategic map rendering.
  - Fixes turn-freeze conditions when AI pathfinding encounters blocked terrain gates.
  - Fixes tactical combat spell targeting desyncs during simultaneous multiplayer turns.
  - Provides `--vanilla-rules` command-line flag to restore original 1999 bugs if desired for exact speedrun / historical fidelity.

---

## 4. File Formats & Clean-Room RE Plan

### Image & Interface Formats (`.ILB`, `.MLD`)
- **`.ILB` image/font/UI libraries:** Use the `ilbtools` reference (`ilb2png` / `dumpilb`) and implement a native C11 decoder for indexed graphic frame sequences and palettes.
- **`.MLD` text databases:** Decode localized text dictionaries and strings.
- **`.DPL` files in the original Windows install are Borland Delphi 3 runtime DLLs, not data archives.**

### Audio & Ruleset Formats (`.IT`, `.WAV`, `.HSS`, `.PFS`)
- **`.HSS` / `.PFS` rulesets:** `TEStorageStream` ruleset and table data with CRC-32 framing.
- **Impulse Tracker music:** Decode `.IT` music with the independent pure-C11 tracker mixer (`DECISIONS.md` D-005), with zero C++/`libopenmpt` dependency.
- **`.WAV` sound effects:** Support PCM and ITU G.711 μ-law.
- **Streaming music:** Optionally stream MP3/OGG playback from `AoW_Soundtrack.zip`.

### Game Data & Scenario Formats (`.HSM`, `.CSM`, `.CAM`, `.SAV`)
- CFS-compressed `.HSM` / `.CSM` / `.SAV` maps and savegames, and `.CAM` campaign trees.

---

## 5. Modular C11 Architecture, Roadmap & Kickoff Checklist

### Module Breakdown (`src/`)
1. **`core/`**: Memory allocation, logging, hash maps, binary streams, configuration (`options.toml`).
2. **`platform/`**: SDL2 initialization, window management, timer ticks, thread sync, file system wrappers.
3. **`vfs/`**: Virtual File System with 16-layer read-only overlay, SHA-256 validation, zip/tar mounting.
4. **`fmt/`**: Binary decoders for `.ILB`, `.MLD`, `.HSS`, `.PFS`, `.HSM`, `.CSM`, `.CAM`, `.SAV`, `.IT`, and `.WAV`.
5. **`rules/`**: Rules definitions, unit statistics, spell formulas, race traits, bugfix parity flags.
6. **`sim/`**: Deterministic simulation engine, turn step logic, pathfinding, movement, tactical turn state.
7. **`rmg/`**: Multi-layer random map generator algorithm, seed handling, climate/resource distribution.
8. **`ai/`**: Classic AI state machine and opt-in `--smart-ai` strategic/tactical planners.
9. **`render/`**: Software blitter and GLES2 GPU renderer, sprite batching, scanline shaders, zoom/pan.
10. **`audio/`**: Mixer engine, SFX player, tracker music player, OGG/MP3 stream decoder.
11. **`input/`**: Mouse, keyboard, touch gestures, controller mappings, radial quick-order menu.
12. **`ui/`**: Widget framework, strategic UI, tactical battle UI, spellbook, diplomacy, launcher GUI.
13. **`editor/`**: Built-in scenario map painter and unit/rules editor (`--editor`).
14. **`net/`**: LAN UDP discovery, TCP peer-to-peer turn sync, AES-256 PBEM encryption.

### L0–L5 Milestone Roadmap

#### Milestone L0: Core Foundation & VFS Architecture
- **Criteria:** Implement `core/` memory/stream utils, `vfs/` 16-layer read-only overlay, SHA-256 manifest parser, and build setup (`CMakeLists.txt` + `Ninja`).
- **Validation:** Test suite parses GOG manifest and mounts VFS directory tree cleanly without errors under ASan/UBSan.

#### Milestone L1: File Format Decoders & Media Playback
- **Criteria:** Implement `fmt/` decoders for `.ILB`, `.MLD`, `.HSS`, `.PFS`, `.HSM`, `.CSM`, `.CAM`, `.SAV`, `.IT`, and `.WAV`. Render static map sprites and play tracker music and sound effects.
- **Validation:** Headless decoder test (`aow-fmt-test`) successfully extracts, unpacks, and verifies graphics/audio assets against SHA-256 baselines.

#### Milestone L2: Map Rendering & Strategic Camera
- **Criteria:** Render multi-layer `.HSM`/`.CSM` strategic map grid in GLES2 and software fallback with smooth panning, continuous zoom (`0.5x..4x`), UI scaling, and CRT scanline shaders.
- **Validation:** Render loaded map at 60+ FPS on Khadas VIM1S target with under 128 MiB RAM usage.

#### Milestone L3: Single-Player Simulation, Rules & AI Parity
- **Criteria:** Complete deterministic simulation loop (`sim/`, `rules/`), unit movement, city production, spellcasting, tactical combat, and classic 1.36 AI parity.
- **Validation:** Automated `--input-script` completes Campaign Scenario 1 headlessly with exact state hash match.

#### Milestone L4: Native Extensions (RMG, NG+, Smart AI, Editor)
- **Criteria:** Functional 3-layer Random Map Generator, New Game+ mode, opt-in `--smart-ai`, and built-in `--editor`.
- **Validation:** Generate and complete 100 seeded 3-layer random maps in automated stress testing without desync or crash.

#### Milestone L5: Multiplayer, Setup Wizard & Release Polish
- **Criteria:** Complete LAN TCP/UDP simultaneous/classic turns, encrypted PBEM, setup wizard GUI (`aow-setup-gui`), handheld UX polish, and cross-platform builds (Linux, ARM64, macOS, Windows).
- **Validation:** Pass 60-minute thermal soak on Khadas VIM1S and multi-node LAN desync verification suite.

---

### Ready-to-Execute Thread Kickoff Checklist
- [x] Verify project root `/srv/storage/projects/aow-port` structure.
- [x] Establish `PLAN.md` with full clean-room policy, platform targets, and technical matrix.
- [x] Establish `docs/MODS.md` with AoW1 mod catalog, disambiguation warnings, and legal intake rules.
- [ ] Create `manifests/aow_v1.36.sha256.txt` asset intake checksum manifest.
- [ ] Initialize CMake build system and C11 standard test harness.
- [ ] Implement VFS layer and binary `.ILB` decoder.

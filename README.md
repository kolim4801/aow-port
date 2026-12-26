# aow-port

An independent, clean-room C11 implementation of *Age of Wonders* (1999), targeting the English GOG release v1.36.0053. It uses SDL2 and builds with CMake and Ninja.

The project is organized into 14 modules: core, platform, VFS, formats, rules, input, simulation, random map generation, AI, rendering, audio, editor, networking, and UI. CMake defines five executables: `aow-port`, `aow-install`, `aow-setup-gui`, `aow-launcher`, and `aow_inspect`, plus 14 CTest suites.

Users provide their own verified GOG installation or installer. The repository and releases exclude proprietary game assets. Original code, disassembly, and derived binary snippets are also excluded.

Project code is licensed under GPL-3.0-or-later; documentation is licensed under CC BY 4.0. See [LEGAL.md](LEGAL.md), [PLAN.md](PLAN.md), and [ROADMAP.md](ROADMAP.md).

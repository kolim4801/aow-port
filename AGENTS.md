# aow-port agent rules (binding)

This project uses the Good Old Games Dev conventions for an independent C11
implementation of Age of Wonders (1999), targeting GOG v1.36.0053.

1. **Clean room.** Follow `LEGAL.md`. Keep original code, disassembly,
   decompiler output, proprietary assets, and third-party archives out of the
   work tree and Git. Record format and behavior facts in `docs/formats/` as
   prose. Generate tiny synthetic fixtures in C in memory or under
   `/srv/storage/tmp`. Keep personal copies, saves, and captures outside the
   work tree.
2. **Scope.** Use `PLAN.md` for the feature inventory and `DECISIONS.md` for
   architectural decisions and corrected disk formats. Preserve original
   gameplay and mouse/keyboard parity and follow D-003 for extensions. Record
   owner-approved scope changes in `DECISIONS.md`.
3. **Language and dependencies.** Use C11, SDL2, CMake, and Ninja. Prefer
   compiled C for new helpers (for GCC, `-O2 -Wall -Wextra`), keeping sources in
   project directories or `/usr/local/src/` as appropriate. No C++ or Python.
   Record the size, license, and portability justification for new
   dependencies in `DECISIONS.md`.
4. **Determinism.** Make turn resolution replayable from saved state and
   ordered inputs. Seed the simulation RNG explicitly and verify deterministic
   state hashes. Load game data from the user's verified copy.
5. **Hardware acceptance.** Measure performance-sensitive changes against
   D-004 using an ARM64 proxy and confirm release targets on the VIM1S.
   Record any owner-approved budget change in `DECISIONS.md`.
6. **Gates.** Run `./tools/check-clean.sh` before committing. Use the organizer
   shared pre-commit and pre-push hooks for staged review and push checks.
   Follow the shared review gate's verdict.
7. **One writer.** One agent writes to this repository at a time. Follow the
   assigned milestone slice in `ROADMAP.md`.
8. **Scratch space.** Build in the project or under `/srv/storage/tmp`.
   Always set `TMPDIR=/srv/storage/tmp` for tools that create temporary files.
   Never build or write temporary files under `/tmp`.
9. **Bounded reads and edits.** Use `rg` for searching and bounded `sed -n`
   reads for large files. Keep changes surgical.

`ROADMAP.md` tracks milestones. `docs/MODS.md`, `docs/outreach/`, and
`manifests/` cover mod compatibility, distribution permissions, and hash
verification. `CHECKLIST.md` is available for ignored local notes.

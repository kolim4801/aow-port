# Legal and clean-room policy

1. **Independence.** aow-port is an independent interoperability project for
   Age of Wonders (1999), targeting the English Windows GOG release v1.36.0053
   (installer 22161). The project has no affiliation with or endorsement from
   Triumph Studios, Paradox Interactive, Epic Games, or GOG. Game names and
   marks identify compatibility and belong to their respective owners.
2. **Clean-room implementation.** Record independently observed format and
   behavior facts as prose in `docs/formats/`. Implement from those notes.
   Original code, decompiler output, disassembly, pseudocode derived from the
   original, and binary snippets stay out of the repository and releases.
3. **Zero proprietary assets.** Keep original executables, runtime DLLs,
   graphics, music, sound, maps, saves, game text, and third-party mod archives
   out of Git and project releases. Generate synthetic test data in C in
   memory or under `/srv/storage/tmp`. Keep owner-derived test data and captures
   private and outside the work tree.
4. **User-owned game intake.** Users supply their own lawfully obtained GOG
   installer or installation. Verify the installer and installed asset bytes
   with SHA-256 using `manifests/aow_v1.36.sha256.txt` as applicable. Reject
   mismatches. Read the original installation without modifying it and place
   extracted files in user data storage. Legacy `.DPL` runtime DLLs are never
   executed or linked by the port or its tools.
5. **Mod intake.** Use local user-supplied archives or setup-time downloads
   whose distribution permission and exact SHA-256 are documented. Apply the
   Age of Wonders (1999) compatibility rules in `docs/MODS.md`. Track outreach
   in `docs/outreach/`.
6. **Licenses.** Project code is GPL-3.0-or-later under `LICENSE`. Project
   documentation is CC BY 4.0 International under `LICENSE-docs`. These
   licenses cover the project's original contributions.

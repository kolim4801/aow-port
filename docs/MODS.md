# Age of Wonders (1999) Modding Catalog & Clean-Room Integration Guide

## 1. Curated Age of Wonders (1999) Mod Catalog

### Age of Wonders X (`AoWx`)
- **Type:** Comprehensive Gameplay Expansion & Campaign Re-imagining.
- **Description:** Highly regarded competitive and LAN rebalance mod for Age of Wonders (1999). 
- **Key Features:**
  - **"A Human Perspective" Campaign:** Replaces the standard Keepers campaign slot with a massive branching human narrative offering up to 8 distinct endings and 17–20 unique scenarios per campaign path.
  - **"Challenge Mode":** Replaces the Cult of Storms campaign slot with 7 high-difficulty tactical scenarios designed to test mastery of unit positioning and spell management.
  - Dynamic spell adjustments, race rebalances, and hero skill branch updates for competitive LAN play.

### Evolved Mod
- **Type:** Core Balance & Tactical Overhaul.
- **Description:** Broad community rebalance targeting base game unit attributes, racial traits, spell mana costs, and AI behavior parameters.
- **Key Features:**
  - Comprehensive unit/race rebalancing, fine-tuning tier 1 through tier 4 unit utility.
  - Upgraded stats and abilities for underutilized racial alignments.
  - Smarter AI production profiles and threat assessment logic.
  - Quality-of-Life improvements for map movement and garrison management.

### Ziggurat Engine & Community Race Reworks
- **Type:** Modular Race Reworks & Total Conversions.
- **Description:** A series of community collaborations (notably by modders *BBB* and *Gloweye*) that leverage the Ziggurat framework to replace or heavily rework core races.
- **Key Features:**
  - **High Elves to Wood Elves Conversion:** Replaces the High Elf faction with a woodland/nature-focused Wood Elf race featuring custom unit trees, forest passage abilities, and guerrilla tactics.
  - Modular race, unit, item, and spell modifications loaded seamlessly via VFS rules overlays.

### AoW Heaven Vault Scenarios & Campaigns (`aow.heavengames.com`)
- **Type:** Community Scenario & Map Library.
- **Description:** Decades of user-created scenario maps, multiplayer battle arenas, and mini-campaigns preserved at AoW Heaven.
- **Key Features:**
  - Hundreds of curated single-player and multiplayer `.HSM`/`.CSM` scenario files.
  - Story-rich mini-campaigns (`.CAM`) with branching victory conditions and custom hero carryovers.

### Clean-Room 1.36 Bugfix Parity (`aowpatch`)
- **Type:** Engine Fix & Stability Patch Set.
- **Description:** Re-implementation of crucial community engine fixes originally provided by tools like `aowpatch`.
- **Key Features:**
  - Fixes the classic `MapViewer.ShowScene` crash exception triggered in late-game strategic views.
  - Resolves turn-freeze bugs occurring when units or AI stacks interact with specific gate/terrain configurations.
  - Fixes tactical combat spell targeting desync bugs during simultaneous multiplayer sessions.
  - **Clean Engine Integration:** Re-implemented natively inside `aow-port` engine rules without distributing or executing legacy binary patches (`--vanilla-rules` provided for optional opt-out).

---

## 2. CRITICAL DISAMBIGUATION WARNING

> **WARNING: ENGINE INCOMPATIBILITY**
> 
> Do **NOT** confuse **Age of Wonders (1999)** mods with mods created for **Age of Wonders II: Shadow Magic** (e.g., *Brave New World*, *UPatch*, *DSR*, or *Children of Ymir*).
> 
> *Age of Wonders (1999)* utilizes a distinct binary data structure (`.ILB` graphics archives, `.MLD` text databases, `.HSS`/`.PFS` rulesets, `.HSM`/`.CSM`/`.CAM` maps and campaigns; `.DPL` files in the original install are Borland Delphi 3 runtime DLLs, not data archives) that is **completely incompatible** with Age of Wonders II / Shadow Magic engine files. Attempting to load AoW2/AoW:SM data files in `aow-port` will result in VFS validation failure.

---

## 3. Clean-Room Legal & Mod Intake Rules

To ensure strict compliance with clean-room policies and copyright laws:

1. **NO Third-Party Archives in Git:**
   - NEVER commit binary mod archives (`.zip`, `.rar`, `.7z`), executable patchers (`.exe`), or compiled DLLs to the Git repository.
2. **Automated Hash-Pinned Intake:**
   - Mod archives are fetched at install/setup time using hash-pinned manifests stored in `manifests/mod-archives.sha256.txt` (when distribution licenses permit public fetching).
3. **User-Supplied Local Archives:**
   - Users may place their own downloaded mod archives into `Mods/` or `import/` for automatic intake by `aow-setup-gui` or `aow-launcher`.
4. **Author Permission Record:**
   - Community mod inclusions and official distribution outreach records are tracked transparently in `docs/outreach/`.

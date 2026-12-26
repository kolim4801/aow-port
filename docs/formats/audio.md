# Audio formats and subsystem (GOG v1.36.0053)

Audio resources use the storage stream conventions described in [storage_stream.md](storage_stream.md); related game data and context are described in [ruleset_pfs_hss.md](ruleset_pfs_hss.md) and [maps_and_campaigns.md](maps_and_campaigns.md).

## 1. Audio subsystem architecture (`SoundP.dpl` and `Galaxy.dll`)

`ims.dpl` is not an audio library: it is the Delphi Internet Mail Suite used for PBEM email and networking. All runtime audio is handled by `SoundP.dpl`, which wraps `Galaxy.dll` (internal name `galaxDll.dll`, Galaxy Sound System, 96 named exports from ordinal base 50) over DirectSound / waveOut.

The `SoundP.dpl` serialized `TEStorageStream` classes are:

| Class | Class ID | Properties and children |
|---|---:|---|
| `TSFX` | `0x00210001` | Property `5`, `rwString`: relative WAV path; omitted when stream mode bit `0x04` is set. |
| `TSFXSequence` | `0x00210002` | Property `5`, `rwInteger`: sequence/SFX ID; child `TSFX` entries use inherited `TEObject` children. |
| `TSFXLibrary` | `0x00210003` | Container of `TSFXSequence` entries. |
| `TSonglist` | `0x00210004` | Property `10`, `rwStrings`: CRLF-delimited `.IT` track paths; omitted when stream mode bit `0x04` is set. `Search(dir, mask)` enumerates directory files. |

`TGalaxySoundSystem` uses a 24-byte configuration record with `GetSoundSettings` and `SetSoundSettings`:

| Offset | Type | Meaning |
|---|---|---|
| `+0x00` | `u8` | `TSoundOutputMode` bitset: bit 0 `omMono`, bit 1 `omStereo`, bit 2 `om8bit`, bit 3 `om16bit`, bit 4 `omHighQuality`. Galaxy flags enable stereo (`0x01`) if `omMono` is unset, 16-bit (`0x02`) if `om8bit` is unset, and high-quality interpolation (`0x04`) if `omHighQuality` is set. |
| `+0x04` | `u32` | Output mixing sample rate in Hz. |
| `+0x09` | `u8` | DirectSound enable flag. |
| `+0x0C` | `u32` | Window handle (`HWND`). |
| `+0x14` | `u32` | `SampleVoices` SFX voice pool size, passed to `glxSetSampleVoices`; separate from tracker channels `glxMusicVoices`. |

Output buffer latency is 200 ms (`0xC8`). Verified RTTI enums and flags:

| Type | Values |
|---|---|
| `TSoundOutputMode` | `0=omMono`, `1=omStereo`, `2=om8bit`, `3=om16bit`, `4=omHighQuality` |
| `TSamplePanning` | `0=spLeft` (`0x0000`), `1=spCenter` (`0x4000`), `2=spRight` (`0x7FFF`), `3=spSurround` (`0x8000`) |
| `TSampleCallBackMode` | `0=scRestartLoop`, `1=scDone` |
| `TPlayingSongStatus` | `0=pssIdle`, `1=pssPlaying`, `2=pssWaitingForFadeIn` |
| `TGalaxySampleDataType` | `0=gstDefault`, `1=gstExclusive` |
| `TSongPlayer` flags | bit 0 `spPlaying`, bit 1 `spPaused` |
| `TSoundSystem` flags | bit 0 `ssActivated`, bit 1 `ssDirectSoundEnabled` |

Master music volume ranges from 0 to 127 (`0x7F`). Per-sample volume is scaled to 0 through 32767; `-1` means default. `TGalaxySampleData` wraps PCM payloads in a 72-byte `SAMP` header, with flags for stereo (`0x40`), 16-bit samples (`0x04`), and full-buffer looping (`0x08`, `loopStart=0`, `loopEnd=frames-1`).

## 2. Tracker music (`Songs/**/*.it` — Impulse Tracker 2.x)

The release ships 24 `.IT` modules under `Songs/`: 20 top-level, three in `Songs/Combat/`, and one in `Songs/Special/`. No other audio files ship in `Songs/`.

The 192-byte `IMPM` header is little-endian:

| Offset | Field | Size / meaning |
|---|---|---|
| `0x00` | Magic | 4 bytes, `IMPM` |
| `0x04` | Title | 26 bytes |
| `0x1E` | `PHilight` | 2 bytes |
| `0x20` | `OrdNum` | 2 bytes |
| `0x22` | `InsNum` | 2 bytes |
| `0x24` | `SmpNum` | 2 bytes |
| `0x26` | `PatNum` | 2 bytes |
| `0x28` | `Cwtv` | 2 bytes |
| `0x2A` | `Cmwt` | 2 bytes |
| `0x2C` | `Flags` | 2 bytes |
| `0x2E` | `Special` | 2 bytes |
| `0x30` | `GV` | 1 byte |
| `0x31` | `MV` | 1 byte |
| `0x32` | `IS` | 1 byte |
| `0x33` | `IT` | 1 byte |
| `0x34` | `Sep` | 1 byte |
| `0x35` | `PWD` | 1 byte |
| `0x36` | `MsgLength` | 2 bytes |
| `0x38` | `MsgOffset` | 4 bytes |
| `0x3C` | `Reserved` | 4 bytes |
| `0x40` | `ChnlPan[64]` | 64 bytes |
| `0x80` | `ChnlVol[64]` | 64 bytes |

Orders and instrument, sample, and pattern offset tables follow the header.

Across all 24 modules, with zero invalid headers, the corpus has these invariants and exceptions:

- All have `Cwtv=0x0214` (IT 2.14), `Special=0x0006`, `MsgLength=0`, `IT=125` BPM, `Sep=128`, and `PWD=0`.
- Twenty-three use sample mode (`Cmwt=0x0100`, `InsNum=0`). Only `Songs/CONTENT.IT` uses instrument mode (`Cmwt=0x0200`, `InsNum=15`, `Flags=0x000D`).
- The stereo flag (`0x0001`) is cleared on `CLOUDS.IT`, `DAMN.IT`, `HEARTWOO.IT`, `MIRAGES.IT`, and `MOUNTAIN.IT`. `IS=6` except for `CLOUDS.IT` (8) and `HEARTWOO.IT` (14); `GV=128` except for `DAMN.IT` (57) and `NATURE.IT` (102); `MV=48` except for `PERIL.IT` (64), `SNOWSCAP.IT` (81), and `Ruins.it` (95).
- Every populated `IMPS` sample header describes uncompressed (`((Flg & 0x08) == 0)`), mono (`((Flg & 0x04) == 0)`), signed PCM (`((Cvt & 0x01) == 1)`), either 8-bit or 16-bit (`((Flg & 0x02) != 0)`), with optional forward (`0x10`) or ping-pong (`0x40`) loops and no sustain loops (`0x20`). Active unmuted channel counts are 12, 16, or 64.

## 3. Exact 1:1 soundtrack mapping (`Songs/**/*.it` to `AoW_Soundtrack.zip`)

`AoW_Soundtrack.zip` contains 25 entries totaling 160,265,613 uncompressed bytes: `AgeOfWonders_OST.jpg` (399,348 bytes) and 24 MP3s. The MP3s are CBR 192 kbps at 44,100 Hz, with an approximately 799 KB ID3v2.3.0 tag containing `TALB`, `TPE1`, `TIT2`, `TCON`, `COMM`, `TCOP`, `TYER`, and embedded cover art; they have no ID3v1 tag. Subdirectories flatten with `Combat_` and `Special_` prefixes.

Counts are order / pattern / sample slots (populated samples, 16-bit samples; instruments where applicable) / active unmuted channels. Sizes are bytes.

| Module | IT size | Counts | Soundtrack file | MP3 size | Duration | Use |
|---|---:|---|---|---:|---:|---|
| `Songs/CARVED.IT` | 638,000 | 19 / 17 / 30 (13, 4×16b) / 16 | `Carved.mp3` | 7,933,501 | 4:57 | Overland; campaign briefing |
| `Songs/CLOUDS.IT` | 1,763,128 | 23 / 31 / 99 (13, 6×16b) / 16 | `Clouds.mp3` | 6,515,992 | 3:58 | Overland; campaign briefing |
| `Songs/Combat/DEFEND.IT` | 735,158 | 44 / 27 / 99 (8, 3×16b) / 64 | `Combat_defend.mp3` | 6,463,956 | 3:56 | Tactical combat |
| `Songs/Combat/OUTNUM.IT` | 1,018,408 | 19 / 14 / 99 (12, 8×16b) / 64 | `Combat_outnum.mp3` | 7,995,568 | 5:00 | Tactical combat |
| `Songs/Combat/RACES.IT` | 836,742 | 20 / 14 / 99 (10, 9×16b) / 64 | `Combat_races.mp3` | 6,637,614 | 4:03 | Tactical combat |
| `Songs/CONTENT.IT` | 410,106 | 29 / 25 / 99 (13, 3×16b; 15 ins) / 64 | `Content.mp3` | 6,176,822 | 3:44 | Overland (only instrument-mode IT) |
| `Songs/DAMN.IT` | 212,849 | 21 / 20 / 28 (9, 0×16b) / 12 | `Damn.mp3` | 8,173,610 | 5:07 | Overland; campaign briefing |
| `Songs/Decept.it` | 1,186,223 | 21 / 20 / 28 (7, 7×16b) / 64 | `Decept.mp3` | 8,173,618 | 5:07 | Overland; campaign briefing |
| `Songs/HEARTWOO.IT` | 1,084,524 | 20 / 38 / 43 (15, 10×16b) / 16 | `Heartwoo.mp3` | 5,492,836 | 3:16 | Overland; campaign briefing; explicit runtime ref |
| `Songs/HIGHMEN.IT` | 1,186,125 | 39 / 33 / 99 (16, 10×16b) / 64 | `Highmen.mp3` | 6,746,710 | 4:08 | Overland; campaign briefing |
| `Songs/Lovdeath.it` | 363,466 | 31 / 20 / 30 (10, 0×16b) / 12 | `Lovdeath.mp3` | 11,843,926 | 7:40 | Overland; campaign briefing |
| `Songs/MACABRE.IT` | 1,042,108 | 25 / 22 / 33 (13, 5×16b) / 64 | `Macabre.mp3` | 7,313,662 | 4:31 | Overland; campaign briefing |
| `Songs/MIRAGES.IT` | 484,737 | 14 / 29 / 99 (9, 3×16b) / 16 | `Mirages.mp3` | 5,395,657 | 3:12 | Overland; campaign briefing |
| `Songs/MOUNTAIN.IT` | 592,752 | 19 / 18 / 35 (12, 5×16b) / 64 | `Mountain.mp3` | 5,224,506 | 3:04 | Overland; campaign briefing |
| `Songs/NATURE.IT` | 814,560 | 28 / 25 / 40 (13, 7×16b) / 16 | `Nature.mp3` | 5,777,458 | 3:27 | Overland |
| `Songs/PASTPRES.IT` | 573,459 | 51 / 32 / 36 (13, 3×16b) / 16 | `Pastpres.mp3` | 7,545,434 | 4:41 | Overland |
| `Songs/PERIL.IT` | 578,402 | 31 / 27 / 36 (15, 3×16b) / 64 | `Peril.mp3` | 7,497,774 | 4:39 | Overland; campaign briefing |
| `Songs/REMARCH.IT` | 3,240,668 | 19 / 18 / 99 (16, 14×16b) / 64 | `Remarch.mp3` | 6,809,404 | 4:10 | Overland; campaign briefing |
| `Songs/Ruins.it` | 590,622 | 21 / 18 / 99 (9, 6×16b) / 64 | `Ruins.mp3` | 6,712,847 | 4:06 | Overland; campaign briefing |
| `Songs/SNOWSCAP.IT` | 1,186,932 | 31 / 22 / 99 (11, 10×16b) / 64 | `Snowscap.mp3` | 6,330,426 | 3:50 | Overland |
| `Songs/Special/Sunset.it` | 2,211,430 | 5 / 4 / 10 (9, 8×16b) / 16 | `Special_Sunset.mp3` | 2,255,316 | 1:01 | Results / victory screen (`AoWResultsWin`) |
| `Songs/THROUGH.IT` | 714,736 | 20 / 21 / 99 (9, 7×16b) / 16 | `Through.mp3` | 5,980,591 | 3:36 | Overland; campaign briefing |
| `Songs/TITLE.IT` | 406,883 | 26 / 44 / 28 (17, 1×16b) / 16 | `Title.mp3` | 5,460,223 | 3:14 | Title / main menu (`AoW.exe`) |
| `Songs/Truth.it` | 491,178 | 26 / 18 / 32 (11, 2×16b) / 16 | `Truth.mp3` | 5,408,814 | 3:12 | Overland; campaign briefing |

`DAMN.IT` and `Decept.it` share identical order / pattern / sample-slot counts (`21/20/28`) and identical 192 kbps audio payload length (7,374,180 bytes = 307.26 seconds). `AoW.exe` also references the unshipped legacy `Songs\Special\end2.s3m` alongside `Songs\Special\Sunset.it`.

## 4. Music cue triggers

| Context | Cue and selection behavior |
|---|---|
| Main menu / title screen | Plays `Songs\Title.IT`. |
| Strategic overland map | `TSonglist.Search("Songs\\", "*.it")` enumerates top-level `Songs/*.it` tracks. When a song finishes, `TSongPlayer.Update` advances to the next index and wraps to 0 at the end of the list. |
| Tactical combat (`TTCMapEvents`) | Rotates through `Songs\Combat\Defend.IT`, `Songs\Combat\Outnum.IT`, and `Songs\Combat\Races.IT`. |
| Campaign briefing | In a `.CAM` file, `TCampaignScenario` property `12` selects `Songs\<track>.it` for the scenario. `Keepers.CAM` and `Storm.CAM` together reference 15 distinct tracks. |
| Results / victory screen (`AoWResultsWin`) | Plays `Songs\Special\Sunset.it`. |
| Map events | `TChangeSongMoveOnEvent` changes the song and `TPlaySampleMoveOnEvent` plays a sample. See [maps_and_campaigns.md](maps_and_campaigns.md). |

`TGalaxySoundSystem` provides `BackupSongStatus` and `RestoreSongStatus` to resume overland playback after combat. `AoW.exe` also explicitly references `Songs\Heartwoo.it`.

## 5. Sound effects (`Sfx/*/*.wav` — 214 RIFF/WAVE files)

The six subdirectories contain 214 files totaling 396.3 s. Durations range from 0.030 s (`Sfx/Int/Btn2.WAV`) to 8.002 s (`Sfx/Attack/Windloop.WAV`).

| Directory | Files | Cue groups and filename stems |
|---|---:|---|
| `Sfx/Attack` | 92 | Melee swings, strikes and misses (`A_*`), projectiles and siege weapons (`Arrow*`, `ArrHit`, `ArBlow*`, `Ballista`, `Cannon`, `Catapult`, `Musket*`, `Sling`), spells and elemental or looping effects (`Magic01..13`, `MagicA/B/C/T*`, `Ench*`, `m_Air/Death/Earth/Fire/Water`, `Fireloop`, `Iceloop`, `Windloop`). |
| `Sfx/Events` | 12 | Turn, diplomacy, resource and chat alerts (`Chat`, `Clock`, `Gems`, `Gold`, `Info1`, `Info2`, `Mana`, `Message`, `Message2`, `NEWTURN`, `NewEvent`, `Roll`). |
| `Sfx/Hit_Death` | 46 | Damage impacts (`H_*`, `*Hit`) and death cues (`D_*`, `*Die`, `BirdScr`, `Screech1..3`, `Splat`). |
| `Sfx/Int` | 9 | Buttons, book and interface sounds (`Btn1..6`, `BookClse`, `Pagef1`, `Center`). |
| `Sfx/Moves` | 33 | Unit movement, including footsteps, wheels, wings and swimming (`FStep1..4`, `SFStep1..4`, `SftStep1..4`, `Horse1..2`, `HvyWh1..3`, `Crawl1..2`, `SlimeS1..4`, `Insect1..2`, `Wing1..2`, `Flutter`, `Air1..2`, `M_Swim1..2`, `waterlg`). |
| `Sfx/Places` | 22 | Structure selection and ambient cues (`ADark`, `AIce`, `ALight`, `APest`, `Arena`, `BGuild`, `CRuin`, `Crypt`, `Dung`, `Farm`, `Forcefld`, `Gate`, `MLair`, `Mine`, `Node`, `Pyramid`, `SGrove`, `SoLife`, `Teleport`, `WNod`, `WTwr`, `Ziggurat`). |

### Encodings and sample rates

There are 150 stereo files (`ch=2`) and 64 mono files (`ch=1`).

| `wFormatTag` | `bps` | Encoding | Files | Coverage |
|---:|---:|---|---:|---|
| 1 | 16 | Signed linear PCM | 211 | All remaining files |
| 1 | 8 | Unsigned linear PCM | 2 | `Sfx/Attack/Explod1.wav`, `Sfx/Events/Gems.wav` |
| 7 | 8 | **ITU G.711 μ-law** | **1** | **`Sfx/Hit_Death/D_Rough2.WAV`**, stereo at 44,100 Hz |

| Sample rate | Files | Paths relative to `Sfx/` |
|---:|---:|---|
| 44,100 Hz | 206 | All remaining files |
| 22,050 Hz | 4 | `Attack/Wind.WAV`, `Events/NEWTURN.WAV`, `Events/NewEvent.WAV`, `Events/Roll.wav` |
| 16,000 Hz | 2 | `Attack/Explod1.wav`, `Events/Gems.wav` |
| 39,062 Hz | 1 | `Attack/MagicC01.WAV` |
| 28,409 Hz | 1 | `Attack/MagicC02.WAV` |

### RIFF chunk boundaries

A fixed 44-byte header assumption fails on shipped files. Read each subchunk's four-byte FourCC and little-endian `u32 ckSize`. From the payload start, advance by `ckSize + (ckSize & 1)` bytes. The alignment byte is excluded from the payload size and sample count.

| File | Chunk layout |
|---|---|
| `Sfx/Hit_Death/D_Rough2.WAV` | A 16-byte `fmt ` chunk precedes a 4-byte `fact` chunk and 52,360 bytes of `data`. |
| `Sfx/Attack/Explod1.wav` | The 26,721-byte `data` payload has one pad byte before a 68-byte `LIST` chunk and a 4-byte `fact` chunk. |

### Ruleset and runtime references

| Source | Sound references |
|---|---|
| `Release/Unitgfx.pfs` | `TUnitGFXResource` properties `15..19` hold five `TSampleList` action groups. Unit graphics reference 95 unique `.WAV` paths. |
| `Release/Spells.pfs` | `TSpell` property `11` holds a `TSampleList`. |
| `Release/Ability.pfs` | `TAbility` property `7` holds a `TSampleList`. |
| `Release/Release.hss` | Structure selection uses `Sfx/Places/*` and `Sfx/Int/Btn1.WAV`. |
| `AoW.exe` | Hardcoded cues include `BookClse.wav`, `Pagef1.wav`, `Btn1.wav`, `Btn3.wav`, `Btn5.wav`, `Btn6.wav`, `Chat.wav`, `NewEvent.Wav` and `Fireloop.wav`. |
| `AoWEPACK.dpl` | Hardcoded cues include `NEWTURN.WAV`, `NewEvent.WAV`, `Info1.WAV`, `Info2.WAV`, `Message.WAV`, `Message2.WAV`, `Roll.WAV`, `Clock.WAV`, `Gold.WAV`, `Mana.WAV`, `Center.WAV`, `Teleport.WAV`, `Storm.WAV`, `StormBig.WAV`, `Lightng.WAV`, `Explod1.WAV`, `MagicB01.WAV`, `MagicB02.WAV` and `EnchP02.WAV`. |

Serialized paths use Windows separators and mixed case, as in `SFX\MOVES\FSTEP1.WAV`. On POSIX systems, normalize `\` to `/` and resolve each path component case-insensitively.

## 6. Clean-room C11 implementation guidance

### Music playback

Implement an independent pure-C11 Impulse Tracker 2.14 decoder and software mixer (`src/audio/it_decoder.c` and `src/audio/audio.c`, per `DECISIONS.md` D-005) to decode `Songs/**/*.it` directly without external C++ library dependencies. For exact IT 2.14 playback, verify sample and instrument modes, old effects, linear slides, ping-pong loops and `GV`/`MV` scaling. Include `CONTENT.IT` in playback checks to exercise instrument mode. For an optional override or fallback, use the one-to-one mapping in Section 3 to select the corresponding pre-rendered MP3 from the user's `AoW_Soundtrack.zip`.

### WAV decoding and mixing

Implement a bounded C11 RIFF/WAVE parser. Check the RIFF extent against the input length. Before reading a chunk, require eight bytes for its header, then check its payload and any odd-byte pad against the remaining RIFF extent. Use subtraction for bounds checks to avoid unsigned overflow. Skip unknown chunks and retain the `fmt ` and `data` spans for decoding.

For `wFormatTag=1`, decode unsigned 8-bit or signed little-endian 16-bit PCM. For `wFormatTag=7`, expand each G.711 μ-law byte through a 256-entry table to signed 16-bit PCM. Validate frame alignment before reading samples. Resample from the declared rate to a common 44,100 Hz stereo 16-bit mix. Support arbitrary input rates, including 16,000, 22,050, 28,409, 39,062 and 44,100 Hz.

Apply `spLeft`, `spCenter`, `spRight` and `spSurround` using the panning values in Section 1. For seamless `Fireloop`, `Iceloop` and `Windloop` playback, wrap from the last frame to the first, preserve fractional resampling phase and interpolate across the loop boundary.

### Mixer and combat transitions

Keep the module music stream separate from the polyphonic SFX voice pool. Give music and SFX independent master volume controls and ramp gain smoothly during fades. Before tactical combat, save the overland track, playlist index, tracker order and row. On return, restore the track and position before fading the overland stream back in.

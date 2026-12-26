# MLD binary dictionaries

The GOG v1.36.0053 installation has eight dictionaries under `Dict/`.
Each maps native strings and optional context to parallel language slots.
Offsets are absolute byte positions. Intervals exclude the upper bound.
The inventory comes from parsing all records without exporting text.

| File | Version | Languages | Translations | Info offset | Info bytes | File bytes |
|---|---:|---:|---:|---:|---:|---:|
| AoW.mld | 3 | 6 | 1095 | 158483 | 13 | 158496 |
| AoWEd.mld | 3 | 6 | 765 | 71250 | 13 | 71263 |
| AoWSetup.mld | 3 | 6 | 75 | 6246 | 27 | 6273 |
| CampMaps.mld | 3 | 6 | 1166 | 76626 | 24 | 76650 |
| Campaign.mld | 3 | 6 | 394 | 537306 | 27 | 537333 |
| CustMaps.mld | 3 | 6 | 1107 | 217501 | 24 | 217525 |
| Release.mld | 3 | 6 | 917 | 675333 | 24 | 675357 |
| ResStr.mld | 3 | 6 | 1164 | 114518 | 13 | 114531 |

## Packed header

The reader consumes 42 bytes. The table gives inclusive byte positions.
Types u8, u16 and u32 are unsigned integers of the indicated bit width.

| Bytes | Size | Type | Field and shipped value |
|---|---:|---|---|
| 0–2 | 3 | ASCII | Magic `MLD` |
| 3 | 1 | u8 | Version, 0x03 |
| 4 | 1 | u8 | Byte order, 1 little-endian, 0 big-endian |
| 5 | 1 | u8 | Encoding, 1 ANSI, 0 UTF-16 |
| 6 | 1 | u8 | Context mode, 1 in every sample |
| 7 | 1 | u8 | Extra field / comment flag, 0 throughout |
| 8–11 | 4 | bytes | Reserved, observed zero |
| 12–13 | 2 | u16 | Language count, 6 |
| 14–17 | 4 | u32 | Language offset, 42 |
| 18–19 | 2 | u16 | Translation count, see inventory |
| 20–23 | 4 | u32 | Translation offset, 280 |
| 24–25 | 2 | u16 | Locale count, 0 |
| 26–29 | 4 | u32 | Locale offset, 0 |
| 30–31 | 2 | u16 | Info size in bytes, see inventory |
| 32–35 | 4 | u32 | Info offset, see inventory |
| 36–41 | 6 | bytes | Reserved, observed zero |

Version 1 takes the encoding from byte 7, clears the effective extra-field
flag and treats both Info fields as zero. Version 2 uses the current header
positions and introduces ISO codes and a second language string. Version 3
adds sized language and locale records and an extra u16 in both. The older
versions and alternate encodings are reader behavior outside the sample set.

Decode all multibyte integers in file order, including the four header
pairs, lengths and year. For byte 4 equal to zero, swap each such value
on a little-endian host, including each UTF-16 code unit. Leave ANSI bytes
and single-byte fields unchanged. No alignment padding is implicit.

* C is one encoded unit of width W, 1 for ANSI or 2 for UTF-16.
  Named languages in this release use Windows-1252.
* S is a u16 unit count followed by exactly count × W bytes without a
  terminator. An empty S still occupies two bytes. Count UTF-16 units,
  including both units of a surrogate pair.
* C[2] is exactly two units without a length or terminator. Preserve spaces.
* For version 3, save the position before reading the u16 record size.
  The size includes its own two bytes. Bound reads by start + size and
  skip any remaining extension bytes to that end. Versions 1 and 2 have
  no size prefix. This framing applies only to languages and locales.

## Languages

Read language_count records in order. The table gives wire order and
relative positions for version 3 ANSI. Letters A through E denote the
total encoded sizes of the five S fields, including their prefixes.
Let P = 10 + A + B and Q = P + 5. Descriptive slot names below preserve
fields whose application meaning has not been established.

| Relative position | Type | Field | Versions |
|---|---|---|---|
| 0 | u16 | Record size | ≥3 |
| 2 | u16 | LangID | all |
| 4 | C[2] | ISO language | ≥2 |
| 6 | u16 | SubLangID | all |
| 8 | C[2] | ISO country | ≥2 |
| 10 | S | Metadata A | all |
| 10 + A | S | Metadata B | ≥2 |
| P | u16 | Extension value, observed 0 | ≥3 |
| P + 2 | u16 | Code page | all |
| P + 4 | u8 | Options, 2 for native and 0 otherwise | all |
| Q | S | Name C | all |
| Q + C | S | Name D | all |
| Q + C + D | S | Metadata E | all |
| Q + C + D + E | u8 | Charset | all |

For other widths or versions advance sequentially over present fields.
All eight files have the following records. A blank code is two spaces.
A, B and E contain zero units in every sample.

| Start | Bytes | LangID | ISO | SubLangID | Country | Code page | Charset | C/D units |
|---:|---:|---:|---|---:|---|---:|---:|---|
| 42 | 38 | 0 | blank | 0 | blank | 0 or 1252 | 0 | 6/6 |
| 80 | 40 | 9 | en | 1 | US | 1252 | 0 | 7/7 |
| 120 | 39 | 7 | de | 1 | DE | 1252 | 0 | 6/7 |
| 159 | 40 | 12 | fr | 1 | FR | 1252 | 0 | 6/8 |
| 199 | 41 | 16 | it | 1 | IT | 1252 | 0 | 7/8 |
| 240 | 40 | 10 | es | 1 | ES | 1252 | 0 | 7/7 |

The native slot has code page 1252 in AoW, CampMaps, CustMaps and Release,
and zero in the other four. The six records consume exactly [42, 280).

## Translations and lookup

Start at translation_offset and read translation_count consecutive rows.
Each item below is S. There is no row size or field count on disk.

| Order | Field | Condition |
|---:|---|---|
| 1 | native | always, language index 0 |
| 2 | form_context | mode 1 or 3 |
| 3 | component_context | mode 1 or 2 |
| 4 | comment | proposed for nonzero byte 7, unverified |
| 5 | translations | language_count − 1 strings, in slot order |

Mode 0 has neither context, 1 both, 2 component only and 3 form only.
Every shipped row has exactly eight strings, comprising native, both
contexts and five translations. All eight scans end at info_offset.
The inspected key and translation readers proceed directly from contexts
to language slots. They do not establish a comment position for flagged
files. Reject that variant until independently verified.

TIvBinaryDictionary supplies keys and language values to
TIvCustomFileDictionary. Treat the key as native text qualified by the
enabled form and component fields. Keep these fields separate so equal
native text can resolve differently by context. The runtime has ordinary
and context-aware sorting and binary search paths. Build a sorted index
of row positions and use the same comparison for sorting and searching.
Preserve slot order inside rows. The probes did not establish exact
collation or duplicate tie breaking.

## Locales

All eight files have count and offset zero. Do not seek to zero for an
absent section. For a populated section, start at locale_offset and read
locale_count records. The following ordered groups describe the complete
reader consumption pattern. Group labels describe formatting roles.
Individual option meanings and string labels remain partly unresolved
because there is no populated sample. B is a one-byte Boolean.

| Order | Encoding | Contents |
|---:|---|---|
| 1 | u16 in v3 | Inclusive record size |
| 2 | u16, C[2] if v2+, u16, C[2] if v2+ | LangID, ISO language, SubLangID, ISO country |
| 3 | u16 if v3+, u16 | Extension value, code page |
| 4 | B, 6 × S | Locale flag and six descriptive strings |
| 5 | u8, S | Measurement/format option and currency string |
| 6 | 3 × u8 | Currency format, negative format and decimal precision slots |
| 7 | 3 × C | Numeric grouping, decimal and date separators |
| 8 | 2 × S | Short and long date patterns |
| 9 | C, 2 × S | Time separator and AM/PM strings |
| 10 | B, 6 × u8 | Time and calendar formatting options |
| 11 | 12 × S, 12 × S | Long month names, then short month names |
| 12 | 7 × S, 7 × S | Long weekday names, then short weekday names |

Each array stores all strings of one width category before the next.
Finish at the declared record end in v3. No populated locale boundary
or ordering relative to Info can be inferred from these files.

## Info and C11 validation

Info occupies [info_offset, info_offset + info_size). Read S description,
S owner, u16 user_count, then user_count S user names. The timestamp is
u8 day, u8 month, u16 year, u8 hour, u8 minute, u8 second. The minimum
size is 13 bytes. All samples have empty owner, zero users and a description
of 0, 11 or 14 ANSI units. Every Info record ends exactly at EOF.

1. Decode from bounded byte spans with explicit shifts. Check magic, version,
   effective flags and a nonzero language count before deriving row widths.
2. Check each active offset against the 42-byte header and file length.
   Bound each section by the next active offset or EOF. Reject overlap,
   inconsistent presence and backward record ends.
3. Require at least two bytes for each size prefix. Check size against
   remaining bytes before addition and unit count against remaining / W.
   Limit allocations and validate text before conversion.
4. Verify counts, exact section consumption and the inventory boundaries
   above for this release. Distinguish unsupported variants from truncation.
   Use synthetic fixtures for alternate modes, truncated strings, invalid
   lengths and unknown record tails. Keep diagnostics free of dictionary text.

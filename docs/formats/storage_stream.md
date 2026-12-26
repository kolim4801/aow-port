# Storage streams

This note describes the serialization conventions used across Age of Wonders
files, including `.HSM`, `.CSM`, `.HSS`, `.PFS`, `.CAM`, and `.SAV`. Integers
are little-endian unless stated otherwise. Ranges `[a, b)` include `a` and
exclude `b`; offsets are measured in bytes. The formats are schema-dependent:
a property table identifies payload locations, not their types or lengths.

## Architecture overview

The stack has three conceptual layers, although a particular file need not use
all three:

1. Optional CFS compression, handled by `TCompressStream`.
2. Integrity or container framing: `.PFS` uses the double CRC framing of
   `ReadFromFileCRC`; `.HSS` has a header and a single trailing CRC; `.HSM`
   and `.CSM` have a 16-byte map header inside CFS.
3. Recursive tagged-offset objects, handled by `TEStorageStream` and
   `TPropertyTable`.

Apply the layers from the outside inward. In particular, map header offsets
refer to the decompressed stream, not the compressed file.

## CFS compression

| File offset | Size | Meaning |
| --- | ---: | --- |
| 0 | 4 | Magic `CFS\0`, bytes `43 46 53 00` |
| 4 | 1 | Compression level |
| 5 | remainder | Uncompressed bytes if level is zero; otherwise an RFC 1950 zlib stream containing deflate data |

A nonzero level, for example `0x01` through `0x09`, selects zlib; its stream
begins immediately at offset 5. The streaming decompression buffer is 8096
bytes (`0x1FA0`). If the first four bytes do not match the magic, rewind to
offset zero and read the entire input as raw, uncompressed data. A matching
magic with a missing level is truncated, not a raw fallback.

| Extension | Outer representation |
| --- | --- |
| `.HSM`, `.CSM` | CFS, then map header and object stream |
| `.PFS` | Uncompressed double-CRC framing when framed |
| `.HSS` | Uncompressed header and single trailing CRC in the documented example |
| `.SAV` | CFS, then a 16-byte `HSM\0` map header identical to `.HSM`, and object stream |
| `.CAM` | Raw unframed `TEStorageStream` (`01 00 00` + `0x00225000`); any in-progress save map is embedded as CFS in properties 5–6 |

## IEEE 802.3 CRC-32 framing

CRC-32 uses reflected polynomial `0xEDB88320`, initial register `0xFFFFFFFF`,
and final XOR `0xFFFFFFFF`. The standard ASCII check input `123456789`
produces `0xCBF43926`. Stored CRCs are unsigned 32-bit little-endian values.

### Double CRC

For a framed `.PFS` file of length `N`, `N > 8`:

| Range | Meaning |
| --- | --- |
| `[0, 4)` | `leading_crc = CRC32(file[4 .. N))` |
| `[4, N-4)` | `TEStorageStream` payload; object reading begins at offset 4 |
| `[N-4, N)` | `trailing_crc = CRC32(file[4 .. N-4))` |

By the IEEE 802.3 CRC-32 residue property, hashing `[4, N)` including its
trailing CRC makes every valid double-CRC `.PFS` start with the constant
little-endian residue `0x2144DF1C` (bytes `1C DF 44 21`). Verify both CRCs,
especially `trailing_crc` over `[4, N-4)`, because checking only the leading
four-byte residue cannot detect corruption.

The leading CRC therefore hashes the payload followed by the stored trailing
CRC of that payload. Check the length first, then verify the leading CRC over
`[4, N)`, then the trailing CRC over `[4, N-4)`, before parsing the payload.
Short files are not valid double-CRC frames; some files, including the
five-byte empty `General.pfs`, are unframed stubs. Framed examples include
`Unitres.pfs` and `Spells.pfs`.

### Single trailing CRC

The documented `Release.hss` framing starts with a 32-bit `header_size`,
`0x34` (52 bytes). The header and object stream follow, and the final four
bytes store `CRC32(file[0 .. N-4))`. Validate the file length and header bounds,
then the CRC, before interpreting the header or object stream.

### Map header

After CFS decompression, `.HSM`, `.CSM`, and `.SAV` start with a 16-byte header
(`header_size = 0x10`), with magic `HSM\0` at offset 4, reserved zero at offset
8, and map class ID `0x00020011` or `0x00220100` at offset 12. At
`header_size` (offset 16) is the 3-byte storage-stream root wrapper `01 00 00`;
the root `TPropertyTable` starts at offset `header_size + 3` (`0x13`). Check
that the complete header and wrapper are present before accessing them; these
offsets are relative to the decompressed stream.

## Recursive property tables

A table indexes properties by integer ID. Its entries give offsets relative to
the position immediately after the complete table, called `data_base`.

| Order | Size | Meaning |
| --- | ---: | --- |
| 1 | 1 | `hdr`: low seven bits are `compact_count`; high bit is `has_wide` |
| 2 | 4 if `has_wide` | `wide_count`, unsigned; the original reader loops on its low 16 bits |
| 3 | `2 * compact_count` | Compact entries: unsigned 8-bit `prop_id`, unsigned 8-bit `rel_offset` |
| 4 | `8 * wide_count` | Wide entries: signed 32-bit `prop_id`, signed 32-bit `rel_offset` |
| 5 | variable | Property data, starting at `data_base` |

Each property begins at `data_base + rel_offset`. On writing, an entry is
compact when `0 <= prop_id <= 127` and `0 <= rel_offset <= 255`; an ID above
127 or offset above 255 requires a wide entry. Negative IDs and offsets are
not valid writer inputs. The wide count is physically 32 bits even though
the original reader uses only its low 16 bits; portable writers should keep
it within that range. A defensive reader can reject larger counts rather than
interpreting an ambiguous table.

Nested objects and child lists use a stack of settings: `BackupSettings` and
`RestoreSettings` save and restore `(base_offset, table_start, cursor, max_id)`
when entering and leaving a nested context. Offsets in each nested table use
that table's own `data_base`.

Writers elide properties with zero, default, empty, or false values according
to the method's rules. Readers supply the appropriate zero, default, empty, or
false value for an absent ID and ignore unrecognized IDs. This supports schema
evolution, but it does not let a generic reader infer unknown payload types.

## Storage method encodings

The following table describes payloads at the address selected by the property
ID, except for the sequential envelope explicitly noted below. `Ex` scalar
variants omit their caller-specified default; ordinary scalar variants omit
zero.

| Method | Payload and omission |
| --- | --- |
| `rwByte`, `rwByteEx` | 1-byte unsigned integer; omit zero or supplied default |
| `rwShortint`, `rwShortintEx` | 1-byte signed two's-complement integer; omit zero or supplied default |
| `rwWord`, `rwWordEx` | 2-byte unsigned integer; omit zero or supplied default |
| `rwInteger`, `rwIntegerEx` | 4-byte signed integer; omit zero or supplied default |
| `rwBool` | No payload bytes; table presence means true, absence false |
| `rwString` | Length tag and raw bytes; omit empty string |
| `rwStrings` | 32-bit byte length and CRLF-delimited text bytes |
| `rwStringsEx` | Same text encoding followed by one signed 32-bit auxiliary value per line |
| `rwData` | Caller-sized raw bytes |
| `rwStreamProc`, `OpenPropertyStream` | Custom block accessed through callback or directly positioned stream |
| `rwEObject` | Nested property table and payload, without a class ID |
| `rwCreateEObject` | 32-bit class ID, followed by nested object if nonzero |
| `rwChildren` | Container property table indexing polymorphic children |
| `rwEObjectStream` | Sequential 32-bit size and optional nested object, outside parent table indexing |

### Scalars and booleans

The four scalar families have the widths, signedness, and omission rules in
the table. Signed values use two's complement. An absent ordinary scalar reads
as zero; an absent `Ex` scalar reads as its supplied default.

`rwBool` emits no data for true: it records the current write cursor as the
property offset. False has no entry. Consequently multiple entries can share
an offset, including an offset at the end of the data region; an offset alone
does not imply a nonempty payload.

### Strings and lists

For a nonempty `rwString`, the first byte is `len_tag`. If it is less than
`0xFF`, it is the byte length. If it is `0xFF`, the next four bytes give the
unsigned length. Exactly that many raw Windows-1252/ANSI bytes follow, with no
NUL terminator. An empty string is omitted.

`rwStrings` stores a 32-bit byte length followed by that many raw ANSI bytes
of CRLF-delimited `TStringList.Text`. `rwStringsEx` uses the same prefix and
text, immediately followed by `line_count` signed 32-bit auxiliary
object/integer values, one per line. Determine the line count according to the
list text semantics, and bounds-check both the text and the auxiliary array.

### Raw data and custom streams

`rwData` transfers exactly `N` raw bytes, with `N` supplied by the caller's
schema; the table supplies no length. `rwStreamProc` invokes a callback on a
stream positioned at the property address. `OpenPropertyStream` provides a
stream positioned there for direct custom binary access. The custom format is
responsible for its own extent and validation.

### Objects and children

`rwEObject` stores a statically typed embedded object directly as a nested
property table and its payload; there is no class ID prefix.

`rwCreateEObject` starts with a 32-bit class ID. Zero represents a null
pointer; a nonzero ID is immediately followed by the nested property table and
payload for that class. A decoder needs a class registry or schema to interpret
its fields safely.

`rwChildren` starts with a container property table. Its property IDs identify
child indices or slots, and each entry points to a `rwCreateEObject` payload:
`[class_id:4][child table][child payload]` for a non-null child. Container
flag bit `0x08` distinguishes indexed from sequential attachment; preserve
the container's attachment semantics when reconstructing children.

`rwEObjectStream` is sequential and is not indexed by a parent property
table. At position `pos`, read a 32-bit `byte_size`. Zero means empty;
otherwise the nested table and payload start at `pos + 4`. On exit the reader
seeks to `pos + 4 + byte_size`, regardless of how much of the envelope the
nested reader consumed. Validate that end position before entering it.

## Worked structural diagram

This synthetic example has two compact entries, one byte property and one true
boolean. It illustrates the wire layout, not a game schema.

```text
Offset  Bytes       Meaning
0       02          hdr: two compact entries, no wide entries
1       01 00       property 1, relative offset 0
3       02 01       property 2, relative offset 1
5       2A          data_base: property 1 is an unsigned byte, value 42
6       (no bytes)  property 2 is true; its offset equals the end
```

Property 2's presence encodes true without occupying a byte. A decoder must
allow equal offsets and an end-of-region offset for zero-byte properties.

## C11 decoder algorithm

The following implementation-independent pseudocode describes a bounded C11
decoder. Use `uint8_t`, `uint32_t`, `int32_t`, and `size_t`; decode integers
from individual bytes rather than casting unaligned pointers. Carry a bounded
slice `[begin, end)` and a recursion-depth counter in every reader context.

```text
open_file(bytes, kind):
    if CFS magic matches:
        require at least 5 bytes
        if level == 0: inner = bytes after prefix
        else: inflate zlib bytes after prefix with bounded output
    else: inner = entire input
    if kind is double_crc:
        require inner.length > 8
        require read_le32(inner, 0) == crc32(inner[4 .. end))
        require read_le32(inner, end - 4) == crc32(inner[4 .. end - 4))
        payload = inner[4 .. end - 4)
    else if kind is single_crc:
        require enough bytes for size field and CRC
        require read_le32(inner, end - 4) == crc32(inner[0 .. end - 4))
        require header_size is within inner excluding CRC
        payload = bounded region specified by header and format
    else if kind is map:
        require inner.length >= 19
        require header_size == 16
        require magic == HSM\0, reserved == 0, and map class ID is 0x00020011 or 0x00220100
        require inner[header_size .. header_size + 3) == 01 00 00
        payload = inner[header_size + 3 .. end)
    else if kind is cam:
        require inner.length >= 7
        require inner[0 .. 3) == 01 00 00
        require read_le32(inner, 3) == 0x00225000
        payload = inner[7 .. end)
    else: payload = inner
    decode_root(payload, depth = 0)

read_table(slice, depth):
    require depth <= configured_limit
    read hdr and optional wide count with checked reads
    reject wide count above 65535
    check entry counts and table byte size using checked arithmetic
    read entries; reject negative IDs or offsets and duplicate IDs
    data_base = position after all entries
    for each entry:
        require offset <= slice.end - data_base
        address = data_base + offset
    return entries, data_base

decode_known_property(entry, schema, enclosing_slice, depth):
    select the schema's method and a bounded property region
    check every fixed-size read and every length before consuming bytes
    permit equal offsets and offsets at end for zero-byte values
    for nested objects, enforce depth limit and use a new table context
    for size-prefixed envelopes, check size <= remaining bytes,
        decode within that slice, then seek to its checked end
    skip unknown IDs without interpreting their payload
```

All addition and multiplication must be checked before computing an end or
allocating memory; impose explicit limits on decompressed size, counts, string
lengths, and recursion. A property table does not itself specify payload ends.
Where the schema and writer ordering establish that property data is ordered,
validate that offsets are nondecreasing in that order and use the next distinct
offset as a bound. Do not assume table entry order alone proves payload order,
or reject shared offsets for boolean properties. Otherwise use the enclosing
object's known bounds and method-specific lengths; reject an object when a
safe extent cannot be established. Check nested and custom readers stay inside
their assigned regions. Reject malformed or truncated input rather than
silently wrapping an offset or reading outside a slice.

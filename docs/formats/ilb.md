# ILB image libraries

This note records observations for interoperability with the GOG 1.36.0053
installation. Integers and 16-bit pixel words are little-endian. The notes
below distinguish corpus observations from verified format behavior. They
are not yet a complete specification of every runtime operation.

## Container

The file begins with `04 49 4c 42 00`, followed by three padding bytes. A
little-endian IEEE-754 binary32 version is at offset 8 and a 32-bit header
section offset is at 12. Version 4 has two additional 32-bit values: the
pixel-data section offset at 16 and end offset at 20. The nominal header
sizes are 16 bytes before version 4 and 24 bytes in version 4. In version 4,
metadata occupies the region from the header section offset to the pixel-data
section offset; separately stored pixels begin at that latter offset.

`TCustomImageLibrary.LoadFromStream` supports versions 1.5, 2.0, 3.0 and
4.0. Version 1.5 omits `TPaletteManager`; later versions read it. The GOG
1.36.0053 corpus contains 535 version 4.0 files and three version 3.0 files,
and no version 1.5 or 2.0 files.

## Palettes and slots

For versions later than 1.5 the metadata begins with a 32-bit palette count.
Each palette has a 32-bit pixel-format identifier followed by 256 four-byte
entries. The examined 213 palettes use identifier `0x88801b18`; their entries
are RGBX, with the last byte zero in all 54,528 entries.

For versions 3 and 4, read a 32-bit slot index until `0xffffffff`. Each
nonterminal slot has an image record followed by a 32-bit alias index;
`0xffffffff` denotes no alias. Image class zero denotes an absent image.
For versions 1.5 and 2.0, each indexed slot instead contains a sequence of
sub-images terminated by class ID zero; slot indices likewise end at
`0xffffffff`.
Class `0x100` is a composite node: it contains image records recursively,
terminated by a zero class identifier. The scanner counted 75 absent-image
slots; identifying every such slot as a valid alias requires validating its
target separately.

## Image record

All fields below are serialized consecutively, without implicit alignment.
After the 32-bit class identifier, ordinary image records contain:

| Field | Encoding |
| --- | --- |
| Record version | u8 |
| Name | u32 byte count followed by that many ANSI bytes |
| Width, height | two u32 values |
| Horizontal and vertical shift | two 32-bit values |
| Additional field | u32; meaning not established |
| Load mode | u8; `TLoadMode` value |
| Data size | u32 |
| Relative pixel-data offset | u32, record version 2 or later |
| Original width, original height | two u32 values, record version 1 or later |
| Default show information | eight bytes, record version 3 or later |

For record version 0, original dimensions are reported to default to width
plus horizontal shift and height plus vertical shift respectively. Their
signed arithmetic and older records require further verification.

For a version 4 container and record version at least 2, a relative offset
other than `0xffffffff` locates pixel data at the container pixel-data offset
plus that relative offset. Otherwise data is inline after the class-specific
header. Offsets and sizes must be checked against the actual file and section
bounds before use.

The eight-byte show-information block has show mode in byte 0 and blend
selector in byte 1; bytes 2–3 have not been
established, and bytes 4–7 contain the 32-bit blend parameter. The setter
copies all eight bytes only if the requested show mode is supported. The
extended show path tests the supplied mode and parameter but selects the blend
operation using the image's stored selector.

Verified Delphi RTTI enum values:

| Type | Values |
| --- | --- |
| `TLoadMode` | 0 `lmLoadAlways`, 1 `lmLoadOnDemand`, 2 `lmLoadFreeOnDemand` |
| `TShowMode` | 0 `smOpaque`, 1 `smTransparent`, 2 `smBlended` |
| `TBlendMode` | 0 `bmUser`, 1 `bmAlpha`, 2 `bmBrighten`, 3 `bmIntensity`, 4 `bmShadow`, 5 `bmLinearAlpha` |
| `TSequenceMode` | 0 `smNone`, 1 `smUp`, 2 `smUpDown`, 3 `smRandom`, 4 `smFrameTable`, 5 `smRndFrameTable` |
| `TSetTextMode` | bit 0 `stmCenter` |

## Image classes and observed counts

Counts include composite nodes. Zero means no instance was encountered, not
that the class is unsupported.

| Class | Name | Count |
| --- | --- | ---: |
| `0x01` | TPicture08 | 0 |
| `0x02` | TRLESprite08 | 13,804 |
| `0x10` | TPicture16 | 1,437 |
| `0x11` | TRLESprite16 | 4,081 |
| `0x12` | TTransparentRLESprite16 | 299 |
| `0x13` | TBitMask | 0 |
| `0x14` | TShadow | 0 |
| `0x15` | TTransparentPicture16 | 0 |
| `0x16` | TSprite16 | 4,056 |
| `0x100` | TImageNode | 510 |

The ordinary 16-bit image classes start their class-specific header with a
u32 pixel-format identifier. Pictures then have width × height 16-bit pixels.
Class `0x16` adds five u32 fields: cropped width, height, x and y offsets, and
color key; its pixel data contains cropped width × cropped height 16-bit
pixels. Classes `0x11` and `0x12` add the same five fields and a sixth u32;
the runtime reads that sixth value and discards it.

The 8-bit classes start with an own-palette u8. If nonzero, a complete
1,028-byte palette follows; otherwise a u32 palette index follows. Class
`0x01` then has width × height bytes of pixels. Class `0x02` adds six u32
fields in the same order as the RLE16 fields; unlike RLE16, the runtime stores
the sixth field in the image object. Its meaning is not yet
established. Mask and shadow headers contain four u32 values: mask width,
height, x offset and y offset.

## RLE scanlines

RLE08 uses one-byte symbols; RLE16 and transparent RLE16 use little-endian
16-bit symbols. Each scanline starts with a little-endian u32 byte length
that includes the length itself. Decode symbols until this line end. A symbol
other than the low 8 or 16 bits of the key emits one literal pixel. A key
symbol is followed by a run length in the same symbol width and emits that
many transparent pixels for RLE08, or half that many for RLE16. RLE16 run
lengths must therefore be even. Runs must be nonzero and fit the remaining
cropped width. Each line must decode to exactly the cropped width. After each
16-bit scanline, advance to the next four-byte boundary relative to the
start of the payload; 8-bit scanlines have no such alignment. Decode exactly
the cropped height, and require the final position to equal the data size.

The supplied scanner accepted all 13,804 RLE08, 4,081 RLE16 and 299
transparent RLE16 records in the 538-file installation with exact final
positions and no reported failures. It checks structure and consumption; it
does not compare rendered pixels with the original runtime or establish
behavior for every possible valid encoding.

## Pixel formats and rendering observations

The 32-bit pixel format ID (`PFID`) encodes total bits per pixel in bits
0–7. Bits 8–9, 10–11, 12–13 and 14–15 give the slot index (0–3, least to
most significant) of channels 0 (alpha or unused), 1 (blue), 2 (green) and
3 (red), respectively. Bits 16–19, 20–23, 24–27 and 28–31 give the
corresponding channel widths. Construct masks by accumulating widths in slot
order 0–3 from bit 0 upward.

| PFID | Layout |
| --- | --- |
| `0x56509310` | RGB565: B, G, R, A slots, widths 5/6/5/0; R `0xf800`, G `0x07e0`, B `0x001f` |
| `0x55509310` | RGB555: R `0x7c00`, G `0x03e0`, B `0x001f` |
| `0x88809318` | 24-bit BGR: B at bit 0, G at bit 8, R at bit 16 |
| `0x88801b18` | Palette RGBX: R at bit 0, G at bit 8, B at bit 16, unused byte 3 is zero |
| `0x00000008` | 8-bit indexed |

`TTransparentRLESprite16` and `TTransparentPicture16` default to show mode
1 (`smTransparent`). Fast 50% transparency computes
`((src & 0xf7df) + (dst & 0xf7df)) >> 1` for RGB565 and
`((src & 0x7bdf) + (dst & 0x7bdf)) >> 1` for RGB555. Paired pixels use
`0xf7def7df` and `0x7bde7bdf`, respectively, with a carry-preserving right
shift.

For `TBlendTable5Bit`, source and destination channels are in 0–31 and `p`
is a floating-point factor. `bmAlpha` computes `round(src * p + dst * (1 - p))`;
`bmBrighten` takes the maximum of `dst` and that result; `bmShadow` computes
`clamp(round(dst * (1 - ((31 - src) / 31) * p)), 0, dst)`; `bmIntensity`
adds a weighted `src` boost clamped to 31.

`TBitMask` rows use little-endian u32 words with byte stride
`((mask_width + 31) >> 5) << 2` and total size `row_stride * mask_height`.
Bit 31 is the leftmost pixel in each word. `TShadow` offsets drawing by
`(x_shift + mask_x_offset, y_shift + mask_y_offset)` and dispatches RGB565
or RGB555 darkening by PFID. RGB565 uses
`((dst >> 1) & 0x7bef) + ((dst & 0xe79c) >> 2)`. Neither class appears in
the shipped corpus; use synthetic fixtures for decoder tests.

## Fonts

`TImageLibraryFont` case modes 0, 1 and 2 apply normal, uppercase and
lowercase conversion before measurement and rendering. `stmCenter` shifts
the initial X left by `GetTextWidth(text) >> 1`. Each ANSI byte indexes a
library slot using safe alias lookup. A present glyph draws and advances X by
`glyph.Width + char_spacing`; an absent or out-of-range glyph advances by
`5 + char_spacing`. `GetTextHeight` returns the maximum `glyph.Height` among
present glyphs in the string.

## Decoder validation

Use checked size arithmetic and explicit little-endian reads; never cast
unaligned input directly to C structures. Validate version and class before
reading dependent fields, bound names and palette counts by remaining bytes,
check section ordering and every relative offset, and limit slot indices,
node depth and total work. Reject out-of-range palette indices, invalid alias
targets and alias cycles. Check cropped rectangles and all allocation
multiplications before allocation. For RLE enforce line boundaries, run sizes,
width, height, padding and exact final payload consumption. Exercise each
class and edge condition with tiny synthetic fixtures, including malformed and
truncated input; the shipped corpus alone does not establish support for
unobserved classes or older versions.

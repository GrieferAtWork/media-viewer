# `dec_psd.c` — Photoshop documents

`src/app/decoder/dec_psd.c`, `src/app/decoder/dec_psd_blend.c`, `src/app/decoder/dec_psd_blend.h`,
`src/app/decoder/dec_psd_extra.c`, `src/app/decoder/dec_psd_extra.h`,
`src/app/decoder/dec_psd_path.c`, `src/app/decoder/dec_psd_path.h`

`8BPS`, the header, the colour-mode data, the image resources, the layer and mask
section, and the flattened composite. Version 1 is `.psd`, version 2 `.psb`: the
large format carries its section lengths and channel data lengths as 8-byte big
endian values. libopenpsd (`src/external/libopenpsd`) parses the document and
decodes a record's channel planes on request; the decoder feeds it through
`psd_stream_create_custom`, so the file is read from the probe's handle in 4096-byte
blocks and never held whole.

| part | contents |
|---|---|
| header | `"8BPS"`, version 1 or 2, 6 reserved bytes, channels (1..56), height, width, depth (1, 8, 16, 32), colour mode |
| colour mode data | a 4-byte length followed by that many bytes |
| image resources | a 4-byte length followed by that many bytes |
| layer & mask section | a length (4 bytes for `.psd`, 8 for `.psb`), the layer info length, the records, then the planes of every record, then a 4-byte global layer mask length |
| record | top, left, bottom, right (4 signed bytes each), channel count, one per channel: id (0 red, 1 green, 2 blue, -1 transparency) and data length, blend signature `"8BIM"`, blend key, opacity byte, clipping byte, flag byte, filler byte, extra data length and its bytes |
| channel data | per channel a 2-byte compression code (0 raw, 1 RLE) followed by the plane |
| composite | a 2-byte compression code, then one plane per channel to the end of the file |

The flag byte's bit `0x02` marks a layer the file hides. Extra data
starts with the layer mask length and the blending range length; after them come
the legacy Pascal name (padded to a multiple of 4) and the tagged blocks
`8BIM` + key + length + data, padded to an even length.

| extra block | contents |
|---|---|
| mask header | top, left, bottom, right (4 signed 4-byte values), default value (1 byte), flags (1 byte: bit 0 the rectangle is layer-relative, bit 1 disabled, bit 2 inverted), then the mask density and feather when the flags say the parameters are present |
| blending ranges | pairs of four signed 2-byte values: source low, source high, destination low, destination high; pair 0 is the composite's grey channel and is ignored, pair 1 maps the record's first channel, pair 2 the second, and so on |
| `luni` | the UTF-16 layer name |
| `lsct` | the group markers |
| `vmsk` / `vsms` | version (4 bytes), flags (4 bytes: bit 0 invert, bit 2 disable) and the path records |
| `SoCo` | version (4 bytes) and an action descriptor holding `R`, `G`, `B` (or `C`, `M`, `Y`, `K`) doubles |

`psd_extra_read` (`dec_psd_extra.c`) walks a record's extra data with a bounds
check per block and fills a `PsdMask`, a `PsdBlendIf`, a `PsdFill` and a
`PsdVectorMask`; a record that cannot be walked yields none of them.
`psd_path_mask` (`dec_psd_path.c`) rasterizes a vector mask: the path records are
scanned for subpaths, knots and the fill rule, then every row is swept at its
centre against the knot crossings, using even-odd or non-zero winding as the
record says, and the initial fill of the path. Coordinates are 8.24 fixed point
relative to the record's bounds.

Records run bottom-up: the first record is the bottom layer. The decoder's layer
list is the display order - top layer first. A record counts as a layer of the
picture when it carries channel data or a solid-colour fill; group markers,
adjustment layers and other records without planes are left out of the reported
list entirely.

`lsct` markers of type 1 or 2 open a group and type 3 closes it: read top-down,
a group's name record comes first, its layers next, its closing divider last. A
reported layer's name is its group path joined with `/` (`Group/Hidden`); a layer
inside a group is hidden by the file when itself hidden **or** any group around it
is, and its opacity is its own times the opacity of every group around it. Groups
themselves never appear in the layer list and cannot be toggled.

## Compositing

The canvas starts empty and every painted layer is put over it bottom-up, clipped
to the document. With `a` the canvas alpha, `b` the layer alpha times its opacity
divided by 255, and `F` the blend of the two channel values:

```
out = (a - a*b) * canvas + (b - a*b) * layer + a*b * F(canvas, layer)
alpha = a + b - a*b
```

Before the blend, the layer's own alpha passes through, in order: the opacity
(byte 41 of the record, scaled by the groups around it), the raster mask, the
vector mask, and - for a record marked as clipped - the coverage the base layer
below it left at that pixel. Coverage is the highest alpha any layer painted at a
pixel so far, so a clipped layer only shows where its base is. Each step is
rounded.

A record with no planes but a `SoCo` block paints its solid colour over its bounds.
Blending ranges move each of the record's first three channels from its source
range to its destination range before the blend.

Each result is clamped to 0..255 and rounded. A document with no layers at all is
shown as its flattened composite plane. The alpha state of the picture is decided
by scanning it once.

Blend modes come from the record's fourcc; an unknown key composites as normal.

| fourcc | mode | `F(canvas, layer)` |
|---|---|---|
| `norm` | normal | layer |
| `diss` | dissolve | layer where the fixed pattern keeps the pixel, canvas otherwise |
| `mul ` | multiply | `c * l` |
| `scrn` | screen | `1 - (1-c)(1-l)` |
| `over` | overlay | `l < 0.5` → `2cl`, else `1 - 2(1-c)(1-l)` |
| `sLit` | soft light | `l <= 0.5` → `c - (1-2l)c(1-c)`, else `c + (2l-1)d` with `d = c <= 0.25 ? ((16c-12)c+4)c : sqrt(c)` |
| `hLit` | hard light | `c < 0.5` → `2cl`, else `1 - 2(1-c)(1-l)` |
| `diff` / `difn` | difference | `|c - l|` |
| `div ` | color dodge | `l >= 1` → 1, else `c / (1-l)` |
| `idiv` | color burn | `l <= 0` → c, else `1 - (1-c)/l` |
| `lbrn` | linear burn | `c + l - 1` |
| `lddg` | linear dodge | `c + l` |
| `lLit` | linear light | `c + 2l - 1` |
| `vLit` | vivid light | `l <= 0.5` → `c - (1-2l)(1-c)`, else `c + (2l-1)c` |
| `pLit` | pin light | `l > 0.5` → `max(c, 2l-1)`, else `min(c, 2l)` |
| `hMix` | hard mix | `l > 1-c` → 1, else 0 |
| `smud` | subtract | `c - l` |
| `colr` | color | hue and saturation of the layer, brightness of the canvas |
| `hue ` | hue | hue of the layer, saturation and brightness of the canvas |
| `sat ` | saturation | saturation of the layer, hue and brightness of the canvas |
| `lum ` | luminosity | brightness of the layer, hue and saturation of the canvas |

The hue, saturation, colour and luminosity modes work in hue/saturation/brightness.
Dissolve's pattern is a hash of the pixel position: the pixel keeps the layer when
the hash's low byte is below the layer's alpha.

## Entry points

`open` parses the document, reads its dimensions and collects the pixel layers -
name, blend mode, file visibility, opacity, clipping, masks, blending ranges and
solid fill - and reports `frames = 1`, `loops = 1` and `can_seek` from the handle.
`load` hands a preview to the thumbnail sink before any layer is decoded: the
flattened composite plane when the document carries one, otherwise the embedded
thumbnail image resource (1036 raw RGB, 1033 raw BGR, or a JFIF block); a document
with neither offers no thumbnail, which is not an error. `first` composites the
picture
with the visibility in `FrameInfo.layers` (layers the request does not mention keep
the visibility the file gives them) and reports back one entry per pixel layer in
display order, top layer first: the group path as its name, the visibility it was
painted with, and the visibility the file gives it. There is no `next` or `seek`.
`close` frees the document, the stream, the layer names, the blending ranges and
the handle.

Samples reach 8 bits through libopenpsd: 16-bit samples are scaled by
`(v * 255 + 32767) / 65535`, 32-bit samples are big-endian floats clamped to
0..1, 1-bit planes are read MSB-first out of each row's packed bytes. Indexed
records use the 768-byte colour table from the colour mode data, CMYK records
convert as `255 - min(255, c + k)`, Lab records convert through D50, and
multichannel records take their first three planes as red, green and blue.

Cancellation is checked before every 4096-byte block the library reads: a stopped
read returns `LOAD_CANCELLED` and sets no error text.

## Not handled

- The mask density and feather parameters of a mask header are read and
  discarded: a mask edge is hard. The section's global layer mask is not applied.
- Gradient fills (`GdFl`), pattern fills (`PtFl`), adjustment records and layer
  effects (`cdef`/`efct`) are not painted: a record that carries none of a solid
  fill, planes, a mask or a path is left out of the layer list.
- The composite blending range (pair 0) has no effect; only the ranges of the
  record's own channels are applied.
- Duotone files are treated as grayscale; the duotone specification itself is not
  parsed.
- Image resources other than the thumbnail (ICC profile, EXIF, clipping paths,
  xMP) are never read.

## Failures

`openpsd could not open the byte source`, `openpsd could not read the document: <libopenpsd message>`,
`openpsd read a psd document of WxH`,
`openpsd could not read the layer list: <libopenpsd message>`,
`out of memory for the N psd layers`, `openpsd could not read the bounds of psd layer N`,
`openpsd could not decode psd layer N: <libopenpsd message>`,
`openpsd could not decode the psd composite: <libopenpsd message>`,
`out of memory for psd layer N`, `out of memory for the psd composite`,
`out of memory for the WxH psd picture`, `out of memory for the first psd frame`,
and the out-of-memory message for the decoder context.

## Fixtures (`src/app/tests/fixtures_psd.c`)

`fixture_write_psd_spec(name, spec)` builds a document from a `PsdSpec`: one
`PsdLayerSpec` per record, top first, written as records bottom-up. A layer with
`seed` 0 is a solid `r,g,b`;
otherwise its pixels are `fixture_expected_pixel(seed, x, y)`. A transparency
plane is written only when `alpha < 255`, a mask plane (`-2`) only when the record
carries a mask. `group` writes a record with no channels and an `lsct` open-folder
marker, `group_close` the matching type-3 marker; a group's layers are the records
listed between them. `preview_seed` writes the flattened composite, `thumb_seed` an
embedded raw RGB thumbnail resource. `mode` picks the colour mode and `depth` the
bit depth (1, 8, 16 or 32). `fixture_psd_layer_pixel(spec, i, x, y)` is one layer's
own pixel (transparent outside its bounds), `fixture_psd_groups(spec, i, &opacity,
&hidden)` the groups a record sits in, and `fixture_psd_pixel(spec, x, y, painted)`
the normal-blend composite of the layers painted bottom-up with their opacity,
raster mask, vector mask, blending ranges and clipping coverage - `painted` is
indexed by the reported pixel layers and overrides the file's visibility when
given.

| name | shape | used by |
|---|---|---|
| `psd_flat.psd` | 8x8, one full-canvas seeded layer, no preview | T38.2, T38.11 |
| `psd_preview.psd` | 16x12, one layer, a preview plane from seed 4242 | T38.10 |
| `psd_stack.psd` | 20x15, `Top`, `Right`, a group holding hidden `Hidden`, `Bottom` | T38.3, T38.4, T38.5, T38.14 |
| `psd_groups.psd` | 24x18, group `Wrap` with `Gift`, hidden group `Off` with `Inside`, `Base` | T38.15, T38.16 |
| `psd_alpha.psd` | 12x10, an alpha-128 layer over a solid base | T38.2, phase 35 |
| `psd_dissolve.psd` | 16x16, a 128-opacity dissolve layer over a solid canvas | T38.7 |
| `psd_psb.psb` | 40x30 version 2, two named layers, preview | T38.1, T38.9 |
| `psd_nolayer.psd` | 6x6, empty layer section, composite only | T38.12 |
| `blend_<fourcc>.psd` | 8x8, a solid `(60,180,140)` layer over a solid `(200,120,80)` canvas | T38.6 |
| `psd_clip.psd` | 10x10, a clipped layer over a half-width base and an orphan clip | T41.6; T38.8 writes its own record at -3,6..14,13 to the same name |
| `psd_big.psd` | 200x200, one layer | T38.13 |
| `psd_mask.psd` | 18x10, a half mask, an inverted mask, a disabled mask over a green base | T41.1–T41.4, T41.17 |
| `psd_vmask.psd` | 10x10, two layers cut by rectangular paths | T41.5 |
| `psd_blendif.psd` | 10x8, a red channel remapped from 0..125 to 200..250 | T41.7 |
| `psd_gopacity.psd` | 10x8, a 128-opacity group holding a black layer over white | T41.8 |
| `psd_fill.psd` | 12x10, a plane-less solid-colour record over a solid base | T41.9 |
| `psd_gray.psd`, `psd_bitmap.psd` | 6x6 grayscale and 8x6 1-bit | T41.12 |
| `psd_indexed.psd`, `psd_cmyk.psd`, `psd_lab.psd`, `psd_multi.psd` | 6x6 in each mode | T41.13 |
| `psd_depth16.psd`, `psd_depth32.psd` | 6x6 RGB at 16 and 32 bits | T41.10, T41.11 |
| `psd_thumb.psd` | 10x8, no layers, an embedded thumbnail | T41.15 |
| `psd_psb_mask.psb` | 40x30 version 2 with a masked layer | T41.14 |
| `sample.psd`, `preview.psd` | `fixture_write_psd`: one layer over the whole canvas | T4.10, T5.9 |

## Tests

T38.1–T38.16 (extension and header routing of `.psd` and `.psb`, a flat document,
the layer list order and names, caller visibility, the file's own visibility, every
blend mode, dissolve, clipping, `.psb`, the composite as the thumbnail, a missing
composite, a layer-less document, cancellation, the band's layer button, group
names, a hidden group's layers) and T41.1–T41.18 (raster masks and their default,
inversion and disable flags, vector masks, clipping to a base layer, blending
ranges, group opacity, solid-colour records, 16- and 32-bit samples, bitmap and
grayscale, indexed, CMYK, Lab and multichannel, a masked `.psb` layer, the embedded
thumbnail as the preview, the composite beating it, the band toggling a masked
layer, and the group markers of `psd_groups.psd` sitting where the format puts them).
Full catalogue: `doc/selftest.md`.

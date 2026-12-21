# `dec_psd.c` — Photoshop documents

`src/app/decoder/dec_psd.c`, `src/app/decoder/dec_psd_blend.c`, `src/app/decoder/dec_psd_blend.h`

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
`8BIM` + key + length + data, padded to an even length. `luni` holds the UTF-16
name, `lsct` the group markers.

Records run bottom-up: the first record is the bottom layer. The decoder's layer
list is the display order - top layer first. A record counts as a layer of the
picture when it carries channel data; group markers, adjustment layers and other
records without planes are left out of the reported list entirely.

`lsct` markers of type 1 or 2 open a group, type 3 closes it. A reported layer's
name is its group path joined with `/` (`Group/Hidden`); a layer inside a group is
hidden by the file when itself hidden **or** any group around it is. Groups
themselves never appear in the layer list and cannot be toggled.

## Compositing

The canvas starts empty and every painted layer is put over it bottom-up, clipped
to the document. With `a` the canvas alpha, `b` the layer alpha times its opacity
divided by 255, and `F` the blend of the two channel values:

```
out = (a - a*b) * canvas + (b - a*b) * layer + a*b * F(canvas, layer)
alpha = a + b - a*b
```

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
name, blend mode, file visibility - and reports `frames = 1`, `loops = 1` and
`can_seek` from the handle. `load` renders the flattened composite plane and hands
it to the thumbnail sink before any layer is decoded; a document with no composite
section offers no thumbnail, which is not an error. `first` composites the picture
with the visibility in `FrameInfo.layers` (layers the request does not mention keep
the visibility the file gives them) and reports back one entry per pixel layer in
display order, top layer first: the group path as its name, the visibility it was
painted with, and the visibility the file gives it. There is no `next` or `seek`.
`close` frees the document, the stream, the layer names and the handle.

Cancellation is checked before every 4096-byte block the library reads: a stopped
read returns `LOAD_CANCELLED` and sets no error text.

## Not handled

- Layer masks (the mask field of a record and the section's global mask) and
  vector masks (`vmsk`/`vmns`) are parsed as lengths and skipped; a masked layer
  paints in full.
- The clipping byte of a record: a layer clipped to a base layer still covers the
  whole canvas area it spans.
- Blending ranges ("blend if"), layer effects (`cdef`/`efct`) and fill or
  adjustment records (solid colour, gradient, pattern) - records without channel
  data are dropped from the layer list and contribute nothing.
- Groups carry no opacity of their own; only their visibility propagates.
- 32-bit depth documents fail (`openpsd could not decode ...`); 16-bit samples
  are read as their high byte. Multichannel files report an unsupported colour
  mode. RGB, grayscale, indexed, CMYK and Lab at 1, 8 or 16 bits composite.
- Image resources (ICC profile, EXIF, embedded thumbnails) are never read; the
  thumbnail comes only from the flattened composite plane.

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
plane is written only when `alpha < 255`. `group` writes a record with no channels
and an `lsct` open-folder marker, `group_close` the matching type-3 marker; a
group's layers are the records listed between them. `preview_seed` writes the
flattened composite. `fixture_psd_layer_pixel(spec, i, x, y)` is one layer's own
pixel (transparent outside its bounds) and `fixture_psd_pixel(spec, x, y, painted)`
the normal-blend composite of the layers painted bottom-up - `painted` is indexed
by the reported pixel layers and overrides the file's visibility when given.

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
| `psd_clip.psd` | 10x10, a layer at -3,6..14,13 over a solid canvas | T38.8 |
| `psd_big.psd` | 200x200, one layer | T38.13 |
| `sample.psd`, `preview.psd` | `fixture_write_psd`: one layer over the whole canvas | T4.10, T5.9 |

## Tests

T38.1–T38.16 (extension and header routing of `.psd` and `.psb`, a flat document,
the layer list order and names, caller visibility, the file's own visibility, every
blend mode, dissolve, clipping, `.psb`, the composite as the thumbnail, a missing
composite, a layer-less document, cancellation, the band's layer button, group
names, a hidden group's layers). Full catalogue: `doc/selftest.md`.

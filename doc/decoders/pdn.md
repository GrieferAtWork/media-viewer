# `dec_pdn.c` — Paint.NET

`src/app/decoder/dec_pdn.c`, `src/app/decoder/dec_pdn_graph.c`, `src/app/decoder/dec_pdn_graph.h`

The ascii magic `PDN3`, three little-endian bytes with the length of the UTF-8 XML
header, that header, `00 01`, the .NET BinaryFormatter object graph
(`dec_pdn_graph.c`, MS-NRBF), and after its `MessageEnd` one deferred block per
layer surface, to the end of the file.

| part | contents |
|---|---|
| header | `"PDN3"`, `xml_len` (3 bytes little-endian), `xml_len` bytes of UTF-8 XML, `00 01` |
| XML header | `<pdnImage width= height= layers= savedWithVersion=>`; `<thumb png="base64">` is the embedded preview |
| object graph | records up to `MessageEnd` (11): the document, its `LayerList`, one `BitmapLayer` per layer |
| deferred block | 1 format byte (0 gzip, 1 raw), 1 big-endian chunk size, then per chunk a big-endian index, a big-endian compressed size and the data |

## The object graph

The first record is the header: root id, header id (`-1`), major and minor
version; only version 1.0 is read. Object ids are arbitrary integers, negative
ones included.

Every record becomes a `PdnObject`: id, class name, member names, member
`BinaryType` bytes, and one value per member. A primitive member holds its value
in `num`; a reference member holds the id of the object it points at in `ref`;
array records hold the ids of their entries in `items` (`-1` for a null). Member
values of type `Primitive` are the raw value, every other type is a full record.
Additional type info follows the member types in order: one primitive-type byte
for `Primitive` and `PrimitiveArray`, a length-prefixed string for
`SystemClass` and `Class` (plus a library id for `Class` in record type 5).
Strings are length-prefixed in 7-bit groups, high bit set while more groups
follow. Reading stops at `MessageEnd`; an unknown record type is an error.

The document is the root object of the header record. Layers come from its
`layers` member, a `LayerList` whose `ArrayList+_size` counts the entries of
`ArrayList+_items`; padded slots of the item array are skipped. Each layer takes
`Layer+width`/`Layer+height`, and from `Layer+properties`: `name` (the layer's own
name, empty when the file gives none), `visible`, `opacity`
(clamped to 0..255) and `blendMode.value__`. `properties.blendOp` — a class name
such as `PaintDotNet.UserBlendOps+MultiplyBlendOp` — is used when no numeric
blend mode is present. `surface` gives `stride`, and `scan0`'s `length64` the
surface size; a layer with no `length64` uses `stride * height`.

## Surfaces and compositing

Surfaces are BGRA rows, `stride` bytes each; `stride` must be at least `width * 4`.
Chunks are read in the order they appear and land at `index * chunkSize`, so they
may arrive out of order; the last chunk holds `min(chunkSize, length - offset)`. A
chunk size of 0 means the whole surface is one chunk. A chunk of a gzip block may
be longer than the chunk size, so the scratch buffer grows to it; the inflated
size must equal the bytes the chunk covers.

The canvas starts empty and each painted layer with a non-zero opacity is blended
bottom-up, clipped to the document. With `a` the canvas alpha, `b` the layer alpha
times its opacity and `F` the blend of the two channel values:

```
out = (a - a*b) * canvas + (b - a*b) * layer + a*b * F(canvas, layer)
alpha = a + b - a*b
```

Blend modes, in the order `LayerBlendMode` numbers them: Normal (the layer
value), Multiply, Additive, ColorBurn, ColorDodge, Reflect, Glow, Overlay,
Difference, Negation, Lighten, Darken, Screen, XOR (bitwise on 8-bit channels).
Each result is clamped to 0..255 and rounded. The alpha state of the composited
picture is decided by scanning it once.

`open` reads the header and the graph, reports `frames = 1`, `loops = 1` and
`can_seek` from the handle. `load` hands the header preview to the thumbnail sink
and decodes every surface. Frame 0 is composited by `first`: the visibility the
caller put in `FrameInfo.layers` decides which layers are painted (entries past the
last layer are dropped, layers the request does not mention keep the visibility the
file gives them); the layer records themselves are never written to. `first` then
reports back the layers it composited - name, the visibility it painted with, and the
visibility the file gives - in file order. Frame 0 is kept in the context and handed
over with `loader_hand_over_frame`;
`close` closes the handle, frees the XML, the surfaces and the frame. Cancellation
is checked before the header, before every record and before every chunk.

Failures: `the media stream is closed`, `the pdn header is shorter than 7 bytes`,
`the pdn magic "PDN3" is missing`, `the pdn header declares an XML block of 0
bytes`, `the pdn XML header ends inside its N bytes`, `out of memory for the pdn
header of N bytes`, `the pdn header has no object graph after its XML block`,
`the pdn object graph starts with XX YY; 00 01 is expected`, `the pdn object graph
ends at byte N`, `the pdn object graph has a string length beyond 28 bits`,
`the pdn object graph names primitive type N, which the protocol does not use`,
`the pdn object graph ends inside a member value`, `the pdn object graph ends
inside an array`, `the pdn class 'X' declares N members`, `the pdn object graph
uses class N before defining it`, `the pdn array N declares a negative rank`,
`the pdn array N declares N entries`, `the pdn object graph has an unknown record
type N`, `the pdn object graph holds no document`, `the pdn document is WxH`,
`the pdn document has no layer list`, `the pdn document has no layer`,
`the pdn layer N has no surface`, `the pdn layer N is WxH`, `the pdn layer N has a
stride of S; B bytes per row are needed`, `the pdn layer N holds L bytes, less than
its R rows of S`, `the pdn layer data ends before its header`, `the pdn layer data
uses format N; gzip (0) and raw (1) are read`, `the pdn layer data ends inside a
chunk header`, `the pdn layer data has chunk N, past its L bytes`, `the pdn chunk
N ends before its B bytes`, `the pdn chunk N inflates to B bytes, not its C`,
`the pdn chunk is not a valid gzip stream`, `zlib could not start the inflation of
a pdn chunk`, and the out-of-memory messages for the context, the layers, a
surface, a chunk, the image and the first frame. A preview that is absent or that
libpng cannot read is not an error: no thumbnail is offered.

## Fixtures (`src/app/tests/fixtures_pdn.c`)

`write_pdn(spec)` builds the header, a graph of `PaintDotNet.Document`,
`PaintDotNet.LayerList`, one `BitmapLayer` per layer (properties, blend mode or
blend-op class, surface, `MemoryBlock`) and the deferred blocks. Object-valued
members are written as member references and the records they point at follow the
record that names them, the way Paint.NET's own writer does. Every layer's
surface bytes come from `fixture_expected_pixel(seed, x, y)`, so a layer with
`alpha = -1` carries the seed's own alpha. `fixture_pdn_pixel(spec, x, y)` is the
composited colour: the same blend formula, applied bottom-up to the visible
layers. `chunk`, `format` (0 gzip, 1 raw), `reverse` (descending indices),
`stride_extra`, `w`/`h` of a layer and `cut` shape the file; the bad_* flags write
a header, record, index, stride or length that refuses itself.

| name | shape | used by |
|---|---|---|
| `pdn_one.pdn` | 10x8, one layer seed 500, 32-byte chunks, a 4x4 preview | T34.2–T34.4, T34.6 |
| `pdn_two.pdn` | 12x9, seeds 501/502, the top layer multiplies | T34.2, T34.7, T34.20 |
| `pdn_blend.pdn` | 8x6, fourteen layers, one per blend mode (seeds 510..523) | T34.8 |
| `pdn_blendname.pdn` | 8x6, the second layer's blend op comes from its class name | T34.9 |
| `pdn_alpha.pdn` | 8x6, one layer with alpha 128 | T34.16 |
| `pdn_invisible.pdn` | 8x6, the top layer invisible | T34.11 |
| `pdn_opacity.pdn` | 8x6, the top layer at opacity 100 | T34.10 |
| `pdn_raw.pdn` | 8x6, raw 8-byte chunks | T34.14 |
| `pdn_order.pdn` | 8x6, chunks with descending indices | T34.15 |
| `pdn_stride.pdn` | 8x6, rows padded to 40 bytes | T34.13 |
| `pdn_clip.pdn` | 10x8, a 6x4 layer and a 12x10 one | T34.12 |
| `pdn_whole.pdn` | 10x8, the surface sent as one chunk | T34.17 |
| `pdn_names.pdn` | 8x6, three layers named `Bottom`, (none), `Top` (seeds 600..602) | T35.1, T35.3, T35.6–T35.10, T35.12–T35.14 |
| `pdn_no_thumb.pdn`, `pdn_bad_thumb.pdn` | no preview, and one whose base64 is three bytes | T34.5 |
| `pdn_bad_magic.pdn`, `pdn_bad_xml.pdn`, `pdn_bad_format.pdn`, `pdn_bad_index.pdn`, `pdn_bad_stride.pdn`, `pdn_bad_length.pdn`, `pdn_bad_record.pdn`, `pdn_cut.pdn` | documents that refuse themselves | T34.18 |
| `pdn_odd.bin`, `pdn_as_txt.txt` | a document under an unknown or text name | T34.2 |
| `not_pdn.pdn` | text named `.pdn` | T34.2, T34.18 |
| `png_as_pdn.pdn` | the bytes of `pdn_thumb.png` under a `.pdn` name | T34.2 |
| `pdn_thumb.png` | the 4x4 seed-500 picture the preview of `pdn_one.pdn` holds | T34.4 |

## Tests

T34.1–T34.20 (name routing, the `PDN3` magic and its preload, geometry, the
header preview as a thumbnail, a missing or unreadable preview, a single surface,
bottom-up compositing, all fourteen blend modes, a blend op named by its class,
opacity, invisible layers, clipping, padded stride rows, raw chunks, out-of-order
chunks, a surface in one chunk, documents that refuse themselves, cancellation,
on-screen still media). Layer names, visibility and recompositing: T35.1, T35.3,
T35.7, T35.10–T35.12, T35.14. Full catalogue: `doc/selftest.md`.

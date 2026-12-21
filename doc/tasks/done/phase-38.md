## Phase 38 — Dedicated PSD/PSB decoder (libopenpsd)

**Goal:** A `.psd` or `.psb` file shows the composited picture, and the user turns its
layers on and off exactly like they do for a PDN file: the layer button and the layer menu
list them, a click recomposes the picture.

**Extra requirements**

- The pixels come from libopenpsd (`src\external\libopenpsd`, built by
  `src\external\libopenpsd\build.bat`, headers in `src\external\libopenpsd\include\openpsd`).
- PSD/PSB have their own decoder: the existing route that sends `FMT_PSD` to the stb
  handler is removed, so stb handles no PSD file at all (including its PSD-only flattened
  preview path).
- `.psb` (large-format) files are recognised and decoded as PSD.
- Layers are toggleable the way the PDN handler does it: the visibility the caller passes
  travels in `FrameInfo`, the picture is composited with it, and the handler reports back
  one entry per layer in file order with the visibility it painted and the one the file
  gives.
- The file is read through `psd_stream_create_custom()`: the decoder feeds the library from
  its own stream, so the whole input file never has to stay resident in memory.
- The decoder supplies a thumbnail: the embedded flattened preview plane is handed over
  before the composited picture is ready, and a file with no preview plane simply has no
  thumbnail.
- The decoder has no dependency on stb: no stb header, entry point or library is used by
  it.

**Tests**

- `T38.1 psd and psb route to openpsd` — the `.psb` extension and a version-2 header both
  probe as PSD, both route to the `openpsd psd` handler, and PSD no longer shares a handler
  with TGA or PPM.
- `T38.2 a one-layer psd decodes` — `psd_flat.psd` decodes at its file size to the seeded
  pixels its single layer carries, and reports that layer as painted.
- `T38.3 layers are listed top first` — `psd_stack.psd` reports four entries named
  `Top`, `Right`, `Hidden`, `Bottom` in display order, the group marker absent,
  each entry's painted visibility equal to the visibility the file stores.
- `T38.4 the caller's visibility drives the composite` — every pixel of a picture requested
  with layer 1 off matches the composite of the layers below it, and the report says layer 1
  was left unpainted while the file marks it visible.
- `T38.5 a layer hidden in the file is not painted` — with no request, the picture matches
  the composite of exactly the layers the file marks visible.
- `T38.6 every blend mode composites` — for each of the twenty-one fourccs (`norm`, `diss`,
  `mul `, `scrn`, `over`, `sLit`, `hLit`, `diff`, `colr`, `hue `, `sat `, `lum `, `div `,
  `idiv`, `lbrn`, `lddg`, `lLit`, `vLit`, `pLit`, `hMix`, `smud`) every pixel of an 8x8 file
  is the Photoshop result of that mode over the canvas.
- `T38.7 dissolve scatters the layer's pixels` — a half-opaque dissolve layer leaves some
  pixels at the canvas colour and others at the blended one, never an intermediate, and the
  same file produces the same pattern twice.
- `T38.8 a layer outside the canvas is clipped` — a record whose bounds run past the
  document paints only the pixels inside it.
- `T38.9 a large-format psb decodes` — `psd_psb.psb` (version 2, 8-byte lengths) decodes to
  the composite of its two named layers.
- `T38.10 the flattened preview becomes the thumbnail` — `load` hands the sink a picture of
  the document's size holding the flattened composite plane.
- `T38.11 a file with no preview produces no thumbnail` — a document with no composite
  section calls the sink not at all and still loads.
- `T38.12 a file with no layers shows its composite` — an empty layer section decodes to the
  flattened plane and reports no layers.
- `T38.13 a cancelled read stops the decode` — a cancel predicate that trips mid-parse makes
  `open` return `LOAD_CANCELLED` with no context and no error text.
- `T38.14 the band's layer button toggles a psd layer` — the media holds four layers, a
  flip recomposes the picture to the composite without that layer, and the requested
  visibility follows.

**Commit.**

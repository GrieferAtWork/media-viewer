## Phase 34 — Paint.NET files (`.pdn`)

**Goal:** A Paint.NET (PDN) file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extension `.pdn` is accepted.
- The reference decoder in `src/external/reference-implementations/pypdn` is consulted
  during implementation.
- That reference decoder is listed in `about_license.txt` (`src/app/about_licenses.txt`).

**Tests**

- `T34.1 names` — a `.pdn` name, whatever its bytes, is routed to the pdn reader.
- `T34.2 magic` — `PDN3` identifies a document under any name; text named `.pdn` is not one, and a PNG header under `.pdn` stays a PNG.
- `T34.3 geometry` — `open` reports the document's width, height, one frame, no loop.
- `T34.4 preview` — the header's `<thumb png="...">` arrives at the thumbnail sink as a 4x4 image.
- `T34.5 no preview` — a header without one, or with unreadable base64, offers nothing and reports no error.
- `T34.6 single layer` — one layer's surface becomes the picture, pixel for pixel.
- `T34.7 order` — two layers composite bottom-up.
- `T34.8 blend ops` — all fourteen blend modes composite to their expected values.
- `T34.9 blend class` — a layer whose blend op comes only from its class name blends like that op.
- `T34.10 opacity` — opacity 100 scales the layer's contribution.
- `T34.11 invisible` — an invisible layer paints nothing.
- `T34.12 clipping` — a layer smaller than the document leaves the rest empty, a larger one is cut off.
- `T34.13 stride` — rows padded past the pixel width are read.
- `T34.14 raw chunks` — an uncompressed deferred block decodes.
- `T34.15 chunk order` — chunks written with descending indices land at their offsets.
- `T34.16 alpha` — a layer with alpha 128 premultiplies onto the canvas.
- `T34.17 one chunk` — a declared chunk size of 0 covers the whole surface.
- `T34.18 refusals` — bad magic, bad XML length, bad chunk format, bad chunk index, bad stride, short length, unknown record, cut file: each reports a pdn error and leaves no image or context behind.
- `T34.19 cancellation` — a cancel predicate stops the read with `LOAD_CANCELLED`.
- `T34.20 on screen` — a pdn document renders as still media: no play/pause control, pixels on screen.

**Commit.**

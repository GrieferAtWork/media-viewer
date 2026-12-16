## Phase 28 — JPEG XR files (`.jxr`, `.hdp`, `.wdp`)

**Goal:** A JPEG XR file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.jxr`, `.hdp` and `.wdp` are accepted.
- Decoding uses the provided library in `src\external\libjxr`.
- The use of that library is listed in `src\app\about_licenses.txt`.

**Tests**

- `T28.1` — `.jxr`, `.JXR`, `.hdp` and `.wdp` map to the JPEG XR format, `.jxr2` does
  not; the handler is a still-image one with `open`/`first`/`close` and no `next`,
  `seek`, `load`, `text` or `raster`, and the format is named `jxr`.
- `T28.2` — every fixture is identified by its header: `II` with `BC` at offset 2,
  and the rule text names the JPEG XR header.
- `T28.3` — `open` reports the fixture's width and height, one frame, one loop and a
  seekable handle.
- `T28.4` — the 40x30 picture decodes to the seeded pixels, pixel by pixel.
- `T28.5` — the planar-alpha picture carries alpha and every pixel matches the seed.
- `T28.6` — a gray picture has no alpha and puts the same value in all three channels.
- `T28.7` — 16-bit samples reach the raster as `sample / 257`.
- `T28.8` — a container with a header and no tile data fails to open with a JPEG XR
  message and leaves no context behind.
- `T28.9` — tile data cut short fails to open with a JPEG XR message.
- `T28.10` — bytes that are no container are identified by the extension only, and
  opening them reports a JPEG XR error.
- `T28.11` — a JPEG XR header beats a `.txt` extension: the picture is an image and
  decodes.
- `T28.12` — the same picture under `.wdp` and `.hdp` opens and decodes.
- `T28.13` — an already-cancelled and a mid-file-cancelled decode return
  `LOAD_CANCELLED`, leave no context and no live pixel buffers.
- `T28.14` — the first frame is held forever (`FRAME_DELAY_FOREVER`), can be replayed,
  and the handler has no `next` or `seek`; closing frees the pixel buffer.
- `T28.15` — a JPEG XR picture on screen is image media, not animated, reports its
  natural size, and shows no Play/Pause control.
- `T28.16` — a 16-bit gray picture decodes and fills every channel.
- `T28.17` — a picture with 16-bit samples and planar alpha carries alpha and every
  pixel matches.
- `T28.18` — YUV 4:2:2 and YUV 4:2:0 tile data decode to their RGB colour.
- `T28.19` — CMYK tile data decodes to that colour in RGB.

**Commit.**

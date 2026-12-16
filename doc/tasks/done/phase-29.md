## Phase 29 — AVIF files (`.avif`, `.avifs`)

**Goal:** An AVIF file is recognised and shown as an image instead of producing a
"no decoder" message.

**Extra requirements**

- The extensions `.avif` and `.avifs` are accepted.
- Decoding uses the provided library in `src\external\libavif`.
- The use of that library, and of `libdav1d` which it uses, is listed in
  `src\app\about_licenses.txt`.
- All AVIF features are supported: animation, alpha, and any file codec inside the
  container decoded to BGRA.

**Tests**

- `T29.1` — `.avif is routed to the libavif reader`: `.avif`, `.AVIFS` and `.avifs`
  pick the `libavif` handler, whose name is `avif`, kind is image and which has
  `next` and `seek`.
- `T29.2` — `the container header identifies the picture`: `avif_rgb.avif` is
  identified by its header, `avif_avis_head.avif` (a header with the `avis` brand and
  nothing behind it) is identified as AVIF too.
- `T29.3` — `open reports the geometry of every fixture`: every fixture reports the
  size, frame count and loop count its container declares, and is seekable.
- `T29.4` — `an AVIF picture decodes to its pixels`: every pixel of `avif_rgb.avif`
  is the fixture's colour within `AVIF_TOLERANCE`, alpha 255.
- `T29.5` — `the second stream becomes the alpha channel`: `avif_alpha.avif` reports
  alpha and its per-block alpha values are read back.
- `T29.6` — `a monochrome picture fills every channel`: R, G and B of `avif_gray.avif`
  are equal and match the fixture.
- `T29.7` — `a 4:4:4 picture decodes to RGB`: `avif_444.avif` decodes to its seeded
  block colours.
- `T29.8` — `a 10-bit picture decodes to 8-bit samples`: `avif_10bit.avif`'s samples
  are scaled down to the fixture's values and are not zero.
- `T29.9` — `an animation walks its frames and reports delays`: `avif_anim.avif`
  reports 4 frames, loops forever, holds each frame 500 ms, and `next` returns
  `LOAD_END` after the last one.
- `T29.10` — `a frame of a sequence is addressed by index`: `seek` returns frame 3 and
  frame 0, and an index outside the sequence is a `LOAD_ERROR` naming AVIF.
- `T29.11` — `a container with no picture is reported`: `avif_head_only.avif` fails
  with a message that names AVIF.
- `T29.12` — `an AV1 payload cut short is reported`: `avif_cut.avif` fails with a
  message that names AVIF.
- `T29.13` — `bytes that are no container say so`: `not_avif.avif` is identified by its
  extension only, and decoding it fails with a message naming AVIF.
- `T29.14` — `a container header beats a text extension`: `avif_as_txt.txt` probes as
  AVIF, not text, and decodes.
- `T29.15` — `the .avifs name is read`: `avif_as_avifs.avifs` decodes to its pixels.
- `T29.16` — `cancellation stops the decode`: a cancel predicate that trips during the
  container read returns `LOAD_CANCELLED` after exactly the allowed reads, and the
  same during `first`.
- `T29.17` — `a still is held forever and has no next frame`: frame 0 of `avif_rgb.avif`
  is handed over, replayed identically, has delay `FRAME_DELAY_FOREVER` and `next`
  returns `LOAD_END`.
- `T29.18` — integration: `avif_alpha.avif` on screen is kind image, format avif, with
  a natural size of 24x16 and no play state.
- `T29.19` — integration: `avif_anim.avif` on screen is animated, loops forever, reports
  4 frames, a 500 ms frame delay and a visible Play/Pause control.

**Commit.**

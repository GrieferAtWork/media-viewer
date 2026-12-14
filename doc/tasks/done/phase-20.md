## Phase 20 — Camera raw through LibRaw (`dec_raw.c/h`)

**Goal:** A camera raw file — any format LibRaw identifies, i.e. `FMT_RAW` — is decoded
into pixels by a LibRaw handler instead of showing a "no decoder" message.

**Extra requirements**

- New decoder `src/app/decoder/dec_raw.c` / `dec_raw.h`.
- The decoder links to the `FMT_RAW` format: the `libraw` loader row routes `FMT_RAW`
  to it.
- The pixels come from `libraw` (`src\external\libraw\lib\libraw.lib`, already built by
  `src\external\libraw\build.bat`; the row's "raw" header probe already uses LibRaw's
  `identify()`).
- LibRaw is listed in `src/app/about_licenses.txt` (dual licence LGPL 2.1 / CDDL 1.0,
  notices in `src\external\libraw\src\LICENSE.LGPL` and `LICENSE.CDDL`).

**Tests**

- `T20.1` — the `libraw` row has `open`/`load`/`first`/`close` and no `next`/`seek`;
  `.dng` and `.nef` map to `FMT_RAW`, and probing `raw_bands.dng` gives format raw,
  kind image.
- `T20.2` — `open` of `raw_bands.dng` (64x48) and `raw_plain.dng` (32x24) reports that
  size, `frames` 1, `loops` 1 and `can_seek` false; `first` produces pixels of the same
  size, no alpha, index 0 and a 0 ms delay.
- `T20.3` — in `raw_bands.dng` every pixel of a twelve-row band equals the band's
  reference colour, the four bands are distinct and brighter in raw-value order, so the
  raw plane really reached the image.
- `T20.4` — `load` of `raw_bands.dng` calls the thumbnail sink once with the 16x12
  preview, whose pixels are `fixture_expected_pixel(301, x, y)`.
- `T20.5` — `load` of `raw_plain.dng` (no IFD1) returns `LOAD_OK` and calls the sink
  zero times.
- `T20.6` — cancellation returns `LOAD_CANCELLED` from `open` before the file is read,
  from `open` while it is being read (flag set after 2 blocks), from `first` (the
  predicate answers LibRaw's progress callback) and from `load`; the cancelled `first`
  leaves no pixels, and a fresh context decodes normally afterwards.
- `T20.7` — `raw_short.dng` (half the declared strip present) opens, `first` returns
  `LOAD_ERROR` with a non-empty message and produces no pixels.
- `T20.8` — non-streaming: after `first(last_call=false)` exactly the caller's pixel
  buffer is live, `close` leaves that count unchanged, and `image_fini` returns it.
- `T20.9` — in the window `raw_bands.dng` displays, is kind image, is not animated, has
  a 64x48 natural size and shows no Play/Pause control.

**Commit.**

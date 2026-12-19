# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | Covers |
|---|---|---|
| 0 | T0.1 – T0.9 | harness |
| 0 | T0.10 – T0.32 | util, command-line parsing, name comparison |
| 1 | T1.1 – T1.21 | config, window geometry |
| 2 | T2.1 – T2.26 | window shell, dropped files |
| 3 | T3.1 – T3.13 | format detection |
| 4 | T4.1 – T4.30 | still-image decoders, decode lifecycle |
| 4.5 | T4.16 – T4.28 | loader interface |
| 5 | T5.1 – T5.20 | async loading, loader threads |
| 6 | T6.1 – T6.45 | zoom/pan, resampling |
| 7 | T7.1 – T7.97 | control bar, input dispatch, menu, zoom rules, glyphs/labels |
| 8 | T8.1 – T8.79 | animation decoding, streaming, on-screen playback |
| 9 | T9.1 – T9.9 | SVG |
| 10 | T10.1 – T10.21 | view-order loading, Explorer integration, seed files |
| 11 | T11.1 – T11.39 | text pane, split unit, panes, backdrops |
| 12 | T12.1 – T12.30 | change watch, clipboard reference, trash, reload |
| 13 | T13.1 – T13.26, T13.30 – T13.37 | FFmpeg video, position store |
| 14 | T14.1 – T14.13 | rename popup, pair rename, Explorer stub |
| 15 | T15.1 – T15.67 | settings window, widgets, scrolling |
| 16 | T16.1 – T16.45 | preload cache: the slots around the cursor, the thread cap, cached decodes staying silent |
| 17 | T17.1 – T17.25 | cursors, animated cursors |
| 18 | T18.1 – T18.13 | fallback view order: the folder walk, its sorting modes, the Explorer switch |
| 19 | T19.1 – T19.13 | WebP decoding, canvas compositing, seeking, playback |
| 20 | T20.1 – T20.9 | camera raw decoding through LibRaw |
| 21 | T21.1 – T21.17 | PCX and DCX pages: geometry, palettes, true colour, run-length decoding, page walking, cancellation, on-screen stepping |
| 22 | T22.1 – T22.21 | TIFF pages through libtiff: geometry, gray/bilevel/palette/alpha pages, PackBits, LZW, JBIG, LZMA, Zstd and LERC, tiles, page walking, BigTIFF and big-endian files, the libraw sub-decoder, cancellation, on-screen stepping |
| 23 | T23.1 – T23.13 | JBIG pictures through libjbig: routing, geometry, bi-level and multi-plane pixels, padded plane widths, progressive layers, stripes, cancellation, truncated and non-JBIG files, on-screen still media |
| 24 | T24.1–T24.16 | Lerc blobs through liblerc: routing, geometry, interleaved and planar bands, alpha, blob masks, value-range scaling, older codec versions, the Lerc 1.0 blob, truncated and non-Lerc files, cancellation, on-screen still media |
| 25 | T25.1 – T25.16 | JPEG 2000 codestreams through libopenjpeg: routing, container and codestream headers, geometry, RGB/gray/alpha pictures, multi-tile and bare codestreams, a codestream behind other boxes (including a 64-bit box size), truncated and non-JPEG 2000 files, cancellation, on-screen still media |
| 26 | T26.1 – T26.18 | JPEG XL codestreams through libjxl: routing, codestream and container headers, geometry, RGB/gray/alpha pictures, a codestream in a container, truncated and non-JPEG XL files, cancellation, embedded previews, animations and frame seeking, on-screen still and animated media |
| 27 | T27.1 – T27.14 | farbfeld pictures: routing, the `farbfeld` magic, geometry, RGBA and alpha pixels, 16-bit sample scaling, a header without pixel data, a cut last row, a zero-sized header, non-farbfeld files, cancellation, frame handover, on-screen still media |
| 29 | T29.1 – T29.19 | AVIF pictures through libavif: routing and the `.avif`/`.avifs` names, the `ftyp` + `avif`/`avis` brand rule, geometry and loop counts, RGB/alpha-plane/monochrome/4:4:4/10-bit pictures, an image sequence with frame delays and seeking, a container without a picture, a cut AV1 payload, non-AVIF files, a container behind a text extension, cancellation, frame handover, on-screen still and animated media |
| 30 | T30.1 – T30.15 | WBMP pictures: routing and the `.wbmp` name, the septet header rule, geometry, black/white pixels, rows padded to a byte, multi-septet dimensions, a missing or cut bitmap, a bad type byte and an oversized septet count, bytes named `.wbmp` that are none, the `.wbmp` name beating another header, WBMP behind a text extension, cancellation, frame handover, on-screen still media |
| 31 | T31.1 – T31.22 | Sun Raster pictures: routing and the `.ras`/`.sun`/`.sunras`/`.im1`/`.im8`/`.im24`/`.im32` names, the `59 A6 6A 95` magic and a little-endian head, geometry and picture counts, the 1/4/8-bit ramps, rows padded to a 16-bit word, RGB and raw colour maps, red-first and blue-first 24-bit pixels, 32-bit alpha and the opaque fallback, run-length streams at every depth, the `length` field as a hint, concatenated pictures as frames, refused headers, a short header, cut pixel data, types 4/5/65535, cancellation, frame handover, on-screen still and stepped media |
| 32 | T32.1 – T32.22 | SGI pictures: routing and the `.sgi`/`.rgb`/`.rgba`/`.bw`/`.int`/`.inta` names, the `01 DA` magic and a little-endian head, geometry from the header, the plane order and bottom-row-first scanlines, gray and colour planes, the alpha plane, 2-byte samples divided by 257, dimensions 1 and 2, run-length pictures against their plain ones, runs, literal runs and terminators, blocks read at their own offsets, refused headers, a short header, the 64-bit pixel-data size, cut pixel data, bad run-length tables, short scanlines, cancellation, frame handover, on-screen still media |
| 33 | T33.1 – T33.18 | DDS surfaces: routing and the `.dds` name, the `DDS ` + `7C 00 00 00` magic and its 128-byte preload, geometry from the header, mask-driven channels (RGBA, BGRA, RGB24, 5:6:5, 4:4:4:4, 10:10:10:2), luminance and alpha formats, BC1 two-colour blocks and the transparent index, BC2 per-texel nibbles, BC3 alpha endpoints, DX10 headers, mip levels, clipped block rows and columns, refused headers, a short header, cut pixel data, cancellation, frame handover, on-screen still media |

## Waiting for asynchronous work

A test that looks at what a loader produced waits for the loader to come to rest on
its state event (`loader_wait_idle`, `test_render_wait_idle`, `test_split_wait_cached`)
and then harvests the published stages on the UI thread (`render_apply_stages` or
`render_poll`) before asserting: a stage sitting in the loader's ring is not yet on
the pipeline. `settle_unit(win, ms)` (`src/app/tests/test_phase16_helpers.h`) does
both for a navigation.

## Files a test writes

A test never writes into a fixture: files it creates, rewrites or deletes
live in `build\selftest\media\private-<test id>-<thread id>` (`test_private_*` and
`test_write_*`, `src/app/tests/test_core.h`). `test_private_clean()` deletes every
`private-*` directory left by an earlier run before the first test starts. Watch tests keep the watched files
there as well, since a watch covers one directory. A test that saves the config (`config_save()`, or a session end) aims it at
its own directory with `test_config_here("<name>.ini")`, so the `.ini` beside the exe is
untouched. Failure images (`build\selftest\fail-T<id>.png`) are review artifacts and
stay in `build\selftest`.

## Fixture media

Every fixture has a `require_fixture_<name>()` function, declared in
`src/app/tests/fixtures.h` and defined in the family file that writes it
(`seed8.png` -> `require_fixture_seed8_png()`). A test calls it before touching the
file; `InitOnceExecuteOnce` runs the writer exactly once, so tests on different
threads never race on it. Nothing is read from disk to know what a fixture
contains: expected pixels come from the same seed function the writer used. Fixture
files stay read-only; a test that has to modify one copies it into its private
directory first. The fixtures of a format are documented with its decoder
(`doc/decoders/`).

```c
fixture_expected_pixel(seed, x, y, &r, &g, &b, &a)
    r = (x*31 + y*17 + seed)      & 0xFF
    g = (x*7  + y*11 + seed*3)    & 0xFF
    b = (x*13 + y*5  + seed*5)    & 0xFF
    a = 255
```

Values below 16 are pushed up, so no fixture is near-black.
`fixture_alpha_at(seed,x,y) = (x*5 + y*3 + seed*11) & 0xFF` and
`fixture_gray_at(seed,x,y)` is the luminance `(r*299 + g*587 + b*114)/1000` of the
seeded pixel. `fixture_decode_rgba(path, &w, &h)` decodes any fixture back to RGBA
through stb (caller frees) for tests that need the bytes rather than the media
engine.

Files that exist only to feed the type probe: `clip.mp4/mkv/avi/flv` and
`png_named_as_txt.txt` (header-only containers), `extension_only.mov` (4 bytes, no
container magic: the extension alone identifies it), `empty.png` (0 B),
`truncated_bmp.bmp` ("BMx"), `mystery.dat`.


## Known flaky tests

Document any sporadic failure here immediately. Flakiness always comes from
asynchronous work happening at the wrong time: identify the async paths, add debug
prints/sleeps at strategic points until the failure reproduces consistently, then fix
it. Never brute-force a flaky test by looping it; fix it in a separate commit once all
other work is done.

Report format:

```md
### T<id>

\```
  FAIL  T<id>    <the assertion, as the test states it>
\```

<guess on asynchronous step(s) that might still be running when the test looks>
```

When writing one such report, I should NOT overanalyse the issue or get distracted.
Actually figuring out the issue will require a process as stated above, so an overly
verbose analysis wouldn't even be that useful once the process of actually fixing
the issue starts.

---

### T16.22

```
  FAIL  T16.22   the shown item's overlay state changed
```

A cached decode on a loader thread reaches its overlay arm while the test reads the
overlay state of the shown item.

### T2.19

```
  FAIL  T2.19    the view order has no current file after the drop
```

The view-order loader thread writes the current entry while the drop handler is
setting it.

## Solo tests

A test that counts a process-wide resource sees the resources held by the tests
running beside it. Such a test is registered with `SOLO_UNIT_TEST`/`SOLO_INTEGRATION_TEST`:
it is handed out only when no other test is running, and no other test starts while
it runs (`doc/harness.md`).

`test_app()` is a per-thread context (`test_context.c`: `static __declspec(thread)
TestContext g_test_context`, one `Application` per test), so `test_image_live_buffers()`,
`test_failure_count()` and the per-thread last error are each a test's own - counting
them needs no solo registration. Process-wide means the loader worker pool, the
`.ini` beside the exe, the posstore database, the window/GDI state and the debug heap
tracker.

- T8.5 — animation residency across the shared loader pool

## Budget issues

These tests are often seen with the `budget exceeded on all 3 attempts` failure. Report here and move on.

The pump waits in T8.4, T8.5 and T8.79 (`the playback pump did not settle`, and the frame
counts read right after it) expire only inside an attempt that already ran past the
budget: the host is down-clocked, not the code.

- T5.14
- T5.15
- T7.45
- T7.47
- T7.58
- T7.67
- T7.68
- T7.69
- T7.72
- T7.73
- T7.74
- T7.75
- T7.77
- T7.78
- T11.28
- T11.34
- T11.35
- T13.19
- T15.1
- T15.2
- T15.3
- T15.4
- T15.19
- T15.20
- T15.21
- T15.34
- T15.37
- T15.46
- T15.47
- T15.50
- T15.51
- T15.52
- T15.55
- T15.56
- T15.59
- T15.60
- T15.61
- T15.66
- T15.72
- T15.74
- T15.75
- T15.76
- T16.10

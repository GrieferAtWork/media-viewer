# Self-test catalogue

Every test ID, grouped by phase. IDs are never removed; the notes at
the bottom state what each one asserts.

Run the whole suite with `test.bat` (debug binary by default; `test.bat --release`
tests the optimized build).

| Phase | IDs | Covers |
|---|---|---|
| 0 | T0.1 – T0.9 | harness |
| 0 | T0.10 – T0.32 | util, command-line parsing, name comparison |
| 0 | T0.33 – T0.34 | the `pixel_bgra` type: byte order, packing, channel edits |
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
| 10 | T10.1 – T10.16 | view-order loading, Explorer integration, seed files |
| 11 | T11.1 – T11.39 | text pane, split unit, panes, backdrops |
| 12 | T12.1 – T12.30 | change watch, clipboard reference, trash, reload |
| 13 | T13.1 – T13.26, T13.30 – T13.37 | FFmpeg video, position store |
| 14 | T14.1 – T14.13 | rename popup, pair rename, Explorer stub |
| 15 | T15.1 – T15.67 | settings window, widgets, scrolling |
| 16 | T16.1 – T16.46 | preload cache slots, thread cap, cached decodes |
| 17 | T17.1 – T17.25 | cursors, animated cursors |
| 18 | T18.1 – T18.13 | fallback view order, sorting modes |
| 19 | T19.1 – T19.13 | WebP decoding, canvas compositing, seeking, playback |
| 20 | T20.1 – T20.9 | camera raw via LibRaw |
| 21 | T21.1 – T21.17 | PCX/DCX pages, palettes, RLE, page walking, cancellation |
| 22 | T22.1 – T22.21 | TIFF via libtiff: pixel formats, PackBits/LZW/JBIG/LZMA/Zstd/LERC, tiles, page walking, BigTIFF, big-endian, libraw sub-decoder, cancellation |
| 23 | T23.1 – T23.13 | JBIG via libjbig: routing, geometry, bi-level/multi-plane pixels, progressive layers, stripes, cancellation |
| 24 | T24.1 – T24.16 | Lerc via liblerc: routing, geometry, band layouts, alpha, masks, value-range scaling, codec versions, cancellation |
| 25 | T25.1 – T25.16 | JPEG 2000 via libopenjpeg: routing, headers, geometry, RGB/gray/alpha, multi-tile, bare codestreams, cancellation |
| 26 | T26.1 – T26.18 | JPEG XL via libjxl: routing, headers, geometry, RGB/gray/alpha, containers, previews, animations, seeking, cancellation |
| 27 | T27.1 – T27.14 | farbfeld: routing, magic, geometry, RGBA pixels, 16-bit scaling, cancellation |
| 29 | T29.1 – T29.19 | AVIF via libavif: routing, brand rule, geometry, loop counts, pixel formats, frame sequences, seeking, cancellation |
| 30 | T30.1 – T30.15 | WBMP: routing, header rule, geometry, black/white pixels, padded rows, cancellation |
| 31 | T31.1 – T31.22 | Sun Raster: routing, magic, geometry, bit depths, colour maps, RLE, concatenated frames, cancellation |
| 32 | T32.1 – T32.22 | SGI: routing, magic, geometry, plane order, alpha, RLE, cancellation |
| 33 | T33.1 – T33.18 | DDS: routing, magic, geometry, mask-driven channels, luminance/alpha formats, BC1/BC2/BC3, DX10 headers, mip levels, cancellation |
| 34 | T34.1 – T34.20 | Paint.NET: routing, magic, geometry, the header preview, layer surfaces, blend modes, opacity, invisible layers, chunk order, cancellation |
| 35 | T35.1 – T35.15 | Layer visibility: names, defaults and the file's own visibility reported by a decoder, requested compositing, meaningless requests, decoders without layers, the "Layers" menu entry, its sub-menu, toggling, reload, navigation, the recompose re-using the open context on a loader worker, worker release for a resting layered still, a preloaded layered file decoded once, a back-and-forth step that recomposes nothing |
| 36 | T36.1 – T36.11 | The layer list on the band: the button only with layered media and its glyph, its far-end placement and the gap around it for every band position and alignment, the list carrying the sub-menu's entries, its box facing the window centre, a release over an entry flipping that layer and recomposing, a release on the button keeping the list open, a press elsewhere closing it without swallowing the click, the highlight following the pointer, the entries following the media on screen, a narrow band dropping the button, a list that cannot fit staying closed |
| 37 | T37.1 – T37.10 | Layers in JPEG XL: every codestream frame a named layer in file order, all layers painted reproducing the picture the file displays, a layer left out, a crop and an add blend, a request past the last frame, the visibility carried by every frame of a run, the "Layers" menu entry and its entries, a click recomposing a still, a flip holding while frames advance, the band's layer button over a run |
| 38 | T38.1 – T38.16 | PSD/PSB: `.psd` and `.psb` routing by extension and header, a one-layer document, the layer list in display order with group-path names and the file's visibility, a layer left out, a layer hidden in the file, every blend mode, dissolve, a layer clipped to the canvas, a large-format `.psb`, the flattened composite as the thumbnail, a missing composite, a document with no layers, cancellation, the band's layer button, a hidden group hiding its layers |
| 39 | T39.1 – T39.14 | Remembered layer visibility: the `layer_states` round trip, the switch keeping it shut, the mark glyph's coverage, nothing written for an untouched file, a changed selection written when the item leaves the screen, a reopened file composing the remembered visibility with its first picture and no recompose, a selection put back leaving no row, the band button marked when the layers differ, a middle click on it putting every layer back, the menu and the layer list marking the entries that differ, a remembered selection marked on the next opening, `bind-reset-layers` unbound by default and runnable once bound, a picture whose handler reports no layers never opening the database |
| 42 | T42.1 – T42.43 | GPU media rendering: the switch off leaves the CPU picture untouched, the media rect being a child window with its own swap chain, a 1:1 view read back from the device, device-drawn backdrop and transparency, no CPU mirror of an uploaded picture, pan/zoom without a re-upload, the refined downsample drawn from its own texture, one upload per animation frame, the loading overlay staying on the CPU, an exact picture after the switch is turned off mid-session, a texture released by an item destroyed mid-decode, a `d3d11va`-decoded video drawn straight from its decoder surface, a zoomed or panned view that matches the CPU picture, a window resize resizing the pane and its swap chain, a frame decoded in memory reaching the pane, the pane's mouse events reaching the window's input handling, the media a navigation lands on being shown, a pane waiting for a decode that outlived its window, a text media hiding the media pane and bringing it back on the way to an image, every pan step drawn through the pane, an opaque media hiding the backdrop, a pan leaving no pixel buffers or textures behind, one presentation per composite, zoom steps keeping the aspect, a layer toggle redrawing the pane, checker tiles staying anchored to the client origin through pans and drags, an alpha media matching the CPU at every pan step, layer toggles flickering nothing, a streamed video advancing on the pane instead of stopping at its thumbnail, a resumed refinement pass drawing the rect it queued, cells carried by a pan painting the whole rect with no row averaged again, a pan at the same zoom keeping the refined picture |
| 41 | T41.1 – T41.17 | PSD/PSB layer kinds: a raster mask trimming a layer, the mask's default value outside its rectangle, an inverted mask, a disabled mask, a vector mask path, a layer clipped to its base, blending ranges, a group's opacity, a solid-colour record, 16- and 32-bit samples, grayscale and bitmap, indexed, CMYK, Lab and multichannel, a masked `.psb` layer, the embedded thumbnail as the preview, the composite beating the thumbnail, the band's layer button on a masked file |
| 40 | T40.1 – T40.10 | Session restore after a reboot: the session file name carrying the process id, a round trip of geometry + media + order, the split pair, restoring into an empty window, the session end writing the file and registering nothing, nothing written when the switch is off, the settings dialog arming and disarming the restart, a geometry-only config change not saved, a saved config keeping the geometry it read, foreign and truncated files refused |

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
threads never race on it. Writers of different fixtures run side by side, so a writer
keeps its scratch in local storage: a `static` buffer it fills is shared with the
other writers. Nothing is read from disk to know what a fixture
contains: expected pixels come from the same seed function the writer used. Fixture
files stay read-only; a test that has to modify one copies it into its private
directory first. The fixtures of a format are documented with its decoder
(`doc/decoders/`).

```c
fixture_expected_pixel(seed, x, y)   // -> pixel_bgra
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

## Solo tests

`test_app()` is thread-local (`test_context.c`: `static __declspec(thread)
TestContext g_test_context`), so every running test has its own `Application`.
`test_image_live_buffers()`, `test_image_live_bytes()`, `test_failure_count()` and the
thread's last error belong to that app: they are per-test and safe to read while other
tests run in parallel. Such a test is registered normally (`UNIT_TEST`/`INTEGRATION_TEST`).

Solo registration (`SOLO_UNIT_TEST`/`SOLO_INTEGRATION_TEST`) is only for tests that count
a genuinely process-wide resource: the process's GDI object total, the window classes
registered in the process, the number of live objects of a subsystem that no test owns.
Such a test is handed out only when no other test is running, and no other test starts
while it runs (`doc/harness.md`). Every `SOLO_*` registration needs a rationale in this
table; anything else is registered normally.

| Test | Why it needs SOLO |
|---|---|
| T1.16 | `GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS)` counts the GDI objects of the whole process, not just this test's windows: a window created or destroyed by a test running beside it moves the baseline. |
| T7.36 | The same process-wide GDI total is read before and after five glyph-drawing passes; a concurrent test's controls would show up as a leak. |
| T11.31 | `test_textview_instance_count()` is the process-wide `g_pane_count`; "two panes alive" and "none left" are only decidable while no other pane exists. |
| T11.32 | Scintilla's window class is registered with the first pane and unregistered with the last one, process-wide: probing the class proves nothing while another test's pane keeps it alive. |

A process-wide GDI total is read only with no window of the test alive, and after one
window has been built and destroyed. The first window of a run takes objects that stay
for the whole run: the icon handles `LoadImage` hands out with `LR_SHARED` are cached by
the system, and the first window that must be redrawn gets the paint surface the system
builds for it. Both are released with the process.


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

*Flaky tests go here*

### T42.12

```
  FAIL  T42.12   the hardware decoder handed over a frame of format 23 instead of a device surface
  FAIL  T42.12   1 frames of the video were copied back to memory
  FAIL  T42.12   the device drew no frame of the video
```

Unknown reason. Format `23` maps to enum `AV_PIX_FMT_NV12`. The expected `AV_PIX_FMT_D3D11`
would be `171`.

### T35.9

```
  FAIL  T35.9    navigation kept the media object
```

Seen once in a release run of the whole suite (debug and the runs around it pass);
the media object handed to the render after a navigation step is still the one the
previous item owned.

## Budget issues

These tests are often seen with the `budget exceeded on all 3 attempts` failure. Report here and move on.

The pump waits in T8.4, T8.5 and T8.79 (`the playback pump did not settle`, and the frame
counts read right after it) expire only inside an attempt that already ran past the
budget: the host is down-clocked, not the code.

- T5.8
- T5.9
- T5.14
- T5.15
- T7.11
- T7.45
- T7.47
- T11.20
- T11.21
- T11.38
- T12.3
- T37.5
- T13.32
- T13.36
- T14.7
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
- T42.11
- T42.12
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
- T26.15, T26.16, T26.17, T37.1, T37.2, T37.4, T37.5, T37.6

The JPEG XL fixtures are encoded by libjxl, so the test that first writes one of
them spends the encoder's warm-up inside its own attempt.

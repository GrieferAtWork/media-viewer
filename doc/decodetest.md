# Headless decode walkthrough (`src/app/decodetest.c`, `src/app/decodetest.h`)

`--test-decode <file>` decodes one file on the calling thread and prints every
step. No window, no loader thread, no UI: the file goes through the same entry
points a media item uses (`doc/loader.md`), so the output shows what a handler
actually answers for that file. Compiled only when the self-test suite is
compiled in.

## The walk, in order

| step | what is printed |
|---|---|
| media type | `mediatype_probe_file()` result: kind, format, whether the header or the extension decided, plus the probe's detail (`doc/mediatype.md`) |
| handler | `loader_find_format()` result: handler name, kind, and which entry points are non-NULL |
| stream | the probe's handle and head moved into a `ByteSource` (`doc/stream` in `doc/decoders/index.md`) |
| `open` | `LoaderInfo`: width, height, frame count, loops, `can_seek` |
| `load` | one line per embedded preview the sink is handed (the sink releases each one) |
| `first` | pixels of frame 0: size, alpha, index, delay, layers with their visibility and the visibility the file gives them |
| `next` | the same for every following frame, until `LOAD_END`; the total frame count is printed |
| `raster` | a zoom-1.0 raster of the whole picture (`dst_w`/`dst_h` = the geometry `open` reported, `sub_x`/`sub_y` = 0) |
| `text` | the document's byte count |
| `close` | the context is released |

`LoaderOptions.stream_frames` comes from the config's **Stream animations**, so
`first` is called with `last_call` as the app would call it: false when the
handler will be streamed, true otherwise. The cancel predicate is NULL: nothing
abandons a walkthrough.

## Failures

Any step that returns something other than `LOAD_OK` ends the run: the step,
its status and `util_last_error()` are printed, the context is closed, the
stream and the probe are released, and the process exits with `1`. A run that
reaches the end prints `test-decode: ok` and exits with `0`.

Exit codes: `doc/exit-codes.md`.

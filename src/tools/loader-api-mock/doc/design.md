# Loader interface (`src/tools/loader-api-mock/loader_api.h`)

One struct per handler, one opaque context per open file. The decoder never
spawns a thread and never blocks the UI: the consumer drives it, step by step.

Build/run: `src\tools\loader-api-mock\build.bat` (`debug` adds RTC1 + the static
debug CRT and a leak report), then
`tools\loader-api-mock\loader-api-mock.exe`. The binary writes its own fixtures
(`loop.mock`, `forever.mock`, `still.mockstill`, `big.mock`, `vector.mockvector`)
into the current directory and self-checks 45 assertions.

## Lifecycle

| Entry point | What it does | Status it may return |
|---|---|---|
| `open(path, probe, opts, cancel, cookie, &ctx, &info)` | create the stream, read the header only | OK / ERROR / CANCELLED |
| `load(ctx, sink, sink_cookie, cancel, cookie)` | decode frame 0; fire `sink` for an embedded preview as soon as it is found | OK / ERROR / CANCELLED |
| `first(ctx, &img, last_call, &fi, cancel, cookie)` | fill the caller's Image with frame 0, rewind the frame cursor | OK / ERROR / CANCELLED |
| `next(ctx, &img, &fi, cancel, cookie)` | refill that same Image with the following frame | OK / **END** / ERROR / CANCELLED |
| `seek(ctx, index, &img, &fi, cancel, cookie)` | read an arbitrary frame (seek bar, streaming loop) | OK / ERROR / CANCELLED |
| `raster(ctx, &img, &req, cancel, cookie)` | produce one raster for a zoom/region (svg); `ctx` is `const` | OK / ERROR / CANCELLED |
| `close(ctx)` | free everything the context owns | — |

`open` reads nothing but the header; frames are read in row blocks
(`MOCK_ROW_BLOCK = 32` rows in the mock). Peak memory is one frame plus the
retained frame 0 — never the file.

## `LOAD_END` belongs to `next` only

- `next` returns `LOAD_END` when there is **no frame to give**. `inout` is left
  exactly as it was: it still owns the frame delivered by the previous OK call,
  and `info` is not written. Calling `next` again keeps returning END until
  `first` rewinds the frame cursor.
- The last frame is not delivered together with END — it came back from the
  call before.
- An out-of-range index for `seek` is `LOAD_ERROR`, not END. No other entry
  point can return END.

## Header data (`LoaderInfo`)

| Field | Meaning |
|---|---|
| `width`, `height` | natural size, 0 while unknown |
| `frames` | number of frames (1 for a still), 0 while unknown |
| `loops` | passes to play: 0 = forever, 1 = once, N = N then pause. Read from the header (gif's Netscape count, apng's chunk count); a header naming no count reports 1 |
| `seekable` | per file, not per handler: false forces frame caching; a frame loop needs a way back to frame 0 |
| `rasterize_at_zoom` | no cached bitmap exists (svg) |

There is no `has_thumbnail` field: `load` either fires the sink or it does not.
There is no `keep_full_resolution` field: retention is the caller's decision,
based on whether the handler has `raster`.

## Capability = which pointers exist

No capability flags. `next != NULL` *is* "animated"; `raster != NULL` *is*
"rasterized per render"; a thumbnail exists when the sink was called. A handler
is wired when it can open and produce something: `open && close && (first || raster)`.

`preloadable` stays on the handler: it describes the format family (only images
are worth preloading), not one file.

## Ownership of pixels

- `first(..., last_call = true)` — the caller will not ask for another frame from
  this context (it caches frames itself, or the format has no `next`): the
  loader transfers the frame-0 buffer into `out` and keeps nothing.
- `first(..., last_call = false)` — the loader retains frame 0 for looping; `out` is
  refilled in place, reallocated only when the dimensions differ.
- `next(...)` / `seek(...)` — afterwards the caller-provided Image owns exactly
  the new frame. Matching dimensions are refilled in place (`image_reuse`),
  otherwise the buffer is freed and reallocated. A streaming caller therefore
  allocates one buffer for the whole run; a caching caller starts each frame
  from an empty Image.
- `raster(...)` — same rule, one raster per paint.
- The thumbnail sink takes ownership of the buffer it is handed; it either
  adopts it or frees it.

Looping lives entirely in the caller: it counts passes against `LoaderInfo.loops`
and either posts a restart (`first`, which rewinds the cursor) or pauses on the
last frame.

## Cancellation

Every entry point that can take time, `open` included, takes
`bool (*cancel)(void* cookie)`. The predicate is called on the loader thread at
each unit of work — header read, chunk read, row block, frame — and returns true
once the in-flight load must be abandoned. It carries its state in the
cookie; there are no globals. A cancelled call returns `LOAD_CANCELLED` and sets
no error text, so the previous media stays on screen. Navigation posts a new
request and flips the flag of the running job; the loader thread notices it at
the next unit of work.

## Threading

- UI thread: posts requests, paints the staging copy, reads status. The only
  entry point it may call is `raster`, which takes `const LoaderCtx*`: a
  raster-capable handler does all of its parsing in `open` and closes the stream
  there, so a paint reads geometry only - no I/O, no scratch stored in the
  context (the caller's Image is the scratch).
- Loader thread: the only caller of `open`/`load`/`first`/`next`/`seek`/`close`.
- Staging (`g_ui.display`) is a copy made by the UI, so a paint can never read
  memory the loader thread is still writing.

## Errors

Every entry point returns `LoadStatus`, and on `LOAD_ERROR` puts the technical
message in the calling thread's last-error slot (`util_set_error` /
`util_last_error`, thread-local). The consumer copies it into its own error slot
before the loader thread moves on; a cancelled load has none.

## Divergence by media kind

| Kind | `open` | `load` | `first` | `next` | `seek` | `raster` |
|---|---|---|---|---|---|---|
| still image | header | thumbnail | frame 0 | NULL | NULL | NULL |
| animation | header, loop count | thumbnail + frame 0 | frame 0 | one frame at a time | any index | NULL |
| vector (svg) | viewBox only | NULL | NULL | NULL | NULL | per paint |
| video | header/duration | poster frame | frame 0 | next decoded frame | by index/time | NULL |
| text | size/encoding | NULL | NULL | NULL | NULL | NULL |

Text and video are not implemented in the mock; the columns show how the same
seven entry points cover them without extra flags.

## What the demo proves

Each section of `mock_consumer.c` is a self-check for one Phase-5 rule:

| Demo section | Rule exercised |
|---|---|
| streaming animation, `loops = 2` | frame 0 displayable immediately, frames arrive one at a time, one buffer reused across the whole run, END restarts for pass 2 and pauses at the end of pass 2, restart and seek work |
| `loops = 0` | an endless animation never pauses |
| still image | `next == NULL` ⇒ no play/pause, one frame, nothing to seek |
| cancelled mid-decode | the predicate abandons `open` before the header is read, and a decode after 3 work units; staging keeps the previous media, no error text |
| navigated away | two queued loads, only the newest one runs |
| caller-cached frames | `last_call = true` transfers frame 0, the cache holds every frame, the loader retains none |
| rasterized per paint | two paints at different zooms from one context, no cached bitmap |

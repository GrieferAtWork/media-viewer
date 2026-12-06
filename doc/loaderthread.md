# Loader thread (`src/app/loaderthread.c`, `src/app/loaderthread.h`)

A `LoaderThread` object owns one thread, the requests it still has to drain and
the stages it has published. `loader_thread_init(&loader)` prepares an object the
caller supplies and starts its thread; every call below works on that object, so
any number of loaders can run side by side. The media module owns one of them
(`media_loader()`, `doc/media.md`).

The UI thread never decodes and never waits. It **posts** a request and returns;
the loader thread drains the pending queue and hands back a **stage** - an
embedded preview, the finished media, or the reason it failed. The UI thread
harvests stages in its `WM_APP` handler and applies them during its composite
pass.

## Requests

`loader_request(loader, path)` creates a record, links it at the tail of the
pending queue and makes it the **active** request. Every request queued before it
at that moment leaves the queue and is marked cancelled; the decode in flight
stops at its next unit of work because its id is no longer the active one.

A split-screen unit also has a **companion** request:
`loader_request_companion(loader, path)` posts the unit's description at the
**front** of the pending queue without making it active, so the thread picks it up
before the media file. Its id goes to `_companion_request_id`, and
`loader_request_is_active(loader, id)` answers true for the active request *or*
the companion, so the description is not abandoned by a navigation request.
`loader_cancel_pending(loader)` and `loader_clear_companion(loader)` clear it.

| status | meaning |
|---|---|
| `REQUEST_PENDING` | queued, not started |
| `REQUEST_RUNNING` | the decode is in flight |
| `REQUEST_LOADED` | the media's pixels reached the UI thread |
| `REQUEST_FAILED` | an error text was handed over |
| `REQUEST_CANCELLED` | superseded, or abandoned halfway - nothing reached the screen |

The pending queue is a linked list holding only requests the UI thread still
wants, so it never carries abandoned work and `loader_idle(loader)` is a pointer
test. Popping a request and marking the loader busy are one locked step. The
stage hand-over, `_running_request_id` returning to -1 and the request's terminal
status are written in one locked step: a waiter that reads a finished request
never finds the loader still busy, and when `loader_idle(loader)` is true no stage
is waiting behind it.

**A record is reference counted.** Two references exist when a request is posted:
the loader's and the caller's. Popping transfers the loader's reference from the
queue to the decode, and the loader releases it when the request reaches a
terminal state; the caller releases its own with `loader_request_close`. A record
therefore lives exactly as long as somebody can still ask about it - nothing
accumulates.

The record type `LoaderThreadRequest` is defined in `loaderthread.c`: callers only
ever pass the handle back. The `id` it carries is only a tag: stages name the
request they came from by id (`MediaStage.request_id`), and
`loader_request_is_active(loader, id)` compares that tag with the active request.
Nothing looks a record up by id.

| entry point | returns |
|---|---|
| `loader_thread_init(loader)` / `loader_thread_fini(loader)` | prepare the object and its thread (0 and a last-error message if the events or the thread cannot be created) / stop the thread and release what the object holds, never the object |
| `test_loader_thread_id(loader)` | that loader thread's id, 0 while it is down |
| `loader_request(loader, path)` | the request handle, NULL for an empty path |
| `loader_request_close(loader, r)` | release the caller's reference |
| `test_loader_request_retain(loader, r)` | an extra reference, for a caller that keeps the handle |
| `loader_cancel_pending(loader)` | abandon every queued request (used by a synchronous load) |
| `test_loader_status(loader, r)` | one request's state |
| `test_loader_request_preview(loader, r)` / `test_loader_request_overlay(loader, r)` | did this request hand over a preview, or pass 10 ms |
| `loader_request_id(r)` | the request's tag |
| `test_loader_is_running(loader)` / `loader_running_request_id(loader)` | the decode in flight, and its tag |
| `loader_request_is_active(loader, id)` | is `id` what the UI asked for |
| `loader_overlay_armed(loader)` | the in-flight decode passed `LOADER_OVERLAY_MS` (10) |
| `loader_idle(loader)` | nothing queued and nothing running |
| `test_loader_pending_stages(loader)` | published stages not yet harvested |

## Stages

Stages travel through a four-slot FIFO under `_lock`: a preview and the media that
follows it are two stages of the same request, and the UI must see both, never the
second stepping over the first. If the UI is slow to harvest, the oldest stage is
dropped.

Ownership: `publish_stage` moves the stage's `pixels`, `path`, `error`, `text`
(`TextDoc`: heap bytes plus their count), `ctx` and `keep_frames` into the queue.
`loader_take_stage` moves them out; `media_apply_stage` steals the pixels into the
media item and a text media's `text` into the pane (`doc/textview.md`), and for an
animation `anim_create` takes the context (`doc/anim.md`). A stage that is never
taken is released by `loader_clear_stage` (dropped stages, shutdown).

`loader_decode_now(path, &stage)` runs the same lifecycle on the calling thread
with no queue and no cancellation; `media_load()` uses it.

**Streaming frames** needs an opened handler that outlives one decode pass.
`decode_media` opens the handler; media with a single frame is a still and its
context is closed at once. For media with more than one frame, when
`opts.stream_frames` is on **and** `info.can_seek` is true, the `LoaderCtx` stays
in the stage with `keep_frames = false`: the pump keeps reading frames with
`first`/`next`/`seek`. When either condition fails - a non-seekable handle, or
`Stream animations` off - the stage still carries the context and sets
`keep_frames = true`; the pump then decodes one frame at a time into its own cache
and closes the context once the whole file has been read. A stage therefore never
carries a frame list. A handler whose only pixel entry is `raster` publishes no
pixels: the stage carries the context, which stays open for the paints that
follow (`doc/media.md`).

## The playback pump

`loader_wake(loader)` sets the queue event so the loader thread reaches
`anim_pump()` after the request queue is drained; `loader_nudge_frames()` posts
`WM_APP`/`LOADER_NUDGE_FRAME` when a produced frame waits for the UI. Before a
pass the thread takes a reference with `media_getanimref()` and gives it back with
`anim_release`, so a frame is never freed while the pump is decoding it. The pump
never touches window or bar state: it only fills the delivery slot
(`doc/anim.md`).

## Nudging the UI thread

The loader thread never draws. It posts `WM_APP` with a reason in `wParam`:

| reason | meaning |
|---|---|
| `LOADER_NUDGE_STAGE` (0) | a stage is waiting to be harvested |
| `LOADER_NUDGE_OVERLAY` (1) | the "Loading..." overlay appeared or went away |
| `LOADER_NUDGE_FRAME` (2) | a produced animation frame waits for the screen |

A stage or an overlay change is invisible until the UI composites, and nothing
else schedules a composite - so both events post a message. The handler harvests a
stage and repaints.

## The 10 ms overlay

`decode_cancel` is the predicate every decoder consults at each unit of work
(JPEG refills and 32-row blocks, stb 4096-byte refills, PNG refills). It returns
true when the request is no longer the active one, and arms the overlay once the
request's elapsed time passes `LOADER_OVERLAY_MS`. The timer is therefore read
*inside* the decode - no timer thread, no polling, and a decode that finishes in
under 10 ms never arms anything. `_overlay_armed` belongs to the decode in flight:
it is cleared when a request starts running and before that request's terminal
state is published.

Elapsed time comes from `QueryPerformanceCounter` converted to milliseconds, using
the object's `_qpc_frequency`, measured from the moment the request was posted.

## Waits

Every wait evaluates its predicate first and then blocks on an auto-reset event
that the loader thread sets on every state change:

```c
loader_wait_idle(loader, ms);          test_loader_wait_running(loader, ms);
test_loader_wait_terminal(loader, r, ms);   test_loader_wait_loaded(loader, r, ms);
test_loader_wait_thumbnail(loader, r, ms);  test_loader_wait_overlay(loader, r, ms);
test_loader_wait_first_frame(loader, r, ms);
```

They return true when the state is reached. The timeout is a safety net, not a
sleep: in a correct run the predicate is true long before it.
`test_loader_request_first_frame(loader, r)` /
`test_loader_wait_first_frame(loader, r, ms)` report whether frame 0 of the media
is decodable: the decode marks the request's own manual-reset event as soon as its
`first` call succeeds, so a file whose later frames are broken still answers this
before its terminal state.

## Locking

- `_lock` (an `SRWLOCK`) protects the pending queue, the stage queue, the ids, the
  reference counts and the overlay flag; every API function that touches them is
  marked `// [lock]` in the header.
- The terminal hand-over of a decode - queueing its stage, clearing
  `_overlay_armed`, returning `_running_request_id` to -1, writing the status and
  releasing the loader's reference - runs with `_lock` held.
- A request is popped and marked running in one locked step, so there is no moment
  in which the loader holds a decode the UI thread cannot reach. Popping hands the
  loader the record's reference; the terminal block releases it.
- Config reads from the loader thread go through `config_lock()`/`config_unlock()`.
- `loader_thread_fini(loader)` sets `_stop_requested`, empties the queue and clears
  the active id, waits for the thread to return - cancellation is cooperative, so
  the decode comes back at its next unit of work - clears the stages and closes the
  events. Records a caller still holds are released by that caller. The thread's
  per-thread error slot is released by `util_thread_shutdown()`.

## Tests

T5.1 an EXIF preview arrives while its picture is still decoding · T5.2 the
overlay during a decode past 10 ms · T5.3 a fast decode never arms it · T5.4 the
previous item stays while a new one loads · T5.5 navigation cancels the in-flight
decode and the next one is what is on screen · T5.6 a promoted preview keeps the
on-screen centre and its span stays inside the media's · T5.7 queueing and
repainting return while a decode is in flight · T5.8 fifty navigations end with
one loaded item and no live pixel buffers · T5.9 a PSD's flattened preview
arrives before its planes · T5.10 an abandoned request publishes no stage ·
T5.11 the overlay appears from the loader's nudge alone · T5.12 a loaded media
is not left wearing the overlay · T5.13 a record is freed when the loader and
its handles are both done with it · T5.14 the overlay's glyphs carry a shadow one
pixel down and right of the text · T5.15 the title bar names the file the decode
started on · T5.16 two `LoaderThread` objects decode on their own threads with
their own queues.

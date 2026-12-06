# Loader thread (`src/app/loaderthread.c`, `src/app/loaderthread.h`)

A `LoaderThread` belongs to one `Media` and decodes exactly one file: the path it
was prepared with. It owns the worker thread running that decode and its playback
pump, the stages it has published, and the state of that single decode - there is
no request queue, because there is never more than one request. `loader_thread_init(&loader, media, window, path)`
prepares an object the caller supplies and starts its worker; every call below works
on that object, so any number of loaders can run side by side. Each `Media` owns
exactly one of them (`media_loader(media)`, `doc/media.md`), so a split-screen pair
decodes its two files on two independent threads.

The UI thread never decodes and never waits. It harvests the stages the worker
published - an embedded preview, the finished media, or the reason it failed - in
its `WM_APP` handler, during its composite pass.

## The worker pool

`LOADER_WORKER_POOL` (3) idle worker threads are kept in a static pool so a new
`LoaderThread` does not have to call `CreateThread` for every media item. The pool
holds only workers that are **not in use**:

| moment | what happens |
|---|---|
| `loader_thread_init` | a parked worker is popped from the pool and claimed; when the pool is empty a new thread is created. The worker belongs to that `LoaderThread` for its whole lifetime |
| `loader_thread_fini` | the worker is handed back: it parks in the pool when there is room, otherwise it is told to exit, joined and its handles closed |
| idle | a parked worker waits for the next claim for `loader-thread-worker-timeout-ms` (30000). When that passes it removes itself from the pool - a claim that arrived while it was leaving is served instead - closes its own handles and ends |
| `loader_pool_clear()` | every parked worker exits, is joined and freed; called at process exit (`main.c`'s `shutdown_all`) and by the self-test harness before each test |

A worker is a `LoaderWorker` (`_thread`, `_claim` - an auto-reset event -, the
`LoaderThread` it was claimed for, and an exit flag). `worker_loop` waits on
`_claim`, runs `loader_thread_body` for the claimed loader, and then waits again -
parked until the next claim, the exit flag or the idle timeout.

Claiming, parking and retiring all happen under `g_pool_lock`, so "in the pool"
is the whole story of who is idle: a worker is claimed exactly when it is out of
the pool.

| entry point | returns |
|---|---|
| `loader_thread_init(loader, media, window, path)` / `loader_thread_fini(loader)` | prepare the object, its events and its worker, and start the decode of `path` (false plus a last-error message when the events or the thread cannot be created) / stop the worker, release what the object holds and end the instance; the storage belongs to the caller |
| `loader_pool_clear()` | empty the pool |
| `test_loader_thread_id(loader)` | that loader's thread id, 0 while it is down |
| `test_loader_pool_count()` / `test_loader_wait_pool_empty(timeout_ms)` | how many workers are parked / wait until none is |
| `loader_abandon(loader)` | the item this loader decodes is no longer the one on screen: the decode stops at its next unit of work and publishes nothing; the worker stays up for playback |
| `loader_wake(loader)` | wake the worker so it runs its pump |
| `loader_nudge_frames(loader)` | post the frame nudge to the window |
| `test_loader_status(loader)` | `LOADER_PENDING`, `LOADER_RUNNING`, `LOADER_LOADED`, `LOADER_FAILED` |
| `loader_running(loader)` / `loader_idle(loader)` | the decode is in flight / it is terminal |
| `loader_overlay_armed(loader)` | the decode passed `LOADER_OVERLAY_MS` (10) |
| `test_loader_pending_stages(loader)` | published stages not yet harvested |
| `test_loader_preview(loader)` / `test_loader_first_frame(loader)` | a preview was handed over / frame 0 is decodable |

## Stages

Stages travel through a four-slot FIFO under `_lock`: a preview and the media that
follows it are two stages of the same decode, and the UI must see both, never the
second stepping over the first. If the UI is slow to harvest, the oldest stage is
dropped.

Ownership: `publish_stage` moves the stage's `pixels`, `path`, `error`, `text`
(`TextDoc`: heap bytes plus their count), `ctx` and `keep_frames` into the queue.
`loader_take_stage` moves them out; `media_apply_stage` steals the pixels into the
media item and a text media's `text` into the pane (`doc/textview.md`), and for an
animation `anim_create` takes the context (`doc/anim.md`). A stage that is never
taken is released by `loader_clear_stage` (dropped stages, shutdown).

`test_loader_decode_now(path, &stage)` runs the same lifecycle on the calling thread
with no worker and no cancellation; the self-test suite uses it.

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

## The decode

`decode_media(path, &stage, cancel, cookie, publish_preview)` is the whole
lifecycle: probe (`doc/mediatype.md`) → registry route (`doc/loader.md`) → `open`
(header) → `load` (frame 0) → either stream through the open context or cache every
frame → publish. It returns 1 for a decoded media, 0 for an error stage, -1 when
the decode was cancelled; a cancelled decode publishes nothing.

`cancel` is `decode_cancel`, the predicate every decoder consults at each unit of
work (JPEG refills and 32-row blocks, stb 4096-byte refills, PNG refills). It
returns true when `_stop_requested` or `_abandoned` is set, and arms
`_overlay_armed` once the decode's elapsed time passes `LOADER_OVERLAY_MS`. The
timer is therefore read *inside* the decode - no timer thread, no polling, and a
decode that finishes in under 10 ms never arms anything. `_overlay_armed` is cleared
before the decode's terminal state is published.

Elapsed time comes from `QueryPerformanceCounter` converted to milliseconds, using
the object's `_qpc_frequency`, measured from the moment the decode started. An
embedded preview reaches the queue through `preview_sink`, which sets
`_preview_published` and publishes the thumbnail stage.

## The playback pump

After the decode the worker stays alive as long as the `LoaderThread` does: it waits
on `_queue_event` and runs `anim_pump()` for the item's playback object.
`loader_wake(loader)` sets that event; `loader_nudge_frames()` posts
`WM_APP`/`LOADER_NUDGE_FRAME` when a produced frame waits for the UI. Before a pass
the thread takes a reference with `media_anim_ref(media)` and gives it back with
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
stage and repaints. The nudge is posted while `_lock` is still held, so a state a
waiter can read is never visible before the message carrying it has been posted.

## Waits

Every wait evaluates its predicate first and then blocks on an auto-reset event
(`_state_event`) that the worker sets at each state change:

```c
loader_wait_idle(loader, ms);            test_loader_wait_running(loader, ms);
test_loader_wait_terminal(loader, ms);   test_loader_wait_loaded(loader, ms);
test_loader_wait_thumbnail(loader, ms);  test_loader_wait_overlay(loader, ms);
test_loader_wait_first_frame(loader, ms);
```

They return true when the state is reached. The timeout is a safety net, not a
sleep: in a correct run the predicate is true long before it. An abandoned decode
counts as terminal. `_first_frame_event` (manual reset) is set as soon as the
decode's `first` call succeeds, so a file whose later frames are broken still
answers `test_loader_first_frame` before its terminal state.

## Locking

- `_lock` (an `SRWLOCK`) protects the status, the flags, the stage queue and the
  head/count; every API function that touches them is marked `// [lock]` in the
  header.
- The terminal hand-over of a decode - queueing its stage, clearing
  `_overlay_armed`, writing the status - runs with `_lock` held.
- The pool's `_claim` events and `g_pool`/`g_pool_count` are guarded by
  `g_pool_lock` (an `SRWLOCK`); joining a worker that must exit happens outside it.
- Config reads from the loader thread go through `config_lock()`/`config_unlock()`.
- `loader_thread_fini(loader)` sets `_stop_requested`, wakes the pump so the worker
  sees the stop, waits for `_finished_event`, then parks or joins the worker, clears
  the stages, closes the events and fills the instance with `0xCC`. An `init` that
  fails leaves the events it did create for the owner's `fini` to close. The
  thread's per-thread error slot is released by `util_thread_shutdown()`.

## Tests

T5.1 an EXIF preview arrives while its picture is still decoding · T5.2 the
overlay during a decode past 10 ms · T5.3 a fast decode never arms it · T5.4 the
previous item stays while a new one loads · T5.5 navigation leaves the abandoned
decode with nothing on screen and the new item loaded · T5.6 a promoted preview
keeps the on-screen centre and its span stays inside the media's · T5.7 queueing and
repainting return while a decode is in flight · T5.8 fifty navigations end with one
loaded pipeline and no live pixel buffers · T5.9 a PSD's flattened preview
arrives before its planes · T5.10 an abandoned decode publishes no stage ·
T5.11 the overlay appears from the loader's nudge alone · T5.12 a loaded media
is not left wearing the overlay · T5.13 pipelines abandoned by navigation are
freed · T5.14 the overlay's glyphs carry a shadow one pixel down and right of the
text · T5.15 the title bar names the file the viewer is on · T5.16 two
`LoaderThread` objects decode on their own threads with their own stage queues.

# Loader thread (`src/app/loaderthread.c`, `src/app/loaderthread.h`)

`loaderthread.c` holds the worker pool, the stage ring and the loader's entry
points; `loader_decode.c` holds the decode itself (preview stages, the
format-handler load, the video worker body). `loaderthread_priv.h` carries the
internals the two share.

A `LoaderThread` belongs to one `Media` and handles exactly one file — the one
`media_create()` gave it. It owns the worker running that work and its playback pump, the
stages it published, and the state of the decode; there is no request queue because there
is never more than one request. `loader_thread_init(&loader, media, window, path)`
prepares caller-supplied storage and starts the worker; the worker sniffs the file
itself (`doc/mediatype.md`), so a pipe is opened and read once. Any number of loaders can
run side by side; each `Media` owns exactly one (`media_loader(media)`, `doc/media.md`),
so a split-screen pair decodes its two files on two independent threads. For a video the
same worker is the decoder: it builds the `Video` and keeps playing it (`doc/video.md`).

The UI thread never decodes and never waits. It harvests published stages — a preview,
the finished media, or the failure reason — in its `WM_APP` handler during the
composite pass.

## Worker pool

`LOADER_WORKER_POOL` (3) idle workers are kept in a process-wide pool so each new
`LoaderThread` needn't `CreateThread`. The pool holds only workers **not in use**:

| moment | what happens |
|---|---|
| `loader_thread_init` | pops a parked worker, or creates a new thread when the pool is empty, and attaches the loader to it. The claim is the last step: a body never runs on a loader whose state is still being built. The worker belongs to that `LoaderThread` until its work has nothing left to do |
| `loader_thread_fini` | waits for every body of the loader to end; a worker a body still runs on was already taken off the loader and parks itself when that body returns |
| idle | a parked worker waits for the next claim for `loader-thread-worker-timeout-ms` (30000), then leaves the pool, closes its handles and ends |
| `loader_pool_clear()` | joins every **parked** worker. Called only during shutdown (`shutdown_globals()` in `main.c`) |

A worker is a `LoaderWorker` (`_thread`, `_claim` — auto-reset event —, `_retired`
— auto-reset, set when a body of this worker ended and it went back to the pool, the
`LoaderThread` it is claimed for (NULL once a body of it released the worker), `_next` in the
live list of the app that claimed it, the idle timeout it waits with, an exit flag,
and the `_sta` flag marking the COM (STA) context it opened for the shell thumbnail
cache — `doc/thumbcache.md`).

The parked pool (`g_pool`, `g_pool_count`) is guarded by `g_pool_lock`; the live list
of a running app (`app->_workers`) is guarded by `app->_worker_lock`. A worker is on
its app's list while a body of it is in flight: `worker_take` attaches, links and clears
`_retired`; a body hands the worker back to its loader's pool (`_loader` becomes NULL)
before it returns, and the thread's own `worker_park` unlinks it, sets `_retired` and
puts it in the pool. `_quit` says
who frees it: the pool that flagged a parked worker joins and frees it, a parked
worker that leaves on its own closes its handles and frees itself.

`app_fini()` starts by waiting for every worker on the app's live list to park
(`loader_wake` wakes the pump, `_retired` is the wait): no loader of this app is
still decoding or pumping when the app's storage goes away. A loader therefore
never touches the window once its item was retired, but is free to use the app and
its settings for as long as the app lives.

A worker with nothing left to run is taken off its loader in the same pass that turns
the status terminal; its thread parks itself once that body has returned. A worker is
never in the pool while a body runs on it, so a claim is always attached to a loader
before the worker consumes it. A full pool makes room for it by dropping an idle parked
worker, which is woken, joined and freed. `loader_thread_fini` waits for
`_finished_event` — set by the body at its end — whenever a worker was ever claimed
for it, so a loader seen at rest has already released its worker. A parked worker
holds no loader at all: it keeps only the idle timeout read from the app when it came
back.

| entry point | what it does |
|---|---|
| `loader_thread_init(loader, media, window, path, displayed)` / `loader_thread_fini(loader)` | prepare/retire the object, its events and worker; `fini` also destroys the `Video` the worker made. false plus a last-error message if the events or thread can't be created |
| `loader_pool_clear()` | join every parked worker |
| `loader_take_media(loader, media)` | stop this loader's item without waiting for its worker: `_stop_requested` is set, the pump, the decode gate and `_state_event` are woken, and the item is held in `_media_owned`. true when a body is in flight — the loader owns the item and frees it when its last body ends; false when none is, leaving the object to the caller |
| `loader_abandon(loader)` | the item is no longer on screen: the decode stops at its next unit of work and publishes nothing; the worker stays up for playback |
| `loader_wake(loader)` | wake the worker so it runs its pump |
| `loader_set_displayed(loader, displayed)` / `loader_displayed(loader)` | put the loader's item on or off the screen; going on wakes the pump and, when the worker is down, claims one again |
| `loader_holds_worker(loader)` | the worker is claimed by this loader: a cached decode that ended and has nothing to pump parked it |
| `loader_pump_needed(loader)` | a video, an unpaid recompose request, or playback of the item on screen keeps the claimed worker up |
| `loader_video(loader)` | the `Video` this loader plays, NULL for every other kind |
| `test_loader_status(loader)` | `LOADER_PENDING` / `LOADER_RUNNING` / `LOADER_LOADED` / `LOADER_FAILED` |
| `test_loader_running(loader)` / `test_loader_idle(loader)` | decode in flight / terminal |
| `loader_overlay_armed(loader)` | the decode ran at least `loading-overlay-ms` (10 by default) |
| `loader_recompose(loader, want, count)` | recompose the layered picture this loader decoded with the visibility `want` names (NULL: the visibility the file gives); false when no context is kept |
| `test_loader_thread_id(loader)` | the loader's thread id, 0 while it is down |
| `test_loader_pending_stages(loader)` | published stages not yet harvested |
| `test_loader_preview(loader)` / `test_loader_first_frame(loader)` | a preview was handed over / frame 0 is decodable |

## Retiring an item

`media_destroy` never waits for a decode (`doc/media.md`). With no body in flight it
closes the loader and frees the item on the calling thread. With one running, the
item's window, watch, overlay, pane and buffers are released there first, and
`loader_take_media` hands the storage to `_media_owned`: the last body of that
loader takes the item, detaches the worker it runs on, closes the loader and frees
the item with `media_release`, which releases the layer list a decode still reads.

**Ownership rule:** once `loader_take_media` returns true, the calling thread owns
nothing of the item any more. It may destroy the window, the app and the config
straight away; the worker thread's only remaining job is cleaning up after itself —
its stages, its decode context, its `Video`, its events, the item's layer list and
the item's storage. A retired loader reads no window: `_owner_window` is set to NULL
by `loader_take_media`, and every path that could have used it
(`loader_nudge_locked`, `publish_stage_locked`, `recompose_picture`, `worker_take`)
checks for it first. Nothing decodes, publishes or nudges after the stop: a body
claimed by a stopped loader decodes nothing and posts no `WM_APP`.

A loader thread holds a reference to its window's pane renderer for as long as it
lives (`render_gpu_hold`/`gpu_release_device`, `doc/gpu.md`); a stage that
uploaded a picture borrows it. Putting the window aside waits for every such
reference to be let go.

The app is the last thing a retired loader still uses: it holds the app pointer from
the window that owned the item, and `app_fini()` waits for every worker of its live
list to park before its settings and buffers are gone.

## Stages

Stages travel through a four-slot FIFO under `_lock`. A preview and the media that
follows it are two stages of one decode and the UI must see both, never the second
stepping over the first; if the UI is slow to harvest, the oldest stage is dropped.

`publish_stage` moves the stage's `pixels`, `path`, `error`, `text` (`TextDoc`: heap
bytes plus count), `ctx` and `keep_frames` into the queue; `loader_take_stage` moves
them out. `media_apply_stage` steals the pixels into the media item and a text media's
document into the pane (`doc/textview.md`); for an animation `anim_create` takes the
context (`doc/anim.md`). A stage never taken is released by `loader_clear_stage`.

`test_loader_decode_now(path, &stage)` runs the same lifecycle on the calling thread
with no worker and no cancellation.

**Streaming frames** needs an opened handler that outlives one decode pass.
`decode_media` opens the handler; single-frame media is a still and its context closes
at once. For multi-frame media, when `opts.stream_frames` is on **and** `info.can_seek`
is true, the `LoaderCtx` stays in the stage with `keep_frames = false` and the pump
keeps reading with `first`/`next`/`seek`. Otherwise the stage carries the context with
`keep_frames = true` and the pump decodes one frame at a time into its own cache,
closing the context once the file is read. A stage never carries a frame list. A
raster-only handler publishes no pixels: the stage carries the context, kept open for
the paints that follow (`doc/media.md`).

A single-frame media **with layers** keeps its context in the loader instead of in a
stage: `loader_hold_layers(loader, handler, ctx, info, format, kind)` stores the handler,
the context, the geometry and the kind, and sets `_layered_still`. Nothing is read from
the file again; a visibility flip runs `first` on that context (`loader_recompose`,
below).

## The decode

`loader_thread_body` probes the path first. A `KIND_VIDEO` never reaches a handler —
`video_loader_body` queues a picture the shell cache holds for the file as a preview
stage (its `info` is the picture's own size, the container not being read yet), then
opens the container and publishes one stage (geometry, or the failure text — from
`video_error()` when the playback object exists, from the thread's last error when
`video_create` never built one) and pumps
the decode (`doc/video.md`, `doc/thumbcache.md`). Everything else goes through
`decode_media(app, path, probe, &stage, cancel, cookie, publish_preview)`: the probe → registry
route (`doc/loader.md`) → `open` through `source_open(probe, ...)` (header) → the shell
cache is asked for the file's picture, queued as a preview stage carrying the geometry
`open` reported → `load` (frame 0) → stream through the open context or cache every
frame → publish. The probe is consumed
and freed there. Returns 1 for a decoded media, 0 for an error stage, -1 when cancelled
(a cancelled decode publishes nothing).

`cancel` is `decode_cancel`, a per-decode wrapper of `loader_decode_cancel(loader)`,
the predicate every decoder consults at each unit of work. It returns true when
`_stop_requested` or `_abandoned` is set and otherwise arms
`_overlay_armed` once the decode's elapsed time reaches `loading-overlay-ms`. The timer is
read *inside* the decode — no timer thread, no polling — so a decode finishing under
the delay never arms anything. A handler decode clears `_overlay_armed` before its terminal
stage is published; a video decode does not, because its stage carries geometry only and
the pane is filled by the first frame the UI thread takes (`doc/media.md`). Elapsed time
comes from `QueryPerformanceCounter` converted to ms using the
object's `_qpc_frequency`, measured from the decode's start. A decode created while
the self-test hold is on sits at its unit-of-work boundary and stays `LOADER_RUNNING`:
`test_loader_step` lets exactly one unit through (`_hold_passes`) and waits for the
decode to sit at the next boundary, `test_loader_release` clears `_held` so it runs to
its end. The overlay timer keeps running through the sitting. `_hold_gate` is auto
reset and is also set by `loader_abandon` and `loader_thread_fini`, so a held worker
always sees the stop; `_hold_sitting` is set each time a held decode starts waiting,
which is how a step knows the decode is back at a boundary. `_held` is set when the
loader is created, so a test that needs the decode to be sitting waits on
`test_loader_wait_sitting` instead of reading the flag. An embedded preview reaches the queue through `preview_sink`, which sets
`_preview_published`; a cached thumbnail is queued the same way and sets the same
flag. A preview stage's `info` is the media's own geometry, not the preview's pixel
size: the item displays the preview at that size (`doc/media.md`).

## The playback pump

After the decode the worker keeps going as long as the item needs it: the pump runs
while the loader has a `Video`, a queued recompose to run, or a displayed item that is
not a resting layered still. It waits on `_queue_event` and runs the item's pump —
`anim_pump()` for an animation, `video_work()` for a video. `loader_wake(loader)` sets
that event. Before each pass the thread takes a reference with `media_anim_ref(media)`
and releases it afterwards, so a frame is never freed while the pump is decoding it. The
pump touches no window or bar state — it only fills the delivery slot (`doc/anim.md`). A
loader created for a preload slot is not displayed and has no video, so its worker parks
as soon as the decode is done; `loader_set_displayed(loader, true)` claims a worker again
for it.

## Recomposing a layered still

A layered picture's context lives in the loader (`_layer_handler`, `_layer_ctx`,
`_layer_info`, `_layer_format`, `_layer_kind`) and `_layered_still` is true: there is no
pump to run, so no worker is held for it. `loader_recompose(loader, want, count)` copies
the visibility into `_wanted_layers`/`_wanted_layer_count` under `_lock` (the newest
request wins), raises `_recompose_asked`, claims a worker when none is up and wakes it.
The pump takes it with `take_wanted_layers`, calls `handler->first(ctx,
&pixels, true, &frame, decode_cancel, cookie)` — the request travels in `frame.layers` —
and publishes a stage carrying the recomposed pixels, the geometry, the handler and the
layers the handler reported. `_overlay_armed` is cleared, `_recompose_done` and
`_recompose_thread` (the worker's thread id) are written, `_state_event` is set, and the
worker then hands itself back to the pool: the recompose claims a worker only for as long
as it runs. When no worker can be claimed, the recompose runs on the calling thread. A
recompose on a loader that keeps no context returns false and does nothing.
`loader_thread_fini` closes the context through its handler and frees the queued request.
An animated item keeps no layer context: its recompose reaches the playback object
(`doc/anim.md`), whose pump carries the visibility into every frame it decodes.

## Nudging the UI thread

The loader thread never draws and never schedules a composite. It posts `WM_APP` with a
reason in `wParam`: `LOADER_NUDGE_STAGE` (0) = a stage waits to be harvested,
`LOADER_NUDGE_OVERLAY` (1) = the "Loading..." overlay appeared or went away,
`LOADER_NUDGE_FRAME` (2) = a frame landed for an item nothing is pacing: the frame a seek
queued for a paused video, the frame a pump delivered to a paused animation,
`LOADER_NUDGE_PRELOAD` (3) = a cached decode ended and its worker is back in the pool.
Frames of running playback are not nudged - the UI thread takes them at the frame boundary in
`window_loop` (`doc/rendering.md`). Only `LOADER_NUDGE_PRELOAD` is posted for an item that
is not the one on screen. The nudge is posted while `_lock` is held, so a state
a waiter can read is never visible before the message carrying it has been posted.

## Waits

Every wait evaluates its predicate first, then blocks on the auto-reset `_state_event`
that the worker sets at each state change:

```c
test_loader_wait_idle(loader, ms);            test_loader_wait_running(loader, ms);
test_loader_wait_terminal(loader, ms);   test_loader_wait_thumbnail(loader, ms);
test_loader_wait_overlay(loader, ms);    test_loader_wait_first_frame(loader, ms);
test_loader_wait_recomposed(loader, ms);
```

They return true when the state is reached; the timeout is a safety net, not a sleep.
An abandoned decode counts as terminal. `_first_frame_event` (manual reset) is set as
soon as the decode's `first` call succeeds, so a file whose later frames are broken
still answers `test_loader_first_frame` before its terminal state.

## Locking

- `_lock` (an `SRWLOCK`) protects status, flags, the stage queue, head/count and the
  retired item in `_media_owned`; API functions touching them are marked `// [lock]`
  in the header.
- The terminal hand-over of a decode (queueing its stage, clearing `_overlay_armed`,
  writing the status) runs with `_lock` held.
- `g_pool`/`g_pool_count` and the `_claim`/`_retired` events are guarded by
  `g_pool_lock`; the live-worker list `app->_workers` is guarded by
  `app->_worker_lock`.
- Config reads from the loader thread use `config_rlock()`/`config_runlock()`.
- `loader_thread_fini(loader)` sets `_stop_requested`, wakes the pump, waits for
  `_finished_event` (always, once a worker was claimed for the loader: a worker that
  parked itself is still inside the body that set that event), parks or joins the
  worker, clears the stages, destroys the playback
  object the worker made, closes the events and fills the instance with `0xCC`. A failed
  `init` leaves the events it did create for the owner's `fini`. The thread's error slot is
  released by `util_thread_shutdown()`.

## Tests

T5.1–T5.20 — previews, the overlay (drawn on a preview of the media still decoding),
abandoned decodes, navigations, pipeline residency, two independent loader threads. See `doc/selftest.md`.

T16.45 — fifty navigations back to back: workers park and are claimed in the same
breath, and a claim taken out of the pool always carries a loader.

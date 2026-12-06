# Loader thread (`src/app/loaderthread.c`, `src/app/loaderthread.h`)

The UI thread never decodes and never waits. It **posts** a request and returns;
one loader thread drains the pending queue and hands back a **stage** - an
embedded preview, the finished media, or the reason it failed. The UI thread
harvests stages in its `WM_APP` handler and applies them during its composite
pass.

## Requests

`loader_request(path)` creates a record, links it at the tail of the pending
queue and makes it the **active** request. Every request queued before it at that
moment leaves the queue and is marked cancelled, and the decode in flight has its
record's `wanted` flag cleared - that flag is the cancel predicate every decoder
already consults.

| status | meaning |
|---|---|
| `REQUEST_PENDING` | queued, not started |
| `REQUEST_RUNNING` | the decode is in flight |
| `REQUEST_LOADED` | the media's pixels reached the UI thread |
| `REQUEST_FAILED` | an error text was handed over |
| `REQUEST_CANCELLED` | superseded, or abandoned halfway - nothing reached the screen |

The pending queue is a linked list holding only requests the UI thread still
wants, so it never carries abandoned work and `loader_idle()` is a pointer test.

**A record is reference counted.** Two references exist when a request is posted:
the loader's and the caller's. Popping transfers the loader's reference from the
queue to the decode, and the loader releases it when the request reaches a
terminal state; the caller releases its own with `loader_request_close`. A record
therefore lives exactly as long as somebody can still ask about it - nothing
accumulates. `loader_live_requests()` reports how many records are allocated.

The `id` a record carries is only a tag: stages name the request they came from by
id (`MediaStage.request_id`), and `loader_request_is_active(id)` compares that tag
with the active request. Nothing looks a record up by id.

| entry point | returns |
|---|---|
| `loader_thread_start` / `loader_thread_shutdown` | start (idempotent; 0 and a last-error message if the thread or its events cannot be created) / stop and drain |
| `loader_thread_alive` / `loader_thread_id` | is the thread up, and which id |
| `loader_request(path)` | the request handle, NULL for an empty path |
| `loader_request_close(r)` | release the caller's reference |
| `loader_request_retain(r)` | an extra reference, for a caller that keeps the handle |
| `loader_cancel_pending()` | abandon every queued request (used by a synchronous load) |
| `loader_request_count` / `loader_live_requests` | requests ever posted, records still allocated |
| `loader_status(r)` / `loader_status_name(r)` | one request's state |
| `loader_request_preview(r)` / `loader_request_overlay(r)` | did this request hand over a preview, or pass 10 ms |
| `loader_request_id(r)` | the request's tag |
| `loader_is_running` / `loader_running_request_id` | the decode in flight, and its tag |
| `loader_request_is_active(id)` | is `id` what the UI asked for |
| `loader_overlay_armed()` | the in-flight decode passed `LOADER_OVERLAY_MS` (10) |
| `loader_idle()` | nothing queued and nothing running |
| `loader_pending_stages()` | published stages not yet harvested |

**Preloading (phase 16)** needs one field on the record: whether the request is
foreground or background. A preload request is appended without superseding the
active one, and `drop_queued_locked`, `decode_cancel` and `publish_stage` branch
on that flag - a preload decode is never cancelled by navigation, and its stage
never reaches the media item (`media_poll` applies only stages of the active
request). The posting code owns each preload handle and closes it when the preload
is dropped.

## Stages

Stages travel through a four-slot FIFO under `g_lock`: a preview and the media
that follows it are two stages of the same request, and the UI must see both,
never the second stepping over the first. If the UI is slow to harvest, the
oldest stage is dropped.

Ownership: `publish_stage` moves the stage's `pixels`, `path` and `error` into
the queue. `loader_take_stage` moves them out; `media_apply_stage` steals them
into the media item. A stage that is never taken is released by
`loader_clear_stage` (dropped stages, shutdown).

`loader_decode_now(path, &stage)` runs the same lifecycle on the calling thread
with no queue and no cancellation; `media_load()` uses it.

**Streaming frames (phase 8)** needs an opened handler that outlives one decode
pass. `decode_media` opens the handler, takes frame 0 and closes it in a single
call, and a stage carries no context handle - so a frame loop cannot resume from
a stage. Before frames are streamed, either the request record or the media item
has to own the opened `LoaderCtx`.

## Nudging the UI thread

The loader thread never draws. It posts `WM_APP` with a reason in `wParam`:

| reason | meaning |
|---|---|
| `LOADER_NUDGE_STAGE` (0) | a stage is waiting to be harvested |
| `LOADER_NUDGE_OVERLAY` (1) | the "Loading..." overlay appeared or went away |

A stage or an overlay change is invisible until the UI composites, and nothing
else schedules a composite - so both events post a message. The handler harvests
a stage and repaints.

## The 10 ms overlay

`decode_cancel` is the predicate every decoder consults at each unit of work
(JPEG refills and 32-row blocks, stb 4096-byte refills, PNG refills). It returns
1 when the request's `wanted` flag is clear, and arms the overlay once the
request's elapsed time passes `LOADER_OVERLAY_MS`. The timer is therefore read
*inside* the decode - no timer thread, no polling, and a decode that finishes in
under 10 ms never arms anything. `g_overlay` is a hot flag set with
`InterlockedExchange`; it is cleared when a request starts running and before
that request's terminal state is published.

Elapsed time comes from `QueryPerformanceCounter` converted to milliseconds
(`now_ms()`), measured from the moment the request was posted.

## Waits

Every wait evaluates its predicate first and then blocks on an auto-reset event
that the loader sets on every state change:

```c
loader_wait_idle(ms);          loader_wait_running(ms);
loader_wait_terminal(r,ms);    loader_wait_loaded(r,ms);
loader_wait_thumbnail(r,ms);   loader_wait_overlay(r,ms);
```

They return 1 when the state is reached. The timeout is a safety net, not a
sleep: in a correct run the predicate is true long before it.

## Locking

- `g_lock` protects the pending queue, the stage queue and the reference counts.
- `g_active_id`, `g_running_id`, `g_overlay` and each record's `wanted` flag are
  read in the cancel path with `Interlocked*`, so the predicate needs no lock.
- A request is popped and marked running in one locked step, so there is no
  moment in which the loader holds a decode the UI thread cannot reach. Popping
  hands the loader the record's reference; the terminal block releases it.
- Config reads from the loader thread go through `config_lock()`/`config_unlock()`.
- `loader_thread_shutdown()` sets `g_stop`, empties the queue, clears the running
  decode's `wanted` flag and waits for the thread to return - cancellation is
  cooperative, so the decode comes back at its next unit of work. It then clears
  the stages. Records a caller still holds are released by that caller. The
  thread's per-thread error slot is released by `util_thread_shutdown()`.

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
its handles are both done with it.

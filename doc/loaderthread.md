# Loader thread (`src/app/loaderthread.c`, `src/app/loaderthread.h`)

The UI thread never decodes and never waits. It puts a request in a queue and
returns; one loader thread drains the queue and hands back a **stage** - an
embedded preview, the finished media, or the reason it failed. The UI thread
harvests stages during its composite pass.

## Requests

`loader_request(path)` appends a record (heap path, id = position + 1) and
makes it the **active** request. The active request is the one the screen wants;
every other queued request is abandoned at the decode's next unit of work.

| status | meaning |
|---|---|
| `REQUEST_PENDING` | queued, not started |
| `REQUEST_RUNNING` | the decode is in flight |
| `REQUEST_LOADED` | the media's pixels were handed over |
| `REQUEST_FAILED` | an error text was handed over |
| `REQUEST_CANCELLED` | superseded, or abandoned halfway - nothing reached the screen |

A request that finished decoding but was superseded before its stage could be
applied is reported as `REQUEST_CANCELLED`: its stage is dropped, so the item
already on screen stays the current one. Records are kept for the whole run, so
a test can ask about any request that was ever queued (`loader_status`,
`loader_request_preview`, `loader_request_overlay`).

A request is a record in the queue with its own status and its own stages; nothing
in the mechanism assumes a single foreground item, so a preload request - one
queued without becoming the active request - is an extra field on the record and
an extra branch in the scan loop rather than a change to the design.

| entry point | returns |
|---|---|
| `loader_thread_start` / `loader_thread_shutdown` | start (idempotent) / stop and free |
| `loader_thread_alive` / `loader_thread_id` | is the thread up, and which id |
| `loader_request(path)` | the new request id, -1 for an empty path |
| `loader_cancel_pending()` | abandon everything queued (used by a synchronous load) |
| `loader_request_count` / `loader_last_request` | how many were queued, and the newest id |
| `loader_status(id)` / `loader_status_name(id)` | one request's state |
| `loader_is_running` / `loader_running_request` | the decode in flight |
| `loader_request_is_active(id)` | is `id` what the UI asked for |
| `loader_overlay_armed()` | the in-flight decode passed `LOADER_OVERLAY_MS` (10) |
| `loader_idle()` | nothing queued and nothing running |
| `loader_pending_stages()` | published stages not yet harvested |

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

## The 10 ms overlay

`decode_cancel` is the predicate every decoder consults at each unit of work
(JPEG refills and 32-row blocks, stb 4096-byte refills, PNG refills). It does
two things: it returns 1 when the request is no longer active, and it arms the
overlay once the request's elapsed time passes `LOADER_OVERLAY_MS`. The timer is
therefore read *inside* the decode - no timer thread, no polling, and a decode
that finishes in under 10 ms never arms anything. `g_overlay` is a hot flag set
with `InterlockedExchange`; it is cleared when a request starts running and when
the request reaches a terminal state.

Elapsed time comes from `QueryPerformanceCounter` converted to milliseconds
(`now_ms()`).

## Waits

Every wait evaluates its predicate first and then blocks on an auto-reset event
that the loader sets on every state change:

```c
loader_wait_idle(ms);      loader_wait_running(ms);
loader_wait_terminal(id,ms); loader_wait_loaded(id,ms);
loader_wait_thumbnail(id,ms); loader_wait_overlay(id,ms);
```

They return 1 when the state is reached. The timeout is a safety net, not a
sleep: in a correct run the predicate is true long before it.

## Locking

- `g_lock` protects the request table and the stage queue.
- `g_active_id`, `g_running_id`, `g_overlay`, `g_stop` are read in the cancel
  path with `Interlocked*`, so the predicate needs no lock. Running is recorded
  in the same locked step in which the request leaves the queue, so there is no
  moment where the loader looks idle while a decode is about to start.
- Config reads from the loader thread go through `config_lock()`/`config_unlock()`.
- The loader thread never touches the window: it posts `WM_APP` so the UI thread
  harvests stages in its own message loop.
- `loader_thread_shutdown()` sets `g_stop`, makes every request non-active,
  waits (2000 ms) for the thread, clears the stages and frees the request table.
  The thread's per-thread error slot is released by `util_thread_shutdown()`.

## Tests

T5.1 an EXIF preview arrives while its picture is still decoding · T5.2 the
overlay during a decode past 10 ms · T5.3 a fast decode never arms it · T5.4 the
previous item stays while a new one loads · T5.5 navigation cancels the in-flight
decode and the next one is what is on screen · T5.6 a promoted preview keeps the
on-screen centre and its span stays inside the media's · T5.7 queueing and
repainting return while a decode is in flight · T5.8 fifty navigations end with
one loaded item and no live pixel buffers · T5.9 a PSD's flattened preview
arrives before its planes · T5.10 an abandoned request publishes no stage.

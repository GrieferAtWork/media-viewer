# Animation playback (`src/app/anim.c`, `src/app/clock.c`)

One animation is on screen at a time, so one playback state exists: `g_anim`.
`media.c` hands it the decode stage and the pixel buffer the composite draws.
Frames are decoded on the loader thread by the **pump** (`anim_pump`); the UI
thread only takes the delivered frame.

## The two shapes of playback

| shape | who holds the frames | frame access |
|---|---|---|
| streamed | the decoder context: frame 0 plus the pump's delivery slot | `first`/`next`/`seek` on the live context |
| full | the pump's cache: one `Image` per frame | `g_anim.frames[index]` |

`streamed` is decided by the loader thread: the handler has `next`,
`LoaderOptions.stream_frames` is on **and** `LoaderInfo.can_seek` is true. A
handler whose handle cannot be re-wound caches frames one by one as the clock
asks for them.

`test_anim_playback_buffers()` reports 2 for a streamed animation (the frame on screen
plus the delivery slot) and the number of cached frames for a full load; it
counts playback's own buffers only. `test_image_live_buffers()` is the exact count: 4
for a streamed GIF (display, pump slot, decoder canvas, the context's retained
frame 0). A full load keeps one buffer per frame and closes the decoder once
every frame is cached.

`count` starts at `info.frames`. Sequential formats report 0 there; the pump
learns the real count at `LOAD_END`. `anim_open` sets the seek range from the
count when it is greater than 1, and each harvest refreshes it.

## Ownership

`anim_open(stage, display)` takes the stage's context (`stage->ctx`) or, for a
full load, the buffer the screen already views as cache entry 0. The pump owns
the context. `anim_close` hands a context that the pump is decoding with to
`queue_close`; the pump drains those closes (`drain_closed_contexts`) before its
next decode. `anim_close_pending` drains the rest on shutdown, on the loader
thread after the join.

`anim_close` frees every cached frame and - for a streamed animation - the
display buffer, which playback owns. A `generation` counter makes frames
produced for an item that changed mid-decode disappear.

## The clock

Playback owns the item's `Clock` object, kept in `anim.c`'s own storage:
`start_clock` = `clock_init` + `clock_set_interval(delay of the current frame)` +
`clock_resume`; `stop_clock` = `clock_fini` and a NULL pointer. `anim_clock()` is
the handle, NULL while nothing plays. Both run on the UI thread only: the pump
never touches the clock, it sets `finished`/`playing` and nudges the window, and
the harvest that follows stops the clock. A paused, finished or absent animation
has no clock, so an idle window wakes nothing. In the self-test
`clock_advance(clock, ms)` drives the tick manually; in the GUI the timer the clock
arms on the app window supplies the real elapsed time.

`anim_tick(delta_ms)` adds the delta to the dwell accumulator and wakes the
loader thread. Nothing is decoded on the UI thread.

## Frames held forever

A frame whose `delay_ms` is `FRAME_DELAY_FOREVER` (`INT_MAX`, `src/app/loader.h`)
never advances. `anim_open` and `anim_harvest` clear `playing` when the frame
they take carries it, so no clock is ever created for such media and the pump
returns without decoding. `anim_playable()` is false whenever the frame on screen
has a forever delay, and `anim_set_playing(true)` does nothing then; Play/Pause
therefore exists neither in the band nor on the menu (`doc/rendering.md`). Frame
stepping and seeking still work: `next` continues the frame cursor and the seek
bar spans the frames.

## The pump

`anim_pump` runs on the loader thread whenever `loader_wake(media_loader())` sets
the queue event. Under `g_anim_lock` it takes a `wanted` frame (a seek), or spends
the dwell: while `dwell_ms >= frame_delay(index)` it subtracts the delay, resolves
the target with `next_index()` and decodes it into `staging`. On `LOAD_END` it
sets `count` to what was read, closes a full-load context and wraps. On
`LOAD_ERROR` the run stops: `playing` and `finished` are set and the window is
nudged, so the harvest stops the clock; the last good frame stays on screen.

`anim_harvest(display)` is the UI side. In a full load it takes the cached
`Image`; in a streamed run it swaps the display buffer with the delivery slot,
so no pixels are copied. It sets the seek thumb, the clock interval, bumps the
content generation and returns true when the screen changed. `media_poll` calls
it after applying a stage.

`test_anim_wait_quiet(timeout_ms)` blocks on the manual-reset `g_quiet_event` until
the pump is idle, nothing is queued and the dwell no longer covers a frame; the
delivered frame is harvested inside the wait. Tests use it instead of sleeping.

## Looping

`passes_left = loop_animations ? info.loops : 1`, and 0 means forever.
`next_index` moves to the next frame, wraps to 0 while passes remain
(decrementing them) and returns -1 on the last pass: the last frame stays on
screen, `playing` becomes false, the clock is deleted and the band's button reads
"Play". Pressing Play clears `finished`, restores `passes_left`, queues frame 0.
`anim_step` wraps around the ends regardless of the loop config.

## Tests

Playback tests live in `src/app/tests/test_phase8_play.c`: frame count reaching
playback, manual clock advances and the matching pixels, pause deleting the
clock, finite loops ending and Play restarting, streamed versus full residency,
playback starting before the file is read to the end, seek-bar thumb → frame
index, transparent pixels over the media background, autoplay off,
animated-vs-still detection, Play/Pause and seek only existing for animated
media, and the non-seekable handle caching frames as the clock asks for them.
`src/app/tests/test_phase8_ico.c` covers the forever-delay case: no clock, no
Play/Pause control, and frame stepping/seeking across the entries.

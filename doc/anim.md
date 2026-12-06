# Animation playback (`src/app/anim.c`, `src/app/clock.c`)

Each animated item on screen gets its own `Anim` object. The struct is opaque:
it lives entirely in `anim.c` and every field of it is private. `media.c` hands
the object the decode stage and the pixel buffer the composite draws. Frames are
decoded on the loader thread by the **pump** (`anim_pump`); the UI thread only
takes the delivered frame.

## References

`anim_create(media, stage, display, window, start_playing)` returns an object with one
reference - the owner's (the `Media` whose item it plays). A caller that keeps
using the object across a call takes a temporary reference with `anim_retain` and
gives it back with `anim_release`; the object, its clock and every pixel buffer it
owns are freed when the last reference goes.

| holder | when |
|---|---|
| the `Media` | from the moment a stage becomes the item until the item leaves the screen |
| the loader thread | for the length of one `anim_pump` pass |

`media_anim(media)` returns the object without a reference: UI thread only, valid
while the item still holds it. `media_anim_ref(media)` takes the reference the
caller must release; both read the pointer under the item's private `_anim_lock`,
which every write of that pointer also takes. Every `anim_*` entry point asserts
the playback object it is handed: deciding whether an item has one is the caller's
job.

`anim_retire` is the UI thread's "the item is gone": the clock is deleted and the
buffer the screen showed is taken into the object. A retired object still lives
while a decode is in flight, and nothing is ever freed while the pump is writing
into it. An object is never re-opened: a new item gets a new object.

## The two shapes of playback

| shape | who holds the frames | frame access |
|---|---|---|
| streamed | the object: the buffer the screen shows plus the pump's decode slot | `first`/`next`/`seek` on the live context |
| full | the object's cache: one `Image` per frame | `cached_frames[index]` |

`streamed` is decided by the loader thread: the handler has `next`,
`LoaderOptions.stream_frames` is on **and** `LoaderInfo.can_seek` is true. A
handler whose handle cannot be re-wound caches frames one by one as the clock
asks for them.

`test_anim_playback_buffers()` reports 2 for a streamed animation once the pump
has swapped buffers (the frame on screen plus the delivery slot) and the number
of cached frames for a full load; it counts playback's own buffers only.
`test_image_live_buffers()` is the exact count: 4 for a streamed GIF (display,
pump slot, decoder canvas, the context's retained frame 0). A full load keeps one
buffer per frame and closes the decoder once every frame is cached.

`_frame_count` starts at `info.frames`. Sequential formats report 0 there; the
pump learns the real count at `LOAD_END`. `anim_create` sets the seek range from
the count when it is greater than 1, and each harvest refreshes it.

## The clock

Playback owns the item's `Clock` object, kept inside the `Anim` struct:
`clock_start` = `clock_init` + `clock_set_interval(delay of the current frame)` +
`clock_resume`; `clock_stop` = `clock_fini` and an unarmed flag. `anim_clock()` is
the handle, NULL while nothing plays. Both run on the UI thread only: the pump
never touches the clock, it sets `run_finished`/`playing` and nudges the window,
and the harvest that follows stops the clock. A paused, finished or absent
animation has no clock, so an idle window wakes nothing. In the self-test
`clock_advance(clock, ms)` drives the tick manually; in the GUI the timer the
clock arms on the window the animation belongs to supplies the real elapsed time.

`anim_tick(delta_ms)` adds the delta to the dwell accumulator and wakes the
loader thread. Nothing is decoded on the UI thread.

## Frames held forever

A frame whose `delay_ms` is `FRAME_DELAY_FOREVER` (`INT_MAX`, `src/app/loader.h`)
never advances. `anim_create` and `anim_harvest` clear `playing` when the frame
they take carries it, so no clock is ever created for such media and the pump
returns without decoding. `anim_playable()` is false whenever the frame on screen
has a forever delay, and `anim_set_playing(true)` does nothing then; Play/Pause
therefore exists neither in the band nor on the menu (`doc/rendering.md`). Frame
stepping and seeking still work: `next` continues the frame cursor and the seek
bar spans the frames.

## The pump

`anim_pump(anim)` runs on the loader thread of the media it belongs to whenever
`loader_wake(media_loader(anim->_media))` sets the queue event; the thread holds a
reference for the whole pass. It takes a
requested frame (a seek), or spends the dwell: while `dwell_ms >= frame_delay(index)`
it subtracts the delay, resolves the target with `next_frame_index` and decodes it
into `_decode_slot`. On `LOAD_END` it sets `_frame_count` to what was read, closes
a full-load context and queues the wrap - frame 0 again, or the end of a finite
run - because the dwell that asked for the missing frame is already spent. On
`LOAD_ERROR` the run stops: `playing` and `run_finished` are set and the window is
nudged, so the harvest stops the clock; the last good frame stays on screen. A
pass that finds the item retired decodes nothing more.

`anim_harvest(anim)` is the UI side. In a full load it points the display at the
cached `Image`; in a streamed run it swaps the display buffer with the decode slot,
so no pixels are copied. It sets the seek thumb, the clock interval, bumps the
content generation and returns true when the screen changed. `media_poll` calls
it after applying a stage.

`test_anim_wait_quiet(anim, timeout_ms)` blocks on the manual-reset quiet event
until no decode is running, nothing is queued and the dwell no longer covers a
frame; the delivered frame is harvested inside the wait. Tests use it instead of
sleeping.

## Looping

`_passes_left = loop_animations ? info.loops : 1`, and 0 means forever.
`next_frame_index` moves to the next frame, wraps to 0 while passes remain
(decrementing them) and returns -1 on the last pass: the last frame stays on
screen, `playing` becomes false, the clock is deleted and the band's button reads
"Play". Pressing Play clears `run_finished`, restores `_passes_left`, queues
frame 0. `anim_step` wraps around the ends regardless of the loop config.

## Where the frame is

`anim_frame_offset_ms(anim)` is the offset of the frame on screen from the first
frame of the pass: the sum of the delays of the frames before it. In a streamed
run the frames before the current one are not decoded, so each counts as the
current frame's delay. It reads `_current_frame` under the lock.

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

# Animation playback (`src/app/anim.c`)

Each animated item has its own opaque `Anim` (defined entirely in `anim.c`).
`media.c` hands it the decode stage and the pixel buffer the composite draws.
Frames are decoded by the **pump** (`anim_pump`) on the loader thread; the UI
thread only takes the delivered frame.

## References

`anim_create(media, stage, display, window, start_playing)` returns an object with
one reference — the owner's. Callers that keep it across a call use `anim_retain`
/`anim_release`; the object and all pixel buffers are freed with the
last reference.

| holder | when |
|---|---|
| the `Media` | while the item is on screen |
| the loader thread | one `anim_pump` pass |

`media_anim(media)` returns the object without a reference (UI thread only).
`media_anim_ref(media)` takes a reference the caller must release; it reads the
pointer under the item's private `_anim_lock`, which every write also takes.
Every `anim_*` entry point asserts its argument; deciding whether an item has one
is the caller's job.

`anim_retire` is the UI thread's "item gone": takes the
displayed buffer into the object. A retired object still lives while a decode is
in flight; nothing is freed while the pump is writing. Objects are never re-opened.

## Streamed vs. full

| shape | frames held by | access |
|---|---|---|
| streamed | display buffer + pump decode slot | `first`/`next`/`seek` on the live context |
| full | `cached_frames[]`, one `Image` per frame | `cached_frames[index]` |

Streamed requires a handler with `next`, `LoaderOptions.stream_frames` on, and
`LoaderInfo.can_seek`. Otherwise frames are cached one by one as the pump reaches
them.

A full load keeps one buffer per frame and closes the decoder once all frames are
cached. Buffer counts for tests: streamed animations report 2 (display + decode
slot); a decoder that keeps its own canvas adds it (streamed GIF: 4,
`doc/decoders/gif.md`).

With the media pane on a device (`doc/gpu.md`) a cached frame is uploaded the moment
the decode has it: `frame_to_device` puts it in the renderer's texture table and
clears the `Image`, so the cache holds a `GpuPicture` per frame (`_cached_picture[]`)
and no memory copy for frames the device already holds. The frame the pump just
decoded is uploaded into `_slot_picture`; `anim_harvest` hands that reference to the
media item, or draws a cached frame from the picture it already has — a revisited
frame is never decoded or uploaded again. Without a renderer the buffers are held and
swapped as before.

Pixel buffers belong to playback: a full load keeps one buffer per frame in the cache
and the display is a view of the frame being shown, a streamed run swaps the display
buffer with the decode slot. Nothing outside playback frees them.

`_frame_count` starts at `info.frames`; sequential formats report 0 there and the
pump learns the real count at `LOAD_END`. `anim_create` sets the seek range when
the count > 1; each harvest refreshes it.

## Frame timing

The UI thread owns the timing: `window_loop` (`src/app/window.c`) waits until the
frame on screen has run out of its hold and only then calls `render_poll`, which
harvests. `anim_frame_delay_ms(anim)` is the hold time of the frame on screen;
`anim_tick(anim, delta_ms)` adds elapsed time to the dwell accumulator and wakes the
loader thread. The dwell therefore tracks the wall clock: a pump pass spends it one
frame delay at a time, so a boundary that came late advances more than one frame and
the ones in between are never seen. Nothing is decoded or harvested on the UI thread
otherwise, so a paused, finished or absent animation costs no CPU. Tests drive the
timing with `anim_tick(anim, ms)`.

## Forever-delay frames

A frame with `delay_ms == FRAME_DELAY_FOREVER` (`INT_MAX`, `src/app/loader.h`)
never advances. `anim_create`/`anim_harvest` clear `playing` for such a frame: the
pump decodes nothing. `anim_playable()` is false then, so
`anim_set_playing(true)` does nothing and Play/Pause is absent from the bar and
menu. Frame stepping and seeking still work.

## Pump

`anim_pump(anim)` runs on the media's loader thread when `loader_wake()` sets the
queue event; the thread holds a reference for the pass. It either takes a
requested frame (a seek) or spends the dwell: while `dwell_ms >= frame_delay(index)`,
it subtracts the delay, resolves the target with `next_frame_index` and decodes into
`_decode_slot`. On `LOAD_END` it sets `_frame_count`, closes a full-load context and
queues the wrap (frame 0, or the end of a finite run) — the dwell that asked for the
missing frame is already spent. On `LOAD_ERROR` the run stops (`playing` cleared,
`run_finished` set, window nudged) and the last good frame stays on screen. A pass
on a retired item decodes nothing.

`anim_harvest(anim)` is the UI side: full load points the display at the cached
`Image` (a view; the cache keeps the buffer); streamed swaps display buffer with
decode slot (no copy). Sets the seek thumb, bumps the content generation, returns true if the screen
changed. `media_harvest_frame` calls it at the frame boundary and on the `WM_APP` frame nudge, which the pump posts
whenever it fills the delivery slot of an item that is not playing
(`doc/loaderthread.md`); a repaint for any other reason applies stages only.

`test_anim_wait_quiet(anim, timeout_ms)` blocks on the quiet event until no decode
is running, nothing is queued and the dwell no longer covers a frame, harvesting
inside the wait — tests use it instead of sleeping.
`test_anim_wait_delivered(anim, timeout_ms)` blocks until the pump has a frame in the
delivery slot and leaves it there: the UI thread still has to harvest it.

## Steps and frames

A handler whose frames are steps rather than pictures counts the steps in
`_frame_count` and maps each step to a picture internally (`doc/decoders/ani.md`).
The pump caches the frames it has decoded, so a step that revisits a frame reuses
the buffer rather than decoding again. A handler whose frames cannot advance on
their own reports `loops = 1` with `FRAME_DELAY_FOREVER` delays
(`doc/decoders/ico.md`, `doc/decoders/pcx.md`).

## Layers

`anim_set_layers(anim, want, count)` is the recompose entry point for an animated
item: the visibility becomes `_pending`, which the pump swaps into `_layers` at the
top of a pass, so every frame it produces is composed with it. The queued copy is a
`strdup`'d clone; only the pump touches `_layers`. A flip while a frame is on screen
drops the frame cache - every cached `Image` except the one the display aliases - and
queues the frame already on screen, so it is read again with the new visibility. The
full-load decoder stays open while the handler reports layers, since a flip needs a
fresh walk.

What the handler reports for a frame is kept in `_reported`; on harvest, a longer
list than the item has is handed to the item with `media_take_layers`, so the layer
menu names every frame the run has walked (`doc/decoders/jxl.md`).

## Looping

`_passes_left = loop_animations ? info.loops : 1`; 0 = forever. `next_frame_index`
moves to the next frame, wraps while passes remain (decrementing), and returns -1
on the last pass: the last frame stays on screen, `playing` clears, and the bar button reads "Play". Play clears `run_finished`, restores
`_passes_left` and queues frame 0. `anim_step(anim, ±1)` clears `playing` first and
then wraps, regardless of loop config.

## Frame offset

`anim_frame_offset_ms(anim)` = sum of delays of the frames before the one on screen.
In a streamed run the earlier frames aren't decoded, so each counts as the current
frame's delay. `anim_total_ms(anim)` = sum of the delays of *every* frame: one pass of
the run; a `FRAME_DELAY_FOREVER` delay counts as 0. Both feed the band's time label
(`doc/rendering.md`).

`anim_seek_ms(anim, ms)` jumps to the frame covering `ms`: the first frame whose
accumulated delay reaches it. A time before 0 lands on frame 0, a time past the end
on the last frame.

## Tests

`src/app/tests/test_phase8_play.c`: frame counts, frame-boundary ticks and matching
pixels, pause stopping the frames, finite loops, Play restarting, streamed vs. full
residency, playback before the file is fully read, seek thumb → frame index,
transparent pixels over the media background, autoplay off, animated-vs-still,
Play/Pause and seek only for animated media, non-seekable handles caching frames on
demand, a repaint taking no frame, a frame step of a paused animation reaching the
screen and a frame step pausing a playing one. `src/app/tests/test_phase8_ico.c`: forever delay —
no play state, no Play/Pause,
stepping/seeking across entries. `src/app/tests/test_phase17_cur_ani.c`: an
animated cursor's steps play and wrap, a cursor steps its entries, streamed and
cached frame counts.

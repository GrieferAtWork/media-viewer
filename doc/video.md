# Video playback (`src/app/video.c`, `src/app/video_audio.c`)

A video is the one kind of media without a loader thread: `media_create()` sniffs
the file, and a `KIND_VIDEO` gets a `Video` object with its own decoder thread.
Everything a video holds is private to `video.c`; the UI thread talks to it only
through the `video_*` entry points. doc/index.md.

## The two threads

- **Decoder thread.** The only reader of the file. It opens the container, picks
  the best video stream and the best audio stream, opens both decoders, publishes
  the state under `_lock` (`_ready`, `_width`/`_height`, `_duration_ms`,
  `_frame_delay_ms`, `_has_audio`, `_audio_rate`) and sets `_terminal`. Then it
  waits on `_work`: a pending `_seek_ms` is served by rewinding the container,
  otherwise one packet is read when a buffer needs filling.
- **UI thread.** Sends commands (seek, play/pause, volume) and harvests what the
  decoder produced: `video_harvest` moves frames to the screen and PCM to the sink.

Nothing is pre-loaded: the file is walked packet by packet, so only the lookahead
is ever in memory.

## Lookahead

`video-decode-ahead` (10..60000 ms, default 250) is how far ahead of `_play_ms`
both buffers are kept. `_video_to_ms` and `_audio_to_ms` are the display times of
the last frame and the last audio frame the decoder read; the decoder keeps
reading packets until both reach `_play_ms + _ahead_ms` (or a seek is pending, or
the container is exhausted). The buffers themselves grow as needed - the horizon
is the only limit. The decoder wakes on every `_work` event, which `wake_decoder`
also nudges the window with (`WM_APP`) so the composite runs. With nothing to do
it blocks on `_work`: an idle video costs no CPU.

## Frames

`sws_getContext` converts the decoder's pixel format to BGRA (`AV_PIX_FMT_RGB32`,
`SWS_POINT`) once per decoder; each received frame becomes one heap BGRA buffer
at source size. Stamps are relative to the earliest stream start (`_base_ms`); a
frame without a pts is timed as `frames_decoded * _frame_delay_ms`. Frames sit
oldest-first in `_frames`; `video_harvest` moves every frame whose stamp is at or
before `_play_ms` into `_shown` (the buffer the screen shows) and compacts the
ring. `media.c` displays `_shown` as a view, never a copy, and scales it on the UI
thread with the nearest kernel: the decoder-side pre-scale is a stub.

## PCM

`swr_alloc_set_opts2`/`swr_init` resample to packed s16 stereo at `_audio_rate`,
into a scratch buffer grown to the largest frame seen, then appended to `_pcm`.
`_pcm_taken` marks the samples the sink has accepted; the buffer restarts once the
sink has consumed all of it. Audio whose pts lies before the seek target is dropped.

## The sink (`video_audio.c`)

XAudio2 is `LoadLibrary`'ed on first use (`xaudio2_9.dll`, system32 search), with
`XAudio2CreateWithVersionInfo` preferred when the module has it. One mastering
voice (`AudioCategory_Media`) plus one s16 stereo source voice with a plain-C COM
callback; every submitted block is a copy freed in `OnBufferEnd`. At most
`AUDIO_MAX_QUEUED` (8) buffers are in flight, `AUDIO_CHUNK_SAMPLES` (2048) samples
each. In self-test mode (`stubs_active()`) the sink counts samples instead of
playing them. The sink is opened on the first harvest that needs it; without an
audio device the video plays silently.

## Clock, seeking and the end of a run

`_clock` exists only while playing - a paused or static video has no clock at all,
hence no CPU use. Its tick adds `delta_ms` to `_play_ms`, clamped to
`_duration_ms`, wakes the decoder and invalidates the render.

`video_seek` clamps to the duration, clears both buffers, flushes the sink and
wakes the decoder with the target. The decoder seeks the container backwards,
which rewinds to the keyframe before the target: the frames in between are
decoded as references and discarded, the frame that reaches the target is queued
with the target as its stamp. A target past the end is addressed at the last
frame (`_duration_ms - _frame_delay_ms`). A failed seek marks the container
exhausted; so does a stream that yields no picture at all. `video_step_frame`
seeks by one frame delay.

`video_harvest` calls the run drained when the container is exhausted, no frames
are queued, no PCM waits, the sink has no buffers left and `_play_ms` has reached
`_duration_ms`. Then `loop-videos` seeks to 0, otherwise playback stops: clock
deleted, sink paused, `_playing` false.

## Shutdown

`video_destroy` sets `_stopping`, wakes `_work`, joins the thread, closes the clock
and the sink, frees the frame ring, the shown frame, the PCM buffer and the error
text, then closes the events. `test_video_wait_terminal` waits on `_terminal` and
is what `test_media_wait_loaded` uses for a video item.

# Video playback (`src/app/video.c`, `src/app/video_decoder.c`, `src/app/video_audio.c`)

A video is the media whose loader thread runs no format handler: the worker sniffs the
file, finds `KIND_VIDEO`, and plays it through FFmpeg. The loader thread **is** the
decoder thread - it creates the `Video`, opens a read head per stream and runs every
decode round. Everything a video holds is private to the video component: `video.h` keeps
`Video` opaque, `video_decoder.h` is the internal header shared by `video.c` and
`video_decoder.c`. The UI thread talks to it only through the `video_*` entry points.
doc/index.md.

## The two sides

- **Loader thread** (`doc/loaderthread.md`). The only reader of the file and the only
  caller of FFmpeg. `video_open()` (in `video.c`) runs `decoder_open()`
  (`video_decoder.c`): open one container per read head, pick the best video and audio
  streams, open both decoders and publish the state under `_lock` (`_ready`,
  `_width`/`_height`, `_duration_ms`, `_frame_delay_ms`, `_has_audio`, `_audio_rate`).
  `video_work()` is one
  round: a pending `_seek_ms` first, otherwise packets until both buffers reach the
  horizon. The worker first asks the shell thumbnail cache for the file's picture -
  before FFmpeg opens the container - then publishes one stage: geometry, or the
  reason the file cannot be decoded. The thread then stays alive as the playback pump.
  That stage carries no pixels: the item keeps the preview the shell cache handed it,
  or the pane keeps the media of the unit it replaced, and the "Loading..." text is
  centred over what is painted (`doc/media.md`), until the first frame is harvested.
- **UI thread.** Sends commands (seek, play/pause, volume), feeds elapsed time to
  `video_tick` at each frame boundary and harvests what the decoder
  produced: `video_harvest` moves frames to the screen and PCM to the sink.

Nothing is pre-loaded: the file is walked packet by packet, so only the lookahead is
ever in memory. Each stream has its own `ReadHead`: its own `AVFormatContext`, hence its
own file position, its own queue of that stream's packets and the decoder it feeds. The
two heads move independently - an audio track stored after hours of video is reached by
seeking the audio head while the video head stays where it is.

A packet is handed to a decoder with `avcodec_send_packet`. `AVERROR(EAGAIN)` means it
still holds the packet sent before that one: its pictures are read out first and the
packet is then sent again. Any other negative return ends that packet. Afterwards every
picture the decoder has is taken with `avcodec_receive_frame` until it returns none.

## Lookahead

`video-decode-ahead` (1..60000 ms, default 250) is how far ahead of `_play_ms` the
buffers are kept. Each head reads until its queue reaches `_play_ms + _ahead_ms -
_run_ms` in file time, never less than `_ahead_ms`; the audio head reads one frame
interval further. `_video_to_ms` and `_audio_to_ms` are the display times of the last
frame and the last audio frame the decoder read. The PCM buffer grows as needed; the
frame ring does not: it holds at most `_frame_limit`
pictures, `_ahead_ms` divided by the frame interval plus two, and a full ring stops the
decode until `video_harvest` empties it. A command or a frame
tick wakes the worker through `loader_wake()`. A published stage posts a `WM_APP`
nudge (`doc/loaderthread.md`), and so does a frame whose stamp is at or before `_play_ms`
while the item is paused; a frame boundary posts nothing. With nothing to do the worker
blocks on `_queue_event`: an idle video costs no CPU.

With `loop-videos` on and the item playing, the end of the video head is not the end of
the decode: once every picture of the file has been read and neither queue holds a
packet, the audio head reads the PCM of the run it has not queued yet, both decoders are
flushed with a NULL packet, both heads are told to resume at `_base_ms` and `_run_ms`
grows by `_duration_ms`. The next run's frames and PCM therefore sit in the buffers with
stamps one duration higher, so the ring is already full when the position reaches the
wrap. A paused item stays at its last frame; a container with no reported length stays
exhausted.

A head seeks only when it is next asked to read: `_want_ms` holds the file time to
resume at, `head_fill` calls `avformat_seek_file` backwards to it, flushes that head's
decoder and empties its queue before reading again.

## Decoders

The video decoder is chosen per stream. `video-hardware-decode` selects how:
`none` and a way the codec or the machine cannot use fall back to FFmpeg's software
decoder; `cuvid`, `qsv` and `amf` name a dedicated vendor decoder (`h264_qsv`,
`hevc_cuvid`, ...) found by `avcodec_find_decoder_by_name`; `cuda`, `d3d11va` and
`dxva2` attach a hwaccel device to the ordinary decoder through
`av_hwdevice_ctx_create`, `ctx->hw_device_ctx` and a `get_format` that keeps the
device's pixel format. `auto` tries d3d11va, cuvid, qsv, amf, cuda, dxva2 in that
order and takes the first that opens. A dedicated decoder hands frames back in memory;
a hwaccel frame is brought back with `av_hwframe_transfer_data` into a freshly allocated
frame, whose properties (pts, colour, side data) are then copied off the hwframe with
`av_frame_copy_props`; the decoder owns the result. When the media pane has a Direct3D device
(`doc/gpu.md`) and the chosen way is `d3d11va`, that device is the hwaccel device:
`av_hwdevice_ctx_alloc` is filled with it (AddRef'd, released when the device context
is freed) instead of `av_hwdevice_ctx_create`, the decoder holds a reference to that
renderer (`gpu_hold_device`/`gpu_release_device`, taken when the renderer pointer is
captured) until its context is closed, and
`gpu_ffmpeg_lock`/`gpu_ffmpeg_unlock`
guard its device context. `ctx->extra_hw_frames` is set before opening a hwaccel
decoder to the number of pictures the app can hold at once: the ring's limit
(`video-decode-ahead` divided by the frame interval, plus two) plus the frame on screen
and the one still leaving the decoder. A frame that then comes out as `AV_PIX_FMT_D3D11` is passed on
unchanged: the pane draws it through its video processor and nothing is copied back to
memory.

## Frames

Every received picture becomes one `AVFrame` the decoder allocated with
`av_frame_alloc`: no pixel copy, no conversion. Stamps are relative to the earliest
stream start (`_base_ms`), plus `_run_ms` - the offset of the run being read, one
duration per loop; a frame without a pts is timed as its index times the exact frame
interval. Frames sit oldest-first in `_frames` as `VideoFrame { frame, pts_ms }`;
a picture decoded while `_seek_ms` is pending is freed before it joins the ring.
Every push first releases the frames whose stamp is at or before `_play_ms` except the
newest of them; that one is what `video_harvest` moves into `_shown` and compacts the
ring around. `_shown_ms` is the stamp of the picture that moved there; emptying
the ring (a seek, a loop restart) or a soft rewind sets it to -1, so the frame still on
screen is never counted as one the decoder produced for the new position. `media.c` holds
a view of `_shown` and scales it for the screen itself with `sws_scale` (doc/media.md).

## PCM

`swr_alloc_set_opts2`/`swr_init` resample to packed s16 stereo at `_audio_rate`, into a
scratch buffer grown to the largest frame seen, then appended to `_pcm`. `_pcm_taken`
marks the samples the sink has accepted; the buffer restarts once the sink has consumed
all of it and `_pcm_base_ms` then holds the display time of its first sample. Audio whose
pts lies before the seek target is dropped.

## The sink (`video_audio.c`)

XAudio2 is `LoadLibrary`'ed on first use (`xaudio2_9.dll`, system32 search), with
`XAudio2CreateWithVersionInfo` preferred when the module has it. One mastering voice
(`AudioCategory_Media`) plus one s16 stereo source voice with a plain-C COM callback;
every submitted block is a copy freed in `OnBufferEnd`. At most `AUDIO_MAX_QUEUED` (8)
buffers are in flight, `AUDIO_CHUNK_SAMPLES` (2048) samples each. In self-test mode
(`stubs_active()`) the sink counts samples instead of playing them. The sink is opened on
the first harvest that needs it; without an audio device the video plays silently and the
PCM it decoded is dropped, so its run still reaches an end. COM is opened for the engine on
the UI thread; where a text pane's window already holds an STA apartment, the engine runs in
that apartment and closing the sink leaves it to the one that opened it.

The sink keeps a clock of its own: every submitted block carries its sample count and the
epoch of the submission, and `OnBufferEnd` adds that count to `_played` for blocks of the
current epoch only. `OnBufferStart` records `_running` - the block the engine is working
through - and `_running_at`, the QPC tick it began at. `audio_sink_samples_played()` reads
both: how much PCM the device has taken in since the sink opened or since the last
`audio_sink_flush()`, counting the block in progress by the time it has been playing, so the
clock moves continuously instead of in whole buffers. It returns -1 while there is no sink.
`audio_sink_flush()` raises the epoch and clears the running block, so the buffers it removes
are not counted. In self-test mode the clock is a number of milliseconds the sink is
started with and stepped by each `video_tick`; `test_audio_sink_stub_clock_ms` sets it outright.

## The audio clock

The UI ticks and the device are two clocks, so the picture slides away from the sound.
`audio_position_ms` (`video.c`) turns the sink's clock into file time: the anchor
`_audio_anchor_ms` - the display time of the first sample the sink took after it opened,
after the last flush or after a seek - plus what it has taken in since, at `_audio_rate`.
The anchor starts at `_play_ms` when the sink opens or a seek flushes it and is corrected to
`_pcm_base_ms`, the display time of the first sample in `_pcm`, with the first submission.

`video_harvest` runs `sync_frames_to_audio` before the frame loop: when `_play_ms` is more
than half the frame interval (never less than 4 ms) away from that clock, it is set back to
it. Half an interval leaves the picture on screen the same, so the correction is invisible;
the audio is never touched. Nothing is corrected once the clock has taken in all the audio
the decoder read (`_audio_end_ms`, the display time of the end of the last audio frame),
which is where a sound shorter than the picture ends.

## Playback position, seeking and the end of a run

`_play_ms` is the position the frames are timed against. `window_loop`
(`src/app/window.c`) arms the pacing with the frame interval and then sets every
boundary to the display time `video_next_frame_ms()` reports for the oldest queued
frame, measured from `_play_ms`: a wait whose wake was late is made up by the next
one, so the boundaries stay on the frames' own stamps. At a boundary the ticks
elapsed since the previous one go to `video_tick(video, delta_ms)`, and harvesting
happens only there. A paused or static video is never ticked, hence no CPU use. With
nothing queued the spacing is `video_frame_delay_ms()`, the frame interval rounded
**down** (`av_guess_frame_rate`, else `r_frame_rate`, else 40 ms): a spacing rounded
up falls after the next frame's stamp and that frame is overtaken, so 60 fps
boundaries land every 16 ms. The position stays 0 until the decoder publishes
geometry, so nothing is skipped while the container opens. The item the boundary is
timed against is `render_paced_media()`: the pipeline's own media, even while a
backdrop still paints its pane (`doc/split.md`).

`video_seek` clamps to the duration, clears both buffers, flushes the sink and wakes the
decoder with the target. Both heads then seek backwards in the file, which rewinds to the
keyframe before the target: the frames in between are decoded as references and
discarded - a hwaccel reference is released straight from its surface, only a queued
picture is copied back to memory - and the frame that reaches the target is queued with
the target as its stamp. A
target past the end is addressed at the end; when no picture reaches it, the last one
decoded is queued with the target as its stamp. A failed seek marks the container
exhausted; so does a stream that yields no picture at all. `video_step_frame` clears
`_playing` - pausing the sink with it - and then seeks by one frame delay, clamped to
0 and the duration. The seek commands seek by `seek-step-seconds` from the current
position and leave `_playing` as it is. A seek of a paused item posts the frame nudge,
so the picture it landed on is painted without a frame boundary.

`video_harvest` calls the run drained when the container is exhausted, no frames are
queued, no PCM waits, the sink has no buffers left and `_play_ms` has reached
`_duration_ms`. Then `loop-videos` seeks to 0, otherwise playback stops:
sink paused, `_playing` false.

The usual looped run is never drained: the decoder rewound long before, so the end of
a run is a wrap. When `_play_ms` reaches `_run_ms`, `video_harvest` soft-rewinds: every
stamp on the timeline (`_play_ms`, the ring's `pts_ms`, `_video_to_ms`, `_audio_to_ms`,
`_audio_end_ms`, `_pcm_base_ms`, `_audio_anchor_ms`) drops by `_run_ms` and `_run_ms`
becomes 0. Nothing is discarded: the frames already decoded for the new run stay in the
ring and the sink is not flushed, so the sound plays straight through the wrap.
`_shown_ms` is set to -1: the picture left on screen is the last one of the run that
ended. A seek clears `_run_ms` outright.

## Ownership and shutdown

The loader thread owns the `Video`: it makes it, and `loader_thread_fini` joins the
worker and only then calls `video_destroy` - sink, FFmpeg contexts, frame ring,
PCM buffer, error text. `video_destroy` touches no window: `media_destroy` records the
playback position in the position store and calls `video_detach_window` first, so
`_owner_window` is NULL by then and the settings the playback reads come from
`_app`. `media_destroy` can run while the worker is still in `video_open`: every read of
the owning window there is done under `_lock`, and an open that finds `_owner_window`
NULL returns false before the container is touched. `media_destroy` clears the item first, dropping its view of the
frame while the playback object still owns the buffer; `media_video(media)` hands out the
object, `media_clear` never frees its pixels. A video whose container will not open keeps
its `Video` around so `video_error()` can name the failure, and the loader publishes the
error stage. A video whose FFmpeg modules cannot be loaded has no `Video` at all: the
stage then carries `unable to decode video "<name>": <reason ffmpeg_require recorded>`.

`ffmpeg_shutdown()` unloads the modules: whoever calls it must have destroyed every media
item first, so no decoder, context or frame is still holding FFmpeg.

## Fixtures (`src/app/tests/fixtures_video.c`)

`build.bat` copies `ffmpeg.exe` (and every FFmpeg dll it needs) next to the exe;
`run_ffmpeg(args)` runs it from the module directory with stdout/stderr redirected
to `build\selftest\ffmpeg.log`, waits up to 20 s and reports a non-zero exit
through `util_set_error`. Every writer returns early when its output file already
exists, so a fixture is encoded once and reused by later runs.

The picture comes from lavfi: `nullsrc=WxH:r=FPS,format=rgb24,geq=...` where the
channel values are `mod(N*53+41,256)`, `mod(N*89+71,256)` and `mod(N*37+103,256)`
(`N` = frame index). FFV1 (`-c:v ffv1`) is lossless, so `fixture_frame_colour(frame,
&r, &g, &b)` reproduces every pixel exactly. The sound is two identical
`aevalsrc` expressions - one per channel - that flip between 0.25 and 0.75 every
half second of sample index `n`, encoded as `pcm_s16le`; `fixture_audio_sample(index,
sample_rate)` is the resulting 8192 / 24576.

`fixture_write_video_bands(name, w, h, frames, fps, split)` writes `yuv420p` FFV1
instead: horizontal bands of `split` rows, band `b` grey at `mod(N*53+41+b*60,256)`,
the value `fixture_band_colour(frame, band, &r, &g, &b)` returns. Grey keeps the
subsampled chroma neutral, so a band decodes to exactly that value.

`fixture_write_video_tiles(name, w, h, frames, fps, tile, codec)` writes `yuv420p`
picture coded by `codec`: every frame is a grid of `tile`-pixel squares of flat grey,
the square at column `x`, row `y` at `mod(x*60+y*40,256)`.

| name | shape | used by |
|---|---|---|
| `video10.mkv`, `video_av.mkv` | 32x24, ten frames at 10 fps, 1 s of 48000 Hz stereo audio | T7.11, T7.14, T7.19, T7.27, T7.104, T13.1-T13.4, T13.10, T13.15, T13.16, T13.19 |
| `video_noaudio.mkv` | the same picture, no audio stream | T13.5, T13.8, T13.9, T13.10 |
| `video_long.mkv` | 64x48, 600 frames at 10 fps with audio | T13.6 |
| `video_100s.mkv` | 32x24, 1000 frames at 10 fps, no audio: a seek bar range past 65535 | T13.14 |
| `audio_last.mkv` | 32x24, 60 frames at 30 fps, one second of audio muxed with `-itsoffset 1 -max_interleave_delta 0`, so its packets sit past the first second of picture; every picture frame is a keyframe (`-g 1`) | T13.27 |
| `video_bands.mkv` | 32x24, ten frames at 10 fps, three eight-row bands of flat grey, `yuv420p` | T13.12 |
| `video_tiles_h264.mkv` | 320x240, ten frames at 10 fps, 8-pixel squares of flat grey, `yuv420p` coded by libopenh264 | T42.51 |
| `broken.mkv` | the first 256 bytes of a real MKV - FFmpeg's three truncation messages are asserted by the tests that open it | T12.30, T13.7 |
| `container.webm/m4v/wmv/mpg/m2ts/ts/ogv` | 32x24, ten frames at 10 fps, muxed into every container the format table routes to FFmpeg, each with the codec that container defaults to (`mpeg2video` for `.mpg`) - lossy, so only geometry and the arrival of a frame are checked | T3.8, T13.17 |

`fixture_write_video_container(name, w, h, frames, fps, codec)` writes one of those:
FFmpeg picks the codec from the extension unless `codec` names one.
`fixture_write_video_audio_last(name, w, h, frames, fps, sample_rate, audio_start_ms)`
muxes one second of PCM starting at `audio_start_ms` with `-itsoffset` and
`-max_interleave_delta 0`, so its packets follow the picture packets that precede
them on the timeline. Its FFV1 picture is written with `-g 1`, so every frame is a
keyframe and a seek never reads an unmarked one.

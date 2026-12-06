# FFmpeg binding (`src/app/ffmpeg.c`)

Nothing links against FFmpeg. `ffmpeg_require()` `LoadLibrary`s the five modules
and resolves every entry point with `GetProcAddress`; the result is one global
`LibFFmpeg` singleton that any FFmpeg user stores as `LibFFmpeg* ffmpeg; // [1..1] [const]`.

## Lazy, once

`ffmpeg_require()` loads on first call and returns the same object afterwards
(`test_ffmpeg_loaded()` reports the state). Loading is serialised by a static
`SRWLOCK`, so two videos opened at once bind only once. On failure it returns
`NULL` and leaves the reason in the calling thread's last-error slot; nothing
stays loaded. `ffmpeg_shutdown()` `FreeLibrary`s all five modules and clears the
singleton, so a later `ffmpeg_require()` starts over. It is only legal when nothing
FFmpeg made is still alive: every media item, loader thread and decoder must be
destroyed first, otherwise FFmpeg's own objects point into unmapped code.

A handed-out `LibFFmpeg` is complete: every handle and every function pointer is
filled before the object is returned, so a user never tests an entry point.

## The modules

`build.bat` copies every dll in `src\external\FFmpeg\bin` next to the executable
(`ffmpeg.exe` needs `avfilter` and `avdevice` as well), and `ffmpeg.exe` itself
along with them - the fixture generator runs it. `ffmpeg_require()` loads the five
it needs by name: a bare name passed to `LoadLibraryW` is looked up in the
executable's own directory first. They come in dependency order - avutil,
swresample, swscale, avcodec, avformat - because avcodec and avformat import the
others, and go out in the reverse order. After binding,
`av_log_set_level(AV_LOG_ERROR)` keeps FFmpeg's own logging to errors.

## Headers

`ffmpeg.h` includes the real headers from `src\external\FFmpeg\include` first, then
the generated ones from `include-dyn` by explicit relative path. The generated
headers only declare `ffmpeg_<name>` function-pointer typedefs and `#error`
without the originals; `include-dyn` is deliberately not on the include path so
the two sets of same-named headers cannot collide.

## Helpers

- `ffmpeg_error_text(ff, code)` — `av_strerror` text for a return code, as a heap
  string; a code with no text becomes `FFmpeg error 0x…`.
- `ffmpeg_open_decoder(ff, fmt, stream, codec)` — context for a stream: allocate a
  context, copy the stream parameters, open it. `codec` NULL means FFmpeg's own choice.
  NULL plus a last-error message when any step fails.
- `test_ffmpeg_capture_logs(on)` — swaps in a log callback that appends every message
  of `AV_LOG_ERROR` or worse to a buffer, and `test_ffmpeg_log_text()` returns it
  (caller frees). Off, the default callback is restored and the log goes to stdout.

`--preload-ffmpeg-dlls` on the command line runs `ffmpeg_require()` and exits; the
OS link cache is cold after every build, and this warms it before the suite runs
(`test.bat`).

## Hardware decoding entry points

The binding also resolves `avcodec_find_decoder_by_name`, `avcodec_get_hw_config`,
`av_hwdevice_ctx_create`, `av_hwframe_transfer_data` and `av_pix_fmt_desc_get` - the
functions `src/app/video_decoder.c` needs to pick a vendor decoder or attach a hwaccel
device. doc/video.md.

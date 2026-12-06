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
singleton, so a later `ffmpeg_require()` starts over.

A handed-out `LibFFmpeg` is complete: every handle and every function pointer is
filled before the object is returned, so a user never tests an entry point.

## The five modules

`build.bat` copies `avutil-61.dll`, `swresample-7.dll`, `swscale-10.dll`,
`avcodec-63.dll` and `avformat-63.dll` next to the executable. `ffmpeg_require()`
names them exactly: a bare name passed to `LoadLibraryW` is looked up in the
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
- `ffmpeg_open_decoder(ff, fmt, stream)` — context for a stream: find the decoder,
  allocate a context, copy the stream parameters, open it. NULL plus a last-error
  message when any step fails.

`--preload-ffmpeg-dlls` on the command line runs `ffmpeg_require()` and exits; the
OS link cache is cold after every build, and this warms it before the suite runs
(`test.bat`).

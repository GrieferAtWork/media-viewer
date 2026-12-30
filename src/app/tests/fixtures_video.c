#include "../definc.h"

#include "fixtures.h"
#include "fixtures_video.h"
#include "test_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <windows.h>

#include "../util.h"

/* --------------------------------------------------------------------------
 * fixtures_video.c - video fixtures built by ffmpeg.exe, which build.bat copies
 * next to the executable.

 * The picture: frame f is flat, its colour fixture_frame_colour(f). FFV1 keeps
 * it lossless, so the decoded pixels are those values exactly.
 * The sound: one channel of pcm_s16le, fixture_audio_sample(i) per sample -
 * 8192 for a half second, 24576 for the next, alternating. Both are exact
 * binary fractions of 1/2^k, so no rounding happens on the way in or out.
 * doc/video.md.
 * -------------------------------------------------------------------------- */

void fixture_frame_colour(int frame, int* r, int* g, int* b)
{
    app_assert(r != NULL);
    app_assert(g != NULL);
    app_assert(b != NULL);

    *r = (frame * 53 + 41) & 0xFF;
    *g = (frame * 89 + 71) & 0xFF;
    *b = (frame * 37 + 103) & 0xFF;
}

int fixture_audio_sample(int index, int sample_rate)
{
    app_assert(sample_rate > 0);
    app_assert(index >= 0);

    int half_second = index * 2 / sample_rate;
    return (half_second % 2) ? 24576 : 8192;
}

/* true when the fixture file is already on disk. Video fixtures are static, so
 * an existing one is reused and ffmpeg.exe is not run for it. */
static bool fixture_file_present(const char* name)
{
    app_assert(name != NULL);

    char* path = fixture_path(name);
    wchar_t* wide = wide_from_utf8(path);
    DWORD attr = GetFileAttributesW(wide);
    free(wide);
    free(path);

    return attr != INVALID_FILE_ATTRIBUTES;
}

/* ffmpeg.exe with `args`; its output goes to build\selftest\ffmpeg.log instead
 * of the console. false when the process could not run or reported an error. */
bool fixture_run_ffmpeg(const char* args)
{
    app_assert(args != NULL);
    char *final_args = heap_format("ffmpeg.exe -y %s", args); /* -y: always overwrite files */
    if (!final_args) { util_set_error("failed to construct cli"); return false; }

    char* dir = heap_module_dir();
    wchar_t* dir_w = wide_from_utf8(dir);
    char* exe = heap_join_path(dir, "ffmpeg.exe");
    free(dir);

    char* log = heap_join_path(selftest_dir(), "ffmpeg.log");
    wchar_t* log_w = wide_from_utf8(log);
    HANDLE out = CreateFileW(log_w, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL,
                             CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    free(log_w);

    STARTUPINFOW si;
    memset(&si, 0, sizeof(si));
    si.cb = sizeof(si);
    if (out != INVALID_HANDLE_VALUE) {
        si.dwFlags    = STARTF_USESTDHANDLES;
        si.hStdOutput = out;
        si.hStdError  = out;
    }

    wchar_t* exe_w  = wide_from_utf8(exe);
    wchar_t* args_w = wide_from_utf8(final_args);
    free(final_args);

    PROCESS_INFORMATION pi;
    bool started = CreateProcessW(exe_w, args_w, NULL, NULL, TRUE,
                                  CREATE_NO_WINDOW, NULL, dir_w, &si, &pi);
    free(dir_w);
    free(exe_w);
    free(args_w);
    free(exe);

    int code = 1;
    if (started) {
        gle_warnif(WaitForSingleObject(pi.hProcess, 20000) == WAIT_FAILED);
        DWORD exit_code = 1;
        gle_warnif(!GetExitCodeProcess(pi.hProcess, &exit_code));
        code = (int)exit_code;
        gle_warnif(!CloseHandle(pi.hThread));
        gle_warnif(!CloseHandle(pi.hProcess));
    }
    if (out != INVALID_HANDLE_VALUE) gle_warnif(!CloseHandle(out));

    if (!started) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not run ffmpeg.exe (error %s)", why);
        free(why);
        return false;
    }
    if (code != 0) {
        size_t len = 0;
        char* why = heap_read_file(log, &len);
        util_set_error("ffmpeg.exe exited with %d: %s", code, why && *why ? why : "no output");
        free(why);
        free(log);
        return false;
    }
    free(log);
    return true;
}

/* "frame N" is the frame number ffmpeg's geq filter sees. Commas inside a lavfi
 * option are escaped so the filter graph parser does not split on them. */
static char* video_source(int w, int h, int fps)
{
    return heap_format("-f lavfi -i \"nullsrc=s=%dx%d:r=%d,format=rgb24,"
                       "geq=r='mod(N*53+41\\,256)':g='mod(N*89+71\\,256)':b='mod(N*37+103\\,256)'\"",
                       w, h, fps);
}

static char* audio_source(int sample_rate, double duration)
{
    /* Two identical expressions: aevalsrc makes one channel per expression, so the
     * stream is stereo and the app's converter is a plain passthrough. `n` is the
     * sample index, so the level flips every half second. */
    char* flip = heap_format("0.25+0.5*mod(floor(n/%d)\\,2)", sample_rate / 2);
    char* source = heap_format("%s|%s", flip, flip);
    free(flip);
    char* args = heap_format("-f lavfi -i \"aevalsrc=%s:sample_rate=%d:duration=%g\"",
                             source, sample_rate, duration);
    free(source);
    return args;
}

bool fixture_write_video(const char* name, int w, int h, int frames, int fps, int sample_rate)
{
    app_assert(name != NULL);
    app_assert(w > 0 && h > 0 && frames > 0 && fps > 0);
    if (fixture_file_present(name)) return true;

    char* out    = fixture_path(name);
    char* source = video_source(w, h, fps);
    char* args;

    if (sample_rate > 0) {
        char* sound = audio_source(sample_rate, (double)frames / (double)fps);
        args   = heap_format("%s %s -frames:v %d -c:v ffv1 -c:a pcm_s16le \"%s\"",
                             source, sound, frames, out);
        free(sound);
    } else {
        args = heap_format("%s -frames:v %d -c:v ffv1 \"%s\"", source, frames, out);
    }

    bool ok = fixture_run_ffmpeg(args);
    free(args);
    free(source);
    free(out);
    return ok;
}

/* A lossless FFV1 video whose sound is one second of PCM starting at
 * `audio_start_ms` inside the timeline, muxed with no interleaving delay: every
 * audio packet sits in the file after the picture packets that precede it on the
 * timeline. `audio_start_ms` must leave a second of room inside the video. */
bool fixture_write_video_audio_last(const char* name, int w, int h, int frames, int fps,
                                    int sample_rate, int audio_start_ms)
{
    app_assert(name != NULL);
    app_assert(w > 0 && h > 0 && frames > 0 && fps > 0);
    app_assert(sample_rate > 0);
    app_assert(audio_start_ms >= 0);
    app_assert((double)audio_start_ms + 1000.0 <= (double)frames * 1000.0 / fps);
    if (fixture_file_present(name)) return true;

    char* out    = fixture_path(name);
    char* source = video_source(w, h, fps);
    char* sound  = audio_source(sample_rate, 1.0);
    char* args   = heap_format("%s -itsoffset %d %s -frames:v %d -c:v ffv1 -g 1 -c:a pcm_s16le "
                               "-max_interleave_delta 0 \"%s\"",
                               source, audio_start_ms / 1000, sound, frames, out);

    bool ok = fixture_run_ffmpeg(args);
    free(args);
    free(sound);
    free(source);
    free(out);
    return ok;
}

/* Band `band` of frame `frame` in a fixture from fixture_write_video_bands: grey,
 * so the subsampled chroma is neutral and the decoded band colour is exact. */
void fixture_band_colour(int frame, int band, int* r, int* g, int* b)
{
    app_assert(r != NULL);
    app_assert(g != NULL);
    app_assert(b != NULL);

    *r = *g = *b = (frame * 53 + 41 + band * 60) & 0xFF;
}

/* A lossless FFV1 yuv420p video whose frames are split into horizontal bands of
 * `split` rows, each band a flat grey of its own. */
bool fixture_write_video_container(const char* name, int w, int h, int frames, int fps,
                                   const char* codec)
{
    app_assert(name != NULL);
    app_assert(w > 0 && h > 0 && frames > 0 && fps > 0);
    if (fixture_file_present(name)) return true;

    char* out    = fixture_path(name);
    char* source = video_source(w, h, fps);
    char* args;

    if (codec)
        args = heap_format("%s -frames:v %d -c:v %s \"%s\"", source, frames, codec, out);
    else
        args = heap_format("%s -frames:v %d \"%s\"", source, frames, out);

    bool ok = fixture_run_ffmpeg(args);
    free(args);
    free(source);
    free(out);
    return ok;
}

bool fixture_write_video_bands(const char* name, int w, int h, int frames, int fps, int split)
{
    app_assert(name != NULL);
    app_assert(w > 0 && h > 0 && frames > 0 && fps > 0);
    app_assert(split > 0 && split < h);
    if (fixture_file_present(name)) return true;

    char* out  = fixture_path(name);
    char* src  = heap_format("-f lavfi -i \"nullsrc=s=%dx%d:r=%d,format=rgb24,"
                             "geq=r='mod(N*53+41+floor(Y/%d)*60\\,256)':"
                             "g='mod(N*53+41+floor(Y/%d)*60\\,256)':"
                             "b='mod(N*53+41+floor(Y/%d)*60\\,256)'\"",
                             w, h, fps, split, split, split);
    char* args = heap_format("%s -frames:v %d -c:v ffv1 -pix_fmt yuv420p \"%s\"",
                             src, frames, out);

    bool ok = fixture_run_ffmpeg(args);
    free(args);
    free(src);
    free(out);
    return ok;
}

bool fixture_write_video_tiles(const char* name, int w, int h, int frames, int fps,
                               int tile, const char* codec)
{
    app_assert(name != NULL);
    app_assert(w > 0 && h > 0 && frames > 0 && fps > 0 && tile > 0 && codec != NULL);
    if (fixture_file_present(name)) return true;

    char* out  = fixture_path(name);
    char* src  = heap_format("-f lavfi -i \"nullsrc=s=%dx%d:r=%d,format=rgb24,"
                             "geq=r='mod(floor(X/%d)*60+floor(Y/%d)*40\\,256)':"
                             "g='mod(floor(X/%d)*60+floor(Y/%d)*40\\,256)':"
                             "b='mod(floor(X/%d)*60+floor(Y/%d)*40\\,256)'\"",
                             w, h, fps, tile, tile, tile, tile, tile, tile);
    char* args = heap_format("%s -frames:v %d -c:v %s -pix_fmt yuv420p \"%s\"",
                             src, frames, codec, out);

    bool ok = fixture_run_ffmpeg(args);
    free(args);
    free(src);
    free(out);
    return ok;
}

bool fixture_write_video_broken(const char* name, int w, int h, int frames, int fps,
                                size_t keep_bytes)
{
    app_assert(name != NULL);
    if (fixture_file_present(name)) return true;

    char* whole = fixture_path("_video_whole.mkv");
    if (!fixture_write_video("_video_whole.mkv", w, h, frames, fps, 48000)) {
        free(whole);
        return false;
    }

    size_t len = 0;
    char* data = heap_read_file(whole, &len);
    free(whole);
    if (!data) { util_set_error("the video fixture could not be read back"); return false; }

    bool ok = fixture_write_raw(name, data, keep_bytes < len ? keep_bytes : len);
    free(data);
    return ok;
}

/* 10 frames at 10 fps: one second of picture and of sound. */
DEFINE_REQUIRE_FIXTURE(require_fixture_video10_mkv)
{
    if (!fixture_write_video("video10.mkv", 32, 24, 10, 10, 48000))
        printf("[fixtures] video10.mkv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_av_mkv)
{
    if (!fixture_write_video("video_av.mkv", 32, 24, 10, 10, 48000))
        printf("[fixtures] video_av.mkv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_noaudio_mkv)
{
    if (!fixture_write_video("video_noaudio.mkv", 32, 24, 10, 10, 0))
        printf("[fixtures] video_noaudio.mkv: %s\n", util_last_error());
}

/* 60 frames at 30 fps with one second of PCM starting at 1000 ms: the whole
 * sound lies past the first half of the picture's packets. */
DEFINE_REQUIRE_FIXTURE(require_fixture_audio_last_mkv)
{
    if (!fixture_write_video_audio_last("audio_last.mkv", 32, 24, 60, 30, 48000, 1000))
        printf("[fixtures] audio_last.mkv: %s\n", util_last_error());
}

/* 24 frames at 24 fps, no audio: the frame interval is not a whole number of
 * milliseconds. */
DEFINE_REQUIRE_FIXTURE(require_fixture_video_24fps_mkv)
{
    if (!fixture_write_video("video_24fps.mkv", 32, 24, 24, 24, 0))
        printf("[fixtures] video_24fps.mkv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_long_mkv)
{
    /* 600 frames: far more than the lookahead can ever hold, so decoding it
     * proves the pipeline streams instead of buffering the file. */
    if (!fixture_write_video("video_long.mkv", 64, 48, 600, 10, 48000))
        printf("[fixtures] video_long.mkv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_100s_mkv)
{
    /* 1000 frames at 10 fps: 100 seconds. Its seek bar spans more than 65535,
     * the largest thumb position WM_HSCROLL can carry. */
    if (!fixture_write_video("video_100s.mkv", 32, 24, 1000, 10, 0))
        printf("[fixtures] video_100s.mkv: %s\n", util_last_error());
}

/* Ten h264 frames: the codec whose hardware decoder sits on the same device as
 * the media pane. */
DEFINE_REQUIRE_FIXTURE(require_fixture_video_h264_mkv)
{
    if (!fixture_write_video_container("video_h264.mkv", 32, 24, 10, 10, "libopenh264"))
        printf("[fixtures] video_h264.mkv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_bands_mkv)
{
    /* Subsampled chroma: three eight-row bands, so a view clipped at the top
     * can be checked for the rows it actually read. */
    if (!fixture_write_video_bands("video_bands.mkv", 32, 24, 10, 10, 8))
        printf("[fixtures] video_bands.mkv: %s\n", util_last_error());
}

/* H.264 tiles: the picture the device's own decoder can take, big enough that a
 * pane half the window cannot hold it whole. */
DEFINE_REQUIRE_FIXTURE(require_fixture_video_tiles_h264_mkv)
{
    if (!fixture_write_video_tiles("video_tiles_h264.mkv", 320, 240, 10, 10, 8, "libopenh264"))
        printf("[fixtures] video_tiles_h264.mkv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_video_tiles_txt)
{
    fixture_write_txt("video_tiles_h264.txt", "the tiled picture's description\n");
}

/* A real file for every container the format table routes to FFmpeg. */
DEFINE_REQUIRE_FIXTURE(require_fixture_container_webm)
{
    if (!fixture_write_video_container("container.webm", 32, 24, 10, 10, NULL))
        printf("[fixtures] container.webm: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_container_m4v)
{
    if (!fixture_write_video_container("container.m4v", 32, 24, 10, 10, NULL))
        printf("[fixtures] container.m4v: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_container_wmv)
{
    if (!fixture_write_video_container("container.wmv", 32, 24, 10, 10, NULL))
        printf("[fixtures] container.wmv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_container_mpg)
{
    if (!fixture_write_video_container("container.mpg", 32, 24, 10, 10, "mpeg2video"))
        printf("[fixtures] container.mpg: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_container_m2ts)
{
    if (!fixture_write_video_container("container.m2ts", 32, 24, 10, 10, NULL))
        printf("[fixtures] container.m2ts: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_container_ts)
{
    if (!fixture_write_video_container("container.ts", 32, 24, 10, 10, NULL))
        printf("[fixtures] container.ts: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_container_ogv)
{
    if (!fixture_write_video_container("container.ogv", 32, 24, 10, 10, NULL))
        printf("[fixtures] container.ogv: %s\n", util_last_error());
}

DEFINE_REQUIRE_FIXTURE(require_fixture_broken_mkv)
{
    /* A real MKV whose container is cut off: FFmpeg reports the failure itself. */
    if (!fixture_write_video_broken("broken.mkv", 32, 24, 10, 10, 256))
        printf("[fixtures] broken.mkv: %s\n", util_last_error());
}

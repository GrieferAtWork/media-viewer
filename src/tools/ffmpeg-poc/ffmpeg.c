/*
 * ffmpeg.c - locating, loading and binding the FFmpeg DLLs.
 */
#include "ffmpeg.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* First file in `dir` matching "<stem>-*.dll"; `out` receives its full path. */
static bool find_dll(const wchar_t *dir, const wchar_t *stem, wchar_t *out, size_t out_cap)
{
    wchar_t pattern[512];
    _snwprintf(pattern, sizeof pattern, L"%s\\%s-*.dll", dir, stem);

    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return false;
    _snwprintf(out, out_cap, L"%s\\%s", dir, fd.cFileName);
    FindClose(h);
    return true;
}

bool locate_ffmpeg_bin(wchar_t *out, size_t out_cap, const wchar_t *override)
{
    wchar_t exe[MAX_PATH];
    wchar_t cand[4][MAX_PATH];

    GetModuleFileNameW(NULL, exe, MAX_PATH);
    wchar_t *slash = wcsrchr(exe, L'\\');
    if (slash) *slash = L'\0';

    cand[0][0] = L'\0';
    if (override) _snwprintf(cand[0], MAX_PATH, L"%s", override);
    _snwprintf(cand[1], MAX_PATH, L"%s", exe);
    _snwprintf(cand[2], MAX_PATH, L"%s\\..\\..\\src\\external\\FFmpeg\\bin", exe);
    _snwprintf(cand[3], MAX_PATH, L"src\\external\\FFmpeg\\bin");

    for (int i = 0; i < 4; i++) {
        wchar_t probe[MAX_PATH];
        if (cand[i][0] && find_dll(cand[i], L"avcodec", probe, sizeof probe)) {
            wchar_t full[MAX_PATH];
            if (GetFullPathNameW(cand[i], sizeof full, full, NULL))
                _snwprintf(out, out_cap, L"%s", full);
            else
                _snwprintf(out, out_cap, L"%s", cand[i]);
            return true;
        }
    }
    return false;
}

static void *ff_symbol(HMODULE mod, const char *name)
{
    void *p = mod ? GetProcAddress(mod, name) : NULL;
    if (!p) printf("[error] symbol %s not found in the loaded DLLs\n", name);
    return p;
}

static bool load_dll(Ffmpeg *ff, const wchar_t *bindir, const wchar_t *stem, HMODULE *out)
{
    wchar_t path[MAX_PATH];
    if (!find_dll(bindir, stem, path, sizeof path)) {
        printf("[error] %S-*.dll not found in %S\n", stem, bindir);
        return false;
    }
    *out = LoadLibraryW(path);
    if (!*out) {
        printf("[error] could not load %S (Win32 error %lu)\n", path, GetLastError());
        return false;
    }
    printf("[info] loaded %S\n", path);
    return true;
}

bool load_ffmpeg(Ffmpeg *ff, const wchar_t *bindir)
{
    /* avcodec/avformat import avutil and swresample, so those are loaded first. */
    if (!load_dll(ff, bindir, L"avutil",      &ff->avutil))      return false;
    if (!load_dll(ff, bindir, L"swresample",  &ff->swresample))  return false;
    if (!load_dll(ff, bindir, L"swscale",     &ff->swscale))     return false;
    if (!load_dll(ff, bindir, L"avcodec",     &ff->avcodec))     return false;
    if (!load_dll(ff, bindir, L"avformat",    &ff->avformat))    return false;

    int missing = 0, bound = 0;
#define FF_BIND(name, module) \
    do { ff->name = (ffmpeg_##name) ff_symbol(module, #name); \
         if (ff->name) bound++; else missing++; } while (0)

    FF_BIND(av_log_set_level,              ff->avutil);
    FF_BIND(av_strerror,                   ff->avutil);
    FF_BIND(av_frame_alloc,                ff->avutil);
    FF_BIND(av_frame_free,                 ff->avutil);
    FF_BIND(avcodec_find_decoder,          ff->avcodec);
    FF_BIND(avcodec_alloc_context3,        ff->avcodec);
    FF_BIND(avcodec_parameters_to_context, ff->avcodec);
    FF_BIND(avcodec_open2,                 ff->avcodec);
    FF_BIND(avcodec_free_context,          ff->avcodec);
    FF_BIND(avcodec_send_packet,           ff->avcodec);
    FF_BIND(avcodec_receive_frame,         ff->avcodec);
    FF_BIND(avcodec_flush_buffers,         ff->avcodec);
    FF_BIND(av_packet_alloc,               ff->avcodec);
    FF_BIND(av_packet_ref,                 ff->avcodec);
    FF_BIND(av_packet_unref,               ff->avcodec);
    FF_BIND(av_packet_free,                ff->avcodec);
    FF_BIND(avformat_open_input,           ff->avformat);
    FF_BIND(avformat_find_stream_info,     ff->avformat);
    FF_BIND(av_read_frame,                 ff->avformat);
    FF_BIND(avformat_seek_file,            ff->avformat);
    FF_BIND(avformat_close_input,          ff->avformat);
    FF_BIND(swr_alloc_set_opts2,          ff->swresample);
    FF_BIND(swr_init,                     ff->swresample);
    FF_BIND(swr_get_out_samples,          ff->swresample);
    FF_BIND(swr_convert,                  ff->swresample);
    FF_BIND(swr_free,                     ff->swresample);
    FF_BIND(sws_getContext,                ff->swscale);
    FF_BIND(sws_scale,                     ff->swscale);
    FF_BIND(sws_freeContext,               ff->swscale);
#undef FF_BIND

    if (missing) { printf("[error] %d symbol(s) missing\n", missing); return false; }
    printf("[info] bound %d FFmpeg functions\n", bound);
    return true;
}

AVCodecContext *open_decoder(const Ffmpeg *ff, const AVFormatContext *fmt, int stream)
{
    const AVCodec *codec = ff->avcodec_find_decoder(fmt->streams[stream]->codecpar->codec_id);
    if (!codec) {
        printf("[error] no decoder for stream %d (codec id %d)\n",
               stream, (int)fmt->streams[stream]->codecpar->codec_id);
        return NULL;
    }

    AVCodecContext *ctx = ff->avcodec_alloc_context3(codec);
    if (!ctx ||
        ff->avcodec_parameters_to_context(ctx, fmt->streams[stream]->codecpar) < 0 ||
        ff->avcodec_open2(ctx, codec, NULL) < 0) {
        printf("[error] could not open the decoder for stream %d\n", stream);
        if (ctx) ff->avcodec_free_context(&ctx);
        return NULL;
    }
    printf("[info] stream %d decoded by %s\n", stream, codec->name);
    return ctx;
}

void ff_error(const Ffmpeg *ff, int code)
{
    char buf[128] = "";
    if (ff->av_strerror && ff->av_strerror(code, buf, sizeof buf) != 0) buf[0] = '\0';
    printf("[error] FFmpeg error 0x%08x%s%s\n", (unsigned)code, buf[0] ? ": " : "", buf);
}

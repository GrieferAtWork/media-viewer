#include "definc.h"

#include "ffmpeg.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

/* --------------------------------------------------------------------------
   The FFmpeg binding singleton. Nothing is linked against FFmpeg:
   ffmpeg_require() LoadLibrarys the five modules that build.bat copies next to
   the executable and resolves every entry point the app uses. doc/ffmpeg.md.
   -------------------------------------------------------------------------- */

static LibFFmpeg g_ffmpeg;              /* the singleton: handles and pointers */
static bool      g_ffmpeg_bound = false;
static SRWLOCK   g_ffmpeg_lock;         /* zero-initialised SRWLOCK is initialised */

/* A bare name: LoadLibraryW looks in the executable's own directory first,
   which is where the FFmpeg DLLs sit. */
static bool load_module(const wchar_t* name, HMODULE* out)
{
    *out = LoadLibraryW(name);
    if (!*out) {
        char* why = win_error_text(GetLastError());
        util_set_error("FFmpeg's %ls is missing next to the executable (Win32 error %s)",
                       name, why);
        free(why);
        return false;
    }
    return true;
}

static bool bind_one(LibFFmpeg* ff, HMODULE module, const char* name, void** out)
{
    void* p = GetProcAddress(module, name);
    if (!p) {
        util_set_error("FFmpeg symbol %s is missing from the loaded DLLs", name);
        return false;
    }
    *out = p;
    return true;
}

#define FF_BIND(name, module) \
    if (!bind_one(ff, module, #name, (void**)&ff->name)) return false

static bool bind_all(LibFFmpeg* ff)
{
    FF_BIND(av_log_set_level,              ff->avutil);
    FF_BIND(av_log_set_callback,           ff->avutil);
    FF_BIND(av_log_default_callback,       ff->avutil);
    FF_BIND(av_strerror,                   ff->avutil);
    FF_BIND(av_frame_alloc,                ff->avutil);
    FF_BIND(av_frame_free,                 ff->avutil);
    FF_BIND(av_pix_fmt_desc_get,           ff->avutil);
    FF_BIND(av_hwdevice_ctx_create,        ff->avutil);
    FF_BIND(av_hwframe_transfer_data,      ff->avutil);
    FF_BIND(avcodec_find_decoder,          ff->avcodec);
    FF_BIND(avcodec_find_decoder_by_name,  ff->avcodec);
    FF_BIND(avcodec_get_hw_config,         ff->avcodec);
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
    FF_BIND(av_find_best_stream,           ff->avformat);
    FF_BIND(av_read_frame,                 ff->avformat);
    FF_BIND(avformat_seek_file,            ff->avformat);
    FF_BIND(avformat_close_input,          ff->avformat);
    FF_BIND(av_guess_frame_rate,           ff->avformat);
    FF_BIND(swr_alloc_set_opts2,           ff->swresample);
    FF_BIND(swr_init,                      ff->swresample);
    FF_BIND(swr_get_out_samples,           ff->swresample);
    FF_BIND(swr_convert,                   ff->swresample);
    FF_BIND(swr_free,                      ff->swresample);
    FF_BIND(sws_getContext,                ff->swscale);
    FF_BIND(sws_scale,                     ff->swscale);
    FF_BIND(sws_freeContext,               ff->swscale);
    return true;
}

static void unload_all(LibFFmpeg* ff)
{
    /* avformat and avcodec import the others, so they go first. */
    if (ff->avformat)    gle_warnif(!FreeLibrary(ff->avformat));
    if (ff->avcodec)     gle_warnif(!FreeLibrary(ff->avcodec));
    if (ff->swscale)     gle_warnif(!FreeLibrary(ff->swscale));
    if (ff->swresample)  gle_warnif(!FreeLibrary(ff->swresample));
    if (ff->avutil)      gle_warnif(!FreeLibrary(ff->avutil));
    memset(ff, 0, sizeof(*ff));
}

LibFFmpeg* ffmpeg_require(void)
{
    AcquireSRWLockExclusive(&g_ffmpeg_lock);

    if (!g_ffmpeg_bound) {
        /* avcodec and avformat import avutil, swresample and swscale: load them
           in that order. */
        bool ok = load_module(L"avutil-61.dll",      &g_ffmpeg.avutil)      &&
                  load_module(L"swresample-7.dll",  &g_ffmpeg.swresample)  &&
                  load_module(L"swscale-10.dll",    &g_ffmpeg.swscale)     &&
                  load_module(L"avcodec-63.dll",    &g_ffmpeg.avcodec)     &&
                  load_module(L"avformat-63.dll",   &g_ffmpeg.avformat)    &&
                  bind_all(&g_ffmpeg);
        if (ok) {
            g_ffmpeg.av_log_set_level(AV_LOG_ERROR);
            g_ffmpeg_bound = true;
        } else {
            unload_all(&g_ffmpeg);
        }
    }

    LibFFmpeg* result = g_ffmpeg_bound ? &g_ffmpeg : NULL;
    ReleaseSRWLockExclusive(&g_ffmpeg_lock);
    return result;
}

void ffmpeg_shutdown(void)
{
    AcquireSRWLockExclusive(&g_ffmpeg_lock);
    if (g_ffmpeg_bound) {
        unload_all(&g_ffmpeg);
        g_ffmpeg_bound = false;
    }
    ReleaseSRWLockExclusive(&g_ffmpeg_lock);
}

char* ffmpeg_error_text(const LibFFmpeg* ff, int code)
{
    app_assert(ff != NULL);
    app_assert(ff->av_strerror != NULL);

    char buf[256];
    buf[0] = '\0';
    if (ff->av_strerror(code, buf, sizeof buf) != 0) buf[0] = '\0';
    if (!buf[0]) return heap_format("FFmpeg error 0x%08x", (unsigned)code);
    return heap_strdup(buf);
}

AVCodecContext* ffmpeg_open_decoder(const LibFFmpeg* ff, const AVFormatContext* fmt,
                                    int stream, const AVCodec* codec)
{
    app_assert(ff != NULL);
    app_assert(fmt != NULL);
    app_assert(stream >= 0);
    app_assert((unsigned)stream < (unsigned)fmt->nb_streams);

    const AVCodecParameters* par = fmt->streams[stream]->codecpar;
    if (!codec) codec = ff->avcodec_find_decoder(par->codec_id);
    if (!codec) {
        util_set_error("no FFmpeg decoder for stream %d (codec id %d)",
                       stream, (int)par->codec_id);
        return NULL;
    }

    AVCodecContext* ctx = ff->avcodec_alloc_context3(codec);
    if (!ctx) {
        util_set_error("could not allocate the decoder for stream %d", stream);
        return NULL;
    }
    if (ff->avcodec_parameters_to_context(ctx, par) < 0 ||
        ff->avcodec_open2(ctx, codec, NULL) < 0) {
        util_set_error("FFmpeg could not open the decoder for stream %d (%s)",
                       stream, codec->name);
        ff->avcodec_free_context(&ctx);
        return NULL;
    }
    return ctx;
}

#ifndef WITHOUT_TESTS
bool test_ffmpeg_loaded(void)   // [lock]
{
    AcquireSRWLockExclusive(&g_ffmpeg_lock);
    bool loaded = g_ffmpeg_bound;
    ReleaseSRWLockExclusive(&g_ffmpeg_lock);
    return loaded;
}

/* FFmpeg's messages collected into a buffer while a test expects an error. */
static Buf  g_log_capture;   // [owned] the messages collected since the capture started

static void collect_av_log(void* obj, int level, const char* fmt, va_list ap)
{
    if (level > AV_LOG_ERROR) return;   /* only what the app would have shown */
    (void)obj;
    char* line = heap_format_v(fmt, ap);
    if (line) {
        buf_append(&g_log_capture, line, strlen(line));
        free(line);
    }
}

void test_ffmpeg_capture_logs(bool on)
{
    LibFFmpeg* ff = ffmpeg_require();
    if (!ff) return;

    if (on) {
        buf_free(&g_log_capture);
        ff->av_log_set_callback(collect_av_log);
    } else {
        ff->av_log_set_callback(ff->av_log_default_callback);
    }
}

char* test_ffmpeg_log_text(void)
{
    char* text = buf_take(&g_log_capture);
    buf_free(&g_log_capture);
    return text;
}
#endif // !WITHOUT_TESTS

#include "definc.h"

#include "video_decoder.h"
#include "window.h"   /* window_bar */
#include "application.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "config.h"
#include "render.h"
#include <libavutil/hwcontext_d3d11va.h>
#include "util.h"

/* --------------------------------------------------------------------------
 * The FFmpeg side of a video: the container, its decoders and the frame and PCM
 * buffers the loader thread fills up to the lookahead horizon. A hardware decoder
 * that keeps its frames on the GPU is brought back to memory before the pixels
 * are converted. doc/video.md.

 * All of it runs on the media item's loader thread: the decoder state belongs to
 * it. Video._lock guards the buffers the UI thread reads; the helpers below take
 * it themselves or run while the caller holds it.
 * -------------------------------------------------------------------------- */

/* ---------------------------------------------------------------- timing */

static int64_t pts_to_ms(int64_t pts, AVRational tb)
{
    if (pts == AV_NOPTS_VALUE || tb.num <= 0 || tb.den <= 0) return 0;
    return (int64_t)((double)pts * tb.num * 1000.0 / tb.den);
}

static int64_t ms_to_pts(int64_t ms, AVRational tb)
{
    if (tb.num <= 0 || tb.den <= 0) return 0;
    return (int64_t)((double)ms * tb.den / (1000.0 * tb.num));
}

static int64_t container_duration_ms(const AVFormatContext* fmt)
{
    int64_t best = 0;
    if (fmt->duration > 0) best = fmt->duration * 1000 / AV_TIME_BASE;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; ++i) {
        int64_t ms = pts_to_ms(fmt->streams[i]->duration, fmt->streams[i]->time_base);
        if (ms > best) best = ms;
    }
    return best;
}

static int64_t earliest_start_ms(const AVFormatContext* fmt)
{
    int64_t best = INT64_MAX;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; ++i) {
        int64_t st = pts_to_ms(fmt->streams[i]->start_time, fmt->streams[i]->time_base);
        if (st < best) best = st;
    }
    return best == INT64_MAX ? 0 : best;
}

/* The stream's frame rate; 0/0 when the container says nothing. */
static AVRational stream_fps(const Decoder* d)
{
    app_assert(d != NULL);
    AVRational fps = d->_ff->av_guess_frame_rate(d->_fmt, d->_fmt->streams[d->_vstream], NULL);
    if (fps.num <= 0 || fps.den <= 0) fps = d->_fmt->streams[d->_vstream]->r_frame_rate;
    return fps;
}

/* The spacing between frames, rounded down. A position that overtakes a frame's
 * display time skips that frame rather than showing it twice, so the interval
 * never rounds up: 60 fps is 16 ms, not 17. */
static int frame_delay_ms(const Decoder* d)
{
    AVRational fps = stream_fps(d);
    if (fps.num <= 0 || fps.den <= 0) return 40;      /* 25 fps */
    int ms = (int)(1000.0 * fps.den / fps.num);
    return ms < 1 ? 1 : ms;
}

/* Display time of frame `index` of a stream that carries no timestamps. */
static int64_t frame_time_ms(const Decoder* d, int64_t index)
{
    AVRational fps = stream_fps(d);
    if (fps.num <= 0 || fps.den <= 0) return index * 40;
    return (int64_t)((double)index * fps.den * 1000.0 / fps.num);
}

/* ----------------------------------------------------------- frame buffer */

static bool frames_reserve(Video* v, int need)   /* caller holds _lock */
{
    app_assert(v != NULL);
    if (need <= v->_frame_space) return true;

    int space = v->_frame_space > 0 ? v->_frame_space : 8;
    while (space < need) space *= 2;

    VideoFrame* grown = (VideoFrame*)realloc(v->_frames, (size_t)space * sizeof(VideoFrame));
    if (!grown) return false;
    memset(grown + v->_frame_space, 0, (size_t)(space - v->_frame_space) * sizeof(VideoFrame));
    v->_frames = grown;
    v->_frame_space = space;
    return true;
}

void frames_clear(Video* video)   /* caller holds _lock */
{
    Video* v = video;
    app_assert(v != NULL);
    for (int i = 0; i < v->_frame_count; ++i) v->_ffmpeg->av_frame_free(&v->_frames[i].frame);
    v->_frame_count = 0;
    v->_shown_ms = -1;   /* nothing decoded since this clear is on the screen */
}

/* One picture straight out of the video decoder, hwaccel surface and all; NULL
 * when the decoder needs more packets or is done. */
static AVFrame* receive_raw_frame(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;
    AVFrame* frame = ff->av_frame_alloc();
    if (!frame) { util_set_error("out of memory for a video frame"); return NULL; }

    if (ff->avcodec_receive_frame(d->_vcodec, frame) != 0) {
        ff->av_frame_free(&frame);
        return NULL;
    }
    return frame;
}

/* The picture FFmpeg just produced, ready for the UI thread: a hwaccel frame is
 * copied back to memory. `frame` is consumed either way; NULL when nothing came
 * out of the decoder. */
static AVFrame* take_video_frame(Decoder* d, AVFrame* frame)
{
    const LibFFmpeg* ff = d->_ff;
    if (!frame) return NULL;
    const AVPixFmtDescriptor* desc = ff->av_pix_fmt_desc_get((enum AVPixelFormat)frame->format);

    if (!desc || !(desc->flags & AV_PIX_FMT_FLAG_HWACCEL)) return frame;

    /* The pane's device is the decoding device: a D3D11 frame is drawn straight
     * from the surface the decoder wrote, with no copy back to memory. */
    if (d->_gpu && frame->format == (int)AV_PIX_FMT_D3D11) return frame;

    AVFrame* mem = ff->av_frame_alloc();
    if (!mem) {
        ff->av_frame_free(&frame);
        util_set_error("out of memory for the frame transfer");
        return NULL;
    }
    if (ff->av_hwframe_transfer_data(mem, frame, 0) < 0) {
        ff->av_frame_free(&mem);
        ff->av_frame_free(&frame);
        util_set_error("the hardware decoder could not hand over the frame");
        return NULL;
    }
    /* The transfer moves pixels only, so the picture's own properties - its
     * display time above all - still live on the hwframe. */
    ff->av_frame_copy_props(mem, frame);
    ff->av_frame_free(&frame);
    return mem;
}

/* One received picture, copied back to memory when it is on a surface; NULL when
 * the decoder needs more packets or is done. */
static AVFrame* receive_video_frame(Decoder* d)
{
    return take_video_frame(d, receive_raw_frame(d));
}

/* `frame` joins the queue and becomes owned by it. Its display time is `stamp_ms`,
 * or its own pts when that is negative. */
static void push_frame(Decoder* d, AVFrame* frame, int64_t stamp_ms)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    if (!frame) return;

    AcquireSRWLockExclusive(&v->_lock);

    /* With `_seek_ms` pending the round's pictures are pre-seek: they are dropped,
     * so the queue only ever holds frames of the seeked position. */
    if (v->_seek_ms >= 0) {
        ReleaseSRWLockExclusive(&v->_lock);
        ff->av_frame_free(&frame);
        return;
    }

    int64_t when = stamp_ms;
    if (when < 0) {
        if (frame->pts != AV_NOPTS_VALUE)
            when = pts_to_ms(frame->pts, d->_fmt->streams[d->_vstream]->time_base) - d->_base_ms;
        else
            when = frame_time_ms(d, d->_frames_decoded);
        when += v->_run_ms;   /* frames of a looped run sit on the loop timeline */
    }

    if (frames_reserve(v, v->_frame_count + 1)) {
        v->_frames[v->_frame_count].frame  = frame;
        v->_frames[v->_frame_count].pts_ms = when;
        v->_frame_count++;
        v->_video_to_ms = when;
        d->_frames_decoded++;

        /* Nothing paces a paused item: the UI thread is nudged before the frame
         * is announced, so whoever waits for it also gets the message. */
        if (!v->_playing && when <= v->_play_ms) loader_nudge(v->_loader, LOADER_NUDGE_FRAME);
        gle_warnif(!SetEvent(v->_frames_ready));
    } else {
        ff->av_frame_free(&frame);
    }
    ReleaseSRWLockExclusive(&v->_lock);
}

/* -------------------------------------------------------------- pcm buffer */

static void pcm_append(Video* v, const short* samples, size_t count)   /* caller holds _lock */
{
    app_assert(v != NULL);
    app_assert(samples != NULL);
    if (count == 0) return;

    if (v->_pcm_taken >= v->_pcm.len / 2) {   /* the sink drained the buffer: start over */
        v->_pcm.len = 0;
        v->_pcm_taken = 0;
    }
    buf_append(&v->_pcm, samples, count * 2);
}

size_t pcm_waiting_samples(const Video* video)   /* caller holds _lock */
{
    const Video* v = video;
    app_assert(v != NULL);
    return v->_pcm.len / 2 - v->_pcm_taken;
}

void pcm_clear(Video* video)   /* caller holds _lock */
{
    Video* v = video;
    app_assert(v != NULL);
    v->_pcm.len = 0;
    v->_pcm_taken = 0;
}

/* -------------------------------------------------------------- hardware */

/* FFmpeg's hardware decode ways: a dedicated vendor decoder (a suffix on the
 * stream's codec name) or a hwaccel device on the ordinary decoder. */
typedef struct HWWay {
    int                 choice;          /* the config value that selects it */
    const char*         suffix;          // [0..1] dedicated decoder suffix, NULL for a hwaccel
    enum AVHWDeviceType device;          // [valid_if(!suffix)] the hwaccel device
} HWWay;

/* The order `auto` tries them in: d3d11va first. */
static const HWWay g_hw_ways[] = {
    { HW_D3D11VA, NULL,      AV_HWDEVICE_TYPE_D3D11VA },
    { HW_CUVID,   "cuvid",   AV_HWDEVICE_TYPE_NONE },
    { HW_QSV,     "qsv",     AV_HWDEVICE_TYPE_NONE },
    { HW_AMF,     "amf",     AV_HWDEVICE_TYPE_NONE },
    { HW_CUDA,    NULL,      AV_HWDEVICE_TYPE_CUDA },
    { HW_DXVA2,   NULL,      AV_HWDEVICE_TYPE_DXVA2 },
};

/* The decoder keeps the GPU pixel format whenever the codec can use it. */
static enum AVPixelFormat hw_get_format(struct AVCodecContext* ctx,
                                        const enum AVPixelFormat* avail)
{
    const Decoder* d = (const Decoder*)ctx->opaque;
    for (int i = 0; avail[i] != AV_PIX_FMT_NONE; ++i)
        if (avail[i] == d->_hw_format) return avail[i];
    return avail[0];      /* this stream cannot use the device */
}

/* Context for `codec` on `par`. `device`/`hw_format` (NONE for a plain decoder)
 * attach a hwaccel: libavcodec owns the device from here on. */
static AVCodecContext* open_codec_context(const LibFFmpeg* ff, const AVCodec* codec,
                                          const AVCodecParameters* par, Decoder* d,
                                          enum AVHWDeviceType device, enum AVPixelFormat hw_format)
{
    app_assert(ff != NULL);
    app_assert(codec != NULL);
    app_assert(par != NULL);
    app_assert(d != NULL);

    AVCodecContext* ctx = ff->avcodec_alloc_context3(codec);
    if (!ctx) {
        util_set_error("could not allocate the %s decoder", codec->name);
        return NULL;
    }
    if (ff->avcodec_parameters_to_context(ctx, par) < 0) {
        ff->avcodec_free_context(&ctx);
        util_set_error("FFmpeg could not prepare the %s decoder", codec->name);
        return NULL;
    }

    if (hw_format != AV_PIX_FMT_NONE) {
        AVBufferRef* dev = NULL;
        if (device == AV_HWDEVICE_TYPE_D3D11VA && d->_gpu) {
            /* The device the pane already has: the decoder decodes into surfaces
             * the swap chain draws. FFmpeg releases the interface when the device
             * context is freed, so a reference is added here. */
            dev = ff->av_hwdevice_ctx_alloc(device);
            if (dev) {
                AVHWDeviceContext* base = (AVHWDeviceContext*)dev->data;
                AVD3D11VADeviceContext* hw = (AVD3D11VADeviceContext*)base->hwctx;
                ID3D11Device* device_handle = gpu_device(d->_gpu);
                if (!device_handle) { ff->av_buffer_unref(&dev); dev = NULL; }
                else {
                    device_handle->lpVtbl->AddRef(device_handle);
                    hw->device     = device_handle;
                    hw->lock       = gpu_ffmpeg_lock;
                    hw->unlock     = gpu_ffmpeg_unlock;
                    hw->lock_ctx   = d->_gpu;
                    if (ff->av_hwdevice_ctx_init(dev) < 0) {
                        ff->av_buffer_unref(&dev);
                        device_handle->lpVtbl->Release(device_handle);
                    }
                }
            }
        } else if (ff->av_hwdevice_ctx_create(&dev, device, NULL, NULL, 0) < 0) {
            dev = NULL;
        }
        if (!dev) {
            ff->avcodec_free_context(&ctx);
            util_set_error("this machine has no hardware decoder for %s", codec->name);
            return NULL;
        }
        ctx->hw_device_ctx = dev;
        ctx->opaque        = d;
        ctx->get_format    = hw_get_format;
        d->_hw_format      = hw_format;
    }

    if (ff->avcodec_open2(ctx, codec, NULL) < 0) {
        ff->avcodec_free_context(&ctx);
        util_set_error("FFmpeg could not open the %s decoder", codec->name);
        d->_hw_format = AV_PIX_FMT_NONE;
        return NULL;
    }
    return ctx;
}

/* `way` for the stream's codec, NULL when the machine or the codec cannot do it. */
static AVCodecContext* try_hw_way(const LibFFmpeg* ff, Decoder* d, const AVCodec* sw,
                                  const AVCodecParameters* par, const HWWay* way)
{
    if (way->suffix) {
        char* name = heap_format("%s_%s", sw->name, way->suffix);
        if (!name) return NULL;
        const AVCodec* codec = ff->avcodec_find_decoder_by_name(name);
        free(name);
        if (!codec) return NULL;
        return open_codec_context(ff, codec, par, d, AV_HWDEVICE_TYPE_NONE, AV_PIX_FMT_NONE);
    }

    for (int i = 0; ; ++i) {
        const AVCodecHWConfig* cfg = ff->avcodec_get_hw_config(sw, i);
        if (!cfg) return NULL;
        if (cfg->device_type == way->device &&
            (cfg->methods & AV_CODEC_HW_CONFIG_METHOD_HW_DEVICE_CTX))
            return open_codec_context(ff, sw, par, d, way->device, cfg->pix_fmt);
    }
}

/* The video decoder: the hardware way the config asks for when this codec and this
 * machine support it, the software decoder otherwise. */
static AVCodecContext* open_video_decoder(const LibFFmpeg* ff, Decoder* d,
                                          const AVFormatContext* fmt, int stream)
{
    const AVCodecParameters* par = fmt->streams[stream]->codecpar;
    const AVCodec* sw = ff->avcodec_find_decoder(par->codec_id);
    if (!sw) {
        util_set_error("no FFmpeg decoder for this video");
        return NULL;
    }

    Config* cfg = app_config(d->_video->_app);
    config_rlock(cfg);
    int choice = cfg->video_hw_decode;
    config_runlock(cfg);

    if (choice != HW_NONE) {
        for (int i = 0; i < (int)countof(g_hw_ways); ++i) {
            const HWWay* way = &g_hw_ways[i];
            if (choice != HW_AUTO && way->choice != choice) continue;
            AVCodecContext* ctx = try_hw_way(ff, d, sw, par, way);
            if (ctx) return ctx;
        }
    }
    return open_codec_context(ff, sw, par, d, AV_HWDEVICE_TYPE_NONE, AV_PIX_FMT_NONE);
}

/* ------------------------------------------------------------- the decoder */

static void decoder_publish(Decoder* d)
{
    Video* v = d->_video;
    AcquireSRWLockExclusive(&v->_lock);
    v->_width = d->_vcodec->width;
    v->_height = d->_vcodec->height;
    v->_duration_ms = (int)container_duration_ms(d->_fmt);
    v->_frame_delay_ms = frame_delay_ms(d);
    v->_has_audio = d->_acodec != NULL;
    v->_audio_rate = d->_acodec && d->_acodec->sample_rate > 0 ? d->_acodec->sample_rate : 48000;
    v->_play_ms = 0;
    v->_video_to_ms = -1;
    v->_audio_to_ms = -1;
    v->_audio_end_ms = -1;
    v->_ready = true;
    ReleaseSRWLockExclusive(&v->_lock);
}

static void decoder_fail(Decoder* d, const char* fmt, ...)
{
    Video* v = d->_video;
    char* message = NULL;
    if (fmt && fmt[0]) {
        va_list ap;
        va_start(ap, fmt);
        message = heap_format_v(fmt, ap);
        va_end(ap);
    }

    AcquireSRWLockExclusive(&v->_lock);
    if (message) error_set(&v->_error, "%s", message);
    else         error_set(&v->_error, "unable to decode video \"%s\": no FFmpeg decoder is available",
                           path_basename(v->_path));
    v->_failed = true;
    ReleaseSRWLockExclusive(&v->_lock);

    free(message);
}

bool decoder_open(Decoder* d, Video* video)
{
    Video* v = video;
    const LibFFmpeg* ff = v->_ffmpeg;
    app_assert(d != NULL);
    app_assert(v != NULL);

    AVFormatContext* fmt = NULL;
    int r = ff->avformat_open_input(&fmt, v->_path, NULL, NULL);
    if (r < 0) {
        char* why = ffmpeg_error_text(ff, r);
        decoder_fail(d, "FFmpeg could not open \"%s\": %s", path_basename(v->_path), why);
        free(why);
        return false;
    }
    d->_fmt = fmt;

    if (ff->avformat_find_stream_info(fmt, NULL) < 0) {
        decoder_fail(d, "FFmpeg could not read the header of \"%s\"",
                     path_basename(v->_path));
        return false;
    }

    d->_vstream = ff->av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (d->_vstream < 0) {
        decoder_fail(d, "\"%s\" has no video stream", path_basename(v->_path));
        return false;
    }
    d->_astream = ff->av_find_best_stream(fmt, AVMEDIA_TYPE_AUDIO, -1, d->_vstream, NULL, 0);

    d->_vcodec = open_video_decoder(ff, d, fmt, d->_vstream);
    if (!d->_vcodec) { decoder_fail(d, util_last_error()); return false; }
    if (d->_vcodec->width <= 0 || d->_vcodec->height <= 0) {
        decoder_fail(d, "the video has no dimensions");
        return false;
    }

    if (d->_astream >= 0) {
        d->_acodec = ffmpeg_open_decoder(ff, fmt, d->_astream, NULL);
        if (!d->_acodec) { decoder_fail(d, util_last_error()); return false; }
    }

    d->_frame = ff->av_frame_alloc();
    d->_pkt   = ff->av_packet_alloc();
    if (!d->_frame || !d->_pkt) {
        decoder_fail(d, "out of memory for the decoder buffers");
        return false;
    }

    d->_base_ms = earliest_start_ms(fmt);
    d->_drop_before_pts = AV_NOPTS_VALUE;
    decoder_publish(d);
    return true;
}

void decoder_close(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;
    if (d->_swr)    ff->swr_free(&d->_swr);
    if (d->_frame)  ff->av_frame_free(&d->_frame);
    if (d->_pkt)    ff->av_packet_free(&d->_pkt);
    if (d->_vcodec) ff->avcodec_free_context(&d->_vcodec);
    if (d->_acodec) ff->avcodec_free_context(&d->_acodec);
    if (d->_fmt)    ff->avformat_close_input(&d->_fmt);
    free(d->_pcm);
    /* The device context is gone: the pane's renderer no longer has to wait for
     * this decoder. */
    /* The decoder's hold on the pane's renderer ends with its contexts. */
    if (d->_gpu) {
        gpu_release_device(d->_gpu);
        d->_gpu = NULL;
    }
}

/* Does either relevant buffer still need filling? Both streams are decoded up to
 * the lookahead horizon: what the UI thread has already consumed is irrelevant,
 * the decoder only cares how far it has read. */
bool decoder_needs_work(Video* video)   /* caller holds _lock */
{
    Video* v = video;
    app_assert(v != NULL);

    if (v->_seek_ms >= 0) return true;
    if (v->_eof) return false;

    int64_t horizon = v->_play_ms + v->_ahead_ms;
    if (v->_video_to_ms < horizon) return true;
    if (v->_has_audio && v->_audio_to_ms < horizon) return true;
    return false;
}

static void mark_eof(Video* v)   /* caller holds _lock */
{
    v->_eof = true;
}

/* Every picture the video decoder currently has to hand out. */
static void drain_video_frames(Decoder* d)
{
    AVFrame* frame;
    while ((frame = receive_video_frame(d)) != NULL) push_frame(d, frame, -1);
}

static void decode_video_packet(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;

    /* FFmpeg refuses a packet while it still holds the previous one: the
     * pictures it already has come out and the packet is sent again. Dropping
     * it here loses part of the stream. */
    int r = ff->avcodec_send_packet(d->_vcodec, d->_pkt);
    if (r == AVERROR(EAGAIN)) {
        drain_video_frames(d);
        r = ff->avcodec_send_packet(d->_vcodec, d->_pkt);
    }
    if (r < 0) return;
    drain_video_frames(d);
}

/* Every audio picture the decoder currently has to hand out. true when at least
 * one came out. */
static bool drain_audio_frames(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    bool any = false;

    while (ff->avcodec_receive_frame(d->_acodec, d->_frame) == 0) {
        if (d->_frame->pts != AV_NOPTS_VALUE && d->_frame->pts < d->_drop_before_pts) continue;

        if (!d->_swr) {
            AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
            SwrContext* swr = NULL;
            if (ff->swr_alloc_set_opts2(&swr, &stereo, AV_SAMPLE_FMT_S16, v->_audio_rate,
                                        &d->_frame->ch_layout, (enum AVSampleFormat)d->_frame->format,
                                        d->_frame->sample_rate, 0, NULL) < 0 ||
                ff->swr_init(swr) < 0) {
                ff->swr_free(&swr);
                util_set_error("could not set up the audio converter");
                return false;
            }
            d->_swr = swr;
        }

        int wanted = ff->swr_get_out_samples(d->_swr, d->_frame->nb_samples);
        if (wanted <= 0) continue;

        if ((size_t)wanted * 2 > d->_pcm_space) {
            size_t space = (size_t)wanted * 2;
            short* grown = (short*)realloc(d->_pcm, space * sizeof(short));
            if (!grown) { util_set_error("out of memory for the audio scratch"); return false; }
            d->_pcm = grown;
            d->_pcm_space = space;
        }

        uint8_t* planes[1] = { (uint8_t*)d->_pcm };
        int got = ff->swr_convert(d->_swr, planes, wanted, d->_frame->extended_data,
                                  d->_frame->nb_samples);
        if (got <= 0) continue;

        int64_t when_ms = pts_to_ms(d->_frame->pts, d->_fmt->streams[d->_astream]->time_base)
                        - d->_base_ms;

        AcquireSRWLockExclusive(&v->_lock);
        when_ms += v->_run_ms;
        if (pcm_waiting_samples(v) == 0) v->_pcm_base_ms = when_ms;   /* the buffer starts here */
        pcm_append(v, d->_pcm, (size_t)got * 2);
        v->_audio_to_ms   = when_ms;
        v->_audio_end_ms  = when_ms + (int64_t)got * 1000 / v->_audio_rate;
        ReleaseSRWLockExclusive(&v->_lock);
        any = true;
    }
    return any;
}

static void decode_audio_packet(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    /* A video with no sink to play into has no use for PCM: without this the
     * buffer fills with every sample of the file. */
    AcquireSRWLockExclusive(&v->_lock);
    bool wanted = v->_has_audio;
    ReleaseSRWLockExclusive(&v->_lock);
    if (!wanted) return;

    /* FFmpeg refuses a packet while it still holds the previous one: the
     * samples it already has come out and the packet is sent again. */
    int r = ff->avcodec_send_packet(d->_acodec, d->_pkt);
    if (r == AVERROR(EAGAIN)) {
        if (!drain_audio_frames(d)) return;
        r = ff->avcodec_send_packet(d->_acodec, d->_pkt);
    }
    if (r < 0) return;
    drain_audio_frames(d);
}

/* The container ran out and `loop-videos` is on: rewind it to its earliest start
 * and move the timeline onto the next run, so the frames and the PCM of the loop
 * are in the buffers before the position reaches the end. false when the file has
 * no length to wrap by or cannot be seeked. Caller does not hold _lock. */
static bool loop_rewind(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    app_assert(d != NULL);

    Config* cfg = app_config(v->_app);
    config_rlock(cfg);
    bool looping = cfg->loop_videos;
    config_runlock(cfg);
    if (!looping) return false;

    AcquireSRWLockShared(&v->_lock);
    int64_t duration = v->_duration_ms;
    bool playing = v->_playing;
    ReleaseSRWLockShared(&v->_lock);
    /* A paused item stays parked at its last frame; the rewind happens when the
     * position's horizon runs past the end. */
    if (duration <= 0 || !playing) return false;

    int64_t ts = d->_base_ms * AV_TIME_BASE / 1000;
    if (ff->avformat_seek_file(d->_fmt, -1, INT64_MIN, ts, INT64_MAX, AVSEEK_FLAG_BACKWARD) < 0)
        return false;

    ff->avcodec_flush_buffers(d->_vcodec);
    if (d->_acodec) ff->avcodec_flush_buffers(d->_acodec);
    d->_drop_before_pts = AV_NOPTS_VALUE;
    d->_frames_decoded  = 0;

    AcquireSRWLockExclusive(&v->_lock);
    v->_run_ms += duration;
    ReleaseSRWLockExclusive(&v->_lock);
    return true;
}

/* Container -> one packet -> the buffers. false when the file is exhausted. */
bool decoder_step(Decoder* decoder)
{
    Decoder* d = decoder;
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    app_assert(d != NULL);

    int r = ff->av_read_frame(d->_fmt, d->_pkt);
    if (r == AVERROR_EOF) {
        ff->avcodec_send_packet(d->_vcodec, NULL);     /* flush what is still inside */
        if (d->_acodec) ff->avcodec_send_packet(d->_acodec, NULL);
        drain_video_frames(d);

        if (d->_frames_decoded == 0) {
            decoder_fail(d, "FFmpeg found no picture in \"%s\"", path_basename(v->_path));
            return false;
        }
        if (loop_rewind(d)) return true;

        AcquireSRWLockExclusive(&v->_lock);
        mark_eof(v);
        ReleaseSRWLockExclusive(&v->_lock);
        return false;
    }
    if (r < 0) {
        char* why = ffmpeg_error_text(ff, r);
        util_set_error("FFmpeg could not read the video: %s", why);
        free(why);
        AcquireSRWLockExclusive(&v->_lock);
        mark_eof(v);
        ReleaseSRWLockExclusive(&v->_lock);
        return false;
    }

    if (d->_pkt->stream_index == d->_vstream)      decode_video_packet(d);
    else if (d->_pkt->stream_index == d->_astream) decode_audio_packet(d);
    ff->av_packet_unref(d->_pkt);
    return true;
}

/* Rewind the container and decode forward to the target: the frames before it
 * only rebuild the decoder state and are dropped; the frame reached carries the
 * target as its display time. */
static int64_t picture_display_ms(const Decoder* d, const AVFrame* frame)
{
    AVStream* st = d->_fmt->streams[d->_vstream];
    int64_t pts = frame->pts == AV_NOPTS_VALUE ? st->start_time : frame->pts;
    return pts_to_ms(pts, st->time_base) - d->_base_ms;
}

/* Pictures out of the video decoder during a seek walk: the first one at or past
 * `land_ms` joins the queue stamped with the target; the earlier ones are held as
 * the picture to show when the file ends before the target. A thrown-away picture
 * is released straight from its hwaccel surface - only a kept one is copied back
 * to memory. */
static void collect_seek_frames(Decoder* d, AVFrame** short_of_target, bool* queued,
                                int land_ms, int target_ms)
{
    const LibFFmpeg* ff = d->_ff;
    while (!*queued) {
        AVFrame* frame = receive_raw_frame(d);
        if (!frame) break;
        if (picture_display_ms(d, frame) >= land_ms) {
            push_frame(d, take_video_frame(d, frame), target_ms);
            *queued = true;
        } else {
            ff->av_frame_free(short_of_target);   /* NULL-safe, clears the pointer */
            *short_of_target = frame;
        }
    }
}

void decoder_seek(Decoder* decoder, int target_ms)
{
    Decoder* d = decoder;
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    app_assert(d != NULL);

    /* The container has no timestamp past its last picture, so a target beyond
     * the end is addressed at the end and lands on the last frame. */
    int land_ms = target_ms;
    int64_t total = container_duration_ms(d->_fmt);
    if (total > 0 && land_ms > total) land_ms = (int)total;

    int64_t ts = (int64_t)(land_ms + d->_base_ms) * AV_TIME_BASE / 1000;
    if (ff->avformat_seek_file(d->_fmt, -1, INT64_MIN, ts, INT64_MAX, AVSEEK_FLAG_BACKWARD) < 0) {
        util_set_error("this video cannot be seeked");
        AcquireSRWLockExclusive(&v->_lock);
        mark_eof(v);
        ReleaseSRWLockExclusive(&v->_lock);
        return;
    }

    ff->avcodec_flush_buffers(d->_vcodec);
    if (d->_acodec) ff->avcodec_flush_buffers(d->_acodec);
    /* Audio packets that start before the target are dropped; a target at or
     * before the beginning keeps every packet. */
    d->_drop_before_pts = (target_ms > 0 && d->_astream >= 0)
                        ? ms_to_pts(target_ms + d->_base_ms, d->_fmt->streams[d->_astream]->time_base)
                        : AV_NOPTS_VALUE;

    AcquireSRWLockExclusive(&v->_lock);
    v->_eof = false;
    frames_clear(v);
    pcm_clear(v);
    v->_video_to_ms = target_ms;
    v->_audio_to_ms = target_ms;
    v->_audio_end_ms = target_ms;
    ReleaseSRWLockExclusive(&v->_lock);

    /* FFmpeg rewinds to the keyframe before the target. The frames in between
     * are needed as references and are decoded but not queued; the frame that
     * reaches the target is queued, stamped with the target. */
    bool queued = false;
    AVFrame* short_of_target = NULL;   /* newest picture decoded before the target */
    while (!queued) {
        int r = ff->av_read_frame(d->_fmt, d->_pkt);
        if (r == AVERROR_EOF) {
            ff->avcodec_send_packet(d->_vcodec, NULL);      /* flush what is left */
            collect_seek_frames(d, &short_of_target, &queued, land_ms, target_ms);
            /* The walk ran off the end of the file without reaching the target:
             * the last picture decoded is the one to show. */
            if (!queued && short_of_target) {
                push_frame(d, take_video_frame(d, short_of_target), target_ms);
                short_of_target = NULL;
                queued = true;
            }
            AcquireSRWLockExclusive(&v->_lock);
            mark_eof(v);
            ReleaseSRWLockExclusive(&v->_lock);
            break;
        }
        if (r < 0) break;

        if (d->_pkt->stream_index == d->_vstream) {
            /* FFmpeg refuses a packet while it still holds the previous one: the
             * pictures it already has come out and the packet is sent again. */
            int s = ff->avcodec_send_packet(d->_vcodec, d->_pkt);
            if (s == AVERROR(EAGAIN)) {
                collect_seek_frames(d, &short_of_target, &queued, land_ms, target_ms);
                s = ff->avcodec_send_packet(d->_vcodec, d->_pkt);
            }
            if (s == 0)
                collect_seek_frames(d, &short_of_target, &queued, land_ms, target_ms);
        } else if (d->_pkt->stream_index == d->_astream) {
            decode_audio_packet(d);
        }
        ff->av_packet_unref(d->_pkt);
    }
    if (short_of_target) ff->av_frame_free(&short_of_target);
}

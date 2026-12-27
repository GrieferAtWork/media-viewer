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

 * Every stream is read by its own head: its own handle on the container (hence
 * its own file position) and its own queue of that stream's packets. The file is
 * never walked as one sequence, so an audio track stored after hours of video is
 * reached without the video head moving.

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
    AVRational fps = d->_ff->av_guess_frame_rate(d->_vhead._fmt, d->_vhead._fmt->streams[d->_vstream], NULL);
    if (fps.num <= 0 || fps.den <= 0) fps = d->_vhead._fmt->streams[d->_vstream]->r_frame_rate;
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

/* Pictures the ring holds at once: the lookahead window, plus the ones that sit
 * outside it - the picture on screen and the one still leaving the decoder. */
static int ring_frame_limit(const Decoder* d)
{
    return d->_video->_ahead_ms / frame_delay_ms(d) + 2;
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

/* Pictures the play position has already passed are never drawn again: the newest
 * of them is the one the UI thread puts on screen, the rest are released, handing
 * their surfaces back to the decoder's pool. */
static void frames_drop_passed(Decoder* d)   /* caller holds _lock */
{
    Video* v = d->_video;
    int cut = 0;
    while (cut + 1 < v->_frame_count && v->_frames[cut + 1].pts_ms <= v->_play_ms) cut++;
    if (cut == 0) return;
    for (int i = 0; i < cut; ++i) v->_ffmpeg->av_frame_free(&v->_frames[i].frame);
    memmove(&v->_frames[0], &v->_frames[cut], (size_t)(v->_frame_count - cut) * sizeof(VideoFrame));
    memset(&v->_frames[v->_frame_count - cut], 0, (size_t)cut * sizeof(VideoFrame));
    v->_frame_count -= cut;
}

/* One picture straight out of the video decoder, hwaccel surface and all; NULL
 * when the decoder needs more packets or is done. */
static AVFrame* receive_raw_frame(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;
    AVFrame* frame = ff->av_frame_alloc();
    if (!frame) { util_set_error("out of memory for a video frame"); return NULL; }

    if (ff->avcodec_receive_frame(d->_vhead._codec, frame) != 0) {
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
            when = pts_to_ms(frame->pts, d->_vhead._fmt->streams[d->_vstream]->time_base) - d->_base_ms;
        else
            when = frame_time_ms(d, d->_frames_decoded);
        when += v->_run_ms;   /* frames of a looped run sit on the loop timeline */
    }

    if (frames_reserve(v, v->_frame_count + 1)) {
        frames_drop_passed(d);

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

/* -------------------------------------------------------------- read heads */

/* A head's packet queue holds the packets of its stream that the decoder has not
 * been given yet. av_read_frame hands out packets of every stream; one of another
 * stream is freed straight away. */
static bool queue_reserve(ReadHead* h, size_t need)
{
    if (need <= h->_space) return true;
    size_t space = h->_space > 0 ? h->_space : 16;
    while (space < need) space *= 2;

    AVPacket** grown = (AVPacket**)realloc(h->_pkts, space * sizeof(AVPacket*));
    if (!grown) { util_set_error("out of memory for the packet queue"); return false; }
    memset(grown + h->_space, 0, (space - h->_space) * sizeof(AVPacket*));
    h->_pkts = grown;
    h->_space = space;
    return true;
}

static void queue_clear(ReadHead* h, const LibFFmpeg* ff)
{
    for (size_t i = 0; i < h->_count; ++i) ff->av_packet_free(&h->_pkts[i]);
    h->_count = 0;
    h->_to_ms = -1;
}

static AVPacket* queue_pop(ReadHead* h)
{
    if (h->_count == 0) return NULL;
    AVPacket* pkt = h->_pkts[0];
    memmove(&h->_pkts[0], &h->_pkts[1], (h->_count - 1) * sizeof(AVPacket*));
    h->_pkts[h->_count - 1] = NULL;
    h->_count--;
    return pkt;
}

/* Open a handle on the file for one head: its own read position. */
static bool head_open(const LibFFmpeg* ff, ReadHead* h, const char* path, int stream)
{
    app_assert(ff != NULL);
    app_assert(h != NULL);
    app_assert(path != NULL);
    app_assert(stream >= 0);

    AVFormatContext* fmt = NULL;
    if (ff->avformat_open_input(&fmt, path, NULL, NULL) < 0) {
        util_set_error("FFmpeg could not open \"%s\"", path_basename(path));
        return false;
    }
    if (ff->avformat_find_stream_info(fmt, NULL) < 0) {
        ff->avformat_close_input(&fmt);
        util_set_error("FFmpeg could not read the header of \"%s\"", path_basename(path));
        return false;
    }

    memset(h, 0, sizeof(*h));
    h->_fmt    = fmt;
    h->_stream = stream;
    h->_to_ms  = -1;
    h->_want_ms = 0;   /* the header probe consumed the opening packets: rewind */
    return true;
}

static void head_close(ReadHead* h, const LibFFmpeg* ff)
{
    if (!h->_fmt) return;
    queue_clear(h, ff);
    free(h->_pkts);
    h->_pkts = NULL;
    h->_space = 0;
    ff->avformat_close_input(&h->_fmt);
    h->_fmt = NULL;
}

/* Ask this head to resume reading at file time `ms`: the seek happens the next
 * time it reads, so a head only moves when packets are wanted. */
static void head_want(ReadHead* h, int64_t ms)
{
    h->_want_ms = ms;
    h->_eof = false;
}

/* Packets of this head's stream until its queue reaches `horizon_ms` (file time)
 * or the container runs out. false when the head has nothing left to hand on. */
static bool head_fill(Decoder* d, ReadHead* h, int64_t horizon_ms)
{
    const LibFFmpeg* ff = d->_ff;
    if (h->_eof && h->_count == 0) return false;

    if (h->_want_ms >= 0) {
        AVRational tb = h->_fmt->streams[h->_stream]->time_base;
        int64_t ts = ms_to_pts(h->_want_ms, tb);
        /* avformat_seek_file rewinds to the keyframe at or before the target;
         * packets before it belong to earlier positions and are dropped by the
         * decoder's own flush. */
        if (ff->avformat_seek_file(h->_fmt, h->_stream, INT64_MIN, ts, INT64_MAX, AVSEEK_FLAG_BACKWARD) < 0) {
            h->_eof = true;
            h->_want_ms = -1;
            return h->_count > 0;
        }
        if (h->_codec) ff->avcodec_flush_buffers(h->_codec);
        queue_clear(h, ff);
        h->_want_ms = -1;
        h->_to_ms   = -1;   /* nothing of the new position is queued yet */
    }

    AVRational tb = h->_fmt->streams[h->_stream]->time_base;
    while (!h->_eof && h->_to_ms < horizon_ms) {
        AVPacket* pkt = ff->av_packet_alloc();
        if (!pkt) { util_set_error("out of memory for a packet"); return h->_count > 0; }

        int r = ff->av_read_frame(h->_fmt, pkt);
        if (r < 0) {                 /* AVERROR_EOF or a read error */
            ff->av_packet_free(&pkt);
            h->_eof = true;
            if (r != AVERROR_EOF) {
                char* why = ffmpeg_error_text(ff, r);
                util_set_error("FFmpeg could not read the file: %s", why);
                free(why);
            }
            break;
        }
        if (pkt->stream_index != h->_stream) { ff->av_packet_free(&pkt); continue; }

        if (!queue_reserve(h, h->_count + 1)) { ff->av_packet_free(&pkt); return false; }
        h->_pkts[h->_count++] = pkt;

        int64_t stamp = pkt->pts != AV_NOPTS_VALUE ? pkt->pts : pkt->dts;
        if (stamp != AV_NOPTS_VALUE) h->_to_ms = pts_to_ms(stamp, tb) - d->_base_ms;
    }
    return h->_count > 0;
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

        /* The app's pictures come out of the decoder's fixed surface pool: the
         * ring (capped at _ring_frames), the one on screen, and the one in transit. */
        ctx->extra_hw_frames = d->_ring_frames + 2;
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
    v->_width = d->_vhead._codec->width;
    v->_height = d->_vhead._codec->height;
    v->_duration_ms = (int)container_duration_ms(d->_vhead._fmt);
    v->_frame_delay_ms = frame_delay_ms(d);
    v->_frame_limit = d->_ring_frames;
    v->_has_audio = d->_ahead._codec != NULL;
    v->_audio_rate = d->_ahead._codec && d->_ahead._codec->sample_rate > 0
                   ? d->_ahead._codec->sample_rate : 48000;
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

    if (!head_open(ff, &d->_vhead, v->_path, 0)) {
        decoder_fail(d, "%s", util_last_error());
        return false;
    }

    d->_vstream = ff->av_find_best_stream(d->_vhead._fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
    if (d->_vstream < 0) {
        decoder_fail(d, "\"%s\" has no video stream", path_basename(v->_path));
        return false;
    }
    d->_astream = ff->av_find_best_stream(d->_vhead._fmt, AVMEDIA_TYPE_AUDIO, -1, d->_vstream, NULL, 0);
    d->_ring_frames = ring_frame_limit(d);

    d->_vhead._codec = open_video_decoder(ff, d, d->_vhead._fmt, d->_vstream);
    if (!d->_vhead._codec) { decoder_fail(d, util_last_error()); return false; }
    if (d->_vhead._codec->width <= 0 || d->_vhead._codec->height <= 0) {
        decoder_fail(d, "the video has no dimensions");
        return false;
    }

    if (d->_astream >= 0) {
        if (head_open(ff, &d->_ahead, v->_path, d->_astream)) {
            d->_ahead._codec = ffmpeg_open_decoder(ff, d->_ahead._fmt, d->_astream, NULL);
            if (!d->_ahead._codec) { decoder_fail(d, util_last_error()); return false; }
        } else {
            d->_astream = -1;   /* the second handle failed: the video plays silent */
        }
    }

    d->_frame = ff->av_frame_alloc();
    if (!d->_frame) {
        decoder_fail(d, "out of memory for the decoder buffers");
        return false;
    }

    d->_base_ms = earliest_start_ms(d->_vhead._fmt);
    d->_drop_before_pts = AV_NOPTS_VALUE;
    decoder_publish(d);
    return true;
}

void decoder_close(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;
    if (d->_swr)    ff->swr_free(&d->_swr);
    if (d->_frame)  ff->av_frame_free(&d->_frame);
    if (d->_vhead._codec) ff->avcodec_free_context(&d->_vhead._codec);
    if (d->_ahead._codec) ff->avcodec_free_context(&d->_ahead._codec);
    head_close(&d->_vhead, ff);
    head_close(&d->_ahead, ff);
    free(d->_pcm);
    /* The decoder's hold on the pane's renderer ends with its contexts. */
    if (d->_gpu) {
        gpu_release_device(d->_gpu);
        d->_gpu = NULL;
    }
}

/* The file time each head must have read up to: the lookahead around the position,
 * never less than one lookahead into the run being read - a looped run is rewound
 * before the position reaches it, so its packets are needed early. */
static int64_t head_horizon_ms(const Video* v)
{
    int64_t horizon = v->_play_ms + v->_ahead_ms - v->_run_ms;
    return horizon < v->_ahead_ms ? v->_ahead_ms : horizon;
}

/* The audio head reads one frame further than the picture head: the PCM reaches
 * the sink in blocks, and the sink's clock is what the pictures are held to. */
static int64_t audio_horizon_ms(const Decoder* d)
{
    return head_horizon_ms(d->_video) + frame_delay_ms(d);
}

/* Does this head still have packets - queued or ahead of the horizon - to give
 * its decoder? */
static bool head_has_packets(const ReadHead* h, int64_t horizon_ms)
{
    return h->_count > 0 || (!h->_eof && h->_to_ms < horizon_ms);
}

/* Is there decoding the buffers can still take? A head that ran out of packets
 * rewinds inside decoder_step, so the buffers keep filling with the frames and
 * PCM from the start of the file while the current run is still playing. A full
 * ring is back-pressure: the decoder waits for the UI thread to consume. */
bool decoder_needs_work(Video* video)   /* caller holds _lock */
{
    Video* v = video;
    app_assert(v != NULL);

    if (v->_seek_ms >= 0) return true;
    if (v->_eof) return false;
    if (v->_frame_count >= v->_frame_limit) return false;

    Decoder* d = &v->_decoder;
    if (head_has_packets(&d->_vhead, head_horizon_ms(v))) return true;
    if (d->_astream >= 0 && v->_has_audio &&
        head_has_packets(&d->_ahead, audio_horizon_ms(d)))
        return true;

    /* Every picture of the file is read and nothing is queued: the round that
     * rewinds the heads for the loop, or closes the item, still has to run. */
    return d->_vhead._eof;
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

/* Every audio picture the decoder currently has to hand out. true when at least
 * one came out. */
static bool drain_audio_frames(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    bool any = false;

    while (ff->avcodec_receive_frame(d->_ahead._codec, d->_frame) == 0) {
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

        int64_t when_ms = pts_to_ms(d->_frame->pts, d->_ahead._fmt->streams[d->_astream]->time_base)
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

/* The packets queued by a head go to its decoder as long as the buffer it fills
 * has room. A packet the decoder refuses is dropped: it is already past the
 * decoder's internal queue. */
static void feed_video_head(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    for (;;) {
        AcquireSRWLockShared(&v->_lock);
        bool room = v->_frame_count < v->_frame_limit;
        ReleaseSRWLockShared(&v->_lock);
        if (!room) return;

        AVPacket* pkt = queue_pop(&d->_vhead);
        if (!pkt) return;

        /* FFmpeg refuses a packet while it still holds the previous one: the
         * pictures it already has come out and the packet is sent again. */
        int r = ff->avcodec_send_packet(d->_vhead._codec, pkt);
        if (r == AVERROR(EAGAIN)) {
            drain_video_frames(d);
            r = ff->avcodec_send_packet(d->_vhead._codec, pkt);
        }
        ff->av_packet_free(&pkt);
        if (r == 0) drain_video_frames(d);
    }
}

static void feed_audio_head(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    /* A video with no sink to play into has no use for PCM: without this the
     * buffer fills with every sample of the file. */
    AcquireSRWLockShared(&v->_lock);
    bool wanted = v->_has_audio;
    ReleaseSRWLockShared(&v->_lock);
    if (!wanted) { queue_clear(&d->_ahead, ff); return; }

    for (;;) {
        AVPacket* pkt = queue_pop(&d->_ahead);
        if (!pkt) return;

        int r = ff->avcodec_send_packet(d->_ahead._codec, pkt);
        if (r == AVERROR(EAGAIN)) {
            if (!drain_audio_frames(d)) { ff->av_packet_free(&pkt); return; }
            r = ff->avcodec_send_packet(d->_ahead._codec, pkt);
        }
        ff->av_packet_free(&pkt);
        if (r == 0) drain_audio_frames(d);
    }
}

static bool loop_rewind(Decoder* d);

/* Both heads ran out of packets: flush the decoders, take the pictures still
 * inside them out, and decide whether the run is over. */
static bool end_of_stream(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    ff->avcodec_send_packet(d->_vhead._codec, NULL);   /* flush what is still inside */
    drain_video_frames(d);
    if (d->_astream >= 0) {
        /* The audio head trails the picture head: read the samples of this run it
         * has not queued yet, hand them to the decoder, then flush it. */
        head_fill(d, &d->_ahead, v->_duration_ms);
        feed_audio_head(d);
        ff->avcodec_send_packet(d->_ahead._codec, NULL);
        drain_audio_frames(d);
    }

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

/* Rewind both heads to the earliest stream start and move the timeline onto the
 * next run, so the frames and the PCM of the loop are in the buffers before the
 * position reaches the end. false when the file has no length to wrap by or
 * cannot be seeked. Caller does not hold _lock. */
static bool loop_rewind(Decoder* d)
{
    Video* v = d->_video;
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

    head_want(&d->_vhead, d->_base_ms);
    if (d->_astream >= 0) head_want(&d->_ahead, d->_base_ms);
    d->_drop_before_pts = AV_NOPTS_VALUE;
    d->_frames_decoded  = 0;

    AcquireSRWLockExclusive(&v->_lock);
    v->_run_ms += duration;
    ReleaseSRWLockExclusive(&v->_lock);
    return true;
}

/* One round: both heads read up to the horizon, then hand their queued packets to
 * their decoders. Once every picture of the file is read and nothing is left to
 * feed, the run is flushed and, when the item loops, the heads rewind to the start
 * of the file so the buffers keep filling with the next run while this one is
 * still playing. false only when the item is over. */
bool decoder_step(Decoder* decoder)
{
    Decoder* d = decoder;
    Video* v = d->_video;
    app_assert(d != NULL);

    AcquireSRWLockShared(&v->_lock);
    int64_t horizon = head_horizon_ms(v);
    int64_t ahead_audio = audio_horizon_ms(d);
    ReleaseSRWLockShared(&v->_lock);

    bool nothing_left = !head_has_packets(&d->_vhead, horizon) &&
                        (d->_astream < 0 || !head_has_packets(&d->_ahead, ahead_audio));
    if (nothing_left && d->_vhead._eof) {
        if (!end_of_stream(d)) return false;
        AcquireSRWLockShared(&v->_lock);
        horizon     = head_horizon_ms(v);     /* the rewind moved the run the heads read */
        ahead_audio = audio_horizon_ms(d);
        ReleaseSRWLockShared(&v->_lock);
    }

    head_fill(d, &d->_vhead, horizon);
    if (d->_astream >= 0) head_fill(d, &d->_ahead, ahead_audio);

    feed_video_head(d);
    if (d->_astream >= 0) feed_audio_head(d);
    return true;
}

/* Display time of a picture straight out of the video decoder. */
static int64_t picture_display_ms(const Decoder* d, const AVFrame* frame)
{
    AVStream* st = d->_vhead._fmt->streams[d->_vstream];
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

/* Walk the video head forward until it reaches the target: the pictures before it
 * only rebuild the decoder state and are dropped. */
static void walk_to_target(Decoder* d, AVFrame** short_of_target, bool* queued,
                           int land_ms, int target_ms)
{
    const LibFFmpeg* ff = d->_ff;
    ReadHead* h = &d->_vhead;

    while (!*queued) {
        if (h->_count == 0) {
            if (!head_fill(d, h, (int64_t)land_ms)) break;   /* head exhausted */
        }
        AVPacket* pkt = queue_pop(h);
        if (!pkt) break;

        /* FFmpeg refuses a packet while it still holds the previous one: the
         * pictures it already has come out and the packet is sent again. */
        int s = ff->avcodec_send_packet(h->_codec, pkt);
        if (s == AVERROR(EAGAIN)) {
            collect_seek_frames(d, short_of_target, queued, land_ms, target_ms);
            s = ff->avcodec_send_packet(h->_codec, pkt);
        }
        ff->av_packet_free(&pkt);
        if (s == 0) collect_seek_frames(d, short_of_target, queued, land_ms, target_ms);
    }

    if (h->_eof && !*queued) {
        ff->avcodec_send_packet(h->_codec, NULL);     /* flush what is left */
        collect_seek_frames(d, short_of_target, queued, land_ms, target_ms);
        /* The walk ran off the end of the file without reaching the target: the
         * last picture decoded is the one to show. */
        if (!*queued && *short_of_target) {
            push_frame(d, take_video_frame(d, *short_of_target), target_ms);
            *short_of_target = NULL;
            *queued = true;
        }
    }
}

void decoder_seek(Decoder* decoder, int target_ms)
{
    Decoder* d = decoder;
    Video* v = d->_video;
    app_assert(d != NULL);

    /* The container has no timestamp past its last picture, so a target beyond
     * the end is addressed at the end and lands on the last frame. */
    int land_ms = target_ms;
    int64_t total = container_duration_ms(d->_vhead._fmt);
    if (total > 0 && land_ms > total) land_ms = (int)total;

    /* Both heads start at the target: each reaches it through its own file
     * position, so a track stored at the far end of the file is read without the
     * other head moving. */
    head_want(&d->_vhead, land_ms + d->_base_ms);
    if (d->_astream >= 0) head_want(&d->_ahead, target_ms + d->_base_ms);

    /* Audio packets that start before the target are dropped; a target at or
     * before the beginning keeps every packet. */
    d->_drop_before_pts = (target_ms > 0 && d->_astream >= 0)
                        ? ms_to_pts(target_ms + d->_base_ms,
                                    d->_ahead._fmt->streams[d->_astream]->time_base)
                        : AV_NOPTS_VALUE;

    AcquireSRWLockExclusive(&v->_lock);
    v->_eof = false;
    frames_clear(v);
    pcm_clear(v);
    v->_video_to_ms = target_ms;
    v->_audio_to_ms = target_ms;
    v->_audio_end_ms = target_ms;
    ReleaseSRWLockExclusive(&v->_lock);

    /* FFmpeg rewinds to the keyframe before the target. The frames in between are
     * needed as references and are decoded but not queued; the frame that reaches
     * the target is queued, stamped with the target. */
    bool queued = false;
    AVFrame* short_of_target = NULL;   /* newest picture decoded before the target */
    walk_to_target(d, &short_of_target, &queued, land_ms, target_ms);
    if (short_of_target) d->_ff->av_frame_free(&short_of_target);
}

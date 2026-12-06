#include "definc.h"

#include "video.h"

#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "ffmpeg.h"
#include "video_audio.h"
#include "config.h"
#include "util.h"
#include "window.h"
#include "render.h"
#include "ui_bar.h"

/* --------------------------------------------------------------------------
   One video's playback. The decoder thread is the only reader of the file: it
   fills a frame buffer and a PCM buffer, each kept at the configured lookahead.
   The UI thread sends it commands (seek, pre-scale) and consumes what it
   produced: frames through video_harvest, PCM into the audio sink. doc/video.md.
   -------------------------------------------------------------------------- */

#define AUDIO_MAX_QUEUED       8      /* XAudio2 buffers in flight before the sink stalls */
#define AUDIO_CHUNK_SAMPLES    2048   /* one submitted block: 1024 stereo frames         */

/* dbg_realloc with the file/line of the call site. */
#define grow(p, n) dbg_realloc(p, n, __FILE__, __LINE__)

/* A decoded frame, in source resolution. */
typedef struct VideoFrame {
    Image   pixels;      /* [owned] BGRA of one frame                   */
    int64_t pts_ms;      /* display time inside the file               */
} VideoFrame;

struct Video {
    Window*     _owner_window;   /* [1..1] [const] the window this item is shown in */
    char*       _path;           /* [1..1] [const] [owned] the video file          */
    LibFFmpeg*  _ffmpeg;         /* [1..1] [const] the bound FFmpeg singleton      */
    int         _ahead_ms;       /* [1..1] [const] how much of the file is decoded ahead */

    SRWLOCK     _lock;           /* guards every field below it */

    HANDLE      _work;           /* [1..1] [owned] manual reset: the decoder has work   */
    HANDLE      _terminal;       /* [1..1] [owned] manual reset: the state was published */
    HANDLE      _frames_ready;   /* [1..1] [owned] manual reset: a frame was decoded     */
    HANDLE      _thread;         /* [1..1] [owned] the decoder thread                   */
    bool        _stopping;       /* [lock(_lock)] the decoder is being shut down        */

    bool        _ready;          /* [lock(_lock)] container and decoders are up         */
    bool        _failed;         /* [lock(_lock)] the decoder gave up                   */
    char*       _error;          /* [0..1] [owned] [lock(_lock)] why there is no playback */
    int         _width, _height; /* [lock(_lock)] [valid_if(_ready)] source frame size  */
    int         _duration_ms;    /* [lock(_lock)] length of the file, 0 when unknown    */
    int         _frame_delay_ms; /* [lock(_lock)] ms one frame is held for              */
    bool        _has_audio;      /* [lock(_lock)] an audio stream is decoded            */
    int         _audio_rate;     /* [lock(_lock)] [valid_if(_has_audio)] its sample rate */
    bool        _playing;        /* [lock(_lock)] the clock is running                  */
    bool        _eof;            /* [lock(_lock)] the container is exhausted            */
    int64_t     _play_ms;        /* [lock(_lock)] playback position inside the file     */

    VideoFrame* _frames;         /* [owned] [0.._frame_count] [owned] [lock(_lock)] frames
                                   decoded ahead of the screen, oldest first */
    int         _frame_count;    /* [lock(_lock)] frames in _frames                     */
    int         _frame_space;    /* [lock(_lock)] slots allocated in _frames            */
    VideoFrame  _shown;          /* [lock(_lock)] [owned] the frame the screen shows    */

    Buf         _pcm;            /* [lock(_lock)] [owned] decoded samples: packed s16 stereo */
    size_t      _pcm_taken;      /* [lock(_lock)] samples of _pcm handed to the sink:
                                   at most _pcm.len / 2                                  */

    int64_t     _video_to_ms;    /* [lock(_lock)] display time of the last frame the decoder
                                   read: how far the frame buffer reaches                 */
    int64_t     _audio_to_ms;    /* [lock(_lock)] [valid_if(_has_audio)] display time of the
                                   last audio frame the decoder read                     */

    int         _seek_ms;        /* [lock(_lock)] pending seek target, -1 while none    */
    bool        _prescale;       /* [lock(_lock)] pre-scale requested (not implemented) */
    int         _prescale_w, _prescale_h;  /* [lock(_lock)] [valid_if(_prescale)]       */

    AudioSink   _audio;          /* [lock(_lock)] [owned] the PCM sink: live while _audio_up */
    bool        _audio_up;       /* [lock(_lock)] the sink is in place                  */
    int         _volume;         /* [lock(_lock)] 0..100 percent                        */

    Clock       _clock;          /* [lock(_lock)] [owned] [valid_if(_clock_armed)] the playback clock */
    bool        _clock_armed;    /* [lock(_lock)] the clock instance exists             */
};

/* Everything the decoder thread holds between the file and the buffers. Its
   members are private to video.c and belong to the decoder thread only. */
typedef struct Decoder {
    Video*            _video;          /* [1..1] [const] the item this decoder belongs to */
    const LibFFmpeg*  _ff;             /* [1..1] [const] the bound FFmpeg singleton       */
    AVFormatContext*  _fmt;            /* [0..1] [owned] the container                    */
    AVCodecContext*   _vcodec;         /* [0..1] [owned] the video decoder                */
    AVCodecContext*   _acodec;         /* [0..1] [owned] [valid_if(_astream >= 0)] the audio decoder */
    AVFrame*          _frame;          /* [0..1] [owned] scratch frame                    */
    AVPacket*         _pkt;            /* [0..1] [owned] scratch packet                   */
    SwsContext*       _sws;            /* [0..1] [owned] decoder pixel format -> BGRA    */
    SwrContext*       _swr;            /* [0..1] [owned] decoder audio -> s16 stereo     */
    short*            _pcm;            /* [0..1] [owned] resampled audio scratch         */
    size_t            _pcm_space;      /* [valid_if(_pcm)] samples the scratch holds     */
    int               _vstream;        /* [1..1] [const] index of the video stream       */
    int               _astream;        /* [1..1] [const] index of the audio stream, -1 without one */
    int64_t           _base_ms;        /* [const] start time of the earliest stream      */
    int64_t           _drop_before_pts;/* audio frames before this pts are not played    */
    int               _frames_decoded; /* frames produced: fallback for a missing pts    */
} Decoder;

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

static int frame_delay_ms(const Decoder* d)
{
    AVRational fps = d->_ff->av_guess_frame_rate(d->_fmt, d->_fmt->streams[d->_vstream], NULL);
    if (fps.num <= 0 || fps.den <= 0) fps = d->_fmt->streams[d->_vstream]->r_frame_rate;
    if (fps.num <= 0 || fps.den <= 0) return 40;      /* 25 fps */
    int ms = (int)(1000.0 * fps.den / fps.num + 0.5);
    return ms < 1 ? 1 : ms;
}

static int clamp_to_duration(const Video* v, int ms)
{
    if (ms < 0) return 0;
    if (v->_duration_ms > 0 && ms > v->_duration_ms) return v->_duration_ms;
    return ms;
}

/* ------------------------------------------------------------- frame buffer */

static bool frames_reserve(Video* v, int need)
{
    app_assert(v != NULL);
    if (need <= v->_frame_space) return true;

    int space = v->_frame_space > 0 ? v->_frame_space : 8;
    while (space < need) space *= 2;

    VideoFrame* grown = (VideoFrame*)grow(v->_frames, (size_t)space * sizeof(VideoFrame));
    if (!grown) return false;
    memset(grown + v->_frame_space, 0, (size_t)(space - v->_frame_space) * sizeof(VideoFrame));
    v->_frames = grown;
    v->_frame_space = space;
    return true;
}

static void frames_clear(Video* v)   // [lock(_lock)]
{
    for (int i = 0; i < v->_frame_count; ++i) image_clear(&v->_frames[i].pixels);
    v->_frame_count = 0;
}

/* The frame the decoder produced, as BGRA at source size. */
static void push_frame(Decoder* d, int64_t stamp_ms)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;
    int w = d->_frame->width;
    int h = d->_frame->height;
    if (w <= 0 || h <= 0) return;

    if (!d->_sws) {
        d->_sws = ff->sws_getContext(w, h, (enum AVPixelFormat)d->_frame->format,
                                    w, h, AV_PIX_FMT_RGB32, SWS_POINT, NULL, NULL, NULL);
        if (!d->_sws) { util_set_error("could not set up the frame converter"); return; }
    }

    unsigned char* px = (unsigned char*)heap_alloc((size_t)w * (size_t)h * 4);
    if (!px) { util_set_error("out of memory for a video frame"); return; }

    uint8_t* planes[4] = { px, NULL, NULL, NULL };
    int stride[4] = { w * 4, 0, 0, 0 };
    if (ff->sws_scale(d->_sws, d->_frame->data, d->_frame->linesize, 0, h, planes, stride) <= 0) {
        free(px);
        return;
    }

    AcquireSRWLockExclusive(&v->_lock);
    int64_t when = stamp_ms;
    if (when < 0) {
        if (d->_frame->pts != AV_NOPTS_VALUE)
            when = pts_to_ms(d->_frame->pts, d->_fmt->streams[d->_vstream]->time_base) - d->_base_ms;
        else
            when = (int64_t)d->_frames_decoded * v->_frame_delay_ms;
    }

    if (frames_reserve(v, v->_frame_count + 1)) {
        /* image_set takes the buffer, freeing it itself when it cannot adopt it. */
        if (image_set(&v->_frames[v->_frame_count].pixels, w, h, px)) {
            v->_frames[v->_frame_count].pts_ms = when;
            v->_frame_count++;
            v->_video_to_ms = when;
            d->_frames_decoded++;
            SetEvent(v->_frames_ready);
        }
    } else {
        free(px);
    }
    ReleaseSRWLockExclusive(&v->_lock);
}

/* -------------------------------------------------------------- pcm buffer */

static void pcm_append(Video* v, const short* samples, size_t count)   // [lock(_lock)]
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

static size_t pcm_waiting_samples(const Video* v)   // [lock(_lock)]
{
    app_assert(v != NULL);
    return v->_pcm.len / 2 - v->_pcm_taken;
}

static void pcm_clear(Video* v)   // [lock(_lock)]
{
    v->_pcm.len = 0;
    v->_pcm_taken = 0;
}

/* ------------------------------------------------------- decoder thread */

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
    v->_ready = true;
    ReleaseSRWLockExclusive(&v->_lock);
    SetEvent(v->_terminal);
}

static void decoder_fail(Decoder* d, const char* fmt, ...)
{
    Video* v = d->_video;
    char* message = NULL;
    if (fmt) {
        va_list ap;
        va_start(ap, fmt);
        message = heap_format_v(fmt, ap);
        va_end(ap);
    }

    AcquireSRWLockExclusive(&v->_lock);
    if (message) error_set(&v->_error, "%s", message);
    else         error_set(&v->_error, "the video could not be decoded");
    v->_failed = true;
    ReleaseSRWLockExclusive(&v->_lock);

    free(message);
    SetEvent(v->_terminal);
}

static bool decoder_open(Decoder* d, Video* v)
{
    const LibFFmpeg* ff = v->_ffmpeg;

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

    d->_vcodec = ffmpeg_open_decoder(ff, fmt, d->_vstream);
    if (!d->_vcodec) { decoder_fail(d, util_last_error()); return false; }
    if (d->_vcodec->width <= 0 || d->_vcodec->height <= 0) {
        decoder_fail(d, "the video has no dimensions");
        return false;
    }

    if (d->_astream >= 0) {
        d->_acodec = ffmpeg_open_decoder(ff, fmt, d->_astream);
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

static void decoder_close(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;
    if (d->_sws)    ff->sws_freeContext(d->_sws);
    if (d->_swr)    ff->swr_free(&d->_swr);
    if (d->_frame)  ff->av_frame_free(&d->_frame);
    if (d->_pkt)    ff->av_packet_free(&d->_pkt);
    if (d->_vcodec) ff->avcodec_free_context(&d->_vcodec);
    if (d->_acodec) ff->avcodec_free_context(&d->_acodec);
    if (d->_fmt)    ff->avformat_close_input(&d->_fmt);
    free(d->_pcm);
}

/* Does either relevant buffer still need filling? Both streams are decoded up to
   the lookahead horizon: what the UI thread has already consumed is irrelevant,
   the decoder only cares how far it has read. */
static bool decoder_needs_work(Video* v)   // [lock(_lock)]
{
    if (v->_seek_ms >= 0) return true;
    if (v->_eof) return false;

    int64_t horizon = v->_play_ms + v->_ahead_ms;
    if (v->_video_to_ms < horizon) return true;
    if (v->_has_audio && v->_audio_to_ms < horizon) return true;
    return false;
}

static void mark_eof(Video* v)   // [lock(_lock)]
{
    v->_eof = true;
}

static void decode_video_packet(Decoder* d)
{
    const LibFFmpeg* ff = d->_ff;
    if (ff->avcodec_send_packet(d->_vcodec, d->_pkt) < 0) return;
    while (ff->avcodec_receive_frame(d->_vcodec, d->_frame) == 0)
        push_frame(d, -1);
}

static void decode_audio_packet(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    if (ff->avcodec_send_packet(d->_acodec, d->_pkt) < 0) return;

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
                return;
            }
            d->_swr = swr;
        }

        int wanted = ff->swr_get_out_samples(d->_swr, d->_frame->nb_samples);
        if (wanted <= 0) continue;

        if ((size_t)wanted * 2 > d->_pcm_space) {
            size_t space = (size_t)wanted * 2;
            short* grown = (short*)grow(d->_pcm, space * sizeof(short));
            if (!grown) { util_set_error("out of memory for the audio scratch"); return; }
            d->_pcm = grown;
            d->_pcm_space = space;
        }

        uint8_t* planes[1] = { (uint8_t*)d->_pcm };
        int got = ff->swr_convert(d->_swr, planes, wanted, d->_frame->extended_data,
                                  d->_frame->nb_samples);
        if (got <= 0) continue;

        AcquireSRWLockExclusive(&v->_lock);
        pcm_append(v, d->_pcm, (size_t)got * 2);
        v->_audio_to_ms = pts_to_ms(d->_frame->pts, d->_fmt->streams[d->_astream]->time_base)
                        - d->_base_ms;
        ReleaseSRWLockExclusive(&v->_lock);
    }
}

/* Container -> one packet -> the buffers. false when the file is exhausted. */
static bool decoder_step(Decoder* d)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    int r = ff->av_read_frame(d->_fmt, d->_pkt);
    if (r == AVERROR_EOF) {
        ff->avcodec_send_packet(d->_vcodec, NULL);     /* flush what is still inside */
        if (d->_acodec) ff->avcodec_send_packet(d->_acodec, NULL);
        if (d->_frames_decoded == 0) {
            decoder_fail(d, "FFmpeg found no picture in \"%s\"", path_basename(v->_path));
            return false;
        }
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
   only rebuild the decoder state and are dropped; the frame reached carries the
   target as its display time. */
static int64_t picture_display_ms(Decoder* d)   // [lock(PRIVATE("decoder thread"))]
{
    AVStream* st = d->_fmt->streams[d->_vstream];
    int64_t pts = d->_frame->pts == AV_NOPTS_VALUE ? st->start_time : d->_frame->pts;
    return pts_to_ms(pts, st->time_base) - d->_base_ms;
}

static void decoder_seek(Decoder* d, int target_ms)
{
    Video* v = d->_video;
    const LibFFmpeg* ff = d->_ff;

    /* A target past the last frame lands on that frame: the container has no
       timestamp for times beyond the end of the stream. */
    int land_ms = target_ms;
    int64_t total = container_duration_ms(d->_fmt);
    int delay = frame_delay_ms(d);
    if (land_ms >= total) land_ms = (int)(total - delay) >= 0 ? (int)(total - delay) : 0;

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
       before the beginning keeps every packet. */
    d->_drop_before_pts = target_ms > 0
                        ? ms_to_pts(target_ms + d->_base_ms, d->_fmt->streams[d->_astream]->time_base)
                        : AV_NOPTS_VALUE;

    AcquireSRWLockExclusive(&v->_lock);
    v->_eof = false;
    frames_clear(v);
    pcm_clear(v);
    v->_video_to_ms = target_ms;
    v->_audio_to_ms = target_ms;
    ReleaseSRWLockExclusive(&v->_lock);

    /* FFmpeg rewinds to the keyframe before the target. The frames in between
       are needed as references and are decoded but not queued; the frame that
       reaches the target is queued, stamped with the target. */
    bool queued = false;
    while (!queued) {
        int r = ff->av_read_frame(d->_fmt, d->_pkt);
        if (r == AVERROR_EOF) {
            ff->avcodec_send_packet(d->_vcodec, NULL);      /* flush what is left */
            while (ff->avcodec_receive_frame(d->_vcodec, d->_frame) == 0)
                if (picture_display_ms(d) >= land_ms) { push_frame(d, target_ms); queued = true; break; }
            AcquireSRWLockExclusive(&v->_lock);
            mark_eof(v);
            ReleaseSRWLockExclusive(&v->_lock);
            break;
        }
        if (r < 0) break;

        if (d->_pkt->stream_index == d->_vstream) {
            if (ff->avcodec_send_packet(d->_vcodec, d->_pkt) == 0) {
                while (ff->avcodec_receive_frame(d->_vcodec, d->_frame) == 0) {
                    if (picture_display_ms(d) >= land_ms) { push_frame(d, target_ms); queued = true; break; }
                }
            }
        } else if (d->_pkt->stream_index == d->_astream) {
            decode_audio_packet(d);
        }
        ff->av_packet_unref(d->_pkt);
    }

    AcquireSRWLockExclusive(&v->_lock);
    SetEvent(v->_work);   /* the buffers start empty: keep filling them */
    ReleaseSRWLockExclusive(&v->_lock);
}

static DWORD WINAPI decoder_thread(void* arg)
{
    TRACE_THREAD_CRASHES_BEGIN();
    Video* v = (Video*)arg;
    Decoder d;
    memset(&d, 0, sizeof(d));
    d._video = v;
    d._ff = v->_ffmpeg;

    if (decoder_open(&d, v)) {
        bool running = true;
        while (running) {
            WaitForSingleObject(v->_work, INFINITE);

            /* One wake covers all the work it asked for: the decoder keeps going
               while either relevant buffer is below the lookahead. */
            while (running) {
                AcquireSRWLockExclusive(&v->_lock);
                if (v->_stopping) {
                    ReleaseSRWLockExclusive(&v->_lock);
                    running = false;
                    break;
                }
                ResetEvent(v->_work);          /* this wake is spent */
                int target = v->_seek_ms;
                if (target >= 0) v->_seek_ms = -1;
                bool need = decoder_needs_work(v);
                ReleaseSRWLockExclusive(&v->_lock);

                if (target >= 0) decoder_seek(&d, target);
                else if (!need)  break;
                else             decoder_step(&d);
            }
        }
    }

    decoder_close(&d);
    util_thread_shutdown();
    TRACE_THREAD_CRASHES_END("decoder thread");
    return 0;
}

static void wake_decoder(Video* v)
{
    app_assert(v != NULL);
    SetEvent(v->_work);
    PostMessageW(window_handle(v->_owner_window), WM_APP, 1, 0);
}

/* ---------------------------------------------------------- the clock */

static void video_clock_tick(void* ctx, int delta_ms);

static void clock_start(Video* v)
{
    if (!v->_clock_armed) {
        clock_init(&v->_clock, v->_owner_window, video_clock_tick, v);
        v->_clock_armed = true;
    }
    clock_set_interval(&v->_clock, v->_frame_delay_ms > 0 ? v->_frame_delay_ms : 40);
    clock_resume(&v->_clock);
}

static void clock_stop(Video* v)
{
    if (!v->_clock_armed) return;
    clock_fini(&v->_clock);        /* a paused video has no clock at all */
    v->_clock_armed = false;
}

static void video_clock_tick(void* ctx, int delta_ms)
{
    Video* v = (Video*)ctx;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);
    if (v->_playing) {
        v->_play_ms += delta_ms;
        if (v->_duration_ms > 0 && v->_play_ms > v->_duration_ms) v->_play_ms = v->_duration_ms;
    }
    ReleaseSRWLockExclusive(&v->_lock);

    wake_decoder(v);
    ui_invalidate(window_render(v->_owner_window));
}

/* -------------------------------------------------------- create / destroy */

Video* video_create(Window* owner_window, const char* path)
{
    app_assert(owner_window != NULL);
    app_assert(path != NULL);
    app_assert(path[0] != '\0');

    LibFFmpeg* ff = ffmpeg_require();
    if (!ff) return NULL;

    Video* v = (Video*)heap_alloc(sizeof(Video));
    if (!v) { util_set_error("out of memory for the video object"); return NULL; }
    memset(v, 0, sizeof(*v));

    InitializeSRWLock(&v->_lock);
    buf_init(&v->_pcm);
    image_init(&v->_shown.pixels);
    v->_owner_window = owner_window;
    v->_ffmpeg = ff;
    v->_path = heap_strdup(path);
    v->_ahead_ms = config()->video_decode_ahead_ms;
    v->_volume = 100;
    v->_seek_ms = -1;

    v->_work         = CreateEventW(NULL, TRUE, FALSE, NULL);
    v->_terminal     = CreateEventW(NULL, TRUE, FALSE, NULL);
    v->_frames_ready = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!v->_work || !v->_terminal || !v->_frames_ready) {
        util_set_error("could not create the decoder events (error %lu)",
                       (unsigned long)GetLastError());
        video_destroy(v);
        return NULL;
    }

    v->_thread = CreateThread(NULL, 0, decoder_thread, v, 0, NULL);
    if (!v->_thread) {
        util_set_error("could not start the video decoder thread (error %lu)",
                       (unsigned long)GetLastError());
        video_destroy(v);
        return NULL;
    }

    if (config()->autoplay) video_set_playing(v, true);
    wake_decoder(v);
    return v;
}

void video_destroy(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);
    v->_stopping = true;
    ReleaseSRWLockExclusive(&v->_lock);
    SetEvent(v->_work);

    if (v->_thread) {
        WaitForSingleObject(v->_thread, 5000);
        CloseHandle(v->_thread);
        v->_thread = NULL;
    }

    if (v->_clock_armed) { clock_fini(&v->_clock); v->_clock_armed = false; }
    audio_sink_close(&v->_audio);

    frames_clear(v);
    image_clear(&v->_shown.pixels);
    free(v->_frames);
    buf_free(&v->_pcm);
    error_clear(&v->_error);
    free(v->_path);

    if (v->_work)         CloseHandle(v->_work);
    if (v->_terminal)     CloseHandle(v->_terminal);
    if (v->_frames_ready) CloseHandle(v->_frames_ready);

    DBG_memset(v, sizeof(*v));
    free(v);
}

/* --------------------------------------------------------- UI thread */

bool video_harvest(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);

    if (!v->_ready) { ReleaseSRWLockExclusive(&v->_lock); return false; }

    if (v->_has_audio && !v->_audio_up) {
        if (audio_sink_open(&v->_audio, v->_audio_rate)) {
            v->_audio_up = true;
            audio_sink_set_volume(&v->_audio, (float)v->_volume / 100.0f);
            if (!v->_playing) audio_sink_pause(&v->_audio);
        } else {
            v->_has_audio = false;   /* no device: the video plays silently */
        }
    }

    bool new_frame = false;
    while (v->_frame_count > 0 && v->_frames[0].pts_ms <= v->_play_ms) {
        /* The queued frame becomes the one on screen: its pixels move to _shown,
           so no slot may keep them a second time. */
        image_clear(&v->_shown.pixels);
        v->_shown = v->_frames[0];
        image_init(&v->_frames[0].pixels);
        v->_frame_count--;
        memmove(&v->_frames[0], &v->_frames[1], (size_t)v->_frame_count * sizeof(VideoFrame));
        image_init(&v->_frames[v->_frame_count].pixels);   /* the slot the shift duplicated */
        new_frame = true;
    }
    if (v->_frame_count == 0) ResetEvent(v->_frames_ready);

    if (v->_audio_up) {
        while (audio_sink_queued_buffers(&v->_audio) < AUDIO_MAX_QUEUED) {
            size_t waiting = pcm_waiting_samples(v);
            if (waiting == 0) break;
            size_t n = waiting > AUDIO_CHUNK_SAMPLES ? AUDIO_CHUNK_SAMPLES : waiting;
            if (!audio_sink_submit(&v->_audio, (const short*)(v->_pcm.data + v->_pcm_taken * 2),
                                   (int)n)) break;
            v->_pcm_taken += n;
        }
    }

    /* Every packet of the file is decoded and handed on, and the clock has run
       out of the file: the run is over. */
    bool drained = v->_eof && v->_frame_count == 0 &&
                   pcm_waiting_samples(v) == 0 &&
                   (!v->_audio_up || audio_sink_queued_buffers(&v->_audio) == 0) &&
                   v->_play_ms >= v->_duration_ms;
    if (v->_playing && drained) {
        if (config()->loop_videos) {
            v->_play_ms = 0;
            pcm_clear(v);
            if (v->_audio_up) audio_sink_flush(&v->_audio);
            v->_seek_ms = 0;
            SetEvent(v->_work);   /* the decoder thread restarts the run */
        } else {
            v->_playing = false;
            clock_stop(v);
            if (v->_audio_up) audio_sink_pause(&v->_audio);
        }
    }

    if (v->_ready) {
        UIBar* bar = window_bar(v->_owner_window);
        if (bar) {
            ui_bar_set_seek_range(bar, 0, v->_duration_ms);
            ui_bar_set_seek(bar, (int)v->_play_ms);
            ui_bar_media_has_audio(bar, v->_has_audio);
        }
    }

    ReleaseSRWLockExclusive(&v->_lock);
    if (new_frame) wake_decoder(v);
    return new_frame;
}

const Image* video_frame(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    const Image* im = image_is_valid(&v->_shown.pixels) ? &v->_shown.pixels : NULL;
    ReleaseSRWLockShared(&v->_lock);
    return im;
}

static bool video_ready_q(Video* v)   // [lock(_lock)]
{
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool ready = v->_ready;
    ReleaseSRWLockShared(&v->_lock);
    return ready;
}

static bool video_failed_q(Video* v)  // [lock(_lock)]
{
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool failed = v->_failed;
    ReleaseSRWLockShared(&v->_lock);
    return failed;
}

bool        video_ready(const Video* video)  { return video_ready_q((Video*)video); }
bool        video_failed(const Video* video) { return video_failed_q((Video*)video); }

const char* video_error(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    const char* text = error_get(v->_error);
    ReleaseSRWLockShared(&v->_lock);
    return text;
}

int video_width(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int w = v->_width;
    ReleaseSRWLockShared(&v->_lock);
    return w;
}

int video_height(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int h = v->_height;
    ReleaseSRWLockShared(&v->_lock);
    return h;
}

int video_duration_ms(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int d = v->_duration_ms;
    ReleaseSRWLockShared(&v->_lock);
    return d;
}

int video_frame_delay_ms(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int d = v->_frame_delay_ms;
    ReleaseSRWLockShared(&v->_lock);
    return d;
}

bool video_has_audio(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool has = v->_has_audio;
    ReleaseSRWLockShared(&v->_lock);
    return has;
}

bool video_playing(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool playing = v->_playing;
    ReleaseSRWLockShared(&v->_lock);
    return playing;
}

int video_position_ms(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int ms = (int)v->_play_ms;
    ReleaseSRWLockShared(&v->_lock);
    return ms;
}

bool video_eof(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    bool eof = v->_eof;
    ReleaseSRWLockShared(&v->_lock);
    return eof;
}

void video_set_playing(Video* video, bool playing)
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);
    if (v->_playing == playing) { ReleaseSRWLockExclusive(&v->_lock); return; }
    v->_playing = playing;
    if (playing) {
        clock_start(v);
        if (v->_audio_up) audio_sink_resume(&v->_audio);
    } else {
        clock_stop(v);
        if (v->_audio_up) audio_sink_pause(&v->_audio);
    }
    ReleaseSRWLockExclusive(&v->_lock);
    wake_decoder(v);
}

void video_toggle(Video* video)
{
    video_set_playing(video, !video_playing(video));
}

void video_seek(Video* video, int ms)
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockExclusive(&v->_lock);
    int target = clamp_to_duration(v, ms);
    v->_seek_ms = target;
    v->_play_ms = target;
    v->_eof = false;        /* reading resumes from the seek position */
    frames_clear(v);        /* the frames decoded before the seek are gone */
    pcm_clear(v);
    ResetEvent(v->_frames_ready);
    if (v->_audio_up) audio_sink_flush(&v->_audio);
    ReleaseSRWLockExclusive(&v->_lock);
    wake_decoder(v);
}

void video_step_frame(Video* video, int direction)
{
    Video* v = video;
    app_assert(v != NULL);

    AcquireSRWLockShared(&v->_lock);
    int step = v->_frame_delay_ms > 0 ? v->_frame_delay_ms : 40;
    int pos = (int)v->_play_ms;
    ReleaseSRWLockShared(&v->_lock);

    video_seek(v, pos + direction * step);
}

void video_set_prescale(Video* video, bool enable, int width, int height)
{
    Video* v = video;
    app_assert(v != NULL);
    AcquireSRWLockExclusive(&v->_lock);
    v->_prescale = enable;
    v->_prescale_w = width;
    v->_prescale_h = height;
    ReleaseSRWLockExclusive(&v->_lock);
}

Clock* video_clock(Video* video)
{
    Video* v = video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    Clock* clock = v->_clock_armed ? &v->_clock : NULL;
    ReleaseSRWLockShared(&v->_lock);
    return clock;
}

void video_set_volume(Video* video, int percent)
{
    Video* v = video;
    app_assert(v != NULL);
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;

    AcquireSRWLockExclusive(&v->_lock);
    v->_volume = percent;
    if (v->_audio_up) audio_sink_set_volume(&v->_audio, (float)percent / 100.0f);
    ReleaseSRWLockExclusive(&v->_lock);
}

int video_volume(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int percent = v->_volume;
    ReleaseSRWLockShared(&v->_lock);
    return percent;
}

#ifndef WITHOUT_TESTS
bool test_video_wait_terminal(Video* video, int timeout_ms)
{
    Video* v = video;
    app_assert(v != NULL);
    return WaitForSingleObject(v->_terminal, (DWORD)timeout_ms) == WAIT_OBJECT_0;
}

/* Blocks until `count` decoded frames are queued. False when the file runs out
   or the timeout passes first. */
bool test_video_wait_frames(Video* video, int count, int timeout_ms)
{
    Video* v = video;
    app_assert(v != NULL);
    app_assert(count >= 0);

    unsigned long long start = GetTickCount64();
    while (test_video_frames_ready(v) < count) {
        if (video_eof(v)) break;
        ResetEvent(v->_frames_ready);
        wake_decoder(v);
        if (WaitForSingleObject(v->_frames_ready, (DWORD)timeout_ms) == WAIT_TIMEOUT) break;
        if (GetTickCount64() - start > (unsigned long long)timeout_ms) break;
    }
    return test_video_frames_ready(v) >= count;
}

int test_video_frames_ready(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int count = v->_frame_count;
    ReleaseSRWLockShared(&v->_lock);
    return count;
}

/* How far the decoder has read into the file, in display milliseconds. */
int test_video_decoded_ms(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    int64_t to = v->_video_to_ms;
    ReleaseSRWLockShared(&v->_lock);
    return (int)to;
}

/* Blocks until the decoder has queued a frame whose display time reaches
   `target_ms`: the frame a seek to that time lands on. */
bool test_video_wait_seek(Video* video, int target_ms, int timeout_ms)
{
    Video* v = video;
    app_assert(v != NULL);

    unsigned long long start = GetTickCount64();
    while (true) {
        AcquireSRWLockShared(&v->_lock);
        bool queued = v->_frame_count > 0 && v->_frames[0].pts_ms >= target_ms;
        ReleaseSRWLockShared(&v->_lock);
        if (queued) break;

        if (GetTickCount64() - start > (unsigned long long)timeout_ms) break;
        ResetEvent(v->_frames_ready);
        wake_decoder(v);
        if (WaitForSingleObject(v->_frames_ready, 200) == WAIT_TIMEOUT) break;
    }

    AcquireSRWLockShared(&v->_lock);
    bool reached = v->_frame_count > 0 && v->_frames[0].pts_ms >= target_ms;
    ReleaseSRWLockShared(&v->_lock);
    return reached;
}

int test_video_pcm_samples(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    AcquireSRWLockShared(&v->_lock);
    size_t waiting = pcm_waiting_samples(v);
    ReleaseSRWLockShared(&v->_lock);
    return (int)waiting;
}

int test_video_decode_ahead_ms(const Video* video)
{
    Video* v = (Video*)video;
    app_assert(v != NULL);
    return v->_ahead_ms;
}
#endif // !WITHOUT_TESTS

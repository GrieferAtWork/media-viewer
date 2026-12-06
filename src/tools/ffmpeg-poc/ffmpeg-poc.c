/*
 * ffmpeg-poc.c (plain C) - FFmpeg-through-GDI player POC: binds the FFmpeg DLLs
 * at runtime and drives a plain GDI window, with audio out of XAudio2.
 *
 *   ffmpeg-poc.exe <video-file> [--frames N] [--loop] [--volume 0-100]
 *                              [--seek MS] [--ffmpeg-bin DIR]
 *
 * Window 800x600, video inside a 400x300 frame. Drag moves the frame, SPACE
 * pauses, -/+ change volume, a bottom track bar seeks. The run ends once the
 * file has been fully played; --loop restarts at EOF instead.
 * Behaviour details: doc/ffmpeg-poc.md.
 */
#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "ffmpeg.h"
#include "audio.h"

#define WINDOW_W      800
#define WINDOW_H      600
#define BAR_BAND      42      /* reserved band at the bottom: the seek bar */
#define CLIENT_H      (WINDOW_H - BAR_BAND)
#define FRAME_W       400
#define FRAME_H       300
#define BAR_MARGIN    12
#define BAR_H         22
#define ID_SEEK_BAR   100

#define FRAME_QUEUE_LEN 8     /* decoded frames held for A/V sync */
#define AUDIO_MAX_QUEUED 8    /* XAudio2 buffers in flight before reading stalls */
#define PACKET_CAP      2048  /* slots per stream queue; also the settling ceiling */
#define PACKET_LIMIT    64    /* packets buffered per stream while playing */

/* A decoded, already-scaled video frame. */
typedef struct Frame {
    uint8_t *pixels;   // [1..1] [owned] view_w * view_h BGRA
    int64_t when_ms;   // display time, relative to the earliest stream start
} Frame;

/* Refcounted packets of one stream, in file order, in a fixed-size ring. */
typedef struct PacketQueue {
    AVPacket *packets;  // [0..1] [owned] [1..PACKET_CAP] live range: [head, head+count)
    int head;           // index of the oldest packet: 0..PACKET_CAP-1
    int count;          // live packets: 0..limit
    int limit;          // packets buffered before reading stalls: 0..PACKET_CAP
} PacketQueue;

/* Playback position. The voice drives it while it is producing samples; the
 * wall clock covers the gaps (before the first sample, while paused, past EOF). */
typedef struct Clock {
    LONGLONG qpc_freq;      // [const]
    LONGLONG anchor_qpc;    // QPC tick at which the wall clock equals `ms`
    int64_t  ms;            // current position; never moves backwards
    int64_t  audio_base_ms; // [valid_if(audio_baselined)] wall time of the voice's first sample
    bool     audio_baselined;  // the voice has emitted samples since the last flush
} Clock;

typedef struct Player {
    HWND    hwnd;             // [1..1]
    Ffmpeg  ff;               // [1..1] after load_ffmpeg()
    Audio   audio;            // [1..1] after audio_open(); inert without an audio stream
    wchar_t title[256];       // [const] file name shown in the caption

    AVFormatContext *fmt;     // [0..1] [owned] the container
    AVCodecContext  *codec;   // [0..1] [owned] video decoder
    AVFrame         *frame;   // [0..1] [owned]
    AVPacket        *pkt;     // [1..1] [owned] scratch packet for av_read_frame()
    SwsContext      *sws;     // [0..1] [owned] decoder output format -> RGB32
    PacketQueue     video_pk; // [owned]
    PacketQueue     audio_pk; // [owned]
    int video_stream;         // [const] index of the decoded video stream
    int64_t base_time_ms;       // [const] start time of the earliest stream
    int64_t duration_ms;      // [const] length of the file, 0 when the container reports none

    int view_w, view_h;       // [const] video size after the aspect-preserving fit
    int view_x, view_y;       // [const] video position inside the frame rect
    int frame_delay_ms;       // [const]

    Frame queue[FRAME_QUEUE_LEN];  // decoded frames, oldest first
    int   q_head;                  // slot of the oldest queued frame: 0..FRAME_QUEUE_LEN-1
    int   q_count;                 // queued frames: 0..FRAME_QUEUE_LEN
    const uint8_t *shown;          // [0..1] pixels of the frame on screen

    Clock clock;

    int frames_done;           // frames painted
    int frames_decoded;        // frames decoded; the fallback for files without pts
    int frames_limit;          // [const] 0 = unlimited

    int frame_x, frame_y;      // top-left of the frame rect
    bool  dragging;            // a frame drag is in progress
    int   grab_dx, grab_dy;    // [valid_if(dragging)] mouse offset from the frame origin

    bool loop;                 // restart automatically at EOF; cleared if the file cannot be rewound
    bool paused;
    bool eof;
    bool quit;

    HWND    seek_bar;          // [0..1] track bar in the bottom band
    WNDPROC bar_proc;          // [valid_if(seek_bar)] the stock proc of the track bar
    int64_t bar_pos_ms;        // position last pushed into the bar
    bool    scrubbing;         // the seek thumb is held down
    bool    scrub_playing;     // play state the scrub interrupted

    HBITMAP  backbmp;          // [0..1] [owned] WINDOW_W x CLIENT_H off-screen buffer
    HDC      backdc;           // [0..1] [owned] the DC selecting backbmp
    uint8_t *backbits;         // [0..1] pixels of backbmp
} Player;

/* ------------------------------------------------------------- packet queues  */

static bool packet_queue_init(PacketQueue *q)
{
    q->packets = (AVPacket *)calloc(PACKET_CAP, sizeof(AVPacket));
    q->head = 0;
    q->count = 0;
    q->limit = PACKET_LIMIT;
    return q->packets != NULL;
}

/* Refcounted copy of `src` at the tail; false when the queue is at its limit. */
static bool packet_queue_push(Player *p, PacketQueue *q, const AVPacket *src)
{
    if (q->count >= q->limit) return false;
    if (q->head + q->count == PACKET_CAP) {      /* the ring is full: compact it */
        memmove(q->packets, q->packets + q->head, (size_t)q->count * sizeof(AVPacket));
        q->head = 0;
    }
    if (p->ff.av_packet_ref(&q->packets[q->head + q->count], src) < 0) return false;
    q->count++;
    return true;
}

static AVPacket *packet_queue_front(const PacketQueue *q)
{
    return &q->packets[q->head];
}

static void packet_queue_pop(Player *p, PacketQueue *q)
{
    if (q->count == 0) return;
    p->ff.av_packet_unref(&q->packets[q->head]);
    q->head++;
    q->count--;
}

static void packet_queue_clear(Player *p, PacketQueue *q)
{
    while (q->count > 0) packet_queue_pop(p, q);
}

static void packet_queue_release(Player *p, PacketQueue *q)
{
    packet_queue_clear(p, q);
    free(q->packets);
    q->packets = NULL;
}

/* ------------------------------------------------------------- timing         */

static LONGLONG qpc_frequency(void)
{
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    return f.QuadPart;
}

static LONGLONG qpc_now(void)
{
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    return t.QuadPart;
}

/* A stream timestamp in ms; 0 when it is missing or the time base is unusable. */
static int64_t pts_to_ms(int64_t pts, AVRational tb)
{
    if (pts == AV_NOPTS_VALUE || tb.num <= 0 || tb.den <= 0) return 0;
    return (int64_t)((double)pts * tb.num * 1000.0 / tb.den);
}

/* `ms` of container time expressed in a stream's own time base. */
static int64_t ms_to_pts(int64_t ms, AVRational tb)
{
    if (tb.num <= 0 || tb.den <= 0) return 0;
    return (int64_t)((double)ms * tb.den / (1000.0 * tb.num));
}

static int64_t stream_time_ms(const AVFormatContext *fmt, int stream)
{
    if (stream < 0) return 0;
    return pts_to_ms(fmt->streams[stream]->start_time, fmt->streams[stream]->time_base);
}

static int64_t earliest_start_ms(const AVFormatContext *fmt)
{
    int64_t best = INT64_MAX;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++) {
        int64_t st = stream_time_ms(fmt, (int)i);
        if (st < best) best = st;
    }
    return best == INT64_MAX ? 0 : best;
}

static int64_t file_duration_ms(const AVFormatContext *fmt)
{
    int64_t best = 0;
    if (fmt->duration > 0) best = fmt->duration * 1000 / AV_TIME_BASE;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++) {
        int64_t ms = pts_to_ms(fmt->streams[i]->duration, fmt->streams[i]->time_base);
        if (ms > best) best = ms;
    }
    return best;
}

/* Re-anchor the wall-clock fallback so it continues from the current position. */
static void clock_anchor(Player *p)
{
    p->clock.anchor_qpc = qpc_now() - (LONGLONG)p->clock.ms * p->clock.qpc_freq / 1000;
}

static void clock_set(Player *p, int64_t ms)
{
    p->clock.ms = ms;
    p->clock.audio_baselined = false;
    clock_anchor(p);
}

static void clock_advance(Player *p)
{
    uint64_t played = audio_samples_played(&p->audio);
    int64_t ms;

    if (played > 0 && (!p->eof || audio_queued_buffers(&p->audio) > 0)) {
        /* Baseline the voice on the wall clock at its first emitted sample. */
        if (!p->clock.audio_baselined) {
            p->clock.audio_base_ms = p->clock.ms - p->audio.start_offset_ms;
            p->clock.audio_baselined = true;
        }
        ms = p->clock.audio_base_ms + p->audio.start_offset_ms +
             (int64_t)(played * 1000 / (uint64_t)p->audio.sample_rate);
    } else {
        ms = (int64_t)((qpc_now() - p->clock.anchor_qpc) * 1000 / p->clock.qpc_freq);
    }
    if (ms > p->clock.ms) p->clock.ms = ms;
}

/* ------------------------------------------------------------- opening video  */

static int first_stream_of_type(const AVFormatContext *fmt, enum AVMediaType type)
{
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++)
        if (fmt->streams[i]->codecpar->codec_type == type) return (int)i;
    return -1;
}

static int frame_delay_ms(const AVFormatContext *fmt, int stream)
{
    AVRational fps = fmt->streams[stream]->avg_frame_rate;
    if (fps.num <= 0 || fps.den <= 0) fps = fmt->streams[stream]->r_frame_rate;
    if (fps.num <= 0 || fps.den <= 0) return 40;               /* 25 fps */
    int ms = (int)(1000.0 * fps.den / fps.num + 0.5);
    return ms < 1 ? 1 : ms;
}

/* Fit the source into the frame rect, keeping the aspect ratio. */
static void fit_view(Player *p, int src_w, int src_h)
{
    double scale = 1.0;
    if (src_w > FRAME_W || src_h > FRAME_H) {
        scale = (double)FRAME_W / src_w;
        double by_height = (double)FRAME_H / src_h;
        if (by_height < scale) scale = by_height;
    }
    p->view_w = src_w * scale < 1 ? 1 : (int)(src_w * scale);
    p->view_h = src_h * scale < 1 ? 1 : (int)(src_h * scale);
    p->view_x = (FRAME_W - p->view_w) / 2;
    p->view_y = (FRAME_H - p->view_h) / 2;
}

static bool open_video(Player *p, const char *filename)
{
    AVFormatContext *fmt = NULL;
    int r = p->ff.avformat_open_input(&fmt, filename, NULL, NULL);
    if (r < 0) { ff_error(&p->ff, r); return false; }
    p->fmt = fmt;
    printf("[info] opened %s\n", filename);

    r = p->ff.avformat_find_stream_info(fmt, NULL);
    if (r < 0) { ff_error(&p->ff, r); return false; }

    int video = first_stream_of_type(fmt, AVMEDIA_TYPE_VIDEO);
    int audio = first_stream_of_type(fmt, AVMEDIA_TYPE_AUDIO);
    if (video < 0) { printf("[error] no video stream in %s\n", filename); return false; }
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++)
        if ((int)i != video && (int)i != audio)
            printf("[info] stream %d ignored: neither video nor audio\n", (int)i);

    p->video_stream    = video;
    p->base_time_ms    = earliest_start_ms(fmt);
    p->duration_ms     = file_duration_ms(fmt);
    p->frame_delay_ms  = frame_delay_ms(fmt, video);
    printf("[info] %d stream(s), duration %lld ms, one frame every %d ms\n",
           fmt->nb_streams, (long long)p->duration_ms, p->frame_delay_ms);

    p->codec = open_decoder(&p->ff, fmt, video);
    if (!p->codec) return false;
    if (p->codec->width <= 0 || p->codec->height <= 0) {
        printf("[error] the video has no dimensions\n");
        return false;
    }
    fit_view(p, p->codec->width, p->codec->height);
    printf("[info] %dx%d source fitted into the %dx%d frame\n",
           p->codec->width, p->codec->height, p->view_w, p->view_h);

    p->frame = p->ff.av_frame_alloc();
    p->pkt   = p->ff.av_packet_alloc();
    if (!p->frame || !p->pkt) { printf("[error] out of memory\n"); return false; }

    size_t pixels = (size_t)p->view_w * (size_t)p->view_h * 4;
    for (int i = 0; i < FRAME_QUEUE_LEN; i++) {
        p->queue[i].pixels = (uint8_t *)calloc(pixels, 1);
        if (!p->queue[i].pixels) { printf("[error] out of memory\n"); return false; }
    }
    if (!packet_queue_init(&p->video_pk) || !packet_queue_init(&p->audio_pk)) {
        printf("[error] out of memory\n");
        return false;
    }

    if (!audio_open(&p->audio, &p->ff, fmt, audio,
                    stream_time_ms(fmt, audio) - p->base_time_ms, p->audio.volume))
        printf("[warn] continuing without sound\n");

    return true;
}

/* ------------------------------------------------------------- rendering      */

static bool create_backbuffer(Player *p)
{
    BITMAPINFO bi;
    memset(&bi, 0, sizeof bi);
    bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth       = WINDOW_W;
    bi.bmiHeader.biHeight      = -CLIENT_H;   /* top-down rows */
    bi.bmiHeader.biPlanes      = 1;
    bi.bmiHeader.biBitCount    = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    p->backbmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&p->backbits, NULL, 0);
    if (!p->backbmp) return false;
    p->backdc = CreateCompatibleDC(NULL);
    if (!p->backdc) return false;
    SelectObject(p->backdc, p->backbmp);
    return true;
}

static void clamp_frame(Player *p)
{
    if (p->frame_x < 0) p->frame_x = 0;
    if (p->frame_y < 0) p->frame_y = 0;
    if (p->frame_x > WINDOW_W - FRAME_W) p->frame_x = WINDOW_W - FRAME_W;
    if (p->frame_y > CLIENT_H - FRAME_H) p->frame_y = CLIENT_H - FRAME_H;
}

static void render(Player *p)
{
    HBRUSH bg = CreateSolidBrush(RGB(16, 16, 16));
    RECT full = { 0, 0, WINDOW_W, CLIENT_H };
    FillRect(p->backdc, &full, bg);
    DeleteObject(bg);

    HBRUSH border = CreateSolidBrush(RGB(90, 90, 90));
    RECT fr = { p->frame_x, p->frame_y, p->frame_x + FRAME_W, p->frame_y + FRAME_H };
    FrameRect(p->backdc, &fr, border);
    DeleteObject(border);

    if (p->shown) {
        BITMAPINFO vi;
        memset(&vi, 0, sizeof vi);
        vi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        vi.bmiHeader.biWidth       = p->view_w;
        vi.bmiHeader.biHeight      = -p->view_h;   /* top-down rows */
        vi.bmiHeader.biPlanes      = 1;
        vi.bmiHeader.biBitCount    = 32;
        vi.bmiHeader.biCompression = BI_RGB;
        SetDIBitsToDevice(p->backdc, p->frame_x + p->view_x, p->frame_y + p->view_y,
                          p->view_w, p->view_h, 0, 0, 0, p->view_h,
                          p->shown, &vi, DIB_RGB_COLORS);
    }

    HFONT font = CreateFontW(16, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Consolas");
    SelectObject(p->backdc, font);
    SetTextColor(p->backdc, RGB(220, 220, 220));
    SetBkMode(p->backdc, TRANSPARENT);
    wchar_t line[512];
    int n = _snwprintf(line, sizeof line,
                       L"%s  |  %s  |  frame %d at (%d,%d)  |  t %.1f / %.1f s  |  vol %d%%  |  space = pause, drag = pan, +/- = volume",
                       p->title, p->eof ? L"eof" : (p->paused ? L"paused" : L"playing"),
                       p->frames_done, p->frame_x, p->frame_y,
                       (double)p->clock.ms / 1000.0, (double)p->duration_ms / 1000.0,
                       (int)(p->audio.volume * 100.0f + 0.5f));
    TextOutW(p->backdc, 10, 8, line, n);
    DeleteObject(font);

    /* The bottom band is painted once, when the seek bar is created. */
    HDC dc = GetDC(p->hwnd);
    BitBlt(dc, 0, 0, WINDOW_W, CLIENT_H, p->backdc, 0, 0, SRCCOPY);
    ReleaseDC(p->hwnd, dc);
}

/* ------------------------------------------------------------- decode loop    */

static void mark_eof(Player *p)
{
    p->eof = true;
    clock_anchor(p);
}

/* Display time of the frame in the decoder output, relative to the container. */
static int64_t frame_when_ms(const Player *p)
{
    AVRational tb = p->fmt->streams[p->video_stream]->time_base;
    if (p->frame->pts != AV_NOPTS_VALUE && tb.num > 0 && tb.den > 0)
        return pts_to_ms(p->frame->pts, tb) - p->base_time_ms;
    return (int64_t)p->frames_decoded * p->frame_delay_ms;
}

static void scale_into(Player *p, uint8_t *dst)
{
    uint8_t *out[4] = { dst, NULL, NULL, NULL };
    const int stride[4] = { p->view_w * 4, 0, 0, 0 };
    p->ff.sws_scale(p->sws, p->frame->data, p->frame->linesize, 0, p->frame->height, out, stride);
}

/* Feed one video packet to the decoder. Returns true when a frame came out; its
 * pixels land in `dst` and its display time in *when_ms. */
static bool decode_video_packet(Player *p, const AVPacket *pkt, uint8_t *dst, int64_t *when_ms)
{
    const Ffmpeg *ff = &p->ff;

    int r = ff->avcodec_send_packet(p->codec, pkt);
    if (r < 0 && r != AVERROR(EAGAIN)) { ff_error(ff, r); return false; }

    r = ff->avcodec_receive_frame(p->codec, p->frame);
    if (r == AVERROR(EAGAIN)) return false;      /* decoder needs more input */
    if (r < 0) { ff_error(ff, r); mark_eof(p); return false; }

    if (!p->sws) {
        /* The scaler is built from the format the decoder actually produces. */
        p->sws = ff->sws_getContext(p->frame->width, p->frame->height,
                                    (enum AVPixelFormat)p->frame->format,
                                    p->view_w, p->view_h, AV_PIX_FMT_RGB32,
                                    SWS_BILINEAR, NULL, NULL, NULL);
        if (!p->sws) { printf("[error] could not create the scaler\n"); mark_eof(p); return false; }
        printf("[info] scaling %dx%d (pix fmt %d) -> %dx%d RGB32\n",
               p->frame->width, p->frame->height, p->frame->format, p->view_w, p->view_h);
    }

    *when_ms = frame_when_ms(p);
    p->frames_decoded++;
    scale_into(p, dst);
    return true;
}

/* Container -> packet queues, bounded by each queue's limit. */
static bool read_packets(Player *p)
{
    const Ffmpeg *ff = &p->ff;
    bool progress = false;

    while (!p->eof &&
           p->video_pk.count < p->video_pk.limit &&
           (!audio_active(&p->audio) || p->audio_pk.count < p->audio_pk.limit)) {
        int r = ff->av_read_frame(p->fmt, p->pkt);
        if (r == AVERROR_EOF) { printf("[info] end of file\n"); mark_eof(p); break; }
        if (r < 0) { ff_error(ff, r); mark_eof(p); break; }

        PacketQueue *q = NULL;
        if (p->pkt->stream_index == p->video_stream)      q = &p->video_pk;
        else if (p->pkt->stream_index == p->audio.stream) q = &p->audio_pk;

        if (q) {
            if (!packet_queue_push(p, q, p->pkt)) { ff->av_packet_unref(p->pkt); break; }
            progress = true;
        }
        ff->av_packet_unref(p->pkt);
    }

    return progress;
}

/* Audio packet queue -> voice, at most AUDIO_MAX_QUEUED buffers in flight. */
static bool drain_audio(Player *p)
{
    bool progress = false;
    while (audio_active(&p->audio) &&
           p->audio_pk.count > 0 &&
           audio_queued_buffers(&p->audio) < AUDIO_MAX_QUEUED) {
        audio_decode(&p->audio, packet_queue_front(&p->audio_pk));
        packet_queue_pop(p, &p->audio_pk);
        progress = true;
    }
    return progress;
}

/* Video packet queue -> frame queue. */
static bool decode_video(Player *p)
{
    bool progress = false;
    while (p->q_count < FRAME_QUEUE_LEN && p->video_pk.count > 0) {
        int slot = (p->q_head + p->q_count) % FRAME_QUEUE_LEN;
        if (decode_video_packet(p, packet_queue_front(&p->video_pk),
                                p->queue[slot].pixels, &p->queue[slot].when_ms))
            p->q_count++;
        packet_queue_pop(p, &p->video_pk);
        progress = true;
    }
    return progress;
}

/* Read, decode and hand out packets. Audio first: the voice is the clock. */
static bool fill_pipeline(Player *p)
{
    bool progress = read_packets(p);
    progress |= drain_audio(p);
    progress |= decode_video(p);
    return progress;
}

/* Pop every frame whose display time has passed; paint the last one popped. */
static void render_due_frames(Player *p)
{
    int last = -1;
    while (p->q_count > 0 && p->queue[p->q_head].when_ms <= p->clock.ms) {
        last = p->q_head;
        p->q_head = (p->q_head + 1) % FRAME_QUEUE_LEN;
        p->q_count--;
    }
    if (last < 0) return;

    p->shown = p->queue[last].pixels;
    p->frames_done++;
    if (p->frames_done % 25 == 0) printf("[info] displayed %d frame(s)\n", p->frames_done);
    render(p);
}

/* True once everything read from the container has been decoded and played. */
static bool pipeline_drained(const Player *p)
{
    return p->eof && p->q_count == 0 &&
           p->video_pk.count == 0 && p->audio_pk.count == 0 &&
           audio_queued_buffers(&p->audio) == 0;
}

/* ------------------------------------------------------------- seeking        */

static int64_t clamp_ms(const Player *p, int64_t ms)
{
    if (ms < 0) return 0;
    if (p->duration_ms > 0 && ms > p->duration_ms) return p->duration_ms;
    return ms;
}

/* Seek the container to `ms`. FFmpeg lands on the keyframe at or before the
 * target, so the decoders have to run forward; audio decoded before the target
 * is dropped by Audio.drop_before_pts. */
static bool seek_to_ms(Player *p, int64_t ms)
{
    const Ffmpeg *ff = &p->ff;
    if (!p->fmt) return false;
    ms = clamp_ms(p, ms);

    int64_t ts = (ms + p->base_time_ms) * (int64_t)AV_TIME_BASE / 1000;
    if (ff->avformat_seek_file(p->fmt, -1, INT64_MIN, ts, INT64_MAX, AVSEEK_FLAG_BACKWARD) < 0) {
        printf("[info] seek to %lld ms not supported by this file\n", (long long)ms);
        return false;
    }

    ff->avcodec_flush_buffers(p->codec);
    if (p->audio.codec) ff->avcodec_flush_buffers(p->audio.codec);
    packet_queue_clear(p, &p->video_pk);
    packet_queue_clear(p, &p->audio_pk);
    audio_flush(&p->audio);
    if (p->audio.stream >= 0)
        p->audio.drop_before_pts = ms_to_pts(ms + p->base_time_ms,
                                            p->fmt->streams[p->audio.stream]->time_base);

    p->eof = false;
    p->q_count = 0;
    p->q_head = 0;
    p->frames_decoded = (int)(ms / p->frame_delay_ms);
    clock_set(p, ms);
    printf("[info] seeked to %lld ms\n", (long long)ms);
    return true;
}

/* Decode forward from the keyframe until a frame at or past the target is
 * produced. The frames before it only rebuild the decoder state and are
 * discarded; the frame reached is queued with the target as its display time,
 * so it is the picture at the target, and the packets left in the queue carry
 * the playback on. */
static void settle_to_target(Player *p, int64_t target_ms)
{
    const int slot = p->q_head;          /* the frame queue is empty after a seek */
    int64_t picture_ms = -1;

    p->audio_pk.limit = PACKET_CAP;      /* a paused voice takes no buffers, so
                                          * audio packets pile up in the queue */

    while (picture_ms < target_ms) {
        if (p->video_pk.count == 0) {
            if (read_packets(p) || drain_audio(p)) continue;
            break;                       /* nothing left to decode */
        }
        int64_t when;
        if (decode_video_packet(p, packet_queue_front(&p->video_pk),
                                p->queue[slot].pixels, &when))
            picture_ms = when;
        packet_queue_pop(p, &p->video_pk);
    }

    p->audio_pk.limit = PACKET_LIMIT;
    if (picture_ms >= 0) {
        p->queue[slot].when_ms = target_ms;
        p->q_count = 1;
    }
}

static void seek_to_position(Player *p, int64_t ms)
{
    ms = clamp_ms(p, ms);
    if (ms == p->bar_pos_ms) return;
    if (!seek_to_ms(p, ms)) return;
    p->bar_pos_ms = ms;
    settle_to_target(p, ms);
}

static void restart_playback(Player *p)
{
    if (!p->fmt) return;
    if (!seek_to_ms(p, 0)) {
        printf("[error] seeking back to the start failed; the file cannot be rewound\n");
        p->loop = false;
        return;
    }
    settle_to_target(p, 0);
    p->paused = false;
    printf("[info] restarting playback\n");
}

/* ------------------------------------------------------------- seek bar       */

static void seek_bar_set_pos(Player *p, int64_t ms)
{
    if (!p->seek_bar) return;
    ms = clamp_ms(p, ms);
    if (ms == p->bar_pos_ms) return;
    p->bar_pos_ms = ms;
    SendMessageW(p->seek_bar, TBM_SETPOS, TRUE, (LPARAM)ms);
}

/* A press on the track pages the thumb; retargeting the press onto the thumb
 * makes the control drag to the clicked spot instead. The press's own
 * notification reports the unchanged position, which is not a seek. */
static LRESULT CALLBACK seek_bar_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Player *p = (Player *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!p || !p->bar_proc) return DefWindowProcW(hwnd, msg, wp, lp);

    if (msg == WM_LBUTTONDOWN) {
        RECT thumb;
        SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);
        LONG cx = thumb.left + (thumb.right - thumb.left) / 2;
        LONG cy = thumb.top  + (thumb.bottom - thumb.top)  / 2;

        CallWindowProcW(p->bar_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, cy));
        CallWindowProcW(p->bar_proc, hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(LOWORD(lp), HIWORD(lp)));
        return 0;
    }
    return CallWindowProcW(p->bar_proc, hwnd, msg, wp, lp);
}

static void handle_seek_scroll(Player *p, int request, int position)
{
    switch (request) {
    case TB_THUMBTRACK:
        if (!p->scrubbing) {
            p->scrubbing     = true;
            p->scrub_playing = !p->paused;
            p->paused        = true;
            audio_pause(&p->audio);
        }
        seek_to_position(p, position);
        return;

    case TB_THUMBPOSITION:
        seek_to_position(p, position);
        return;

    /* Line, page, Home and End are applied by the control itself; seek to the
     * position it settled on. */
    case TB_LINEUP:
    case TB_LINEDOWN:
    case TB_PAGEUP:
    case TB_PAGEDOWN:
    case TB_TOP:
    case TB_BOTTOM:
        seek_to_position(p, (int)SendMessageW(p->seek_bar, TBM_GETPOS, 0, 0));
        return;

    case TB_ENDTRACK:
        if (p->scrubbing) {
            p->scrubbing = false;
            if (p->scrub_playing) {
                p->paused = false;
                clock_anchor(p);
                audio_resume(&p->audio);
            }
        }
        SetFocus(p->hwnd);   /* the keyboard shortcuts live on the window */
        return;
    }
}

static void create_seek_bar(Player *p)
{
    HDC dc = GetDC(p->hwnd);
    HBRUSH band = CreateSolidBrush(RGB(30, 30, 30));
    RECT r = { 0, CLIENT_H, WINDOW_W, WINDOW_H };
    FillRect(dc, &r, band);
    DeleteObject(band);
    ReleaseDC(p->hwnd, dc);

    if (p->duration_ms <= 0) {
        printf("[warn] the container reports no duration; the seek bar is disabled\n");
        return;
    }

    p->seek_bar = CreateWindowExW(0, TRACKBAR_CLASSW, L"Seek",
                                  WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                  BAR_MARGIN, CLIENT_H + (BAR_BAND - BAR_H) / 2,
                                  WINDOW_W - 2 * BAR_MARGIN, BAR_H,
                                  p->hwnd, (HMENU)ID_SEEK_BAR, NULL, NULL);
    if (!p->seek_bar) {
        printf("[error] could not create the seek bar (error %lu)\n",
               (unsigned long)GetLastError());
        return;
    }

    p->bar_proc = (WNDPROC)(void *)GetWindowLongPtrW(p->seek_bar, GWLP_WNDPROC);
    SetWindowLongPtrW(p->seek_bar, GWLP_USERDATA, (LONG_PTR)p);
    if (p->bar_proc) SetWindowLongPtrW(p->seek_bar, GWLP_WNDPROC, (LONG_PTR)seek_bar_proc);

    /* Positions are milliseconds: a range wider than 65535 needs the 32-bit
     * min/max messages. */
    SendMessageW(p->seek_bar, TBM_SETRANGEMIN, TRUE, 0);
    SendMessageW(p->seek_bar, TBM_SETRANGEMAX, TRUE, (LPARAM)p->duration_ms);
    SendMessageW(p->seek_bar, TBM_SETLINESIZE, 0, (LPARAM)p->frame_delay_ms);
    SendMessageW(p->seek_bar, TBM_SETPAGESIZE, 0, (LPARAM)1000);
    seek_bar_set_pos(p, 0);
    printf("[info] seek bar: 0 - %lld ms, one line = one frame\n",
           (long long)p->duration_ms);
}

/* ------------------------------------------------------------- main loop      */

static void pump_messages(Player *p)
{
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) { p->quit = true; return; }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

static void run(Player *p)
{
    clock_anchor(p);
    printf("[info] playing\n");

    while (!p->quit) {
        pump_messages(p);

        bool drained = pipeline_drained(p);
        if (drained) {
            if (!p->loop) break;                 /* nothing left to play */
            restart_playback(p);
            drained = false;
        }

        /* Past EOF the queued packets still have to reach the decoders. */
        if (!p->paused) {
            fill_pipeline(p);
            clock_advance(p);
        }
        render_due_frames(p);
        if (!p->scrubbing) seek_bar_set_pos(p, p->clock.ms);

        if (p->frames_limit > 0 && p->frames_done >= p->frames_limit) {
            printf("[info] frame limit reached (%d)\n", p->frames_limit);
            break;
        }
        Sleep(p->paused || drained ? 50 : 10);
    }
}

/* ------------------------------------------------------------- window         */

static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Player *p = (Player *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!p) return DefWindowProcW(hwnd, msg, wp, lp);

    switch (msg) {
    case WM_LBUTTONDOWN:
        p->dragging = true;
        p->grab_dx  = LOWORD(lp) - p->frame_x;
        p->grab_dy  = HIWORD(lp) - p->frame_y;
        printf("[info] drag started at (%d,%d)\n", LOWORD(lp), HIWORD(lp));
        return 0;

    case WM_MOUSEMOVE:
        if (p->dragging) {
            p->frame_x = LOWORD(lp) - p->grab_dx;
            p->frame_y = HIWORD(lp) - p->grab_dy;
            clamp_frame(p);
            render(p);
        }
        return 0;

    case WM_LBUTTONUP:
        if (p->dragging) {
            p->dragging = false;
            printf("[info] frame moved to (%d,%d)\n", p->frame_x, p->frame_y);
        }
        return 0;

    case WM_HSCROLL:
        if ((HWND)lp != p->seek_bar) return DefWindowProcW(hwnd, msg, wp, lp);
        handle_seek_scroll(p, (int)LOWORD(wp), (int)HIWORD(wp));
        return 0;

    case WM_KEYDOWN:
        if (wp == VK_SPACE) {
            p->paused = !p->paused;
            if (p->paused) audio_pause(&p->audio);
            else { clock_anchor(p); audio_resume(&p->audio); }
            printf("[info] %s\n", p->paused ? "paused" : "resumed");
            render(p);
        } else if (wp == VK_OEM_MINUS || wp == VK_OEM_PLUS) {
            audio_set_volume(&p->audio, p->audio.volume + (wp == VK_OEM_PLUS ? 0.1f : -0.1f));
            printf("[info] volume %d%%\n", (int)(p->audio.volume * 100.0f + 0.5f));
            render(p);
        }
        return 0;

    case WM_PAINT: {
        PAINTSTRUCT ps;
        BeginPaint(hwnd, &ps);
        render(p);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_DESTROY:
        printf("[info] window closed\n");
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void close_player(Player *p)
{
    audio_close(&p->audio);
    if (p->sws)   p->ff.sws_freeContext(p->sws);
    if (p->frame) p->ff.av_frame_free(&p->frame);
    if (p->pkt)   p->ff.av_packet_free(&p->pkt);
    if (p->codec) p->ff.avcodec_free_context(&p->codec);
    if (p->fmt)   p->ff.avformat_close_input(&p->fmt);
    packet_queue_release(p, &p->video_pk);
    packet_queue_release(p, &p->audio_pk);
    for (int i = 0; i < FRAME_QUEUE_LEN; i++) free(p->queue[i].pixels);
    if (p->backdc)  DeleteDC(p->backdc);
    if (p->backbmp) DeleteObject(p->backbmp);
    FreeLibrary(p->ff.avutil);
    FreeLibrary(p->ff.swresample);
    FreeLibrary(p->ff.swscale);
    FreeLibrary(p->ff.avcodec);
    FreeLibrary(p->ff.avformat);
    printf("[info] FFmpeg unloaded\n");
}

static void utf8_to_utf16(const char *src, wchar_t *dst, size_t dst_cap)
{
    if (MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, (int)dst_cap) <= 0) dst[0] = L'\0';
}

static void usage(void)
{
    printf("usage: ffmpeg-poc <video-file> [--frames N] [--loop] [--volume 0-100] [--seek MS] [--ffmpeg-bin DIR]\n");
}

int main(int argc, char **argv)
{
    const char *file    = NULL;
    wchar_t    bindir[MAX_PATH] = L"";
    int        frames   = 0;
    int        volume   = 100;
    int64_t    start_ms = 0;
    bool       loop     = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc)      frames   = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--loop"))                   loop     = true;
        else if (!strcmp(argv[i], "--volume") && i + 1 < argc) volume   = atoi(argv[++i]);
        else if (!strcmp(argv[i], "--seek") && i + 1 < argc)   start_ms = strtoll(argv[++i], NULL, 10);
        else if (!strcmp(argv[i], "--ffmpeg-bin") && i + 1 < argc) utf8_to_utf16(argv[++i], bindir, sizeof bindir);
        else if (!strcmp(argv[i], "--help")) { usage(); return 0; }
        else if (!file) file = argv[i];
        else { usage(); return 1; }
    }
    if (!file) { usage(); return 1; }

    wchar_t bin[MAX_PATH];
    if (!locate_ffmpeg_bin(bin, sizeof bin, bindir)) {
        printf("[error] FFmpeg DLLs not found (exe directory, ..\\..\\src\\external\\FFmpeg\\bin, or --ffmpeg-bin)\n");
        return 1;
    }
    printf("[info] FFmpeg DLL directory: %S\n", bin);

    SetProcessDPIAware();

    Player player;
    memset(&player, 0, sizeof player);
    player.frames_limit = frames;
    player.loop = loop;
    player.clock.qpc_freq = qpc_frequency();
    player.frame_x = (WINDOW_W - FRAME_W) / 2;
    player.frame_y = (CLIENT_H - FRAME_H) / 2;
    audio_set_volume(&player.audio, (float)volume / 100.0f);
    utf8_to_utf16(file, player.title, sizeof player.title);

    if (!load_ffmpeg(&player.ff, bin)) return 1;
    player.ff.av_log_set_level(AV_LOG_ERROR);

    if (!open_video(&player, file)) { close_player(&player); return 1; }

    WNDCLASSW wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc   = wnd_proc;
    wc.hInstance     = GetModuleHandleW(NULL);
    wc.lpszClassName = L"FfmpegPocWindow";
    wc.hbrBackground = NULL;   /* render() fills the whole client area */
    if (!RegisterClassW(&wc)) { printf("[error] could not register the window class\n"); return 1; }

    player.hwnd = CreateWindowW(wc.lpszClassName, player.title,
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                CW_USEDEFAULT, CW_USEDEFAULT, WINDOW_W, WINDOW_H,
                                NULL, NULL, wc.hInstance, NULL);
    if (!player.hwnd) { printf("[error] could not create the window\n"); return 1; }

    /* WINDOW_W x WINDOW_H is the client area, so the window grows by the caption
     * and the borders. */
    RECT cr;
    GetClientRect(player.hwnd, &cr);
    SetWindowPos(player.hwnd, NULL, 0, 0,
                 WINDOW_W + (WINDOW_W - cr.right), WINDOW_H + (WINDOW_H - cr.bottom),
                 SWP_NOMOVE | SWP_NOZORDER);
    GetClientRect(player.hwnd, &cr);
    printf("[info] client area %dx%d\n", cr.right, cr.bottom);

    SetWindowLongPtrW(player.hwnd, GWLP_USERDATA, (LONG_PTR)&player);
    if (!create_backbuffer(&player)) { printf("[error] could not create the back buffer\n"); return 1; }
    ShowWindow(player.hwnd, SW_SHOW);
    create_seek_bar(&player);
    if (start_ms > 0) seek_to_position(&player, start_ms);
    printf("[info] window created: %dx%d, frame rect at (%d,%d)\n",
           WINDOW_W, WINDOW_H, player.frame_x, player.frame_y);

    run(&player);
    printf("[info] finished after %d frame(s)\n", player.frames_done);

    close_player(&player);
    return 0;
}

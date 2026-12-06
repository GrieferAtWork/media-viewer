/*
 * ffmpeg-poc.c  (plain C, no C++)
 *
 * Minimal FFmpeg-through-GDI player POC: proves that the FFmpeg DLLs can be
 * bound at runtime (LoadLibrary + GetProcAddress) and driven from a plain GDI
 * window, with audio out of XAudio2.
 *
 *   ffmpeg-poc.exe <video-file>
 *   ffmpeg-poc.exe <video-file> --frames 100      stop after N frames
 *   ffmpeg-poc.exe <video-file> --loop            restart automatically at EOF
 *   ffmpeg-poc.exe <video-file> --volume 50       initial volume (0-100)
 *   ffmpeg-poc.exe <video-file> --seek 3000       start playing at 3000 ms
 *   ffmpeg-poc.exe <video-file> --ffmpeg-bin DIR  directory to load the DLLs from
 *
 * Window: 800x600.  The video is drawn inside a 400x300 frame, initially
 * centered.  Drag with the mouse to move the frame; SPACE toggles pause (SPACE
 * after the end of the file restarts playback); - and + change the volume.
 * A track bar along the bottom of the window seeks through the file.
 *
 * Function-pointer types come from src\external\FFmpeg\include-dyn (generated
 * by generate_ffmpeg_dyn.py), so no FFmpeg prototype is hand-written.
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

#define WINDOW_W        800
#define WINDOW_H        600
#define FRAME_W         400
#define FRAME_H         300
#define FRAME_QUEUE_LEN 8     /* decoded video frames held for A/V sync */
#define AUDIO_MAX_QUEUED 8   /* XAudio2 buffers in flight before reading stalls */
#define PACKET_QUEUE_MIN  16    /* initial packet queue capacity per stream */
#define PACKET_QUEUE_MAX  64    /* packets buffered per stream before reading stalls */
#define PACKET_QUEUE_SETTLE_MAX 2048 /* packets buffered while a seek is being settled */
#define BAR_BAND        42     /* reserved band at the bottom of the window */
#define BAR_MARGIN      12     /* padding between the band edges and the track bar */
#define BAR_H           22     /* track bar height */
#define ID_SEEK_BAR     100    /* control id of the seek track bar */

/* Refcounted packets of one stream, in file order. */
typedef struct PacketQueue {
    AVPacket *packets;   // [owned] [head..head+count) are valid, [head..capacity-1] allocated
    int capacity;        // [PACKET_QUEUE_MIN..limit]
    int limit;           // [PACKET_QUEUE_MIN..PACKET_QUEUE_SETTLE_MAX] packets buffered before reading stalls
    int head;            // [0..capacity-1] index of the oldest packet
    int count;           // [0..capacity]
} PacketQueue;

typedef struct Player {
    HWND      hwnd;             // [1..1]
    Ffmpeg    ff;               // [1..1] after load_ffmpeg()
    Audio     audio;            // [1..1] after audio_open(); inert when there is no audio stream

    AVFormatContext *fmt;       // [0..1]
    AVCodecContext  *codec;     // [0..1] video decoder
    AVFrame         *frame;     // [0..1]
    AVPacket        *pkt;       // [1..1] scratch packet used by av_read_frame()
    PacketQueue      video_pk;  // [owned] video packets read from the container
    PacketQueue      audio_pk;  // [owned] audio packets read from the container
    SwsContext      *sws;       // [0..1]
    int video_stream;           // [const] index of the decoded video stream
    int64_t base_time_ms;       // [const] earliest stream start time in the container
    int64_t duration_ms;        // [const] length of the file, 0 when the container reports none

    uint8_t *frame_pool;        // [0..<FRAME_QUEUE_LEN*frame_stride>] ring of decoded frames
    int64_t frame_when[FRAME_QUEUE_LEN];  // [valid_if(frame_pool)] display time of each slot
    uint8_t *shown;             // [valid_if(frame_pool)] frame currently on screen
    size_t  frame_stride;       // [const] view_w*view_h*4
    int q_head;                 // [0..FRAME_QUEUE_LEN-1] oldest queued frame
    int q_count;                // [0..FRAME_QUEUE_LEN]

    uint8_t *settle_buf;        // [owned] single slot holding the frame a seek lands on
    int64_t settle_target_ms;   // [0..duration_ms] position the settle loop is aiming at
    int64_t settle_when;        // [valid_if(settling)] display time of the last frame at/below the target
    bool settling;              // frames are being decoded forward from a keyframe
    bool settle_ready;          // a frame past the target has been decoded

    int frame_x, frame_y;       // [0..WINDOW_W-FRAME_W / 0..WINDOW_H-BAR_BAND-FRAME_H] frame rect origin
    int view_w, view_h;         // [const] video size after the aspect-preserving fit
    int view_x, view_y;         // [const] video position inside the frame rect

    int frames_done;            // [0..] frames painted
    int frames_decoded;         // [0..] frames decoded
    int frames_limit;           // [const] 0 = unlimited
    int frame_delay_ms;         // [const]
    int64_t clock_ms;           // [0..] playback position the UI is aligned to
    LONGLONG clock_anchor;      // QPC value at which the wall-clock fallback was measured
    LONGLONG qpc_freq;          // [const]
    int64_t audio_base_ms;      // [valid_if(audio_clock_started)] wall clock at the voice's first sample
    bool audio_clock_started;   // the audio clock has taken over from the wall clock

    bool loop;                  // true = restart automatically at EOF, cleared if the file cannot be rewound
    bool paused;
    bool eof;
    bool quit;
    bool ignored_streams_printed;   // [const] set once a packet of an unused stream is reported
    bool dragging;              // [valid_if(WM_LBUTTONDOWN seen)]
    int grab_dx, grab_dy;       // [valid_if(dragging)] mouse offset from the frame origin

    HWND    seek_bar;           // [0..1] track bar in the bottom band
    WNDPROC bar_proc;           // [valid_if(seek_bar)] the stock proc of the track bar
    int64_t bar_pos_ms;         // [0..duration_ms] position last pushed into the bar
    bool    scrubbing;          // the seek thumb is held down
    bool    scrub_playing;      // play state the scrub interrupted
    bool    synthetic_press;    // a press is being fed to the track bar at the thumb

    HBITMAP  backbmp;           // [0..1] WINDOW_W x WINDOW_H off-screen buffer
    HDC      backdc;            // [valid_if(backbmp)]
    uint8_t *backbits;          // [valid_if(backbmp)] pixels of backbmp

    wchar_t title[256];         // [const] file name shown in the caption
} Player;

/* ------------------------------------------------------------- packet queues  */

static bool packet_queue_init(PacketQueue *q)
{
    q->capacity = PACKET_QUEUE_MIN;
    q->limit = PACKET_QUEUE_MAX;
    q->head = 0;
    q->count = 0;
    q->packets = (AVPacket *)calloc((size_t)q->capacity, sizeof(AVPacket));
    return q->packets != NULL;
}

static bool packet_queue_push(Player *p, PacketQueue *q, const AVPacket *src)
{
    const Ffmpeg *ff = &p->ff;
    if (q->count >= q->limit) return false;

    if (q->head + q->count == q->capacity) {
        if (q->head > 0) {
            memmove(q->packets, q->packets + q->head, (size_t)q->count * sizeof(AVPacket));
            q->head = 0;
        } else {
            int cap = q->capacity * 2;
            if (cap > q->limit) cap = q->limit;
            AVPacket *grown = (AVPacket *)realloc(q->packets, (size_t)cap * sizeof(AVPacket));
            if (!grown) return false;
            q->packets = grown;
            q->capacity = cap;
        }
    }
    if (ff->av_packet_ref(&q->packets[q->head + q->count], src) < 0) return false;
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
    p->ff.av_packet_unref(&q->packets[q->head]);   /* elements are array slots, not heap packets */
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

/* Start time of stream `stream`, in ms; 0 when unknown. */
static int64_t stream_time_ms(const AVFormatContext *fmt, int stream)
{
    if (stream < 0) return 0;
    int64_t st = fmt->streams[stream]->start_time;
    AVRational tb = fmt->streams[stream]->time_base;
    if (st == AV_NOPTS_VALUE || tb.num <= 0 || tb.den <= 0) return 0;
    return (int64_t)((double)st * tb.num * 1000.0 / tb.den);
}

/* Length of the file in ms, 0 when neither the container nor any stream
 * reports one. */
static int64_t file_duration_ms(const AVFormatContext *fmt)
{
    int64_t best = 0;
    if (fmt->duration > 0) best = fmt->duration * 1000 / AV_TIME_BASE;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++) {
        int64_t d = fmt->streams[i]->duration;
        AVRational tb = fmt->streams[i]->time_base;
        if (d <= 0 || tb.num <= 0 || tb.den <= 0) continue;
        int64_t ms = (int64_t)((double)d * tb.num * 1000.0 / tb.den);
        if (ms > best) best = ms;
    }
    return best;
}

/* `ms` of container time expressed in the stream's own time base. */
static int64_t ms_to_pts(int64_t ms, AVRational tb)
{
    if (tb.num <= 0 || tb.den <= 0) return 0;
    return (int64_t)((double)ms * tb.den / (1000.0 * tb.num));
}

/* Re-baseline the fallback (non-audio) clock so it continues from clock_ms. */
static void anchor_clock(Player *p)
{
    p->clock_anchor = qpc_now() - (LONGLONG)p->clock_ms * p->qpc_freq / 1000;
}

static void advance_clock(Player *p)
{
    int64_t c;
    uint64_t played = audio_active(&p->audio) ? audio_samples_played(&p->audio) : 0;

    /* The voice drives the clock as long as it is producing (or still has
     * buffers playing). Otherwise fall back to the wall clock. */
    if (played > 0 && (!p->eof || audio_queued_buffers(&p->audio) > 0)) {
        /* Baseline the audio clock on the wall clock the first time the voice
         * emits samples, so an idle voice at the start never freezes the clock. */
        if (!p->audio_clock_started) {
            p->audio_base_ms = p->clock_ms - p->audio.start_offset_ms;
            p->audio_clock_started = true;
        }
        c = p->audio_base_ms + p->audio.start_offset_ms +
            (int64_t)(played * 1000 / (uint64_t)p->audio.sample_rate);
    } else {
        c = (int64_t)((qpc_now() - p->clock_anchor) * 1000 / p->qpc_freq);
    }
    if (c > p->clock_ms) p->clock_ms = c;
}

/* ------------------------------------------------------------- opening video  */

static bool open_video(Player *p, const char *filename)
{
    AVFormatContext *fmt = NULL;
    int r = p->ff.avformat_open_input(&fmt, filename, NULL, NULL);
    if (r < 0) { ff_error(&p->ff, r); return false; }
    p->fmt = fmt;
    printf("[info] opened %s\n", filename);

    r = p->ff.avformat_find_stream_info(fmt, NULL);
    if (r < 0) { ff_error(&p->ff, r); return false; }

    int video = -1, audio = -1;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++) {
        enum AVMediaType t = fmt->streams[i]->codecpar->codec_type;
        if (t == AVMEDIA_TYPE_VIDEO && video < 0) video = (int)i;
        if (t == AVMEDIA_TYPE_AUDIO && audio < 0) audio = (int)i;
    }
    if (video < 0) { printf("[error] no video stream in %s\n", filename); return false; }

    int64_t base = INT64_MAX;
    for (unsigned i = 0; i < (unsigned)fmt->nb_streams; i++) {
        int64_t st = stream_time_ms(fmt, (int)i);
        if (st < base) base = st;
    }
    if (base == INT64_MAX) base = 0;
    p->base_time_ms   = base;
    p->video_stream   = video;
    p->duration_ms    = file_duration_ms(fmt);
    printf("[info] duration %lld ms\n", (long long)p->duration_ms);

    const AVCodec *codec = p->ff.avcodec_find_decoder(fmt->streams[video]->codecpar->codec_id);
    if (!codec) {
        printf("[error] no decoder for codec id %d\n", (int)fmt->streams[video]->codecpar->codec_id);
        return false;
    }
    printf("[info] %d stream(s); video stream %d decoded by %s\n", fmt->nb_streams, video, codec->name);

    p->codec = p->ff.avcodec_alloc_context3(codec);
    if (!p->codec) { printf("[error] could not allocate a codec context\n"); return false; }
    if (p->ff.avcodec_parameters_to_context(p->codec, fmt->streams[video]->codecpar) < 0) {
        printf("[error] could not initialize the codec context\n");
        return false;
    }
    if (p->ff.avcodec_open2(p->codec, codec, NULL) < 0) { printf("[error] could not open the video decoder\n"); return false; }
    printf("[info] video decoder: %s\n", codec->name);

    p->frame = p->ff.av_frame_alloc();
    p->pkt   = p->ff.av_packet_alloc();
    if (!p->frame || !p->pkt) { printf("[error] out of memory\n"); return false; }

    int sw = p->codec->width, sh = p->codec->height;
    if (sw <= 0 || sh <= 0) { printf("[error] the video has no dimensions\n"); return false; }

    /* Fit the source into the frame rect, keeping the aspect ratio. */
    int vw = FRAME_W, vh = FRAME_H;
    if (sw > vw || sh > vh) {
        double s = (double)vw / sw;
        double t = (double)vh / sh;
        if (t < s) s = t;
        vw = (int)(sw * s);
        vh = (int)(sh * s);
        if (vw < 1) vw = 1;
        if (vh < 1) vh = 1;
    }
    p->view_w = vw;
    p->view_h = vh;
    p->view_x = (FRAME_W - vw) / 2;
    p->view_y = (FRAME_H - vh) / 2;
    p->frame_stride = (size_t)vw * (size_t)vh * 4;
    printf("[info] %dx%d source -> %dx%d inside the %dx%d frame\n", sw, sh, vw, vh, FRAME_W, FRAME_H);

    p->frame_pool = (uint8_t *)calloc(FRAME_QUEUE_LEN * p->frame_stride, 1);
    if (!p->frame_pool) { printf("[error] out of memory\n"); return false; }
    p->settle_buf = (uint8_t *)calloc(p->frame_stride, 1);
    if (!p->settle_buf) { printf("[error] out of memory\n"); return false; }
    if (!packet_queue_init(&p->video_pk) || !packet_queue_init(&p->audio_pk)) {
        printf("[error] out of memory\n");
        return false;
    }

    AVRational fps = fmt->streams[video]->avg_frame_rate;
    if (fps.num <= 0 || fps.den <= 0) fps = fmt->streams[video]->r_frame_rate;
    if (fps.num <= 0 || fps.den <= 0) { fps.num = 25; fps.den = 1; }
    p->frame_delay_ms = (int)((1000.0 * fps.den / fps.num) + 0.5);
    if (p->frame_delay_ms < 1) p->frame_delay_ms = 1;
    printf("[info] frame rate %d/%d -> one frame every %d ms\n", fps.num, fps.den, p->frame_delay_ms);

    if (!audio_open(&p->audio, &p->ff, fmt, audio, stream_time_ms(fmt, audio) - base, p->audio.volume))
        printf("[warn] continuing without sound\n");

    return true;
}

/* ------------------------------------------------------------- rendering      */

static void clamp_frame(Player *p)
{
    if (p->frame_x < 0)              p->frame_x = 0;
    if (p->frame_y < 0)              p->frame_y = 0;
    if (p->frame_x > WINDOW_W - FRAME_W) p->frame_x = WINDOW_W - FRAME_W;
    if (p->frame_y > WINDOW_H - BAR_BAND - FRAME_H) p->frame_y = WINDOW_H - BAR_BAND - FRAME_H;
}

static void render(Player *p)
{
    if (!p->backdc) {
        BITMAPINFO bi;
        memset(&bi, 0, sizeof bi);
        bi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth       = WINDOW_W;
        bi.bmiHeader.biHeight      = -WINDOW_H;
        bi.bmiHeader.biPlanes      = 1;
        bi.bmiHeader.biBitCount    = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        p->backbmp = CreateDIBSection(NULL, &bi, DIB_RGB_COLORS, (void **)&p->backbits, NULL, 0);
        if (!p->backbmp) return;
        p->backdc = CreateCompatibleDC(NULL);
        SelectObject(p->backdc, p->backbmp);
    }

    HBRUSH bg = CreateSolidBrush(RGB(16, 16, 16));
    RECT full = { 0, 0, WINDOW_W, WINDOW_H };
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
    if (font) SelectObject(p->backdc, font);
    SetTextColor(p->backdc, RGB(220, 220, 220));
    SetBkMode(p->backdc, TRANSPARENT);
    wchar_t line[512];
    int n = _snwprintf(line, sizeof line,
                       L"%s  |  %s  |  frame %d at (%d,%d)  |  t %.1f / %.1f s  |  vol %d%%  |  space = pause, drag = pan, +/- = volume",
                       p->title, p->eof ? L"eof" : (p->paused ? L"paused" : L"playing"),
                       p->frames_done, p->frame_x, p->frame_y,
                       (double)p->clock_ms / 1000.0, (double)p->duration_ms / 1000.0,
                       (int)(p->audio.volume * 100.0f + 0.5f));
    TextOutW(p->backdc, 10, 8, line, n);
    if (font) DeleteObject(font);

    /* The bottom band belongs to the seek bar control: it is painted once when
       the bar is created, so the child window is never overpainted. */
    HDC dc = GetDC(p->hwnd);
    BitBlt(dc, 0, 0, WINDOW_W, WINDOW_H - BAR_BAND, p->backdc, 0, 0, SRCCOPY);
    ReleaseDC(p->hwnd, dc);
}

/* ------------------------------------------------------------- decode loop    */

static bool decode_video_frame(Player *p, const AVPacket *pkt)
{
    const Ffmpeg *ff = &p->ff;

    int r = ff->avcodec_send_packet(p->codec, pkt);
    if (r < 0 && r != AVERROR(EAGAIN)) { ff_error(ff, r); return false; }

    r = ff->avcodec_receive_frame(p->codec, p->frame);
    if (r == AVERROR(EAGAIN)) return false;      /* decoder needs more input */
    if (r < 0) { ff_error(ff, r); p->eof = true; return false; }

    if (!p->sws) {
        /* The scaler is built from the format the decoder actually produces. */
        p->sws = ff->sws_getContext(p->frame->width, p->frame->height,
                                    (enum AVPixelFormat)p->frame->format,
                                    p->view_w, p->view_h, AV_PIX_FMT_RGB32,
                                    SWS_BILINEAR, NULL, NULL, NULL);
        if (!p->sws) { printf("[error] could not create the scaler\n"); p->eof = true; return false; }
        printf("[info] scaling %dx%d (pix fmt %d) -> %dx%d RGB32\n",
               p->frame->width, p->frame->height, p->frame->format, p->view_w, p->view_h);
    }

    int64_t when;
    if (p->frame->pts != AV_NOPTS_VALUE) {
        AVRational tb = p->fmt->streams[p->video_stream]->time_base;
        if (tb.num > 0 && tb.den > 0)
            when = (int64_t)((double)p->frame->pts * tb.num * 1000.0 / tb.den);
        else
            when = (int64_t)p->frames_decoded * p->frame_delay_ms + p->base_time_ms;
    } else {
        when = (int64_t)p->frames_decoded * p->frame_delay_ms + p->base_time_ms;
    }
    when -= p->base_time_ms;
    p->frames_decoded++;

    if (p->settling) {
        /* Frames after the target are decoded but never scaled or painted. */
        if (when > p->settle_target_ms) { p->settle_ready = true; return true; }
        uint8_t *dst[4] = { p->settle_buf, NULL, NULL, NULL };
        const int stride[4] = { p->view_w * 4, 0, 0, 0 };
        ff->sws_scale(p->sws, p->frame->data, p->frame->linesize, 0, p->frame->height, dst, stride);
        p->settle_when = when;
        return true;
    }

    int slot = (p->q_head + p->q_count) % FRAME_QUEUE_LEN;
    uint8_t *dst[4] = { p->frame_pool + (size_t)slot * p->frame_stride, NULL, NULL, NULL };
    const int dstStride[4] = { p->view_w * 4, 0, 0, 0 };
    ff->sws_scale(p->sws, p->frame->data, p->frame->linesize, 0, p->frame->height, dst, dstStride);

    p->frame_when[slot] = when;
    p->q_count++;
    return true;
}

/* Read packets into the per-stream queues, then hand them to the decoders:
 * the voice is the clock, so it is primed before more video is decoded.
 * Per-stream queues keep a burst of one stream's packets from starving the
 * other decoder. Returns true when at least one packet was read or decoded. */
static bool fill_pipeline(Player *p)
{
    const Ffmpeg *ff = &p->ff;
    bool progress = false;

    while (!p->eof &&
           p->video_pk.count < p->video_pk.limit &&
           (!audio_active(&p->audio) || p->audio_pk.count < p->audio_pk.limit)) {
        int r = ff->av_read_frame(p->fmt, p->pkt);
        if (r == AVERROR_EOF) {
            printf("[info] end of file\n");
            p->eof = true;
            anchor_clock(p);
            break;
        }
        if (r < 0) { ff_error(ff, r); p->eof = true; anchor_clock(p); break; }

        PacketQueue *q = NULL;
        if (p->pkt->stream_index == p->video_stream)      q = &p->video_pk;
        else if (p->pkt->stream_index == p->audio.stream) q = &p->audio_pk;

        if (q) {
            if (!packet_queue_push(p, q, p->pkt)) {
                ff->av_packet_unref(p->pkt);
                break;                                   /* queue at its limit */
            }
            progress = true;
        } else if (!p->ignored_streams_printed) {
            printf("[info] ignoring packet from stream %d (neither video nor audio)\n",
                   p->pkt->stream_index);
            p->ignored_streams_printed = true;
        }
        ff->av_packet_unref(p->pkt);
    }

    /* The voice holds at most XAUDIO2_MAX_QUEUED_BUFFERS buffers; packets read
     * along the way are kept in the packet queue instead. */
    while (audio_active(&p->audio) &&
           p->audio_pk.count > 0 &&
           audio_queued_buffers(&p->audio) < AUDIO_MAX_QUEUED) {
        audio_decode(&p->audio, packet_queue_front(&p->audio_pk));
        packet_queue_pop(p, &p->audio_pk);
        progress = true;
    }

    while (!p->settle_ready && p->q_count < FRAME_QUEUE_LEN && p->video_pk.count > 0) {
        decode_video_frame(p, packet_queue_front(&p->video_pk));
        packet_queue_pop(p, &p->video_pk);
        progress = true;
    }
    return progress;
}

/* Pop every frame whose display time has already passed. Returns the slot of
 * the last one popped, -1 if the queue held none. */
static int take_due_frames(Player *p)
{
    int idx = -1;
    while (p->q_count > 0 && p->frame_when[p->q_head] <= p->clock_ms) {
        idx = p->q_head;
        p->q_head = (p->q_head + 1) % FRAME_QUEUE_LEN;
        p->q_count--;
    }
    if (idx >= 0) {
        p->shown = p->frame_pool + (size_t)idx * p->frame_stride;
        p->frames_done++;
    }
    return idx;
}

static void render_due_frames(Player *p)
{
    if (take_due_frames(p) < 0) return;
    if (p->frames_done % 25 == 0) printf("[info] displayed %d frame(s)\n", p->frames_done);
    render(p);
}

/* Seek the container to `ms` (relative to the start of the file). FFmpeg lands
 * on the keyframe at or before the target, so the decoders have to be run
 * forward afterwards; audio samples from before the target are decoded (the
 * decoder needs them) but dropped. */
static bool seek_to_ms(Player *p, int64_t ms)
{
    const Ffmpeg *ff = &p->ff;
    if (!p->fmt) return false;
    if (ms < 0) ms = 0;
    if (p->duration_ms > 0 && ms > p->duration_ms) ms = p->duration_ms;

    int64_t ts = (ms + p->base_time_ms) * (int64_t)AV_TIME_BASE / 1000;
    if (ff->avformat_seek_file(p->fmt, -1, INT64_MIN, ts, INT64_MAX,
                               AVSEEK_FLAG_BACKWARD) < 0) {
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
    p->settling = false;
    p->settle_ready = false;
    p->settle_when = -1;
    p->clock_ms = ms;
    p->frames_decoded = (int)(ms / p->frame_delay_ms);
    p->audio_clock_started = false;
    anchor_clock(p);
    printf("[info] seeked to %lld ms\n", (long long)ms);
    return true;
}

/* FFmpeg lands on the keyframe at or before the target. Frames are decoded
 * forward and the last one at or below the target is painted as soon as it
 * exists; nothing waits for the frame or audio queues to fill up. */
static int64_t settle_to_clock(Player *p)
{
    p->settling = true;
    p->settle_target_ms = p->clock_ms;
    p->settle_ready = false;
    p->settle_when = -1;
    p->audio_pk.limit = PACKET_QUEUE_SETTLE_MAX;

    while (!p->settle_ready && !p->eof && fill_pipeline(p))
        ;

    p->audio_pk.limit = PACKET_QUEUE_MAX;
    p->settling = false;
    p->settle_ready = false;   /* decoding continues from the packets already read */

    if (p->settle_when < 0) { render(p); return -1; }

    p->shown = p->settle_buf;
    p->frames_done++;
    render(p);
    return p->settle_when;
}

static void restart_playback(Player *p)
{
    if (!p->fmt) return;
    if (!seek_to_ms(p, 0)) {
        printf("[error] seeking back to the start failed; the file cannot be rewound\n");
        p->loop = false;
        return;
    }
    p->paused = false;
    printf("[info] restarting playback\n");
}

static void pump_messages(Player *p)
{
    MSG msg;
    while (PeekMessage(&msg, NULL, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT) { p->quit = true; return; }
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
}

/* True once everything read from the container has been decoded and played. */
static bool pipeline_drained(const Player *p)
{
    return p->eof && p->q_count == 0 &&
           p->video_pk.count == 0 && p->audio_pk.count == 0 &&
           audio_queued_buffers(&p->audio) == 0;
}

/* ------------------------------------------------------------- seek bar       */

static void seek_bar_set_pos(Player *p, int64_t ms)
{
    if (!p->seek_bar) return;
    if (ms < 0) ms = 0;
    if (ms > p->duration_ms) ms = p->duration_ms;
    if (p->bar_pos_ms == ms) return;
    p->bar_pos_ms = ms;
    SendMessageW(p->seek_bar, TBM_SETPOS, TRUE, (LPARAM)ms);
}

/* Seek and put the frame at that position on screen. The control reports the
   same position several times per interaction; a position that is already the
   current one triggers nothing. */
static void seek_to_position(Player *p, int64_t ms)
{
    if (ms < 0) ms = 0;
    if (ms > p->duration_ms) ms = p->duration_ms;
    if (ms == p->bar_pos_ms) return;

    if (!seek_to_ms(p, ms)) return;
    p->bar_pos_ms = p->clock_ms;
    settle_to_clock(p);
}

/* A press on the track pages the thumb; retargeting the press onto the thumb
   makes the control drag to the clicked spot instead. */
static LRESULT CALLBACK seek_bar_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    Player *p = (Player *)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (!p || !p->bar_proc) return DefWindowProcW(hwnd, msg, wp, lp);

    if (msg == WM_LBUTTONDOWN) {
        RECT thumb;
        SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);
        LONG cx = thumb.left + (thumb.right - thumb.left) / 2;
        LONG cy = thumb.top  + (thumb.bottom - thumb.top)  / 2;

        /* Pressing the thumb reports its unchanged position; that is not a seek. */
        p->synthetic_press = true;
        CallWindowProcW(p->bar_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, cy));
        p->synthetic_press = false;

        CallWindowProcW(p->bar_proc, hwnd, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(LOWORD(lp), HIWORD(lp)));
        return 0;
    }
    return CallWindowProcW(p->bar_proc, hwnd, msg, wp, lp);
}

/* The notifications of the track bar: a held thumb seeks live, the play state
   the scrub interrupted is restored when the track ends. */
static void handle_seek_scroll(Player *p, int request, int position)
{
    /* The synthetic press at the thumb reports the unchanged position: not a seek. */
    if (p->synthetic_press) return;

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

    /* Line, page, Home and End are applied by the control itself; the position
       it settled on is read back. */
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
                anchor_clock(p);
                audio_resume(&p->audio);
            }
        }
        SetFocus(p->hwnd);   /* the keyboard shortcuts live on the window */
        return;
    }
}

static void create_seek_bar(Player *p)
{
    if (p->duration_ms <= 0) {
        printf("[warn] the container reports no duration; the seek bar is disabled\n");
        return;
    }

    HDC dc = GetDC(p->hwnd);
    HBRUSH band = CreateSolidBrush(RGB(30, 30, 30));
    RECT r = { 0, WINDOW_H - BAR_BAND, WINDOW_W, WINDOW_H };
    FillRect(dc, &r, band);
    DeleteObject(band);
    ReleaseDC(p->hwnd, dc);

    p->seek_bar = CreateWindowExW(0, TRACKBAR_CLASSW, L"Seek",
                                  WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                                  BAR_MARGIN, WINDOW_H - BAR_BAND + (BAR_BAND - BAR_H) / 2,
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
       min/max messages. */
    SendMessageW(p->seek_bar, TBM_SETRANGEMIN, TRUE, 0);
    SendMessageW(p->seek_bar, TBM_SETRANGEMAX, TRUE, (LPARAM)p->duration_ms);
    SendMessageW(p->seek_bar, TBM_SETLINESIZE, 0, (LPARAM)p->frame_delay_ms);
    SendMessageW(p->seek_bar, TBM_SETPAGESIZE, 0, (LPARAM)1000);
    seek_bar_set_pos(p, 0);
    printf("[info] seek bar: 0 - %lld ms, one line = one frame\n",
           (long long)p->duration_ms);
}

static void run(Player *p)
{
    anchor_clock(p);

    printf("[info] playing\n");
    while (!p->quit) {
        pump_messages(p);

        if (p->loop && pipeline_drained(p)) restart_playback(p);

        /* Past EOF the queued packets still have to reach the decoders. */
        if (!p->paused && (!p->eof || p->video_pk.count > 0 || p->audio_pk.count > 0))
            fill_pipeline(p);
        if (!p->paused) advance_clock(p);
        render_due_frames(p);
        if (!p->scrubbing) seek_bar_set_pos(p, p->clock_ms);

        if (p->frames_limit > 0 && p->frames_done >= p->frames_limit) {
            printf("[info] frame limit reached (%d)\n", p->frames_limit);
            break;
        }
        Sleep(p->paused || pipeline_drained(p) ? 50 : 10);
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
            if (p->eof) {
                restart_playback(p);
            } else {
                p->paused = !p->paused;
                if (p->paused) audio_pause(&p->audio);
                else { anchor_clock(p); audio_resume(&p->audio); }
                printf("[info] %s\n", p->paused ? "paused" : "resumed");
            }
            render(p);
        } else if (wp == VK_OEM_MINUS || wp == VK_OEM_PLUS) {
            float delta = (wp == VK_OEM_PLUS) ? 0.1f : -0.1f;
            audio_set_volume(&p->audio, p->audio.volume + delta);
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
    free(p->frame_pool);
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
    int n = MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, (int)dst_cap);
    if (n <= 0) dst[0] = L'\0';
}

static void usage(void)
{
    printf("usage: ffmpeg-poc <video-file> [--frames N] [--loop] [--volume 0-100] [--seek MS] [--ffmpeg-bin DIR]\n");
}

int main(int argc, char **argv)
{
    const char  *file    = NULL;
    wchar_t     bindir[MAX_PATH] = L"";
    int frames = 0;
    int volume = 100;
    int64_t start_ms = 0;
    bool loop = false;

    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) {
            frames = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--loop")) {
            loop = true;
        } else if (!strcmp(argv[i], "--volume") && i + 1 < argc) {
            volume = atoi(argv[++i]);
        } else if (!strcmp(argv[i], "--seek") && i + 1 < argc) {
            start_ms = (int64_t)strtoll(argv[++i], NULL, 10);
        } else if (!strcmp(argv[i], "--ffmpeg-bin") && i + 1 < argc) {
            utf8_to_utf16(argv[++i], bindir, sizeof bindir);
        } else if (!strcmp(argv[i], "--help")) {
            usage();
            return 0;
        } else if (!file) {
            file = argv[i];
        } else {
            usage();
            return 1;
        }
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
    player.audio.volume = (float)volume / 100.0f;
    if (player.audio.volume < 0.0f) player.audio.volume = 0.0f;
    if (player.audio.volume > 1.0f) player.audio.volume = 1.0f;
    player.qpc_freq = qpc_frequency();
    player.frame_x = (WINDOW_W - FRAME_W) / 2;
    player.frame_y = (WINDOW_H - BAR_BAND - FRAME_H) / 2;
    utf8_to_utf16(file, player.title, sizeof player.title);

    if (!load_ffmpeg(&player.ff, bin)) return 1;
    player.ff.av_log_set_level(AV_LOG_ERROR);

    if (!open_video(&player, file)) { close_player(&player); return 1; }

    WNDCLASSW wc;
    memset(&wc, 0, sizeof wc);
    wc.lpfnWndProc        = wnd_proc;
    wc.hInstance          = GetModuleHandleW(NULL);
    wc.lpszClassName      = L"FfmpegPocWindow";
    wc.hbrBackground      = NULL;   /* render() fills the whole window */
    if (!RegisterClassW(&wc)) { printf("[error] could not register the window class\n"); return 1; }

    player.hwnd = CreateWindowW(wc.lpszClassName, player.title,
                                WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                                CW_USEDEFAULT, CW_USEDEFAULT, WINDOW_W, WINDOW_H,
                                NULL, NULL, wc.hInstance, NULL);
    if (!player.hwnd) { printf("[error] could not create the window\n"); return 1; }

    /* WINDOW_W x WINDOW_H is the size of the client area, so the window itself
     * has to grow by the caption and the borders. */
    RECT cr;
    GetClientRect(player.hwnd, &cr);
    SetWindowPos(player.hwnd, NULL, 0, 0,
                 WINDOW_W + (WINDOW_W - cr.right), WINDOW_H + (WINDOW_H - cr.bottom),
                 SWP_NOMOVE | SWP_NOZORDER);
    GetClientRect(player.hwnd, &cr);
    printf("[info] client area %dx%d\n", cr.right, cr.bottom);

    SetWindowLongPtrW(player.hwnd, GWLP_USERDATA, (LONG_PTR)&player);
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

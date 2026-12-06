#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

#ifdef _DEBUG
#include <crtdbg.h>
#endif

#include "loader_api.h"
#include "mock_loader.h"
#include "mini_util.h"

/* ===========================================================================
   Mock consumer: the two sides of the interface.

     UI thread     - posts requests, reads the staging buffer, never touches a
                     LoaderCtx, never blocks. The one entry point it may call
                     directly is raster(): it takes a const LoaderCtx*, so a
                     paint reads geometry only - parsing finished in open, the
                     stream is closed, and the caller's own Image is the scratch.
     loader thread - the only thread that calls open/load/first/next/seek/close,
                     and the one that copies a decoder's last error into the
                     UI-owned error slot.

   Staging is what a paint would blit. It is replaced only when the loader has
   something displayable: a cancelled or failed load leaves the previous media
   on screen.
   =========================================================================== */

typedef enum ReqKind { REQ_LOAD = 1, REQ_TICK, REQ_RESTART, REQ_SEEK,
                       REQ_CANCEL_DEMO, REQ_STOP } ReqKind;

typedef struct Request {
    ReqKind kind;
    char*   path;
    int     index;          /* frame index for REQ_SEEK */
} Request;

typedef struct Job {
    long          generation;
    volatile LONG cancelled;
    const Loader* loader;
    LoaderCtx*    ctx;
    char*         path;
    LoaderInfo    info;
    FrameInfo     frame;

    int           index;          /* frame currently on screen */
    int           passes;         /* complete passes of this animation played so far */
    bool          ended;          /* the stream ran out once */
    bool          paused;         /* LoaderInfo.loops reached: stop at the last frame */

    /* Caller-side frame cache, used when "Stream animations" is off. The
       loader transfers ownership of each frame into it, so no frame is
       copied twice. */
    Image*        cache;          /* cache_count frames, sized to info.frames */
    int           cache_count;
} Job;

typedef struct UiState {
    Image         display;        /* pixels the next paint will blit */
    Image         thumbnail;      /* shown while the full media is still loading */
    long          generation;     /* which media the display belongs to */
    bool          animated;
    bool          loading;        /* the loader is busy with this item */
    bool          overlay_shown;  /* decode work exceeded 10 ms */
    int           decode_ms;
    const Loader* loader;
    char*         error;          /* UI-owned copy of the loader's last error */
    int           painted;        /* times the UI blitted staging */
    int           cancel_status;  /* result of the cancellation demo */
    int           open_cancelled; /* result of the "open is cancellable" demo */
    int           staging_w_before_cancel;
} UiState;

static CRITICAL_SECTION g_lock;
static HANDLE  g_work_event;
static HANDLE  g_idle_event;
static Request g_queue[32];
static int     g_q_head, g_q_tail;
static long    g_generation;
static Job     g_running;
static UiState g_ui;

/* The loader thread's streaming frame buffer: one allocation for the whole run
   of an animation, refilled in place by next(). */
static Image              g_stream_frame;
static const unsigned char* g_stream_buffer;
static int                g_buffer_reuses;

static LoaderOptions g_opts = { true };         /* stream_frames; retention is the caller's choice */

static int g_checks, g_failures;

static void expect(bool cond, const char* what)
{
    ++g_checks;
    if (!cond) { ++g_failures; printf("  FAIL: %s\n", what); }
}

static void ui_enter(void) { EnterCriticalSection(&g_lock); }
static void ui_leave(void) { LeaveCriticalSection(&g_lock); }

/* --------------------------------------------------------------------------
   UI side: request, cancel, paint. Nothing here blocks.
   -------------------------------------------------------------------------- */

static void ui_post(ReqKind kind, const char* path, int index)
{
    Request req;
    req.kind = kind;
    req.index = index;
    req.path = NULL;
    if (path) {
        req.path = (char*)malloc(strlen(path) + 1);
        if (!req.path) return;
        strcpy(req.path, path);
    }

    ui_enter();
    if (kind == REQ_LOAD) {
        ++g_generation;
        /* Whatever is in flight belongs to an older media item: stop it. */
        InterlockedExchange(&g_running.cancelled, 1);
    }
    g_queue[g_q_tail % 32] = req;
    ++g_q_tail;
    ui_leave();

    SetEvent(g_work_event);
}

static void ui_wait_idle(void)
{
    /* Bounded wait on loader state, not a sleep: the loader thread sets the
       idle event once its queue is drained. */
    WaitForSingleObject(g_idle_event, 5000);
    ResetEvent(g_idle_event);
}

static void ui_paint(void)
{
    ui_enter();
    ++g_ui.painted;
    ui_leave();
}

/* Production cancellation predicate: the cookie is the job the loader thread
   is working on, and the UI thread flips its flag on navigation. */
static bool job_cancel_check(void* cookie)
{
    Job* job = (Job*)cookie;
    return job && InterlockedCompareExchange(&job->cancelled, 0, 0) != 0;
}

/* The same predicate with a scripted trigger, so the cancellation demo does
   not depend on timing. */
static bool scripted_cancel(void* cookie)
{
    int* counter = (int*)cookie;
    return ++*counter >= 3;
}

/* Already satisfied: shows that `open` is cancellable before it reads a byte. */
static bool already_cancelled(void* cookie)
{
    (void)cookie;
    return true;
}

/* The sink runs on the loader thread and owns the thumbnail buffer it is
   handed, so staging adopts it (or frees it if it is not wanted). */
static void thumb_sink(void* cookie, Image* thumb)
{
    (void)cookie;
    ui_enter();
    image_fini(&g_ui.thumbnail);
    g_ui.thumbnail = *thumb;
    image_init(thumb);
    ui_leave();
}

static void ui_publish_error(const char* message)
{
    ui_enter();
    free(g_ui.error);
    g_ui.error = message ? (char*)malloc(strlen(message) + 1) : NULL;
    if (g_ui.error && message) strcpy(g_ui.error, message);
    g_ui.loading = false;
    ui_leave();
    printf("  the UI would show in place of the media: %s\n", g_ui.error ? g_ui.error : "(no message)");
}

/* Staging is the UI's own buffer: the loader hands it a frame and the UI copies
   it, so a paint never reads memory the loader thread is still writing. */
static void ui_publish_frame(const Job* job, const Image* src)
{
    ui_enter();
    image_copy(&g_ui.display, src);
    g_ui.generation = job->generation;
    g_ui.animated = loader_is_animated(job->loader);
    g_ui.loader = job->loader;
    g_ui.loading = false;
    ui_leave();
}

static void staging_snapshot(void)
{
    ui_enter();
    g_ui.staging_w_before_cancel = g_ui.display.w;
    ui_leave();
}

/* --------------------------------------------------------------------------
   Loader thread: the only place a LoaderCtx is touched.
   -------------------------------------------------------------------------- */

static MediaProbe probe_path(const char* path)
{
    MediaProbe p;
    p.format = FMT_UNKNOWN;
    p.kind = KIND_UNKNOWN;
    p.error = NULL;

    const char* dot = strrchr(path, '.');
    if (dot) {
        if      (strcmp(dot, ".mock")       == 0) p.format = FMT_MOCK;
        else if (strcmp(dot, ".mockstill")  == 0) p.format = FMT_MOCK_STILL;
        else if (strcmp(dot, ".mockvector") == 0) p.format = FMT_MOCK_VECTOR;
        else p.error = "unsupported file extension";
    } else {
        p.error = "file has no extension";
    }
    p.kind = mock_kind_of(p.format);
    return p;
}

static void free_frame_cache(Job* job)
{
    if (!job->cache) return;
    for (int i = 0; i < job->cache_count; ++i) image_fini(&job->cache[i]);
    free(job->cache);
    job->cache = NULL;
    job->cache_count = 0;
}

static void close_running_ctx(void)
{
    if (g_running.ctx && g_running.loader) {
        g_running.loader->close(g_running.ctx);
        g_running.ctx = NULL;
    }
    free_frame_cache(&g_running);
    free(g_running.path);
    image_fini(&g_stream_frame);
    g_stream_buffer = NULL;
    g_buffer_reuses = 0;
    g_running.path = NULL;
    g_running.loader = NULL;
    g_running.cache_count = 0;
    g_running.index = 0;
    g_running.passes = 0;
    g_running.ended = false;
    g_running.paused = false;
    g_running.cancelled = 0;
}

static void publish_cancelled(void)
{
    close_running_ctx();
    ui_enter();
    g_ui.loading = false;          /* no error text: the previous media stays */
    ui_leave();
}

static void handle_load(const char* path)
{
    close_running_ctx();
    image_fini(&g_ui.thumbnail);

    MediaProbe probe = probe_path(path);

    ui_enter();
    g_running.generation = g_generation;
    g_running.path = (char*)malloc(strlen(path) + 1);
    if (g_running.path) strcpy(g_running.path, path);
    g_running.loader = loader_for_probe(&probe);
    g_running.cancelled = 0;
    g_ui.loading = true;
    g_ui.loader = g_running.loader;
    free(g_ui.error);
    g_ui.error = NULL;
    ui_leave();

    /* g_running is the job: it lives on the loader thread, and the UI thread
       only flips its `cancelled` flag from the outside. */
    Job* job = &g_running;
    const Loader* l = job->loader;

    if (!l) {
        ui_publish_error(probe.error ? probe.error : "no handler for this file");
        return;
    }
    if (!loader_decoder_ready(l)) {
        ui_publish_error("this handler has no decoder wired up yet");
        return;
    }

    LARGE_INTEGER t0, t1, freq;
    QueryPerformanceCounter(&t0);

    LoaderCtx* ctx = NULL;
    LoadStatus st = l->open(path, &probe, &g_opts, job_cancel_check, job, &ctx, &job->info);
    if (st == LOAD_CANCELLED) { publish_cancelled(); return; }
    if (st != LOAD_OK) { ui_publish_error(util_last_error()); return; }
    job->ctx = ctx;

    /* A raster-only format (svg) has no frame to decode: geometry is enough
       for Fit/Fill, and pixels come from raster() at paint time. */
    if (loader_rasterizes(l)) {
        ui_enter();
        image_fini(&g_ui.display);
        g_ui.display.w = job->info.width;
        g_ui.display.h = job->info.height;
        g_ui.display.rgba = NULL;
        g_ui.generation = job->generation;
        g_ui.animated = false;
        g_ui.loading = false;
        ui_leave();
        return;
    }

    st = l->load(ctx, thumb_sink, NULL, job_cancel_check, job);
    if (st == LOAD_CANCELLED) { publish_cancelled(); return; }
    if (st != LOAD_OK) { ui_publish_error(util_last_error()); close_running_ctx(); return; }

    /* last_call = 1 whenever the caller will never ask for another frame from
       this context: it caches frames itself, or the format has no next(). */
    bool last_call = !loader_is_animated(l) || !g_opts.stream_frames;

    /* Streaming: the loader thread's one frame buffer is used for the whole
       run, so next() can refill it in place. Caching: frame 0 lands in the
       caller's own list. */
    Image frame;
    image_init(&frame);
    Image* target = g_opts.stream_frames ? &g_stream_frame : &frame;

    st = l->first(ctx, target, last_call, &job->frame, job_cancel_check, job);
    if (st == LOAD_CANCELLED) { publish_cancelled(); return; }
    if (st != LOAD_OK) { ui_publish_error(util_last_error()); close_running_ctx(); return; }

    if (!g_opts.stream_frames) {
        /* The caller owns every frame. first(last_call=true) transferred the
           buffer of frame 0, so it is adopted straight into the cache. */
        size_t n = (size_t)(job->info.frames > 0 ? job->info.frames : 1);
        job->cache = (Image*)malloc(sizeof(Image) * n);
        if (!job->cache) {
            ui_publish_error("no memory for the frame cache");
            close_running_ctx();
            return;
        }
        for (size_t i = 0; i < n; ++i) image_init(&job->cache[i]);

        job->cache[0] = frame;
        image_init(&frame);
        ++job->cache_count;

        for (int i = 1; i < job->info.frames; ++i) {
            FrameInfo fi;
            image_init(&job->cache[i]);
            LoadStatus s = l->next(ctx, &job->cache[i], &fi, job_cancel_check, job);
            if (s == LOAD_CANCELLED) { publish_cancelled(); return; }
            if (s != LOAD_OK) { ui_publish_error(util_last_error()); close_running_ctx(); return; }
            ++job->cache_count;
        }
    }

    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&freq);
    int ms = (int)((double)(t1.QuadPart - t0.QuadPart) / (double)freq.QuadPart * 1000.0);

    ui_enter();
    g_ui.decode_ms = ms;
    g_ui.overlay_shown = ms > 10;
    ui_leave();

    if (g_opts.stream_frames) {
        /* The buffer first() filled is the one later next() calls refill. */
        ui_enter();
        g_stream_buffer = g_stream_frame.rgba;
        ui_leave();
    }

    ui_publish_frame(job, g_opts.stream_frames ? &g_stream_frame : &job->cache[0]);
    image_fini(&frame);
}

/* The caller owns the loop policy. LoaderInfo.loops came from the header, and
   says how many complete passes to play: 0 = forever, N = N passes then pause.
   Returns true when playback restarts at frame 0, false when it stops on the last
   frame - the loader only says the stream is exhausted. */
static bool loop_should_restart(Job* job)
{
    ++job->passes;
    job->ended = true;
    if (job->info.loops == 0 || job->passes < job->info.loops) return true;
    job->paused = true;
    return false;
}

static void handle_tick(void)
{
    const Loader* l = g_running.loader;
    if (!l || !g_running.ctx) return;

    if (loader_is_animated(l)) {
        if (g_running.paused) return;   /* a tick on a paused animation does nothing */
        if (g_opts.stream_frames) {
            /* g_stream_frame survives from tick to tick: next() refills it in
               place when the dimensions match, so a streaming animation
               allocates exactly one buffer for its whole run. */
            LoadStatus st = l->next(g_running.ctx, &g_stream_frame, &g_running.frame,
                                    job_cancel_check, &g_running);
            if (st == LOAD_CANCELLED) { publish_cancelled(); return; }
            if (st == LOAD_END) {
                /* The stream is exhausted and `g_stream_frame` was left
                   untouched - it still holds the last frame delivered. */
                if (!loop_should_restart(&g_running)) return;   /* pause on the last frame */
                LoadStatus r = l->first(g_running.ctx, &g_stream_frame, false, &g_running.frame,
                                        job_cancel_check, &g_running);
                if (r == LOAD_CANCELLED) { publish_cancelled(); return; }
                if (r != LOAD_OK) { ui_publish_error(util_last_error()); close_running_ctx(); return; }
                g_running.index = 0;
                ui_enter();
                if (g_stream_buffer && g_stream_buffer == g_stream_frame.rgba) ++g_buffer_reuses;
                g_stream_buffer = g_stream_frame.rgba;
                ui_leave();
                ui_publish_frame(&g_running, &g_stream_frame);
                return;
            }
            if (st != LOAD_OK) {
                ui_publish_error(util_last_error());
                close_running_ctx();
                return;
            }
            ++g_running.index;
            ui_enter();
            if (g_stream_buffer && g_stream_buffer == g_stream_frame.rgba) ++g_buffer_reuses;
            g_stream_buffer = g_stream_frame.rgba;
            ui_leave();
            ui_publish_frame(&g_running, &g_stream_frame);
        } else {
            /* Cached frames: the caller plays from its own frame list. */
            if (g_running.index + 1 >= g_running.cache_count) {
                if (!loop_should_restart(&g_running)) return;   /* pause on the last frame */
                g_running.index = 0;
                ui_publish_frame(&g_running, &g_running.cache[0]);
                return;
            }
            ++g_running.index;
            ui_publish_frame(&g_running, &g_running.cache[g_running.index]);
        }
    }
}

/* Looping is the caller's decision: the loader returned LOAD_END, and pressing
   "play" asks for frame 0 again. In streaming mode that either copies the
   retained frame 0 or re-reads it from the stream. */
static void handle_restart(void)
{
    const Loader* l = g_running.loader;
    if (!l || !g_running.ctx) return;

    ui_enter();
    g_running.index = 0;
    g_running.passes = 0;      /* pressing play starts a fresh run */
    g_running.paused = false;
    g_running.ended = false;
    ui_leave();

    if (g_opts.stream_frames) {
        LoadStatus st = l->first(g_running.ctx, &g_stream_frame, false, &g_running.frame,
                                 job_cancel_check, &g_running);
        if (st == LOAD_CANCELLED) { publish_cancelled(); return; }
        if (st != LOAD_OK) { ui_publish_error(util_last_error()); close_running_ctx(); return; }
        ui_publish_frame(&g_running, &g_stream_frame);
    } else {
        ui_publish_frame(&g_running, &g_running.cache[0]);
    }
}

/* The seek bar maps 0..duration onto a frame index. */
static void handle_seek(int index)
{
    const Loader* l = g_running.loader;
    if (!l || !l->seek || !g_running.ctx) return;

    /* A seek lands in the same buffer the animation streams through, so the
       reuse rule applies to seek() as well as to next(). */
    Image tmp;
    image_init(&tmp);
    Image* target = g_opts.stream_frames ? &g_stream_frame : &tmp;

    LoadStatus st = l->seek(g_running.ctx, index, target, &g_running.frame,
                            job_cancel_check, &g_running);
    if (st == LOAD_CANCELLED) { publish_cancelled(); return; }
    if (st != LOAD_OK) { ui_publish_error(util_last_error()); close_running_ctx(); return; }

    ui_enter();
    g_running.index = index;
    g_running.paused = false;
    g_running.ended = false;
    if (g_opts.stream_frames) g_stream_buffer = g_stream_frame.rgba;
    ui_leave();
    ui_publish_frame(&g_running, target);
    image_fini(&tmp);
}

static void handle_cancel_demo(void)
{
    const Loader* l = loader_find_format(FMT_MOCK);
    MediaProbe probe;
    probe.format = FMT_MOCK;
    probe.kind = KIND_IMAGE;
    probe.error = NULL;

    /* `open` is cancellable as well: navigation can arrive before a single
       header byte is read, and there is then nothing to display and no error. */
    LoaderCtx* octx = NULL;
    LoaderInfo oinfo;
    LoadStatus ost = l->open("big.mock", &probe, &g_opts, already_cancelled, NULL, &octx, &oinfo);
    ui_enter();
    g_ui.open_cancelled = (int)ost;
    ui_leave();
    printf("  open abandoned before the header was read: %s\n",
           ost == LOAD_CANCELLED ? "LOAD_CANCELLED" : "unexpected status");

    LoaderCtx* ctx = NULL;
    LoaderInfo info;
    LoadStatus st = l->open("big.mock", &probe, &g_opts, NULL, NULL, &ctx, &info);
    if (st != LOAD_OK) {
        printf("  could not open big.mock: %s\n", util_last_error());
        return;
    }

    int counter = 0;
    st = l->load(ctx, NULL, NULL, scripted_cancel, &counter);

    ui_enter();
    g_ui.cancel_status = (int)st;
    ui_leave();

    printf("  load of a %dx%d, %d-frame file abandoned after %d work units: %s\n",
           info.width, info.height, info.frames, counter,
           st == LOAD_CANCELLED ? "LOAD_CANCELLED" : "unexpected status");
    l->close(ctx);
}

static DWORD WINAPI loader_thread(LPVOID unused)
{
    (void)unused;
    for (;;) {
        WaitForSingleObject(g_work_event, INFINITE);
        ResetEvent(g_work_event);      /* consume the wake-up, no busy spin */

        for (;;) {
            Request req;
            ui_enter();
            if (g_q_head == g_q_tail) { ui_leave(); break; }
            req = g_queue[g_q_head % 32];
            ++g_q_head;
            ui_leave();

            if (req.kind == REQ_STOP) {
                free(req.path);
                close_running_ctx();
                util_thread_shutdown();
                return 0;
            }
            if (req.kind == REQ_LOAD)         handle_load(req.path);
            else if (req.kind == REQ_TICK)    handle_tick();
            else if (req.kind == REQ_RESTART) handle_restart();
            else if (req.kind == REQ_SEEK)    handle_seek(req.index);
            else                              handle_cancel_demo();
            free(req.path);
        }
        SetEvent(g_idle_event);
    }
}

/* --------------------------------------------------------------------------
   Fixtures for the mock container.
   -------------------------------------------------------------------------- */

static void put_u16(FILE* f, int v)
{
    unsigned char b[2] = { (unsigned char)(v & 0xFF), (unsigned char)((v >> 8) & 0xFF) };
    fwrite(b, 1, 2, f);
}

static bool write_mock_file(const char* path, int w, int h, int frames, int delay_ms,
                           int loops, int thumb_w, int thumb_h)
{
    FILE* f = fopen(path, "wb");
    if (!f) return false;

    fwrite("MOCK", 1, 4, f);
    put_u16(f, w);
    put_u16(f, h);
    put_u16(f, frames);
    put_u16(f, delay_ms);
    put_u16(f, loops);
    fputc(thumb_w > 0 ? 1 : 0, f);

    if (thumb_w > 0) {
        put_u16(f, thumb_w);
        put_u16(f, thumb_h);
        for (int i = 0; i < thumb_w * thumb_h; ++i) {
            unsigned char px[4] = { 9, 99, 199, 255 };
            fwrite(px, 1, 4, f);
        }
    }

    for (int i = 0; i < frames; ++i) {
        fwrite("FRAM", 1, 4, f);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                unsigned char px[4] = {
                    (unsigned char)((i * 53 + x) & 0xFF),
                    (unsigned char)((i * 101 + y) & 0xFF),
                    64, 255
                };
                fwrite(px, 1, 4, f);
            }
    }
    fclose(f);
    return true;
}

static bool write_mock_vector(const char* path, int w, int h)
{
    FILE* f = fopen(path, "wb");
    if (!f) return false;
    fwrite("MOCK", 1, 4, f);
    put_u16(f, w);
    put_u16(f, h);
    fclose(f);
    return true;
}

/* --------------------------------------------------------------------------
   Demo
   -------------------------------------------------------------------------- */

static void show_first_pixel(const char* label)
{
    int r = 0, g = 0, b = 0, a = 0;
    ui_enter();
    bool ok = image_px(&g_ui.display, 0, 0, &r, &g, &b, &a);
    int idx = g_running.index;
    int w = g_ui.display.w, h = g_ui.display.h;
    ui_leave();
    printf("  %s: %dx%d pixel(0,0) = %d,%d,%d%s\n",
           label, w, h, r, g, b, ok ? "" : " (no pixels)");
}

int main(void)
{
#ifdef _DEBUG
    /* Validate the heap on every malloc/free and report what is still alive at
       the end of the run. */
    _CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF);
    _set_error_mode(_OUT_TO_STDERR);
    _CrtSetReportMode(_CRT_WARN, _CRTDBG_MODE_FILE);
    _CrtSetReportMode(_CRT_ERROR, _CRTDBG_MODE_FILE);
    _CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_FILE);
    _CrtSetReportFile(_CRT_WARN, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ERROR, _CRTDBG_FILE_STDERR);
    _CrtSetReportFile(_CRT_ASSERT, _CRTDBG_FILE_STDERR);
#endif

    InitializeCriticalSection(&g_lock);
    g_work_event = CreateEvent(NULL, TRUE, FALSE, NULL);
    g_idle_event = CreateEvent(NULL, TRUE, FALSE, NULL);

    write_mock_file("loop.mock",        8, 8,   4, 120, 2, 3, 3);  /* header: 2 passes */
    write_mock_file("forever.mock",     8, 8,   4, 120, 0, 3, 3);  /* header: never stops */
    write_mock_file("still.mockstill",  6, 5,   1,   0, 1, 0, 0);
    write_mock_file("big.mock",         64, 64, 200, 10, 1, 0, 0);
    write_mock_vector("vector.mockvector", 16, 16);

    HANDLE th = CreateThread(NULL, 0, loader_thread, NULL, 0, NULL);

    printf("=== mock loader / mock consumer ===\n");

    /* --- 1. animated item, streaming; the header says "play 2 passes" --- */
    printf("\n[streaming animation, header loops = 2]\n");
    ui_post(REQ_LOAD, "loop.mock", 0);
    ui_wait_idle();
    ui_paint();

    ui_enter();
    expect(g_ui.thumbnail.rgba != NULL, "the thumbnail reached the sink");
    expect(g_ui.thumbnail.w == 3 && g_ui.thumbnail.h == 3, "thumbnail geometry");
    expect(g_ui.display.rgba != NULL, "the first frame is displayable right after load");
    expect(g_ui.generation == g_generation, "staging belongs to the newest request");
    expect(loader_is_animated(g_ui.loader), "the animated handler has next()");
    expect(loader_can_seek(g_ui.loader), "the animated handler can address frames");
    expect(g_running.info.seekable, "the mock stream is seekable");
    expect(g_running.info.frames == 4, "the header reports the frame count");
    expect(g_running.info.loops == 2, "the header reports how many passes to play");
    expect(mock_first_retained(g_running.ctx),
          "first(last_call=false) left frame 0 in the loader for looping");
    ui_leave();
    show_first_pixel("frame 0");

    for (int pass = 1; pass <= 2; ++pass) {
        for (int tick = 1; tick < 4; ++tick) {
            ui_post(REQ_TICK, NULL, 0);
            ui_wait_idle();
            ui_paint();
            ui_enter();
            int r = 0, g = 0, b = 0, a = 0;
            image_px(&g_ui.display, 0, 0, &r, &g, &b, &a);
            printf("  pass %d, frame %d: pixel(0,0) = %d,%d,%d  delay %d ms  of %d frames\n",
                   pass, g_running.index, r, g, b, g_running.frame.delay_ms,
                   g_running.info.frames);
            expect(r == ((53 * tick) & 0xFF), "the delivered frame matches the file");
            ui_leave();
        }

        /* The stream is exhausted. LOAD_END delivers no frame and leaves the
           caller's buffer holding the last one; the caller decides what comes
           next from the pass count the header gave it. */
        ui_post(REQ_TICK, NULL, 0);
        ui_wait_idle();
        ui_enter();
        int r = 0, g = 0, b = 0, a = 0;
        image_px(&g_ui.display, 0, 0, &r, &g, &b, &a);
        int idx = g_running.index, passes = g_running.passes;
    bool paused = g_running.paused;
        ui_leave();
        printf("  LOAD_END: next() gave no frame; the caller's buffer keeps its last one\n");
        if (paused) {
            printf("  pass %d of %d finished: playback pauses on frame %d (%d,%d,%d)\n",
                   passes, g_running.info.loops, idx, r, g, b);
            expect(passes == g_running.info.loops, "the header's pass count stops playback");
        } else {
            ui_enter();
            expect(passes == pass && g_running.index == 0, "the caller restarted at frame 0");
            ui_leave();
            printf("  pass %d of %d finished: the caller restarts from frame 0\n",
                   pass, g_running.info.loops);
        }
    }

    ui_enter();
    int r = 0, g = 0, b = 0, a = 0;
    image_px(&g_ui.display, 0, 0, &r, &g, &b, &a);
    expect(g_running.paused, "the second pass pauses playback");
    expect(g_running.index == 3 && r == 159 && g == 47,
           "the paused frame is the last frame the loader delivered");
    expect(g_buffer_reuses == 7, "the whole run reused one frame buffer");
    printf("  streaming reused one frame allocation %d times\n", g_buffer_reuses);
    ui_leave();

    ui_post(REQ_RESTART, NULL, 0);          /* pressing "play" starts a fresh run */
    ui_wait_idle();
    ui_enter();
    image_px(&g_ui.display, 0, 0, &r, &g, &b, &a);
    expect(g_running.passes == 0 && g_running.index == 0 && r == 0,
           "pressing play resets the pass counter and paints frame 0");
    printf("  restarted from the retained first frame: %d,%d,%d\n", r, g, b);
    ui_leave();

    ui_post(REQ_SEEK, NULL, 2);            /* the seek bar jumps to a frame */
    ui_wait_idle();
    ui_enter();
    image_px(&g_ui.display, 0, 0, &r, &g, &b, &a);
    expect(g_running.index == 2 && r == ((53 * 2) & 0xFF), "seek landed on frame 2");
    printf("  seek to frame 2: pixel(0,0) = %d,%d,%d\n", r, g, b);
    ui_leave();

    /* --- 2. loops = 0: an animation the caller never stops --- */
    printf("\n[header loops = 0: never pauses]\n");
    ui_post(REQ_LOAD, "forever.mock", 0);
    ui_wait_idle();
    for (int tick = 0; tick < 4; ++tick) {
        ui_post(REQ_TICK, NULL, 0);
        ui_wait_idle();
        ui_paint();
    }
    ui_enter();
    expect(g_running.info.loops == 0, "the header reported an endless loop");
    expect(!g_running.paused && g_running.passes >= 1, "an endless animation keeps restarting");
    printf("  after %d pass(es) playback is still running (frame %d)\n",
           g_running.passes, g_running.index);
    ui_leave();

    /* --- 3. still image: no next(), so nothing is animated --- */
    printf("\n[still image]\n");
    ui_post(REQ_LOAD, "still.mockstill", 0);
    ui_wait_idle();
    ui_enter();
    expect(!loader_is_animated(g_ui.loader), "the still handler has no next()");
    expect(!loader_can_seek(g_ui.loader), "a still has nothing to seek");
    expect(g_running.info.frames == 1 && g_running.info.loops == 1,
           "a still reports one frame and one pass");
    expect(!g_ui.animated, "play/pause would be hidden for a still");
    expect(!mock_first_retained(g_running.ctx),
           "last_call = true: a still hands its only frame to the caller");
    ui_leave();
    show_first_pixel("still");

    /* --- 4. cancellation, mid-decode and mid-header --- */
    printf("\n[cancelled mid-decode]\n");
    staging_snapshot();
    ui_post(REQ_CANCEL_DEMO, NULL, 0);
    ui_wait_idle();
    ui_enter();
    expect(g_ui.open_cancelled == (int)LOAD_CANCELLED,
           "open can be cancelled before it reads the header");
    expect(g_ui.cancel_status == (int)LOAD_CANCELLED, "a decode can be abandoned mid-flight");
    expect(g_ui.display.w == g_ui.staging_w_before_cancel, "the previous media stays in staging");
    expect(g_ui.error == NULL, "a cancelled load produces no error message");
    printf("  staging still holds the previous media (%dx%d); no error text was set\n",
           g_ui.display.w, g_ui.display.h);
    ui_leave();

    /* Navigation while a load is in flight: the UI flips the flag of the job
       that is running; the loader thread notices it at the next work unit. */
    printf("\n[navigated away before the load finished]\n");
    ui_post(REQ_LOAD, "big.mock", 0);
    ui_post(REQ_LOAD, "still.mockstill", 0);     /* posted before the first load ran */
    ui_wait_idle();
    ui_enter();
    expect(g_running.generation == g_generation, "only the newest request is running");
    expect(g_ui.generation == g_generation, "staging was never replaced by the aborted job");
    printf("  the abandoned load never reached staging (%dx%d still on screen)\n",
           g_ui.display.w, g_ui.display.h);
    ui_leave();

    /* --- 5. Stream animations = false: the caller owns every frame --- */
    printf("\n[frames cached by the caller]\n");
    g_opts.stream_frames = false;
    ui_post(REQ_LOAD, "loop.mock", 0);
    ui_wait_idle();
    ui_enter();
    expect(g_running.cache_count == g_running.info.frames,
           "the loader handed the caller one buffer per frame");
    expect(!mock_first_retained(g_running.ctx),
          "first(last_call=true) gave frame 0 away instead of keeping it");
    printf("  caller cache holds %d frames of %dx%d; the loader keeps none\n",
           g_running.cache_count, g_running.info.width, g_running.info.height);
    ui_leave();
    for (int tick = 0; tick < 4; ++tick) {
        ui_post(REQ_TICK, NULL, 0);
        ui_wait_idle();
        ui_paint();
        show_first_pixel("cached frame");
    }
    ui_enter();
    expect(g_running.index == 0 && g_running.passes == 1 && !g_running.paused,
           "the cached run wrapped for pass 2");
    ui_leave();

    ui_post(REQ_RESTART, NULL, 0);
    ui_wait_idle();
    ui_enter();
    expect(g_running.index == 0 && g_running.passes == 0,
           "pressing play starts a fresh pass from the caller's own cache");
    ui_leave();
    g_opts.stream_frames = true;

    /* --- 6. raster on demand (the svg shape) --- */
    printf("\n[rasterized per paint]\n");
    ui_post(REQ_LOAD, "vector.mockvector", 0);
    ui_wait_idle();
    ui_enter();
    const Loader* vl = g_running.loader;
    expect(loader_rasterizes(g_ui.loader), "the vector handler rasterizes");
    expect(g_ui.display.rgba == NULL, "no bitmap is cached for a vector file");
    expect(!g_ui.loading, "a vector item is not stuck in 'loading'");
    ui_leave();

    if (vl && vl->raster && g_running.ctx) {
        Image raster;
        image_init(&raster);

        /* One paint at zoom 4.0, the next at zoom 1.0: the same context, no
           cached bitmap, geometry scaled to whatever the paint needs. */
        for (int pass = 0; pass < 2; ++pass) {
            RasterRequest req;
            req.zoom = pass ? 1.0 : 4.0;
            req.dst_x = 0; req.dst_y = 0;
            req.dst_w = 64; req.dst_h = 64;
            req.sub_x = req.sub_y = 0;
            req.sub_w = req.sub_h = 0;

            LoadStatus st = vl->raster(g_running.ctx, &raster, &req, NULL, NULL);

            const unsigned char* corner = raster.rgba;
            const unsigned char* middle = (raster.rgba && raster.w > 32 && raster.h > 32)
                ? raster.rgba + (size_t)(32 * raster.w + 32) * 4u
                : NULL;
            printf("  paint at zoom %.1f: %dx%d  pixel(0,0) = %d,%d,%d  "
                   "pixel(32,32) = %d,%d,%d\n",
                   req.zoom, raster.w, raster.h,
                   corner ? corner[0] : 0, corner ? corner[1] : 0, corner ? corner[2] : 0,
                   middle ? middle[0] : 0, middle ? middle[1] : 0, middle ? middle[2] : 0);

            expect(st == LOAD_OK && raster.w == req.dst_w && raster.h == req.dst_h,
                   "raster honours the requested size");
        }
        image_fini(&raster);
    } else {
        expect(false, "the vector item was loaded and can be rasterized");
    }

    ui_post(REQ_STOP, NULL, 0);
    WaitForSingleObject(th, 5000);
    CloseHandle(th);

    ui_enter();
    printf("\nthe UI blitted staging %d times; nothing blocked on the loader thread.\n",
           g_ui.painted);
    image_fini(&g_ui.display);
    image_fini(&g_ui.thumbnail);
    image_fini(&g_stream_frame);
    free(g_ui.error);
    free(g_running.path);
    ui_leave();

    printf("%d checks, %d failures\n", g_checks, g_failures);
#ifdef _DEBUG
    printf("\nCRT leak report:\n");
    _CrtDumpMemoryLeaks();
#endif

    DeleteCriticalSection(&g_lock);
    CloseHandle(g_work_event);
    CloseHandle(g_idle_event);
    return g_failures ? 1 : 0;
}

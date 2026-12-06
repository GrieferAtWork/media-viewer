#include "definc.h"
//

#include "anim.h"

#include <string.h>
#include "clock.h"
#include "config.h"
#include "image.h"
#include "loader.h"
#include "media.h"
#include "ui_bar.h"
#include "util.h"

/* --------------------------------------------------------------------------
    Playing the animation on screen.

    The clock ticks on the UI thread; every frame is produced on the loader
    thread. A tick feeds the frame accumulator and wakes the pump; the pump
    decodes the frame the accumulator asked for, puts it in the delivery slot
    and nudges the window. The composite picks the delivered frame up in the
    same pass that paints it, so the UI thread never touches a decoder.

    | shape    | frame buffers playback holds                       |
    |----------|----------------------------------------------------|
    | streamed | the frame on screen + the pump's delivery slot     |
    | cached   | one buffer per frame, filled as the file is read   |

    A streamed context is kept open and pulls one frame at a time; looping
    calls first(), which rewinds and repaints frame 0. A cached run keeps every
    frame it has read, so a frame already in the cache is served without
    touching the file.

    The pump owns the decoder context. Closing one is queued and carried out
    by the pump, so no decoder call ever happens on the UI thread.

    The clock exists only while the item plays: playback owns the Clock object,
    creates it on play and deletes it on pause, at the end of a finite run and on
    media_clear.
    -------------------------------------------------------------------------- */

typedef struct Anim {
    const Loader* loader;
    LoaderCtx*    ctx;            /* the open decoder; NULL once it is closed  */
    int           generation;     /* changes with every open and close          */
    bool          pumping;        /* the pump is inside a decode                */

    Image*        frames;         /* cached: one owned buffer per frame         */
    int*          delays;         /* cached: hold time of each frame, ms        */
    int           cap;            /* entries frames/delays can hold             */
    int           filled;         /* frames the cache holds                     */

    int           count;          /* frames in the file; 0 while unknown        */
    bool          open;           /* playback owns an item's frames             */
    int           loops;          /* 0 = forever, 1 = once, N = N passes        */
    int           passes_left;    /* 0: loop forever                            */
    int           index;          /* the frame the screen shows                 */
    int           delay_ms;       /* hold time of that frame                    */
    int           dwell_ms;       /* how long it has been shown                 */
    int           wanted;         /* >= 0: an index the pump still has to make  */
    int           ready;          /* >= 0: a produced frame waiting for screen  */
    int           ready_delay;    /* hold time of the frame in the slot         */
    Image         staging;        /* streamed: the produced frame               */

    bool          playing;
    bool          finished;       /* a finite run reached its last frame        */
    Image*        display;        /* the buffer the screen shows                */
    Clock*        clock;          /* the playback clock       [0..1]
                                     [lock(PRIVATE("UI thread"))]              */
} Anim;

/* A context the pump has to release. */
typedef struct CtxClose {
    LoaderCtx*       ctx;
    const Loader*    loader;
    struct CtxClose* next;
} CtxClose;

static Anim             g_anim;
static Clock            g_clock;        /* playback's clock: g_anim.clock points
                                           at it while it runs                   */
static CtxClose*        g_close_head;
static CRITICAL_SECTION g_anim_lock;
static HANDLE           g_quiet_event;    /* manual reset: the pump is idle    */
static bool             g_anim_ready = false;

static void anim_lock_prepare(void)
{
    if (g_anim_ready) return;
    InitializeCriticalSection(&g_anim_lock);
    g_quiet_event = CreateEvent(NULL, TRUE, TRUE, NULL);
    g_anim_ready = true;
}

static bool anim_caching(void) { return g_anim.frames != NULL; }

static int frame_delay(int index)
{
    int d = anim_caching() ? (index < g_anim.filled ? g_anim.delays[index]
                                                    : g_anim.delay_ms)
                           : g_anim.delay_ms;
    return d > 0 ? d : 1;
}

/* The clock hands its delta to the frame accumulator: the pump does the work. */
static void anim_clock_tick(void* ctx, int delta_ms)
{
    (void)ctx;
    anim_tick(delta_ms);
}

/* The number of passes left for a finite run; 0 loops forever. */
static int passes_of(int loops)
{
    if (!config()->loop_animations) return 1;
    return loops > 0 ? loops : 0;
}

static void start_clock(void)
{
    if (!g_anim.clock) {
        clock_init(&g_clock, anim_clock_tick, NULL);
        g_anim.clock = &g_clock;
    }
    clock_set_interval(g_anim.clock, frame_delay(g_anim.index));
    clock_resume(g_anim.clock);
}

static void stop_clock(void)
{
    if (!g_anim.clock) return;
    clock_fini(g_anim.clock);
    g_anim.clock = NULL;
}

/* Release the contexts the UI thread handed over. The list is pushed by the UI
   thread and popped here, so the swap happens under the playback lock; a queue
   only exists once that lock is live. */
static void drain_closed_contexts(void)
{
    if (!g_anim_ready) return;

    EnterCriticalSection(&g_anim_lock);
    CtxClose* head = g_close_head;
    g_close_head = NULL;
    LeaveCriticalSection(&g_anim_lock);

    while (head) {
        CtxClose* n = head;
        head = n->next;
        if (n->loader && n->ctx) n->loader->close(n->ctx);
        free(n);
    }
}

static void queue_close(LoaderCtx* ctx, const Loader* loader)
{
    CtxClose* n = (CtxClose*)malloc(sizeof(CtxClose));
    if (!n) { if (loader && ctx) loader->close(ctx); return; }
    n->ctx    = ctx;
    n->loader = loader;

    EnterCriticalSection(&g_anim_lock);
    n->next      = g_close_head;
    g_close_head = n;
    LeaveCriticalSection(&g_anim_lock);
}

/* Grow the cache until frame `index` is in it. LOAD_END: the file has no more
   frames; LOAD_ERROR: the decoder failed. */
static LoadStatus cache_reach(int index, LoaderCtx* ctx)
{
    while (g_anim.filled <= index) {
        if (!ctx) return LOAD_ERROR;

        if (g_anim.filled == g_anim.cap) {
            int bigger = g_anim.cap * 2;
            Image* nc = (Image*)realloc(g_anim.frames, (size_t)bigger * sizeof(Image));
            int*   nd = (int*)realloc(g_anim.delays, (size_t)bigger * sizeof(int));
            if (!nc || !nd) {
                if (nc) g_anim.frames = nc;
                if (nd) g_anim.delays = nd;
                util_set_error("out of memory for the frames of the animation");
                return LOAD_ERROR;
            }
            g_anim.frames = nc;
            g_anim.delays = nd;
            for (int i = g_anim.cap; i < bigger; ++i) image_init(&g_anim.frames[i]);
            g_anim.cap = bigger;
        }

        FrameInfo fi;
        fi.index    = g_anim.filled;
        fi.delay_ms = 0;
        LoadStatus st = g_anim.loader->next(ctx, &g_anim.frames[g_anim.filled],
                                           &fi, NULL, NULL);
        if (st != LOAD_OK) return st;
        g_anim.delays[g_anim.filled] = fi.delay_ms;
        ++g_anim.filled;
    }
    return LOAD_OK;
}

/* Frame `index` reaches the delivery slot. `ctx` is the context the pump holds. */
static LoadStatus produce_frame(int index, LoaderCtx* ctx)
{
    if (anim_caching()) {
        if (index < g_anim.filled) {
            g_anim.ready_delay = g_anim.delays[index];
            return LOAD_OK;
        }
        if (!ctx) return LOAD_ERROR;
        LoadStatus st = cache_reach(index, ctx);
        if (st == LOAD_OK) g_anim.ready_delay = g_anim.delays[index];
        return st;
    }

    if (!ctx) return LOAD_ERROR;

    FrameInfo fi;
    fi.index    = index;
    fi.delay_ms = 0;

    LoadStatus st;
    if (index == 0)                      st = g_anim.loader->first(ctx, &g_anim.staging, false, &fi, NULL, NULL);
    else if (index == g_anim.index + 1)  st = g_anim.loader->next(ctx, &g_anim.staging, &fi, NULL, NULL);
    else if (g_anim.loader->seek)        st = g_anim.loader->seek(ctx, index, &g_anim.staging, &fi, NULL, NULL);
    else                                 return LOAD_ERROR;

    if (st == LOAD_OK) g_anim.ready_delay = fi.delay_ms;
    return st;
}

/* The frame after the one on screen; -1 when the run is over. */
static int next_index(void)
{
    if (g_anim.count == 0 || g_anim.index + 1 < g_anim.count) return g_anim.index + 1;

    if (g_anim.passes_left == 0) return 0;
    if (g_anim.passes_left > 1) { --g_anim.passes_left; return 0; }
    g_anim.finished = true;
    return -1;
}

/* The loader thread's playback pump: runs while the accumulator has a frame
   to ask for. */
void anim_pump(void)
{
    drain_closed_contexts();
    if (!anim_active()) return;

    for (;;) {
        int target;

        EnterCriticalSection(&g_anim_lock);
        if (g_anim.wanted >= 0) {
            target = g_anim.wanted;
            g_anim.wanted = -1;
        } else if (!g_anim.playing) {
            SetEvent(g_quiet_event);
            LeaveCriticalSection(&g_anim_lock);
            return;
        } else if (g_anim.dwell_ms < frame_delay(g_anim.index)) {
            SetEvent(g_quiet_event);
            LeaveCriticalSection(&g_anim_lock);
            return;
        } else {
            g_anim.dwell_ms -= frame_delay(g_anim.index);
            target = next_index();
            if (target < 0) {
                g_anim.playing  = false;
                g_anim.finished = true;
                SetEvent(g_quiet_event);
                LeaveCriticalSection(&g_anim_lock);
                /* The clock belongs to the UI thread: the nudge below makes the
                   harvest delete it. */
                loader_nudge_frames();
                return;
            }
        }

        LoaderCtx* ctx    = g_anim.ctx;
        int        gen    = g_anim.generation;
        g_anim.pumping    = true;
        LeaveCriticalSection(&g_anim_lock);

        LoadStatus st = produce_frame(target, ctx);

        EnterCriticalSection(&g_anim_lock);
        g_anim.pumping = false;

        if (g_anim.generation != gen) {
            /* The item changed while the frame was being read. */
            LeaveCriticalSection(&g_anim_lock);
            drain_closed_contexts();
            return;
        }

        if (st == LOAD_END) {
            /* The file is exhausted: the count is what was read and the run
               wraps around the start. A cached run no longer needs the decoder. */
            g_anim.count = anim_caching() ? g_anim.filled : g_anim.index + 1;
            if (anim_caching() && g_anim.ctx == ctx) {
                g_anim.ctx = NULL;
                g_anim.loader->close(ctx);
            }
            target = next_index();
            st = target < 0 ? LOAD_END : produce_frame(target, g_anim.ctx);
        }

        if (st != LOAD_OK) {
            g_anim.playing  = false;
            g_anim.finished = true;
            SetEvent(g_quiet_event);
            LeaveCriticalSection(&g_anim_lock);
            loader_nudge_frames();
            return;
        }

        /* Every frame of a cached run is resident: the decoder is done. */
        if (anim_caching() && g_anim.ctx && g_anim.count > 0 &&
            g_anim.filled >= g_anim.count) {
            LoaderCtx* done  = g_anim.ctx;
            g_anim.ctx       = NULL;
            g_anim.loader->close(done);
        }

        g_anim.index     = target;
        g_anim.ready     = target;
        g_anim.delay_ms  = g_anim.ready_delay;
        LeaveCriticalSection(&g_anim_lock);

        loader_nudge_frames();
        drain_closed_contexts();
        if (!anim_active()) return;
    }
}

/* The UI thread: the frame the pump produced lands on the screen. */
bool anim_harvest(Image* display)
{
    if (!display || !g_anim_ready || !g_anim.open) return false;

    int  index, delay, count;
    bool ended;

    EnterCriticalSection(&g_anim_lock);
    ended = g_anim.finished;
    if (g_anim.ready < 0) {
        LeaveCriticalSection(&g_anim_lock);
        /* A run that ended has no frame to deliver: its clock goes here, on the
           UI thread, and nowhere else. */
        if (ended) stop_clock();
        return false;
    }
    index  = g_anim.ready;
    delay  = g_anim.ready_delay;
    count  = g_anim.count;

    if (anim_caching()) {
        *display = g_anim.frames[index];
    } else {
        /* The delivered frame and the buffer the screen held swap: no copy. */
        Image tmp = *display;
        *display = g_anim.staging;
        g_anim.staging = tmp;
    }
    g_anim.ready    = -1;
    g_anim.delay_ms = delay;

    /* A frame that never ends has no play state: the pump holds it there. */
    if (delay >= FRAME_DELAY_FOREVER) g_anim.playing = false;

    LeaveCriticalSection(&g_anim_lock);

    if (count > 1) ui_bar_set_seek_range(0, count - 1);
    ui_bar_set_seek(index);
    clock_set_interval(g_anim.clock, delay);
    if (ended) stop_clock();
    media_frame_changed();
    return true;
}

/* true once the pump has produced every frame the clock asked for and the
   delivered frame is on screen. */
bool test_anim_wait_quiet(int timeout_ms)
{
    if (!anim_active()) return true;
    anim_lock_prepare();

    long long left = timeout_ms > 0 ? timeout_ms : 0;
    for (;;) {
        bool busy;

        EnterCriticalSection(&g_anim_lock);
        busy = g_anim.pumping || g_anim.ready >= 0 || g_anim.wanted >= 0 ||
               (g_anim.playing && g_anim.dwell_ms >= frame_delay(g_anim.index));
        if (!busy) {
            LeaveCriticalSection(&g_anim_lock);
            break;
        }
        ResetEvent(g_quiet_event);
        LeaveCriticalSection(&g_anim_lock);

        if (left <= 0) return false;
        DWORD slice = left < 100 ? (DWORD)left : 100;
        WaitForSingleObject(g_quiet_event, slice);
        left -= slice;
        anim_harvest(g_anim.display);
    }
    anim_harvest(g_anim.display);
    return true;
}

void anim_tick(int delta_ms)
{
    if (!anim_active() || !g_anim.playing || delta_ms <= 0) return;

    EnterCriticalSection(&g_anim_lock);
    g_anim.dwell_ms += delta_ms;
    LeaveCriticalSection(&g_anim_lock);

    loader_wake(media_loader());
}

void anim_open(MediaStage* stage, Image* display, bool start_playing)
{
    anim_close();
    if (!stage || !display) return;
    if (stage->is_thumbnail) return;
    if (!loader_is_animated(stage->loader) || stage->info.frames == 1) return;
    if (!stage->ctx) return;

    anim_lock_prepare();

    g_anim.generation  = g_anim.generation + 1;
    g_anim.loader      = stage->loader;
    g_anim.ctx         = stage->ctx;      /* the pump decodes with it           */
    stage->ctx         = NULL;
    g_anim.count       = stage->info.frames;
    g_anim.loops       = stage->info.loops;
    g_anim.index       = 0;
    g_anim.dwell_ms    = 0;
    g_anim.delay_ms    = stage->first_delay;
    g_anim.passes_left = passes_of(g_anim.loops);
    g_anim.wanted      = -1;
    g_anim.ready       = -1;
    g_anim.ready_delay = stage->first_delay;
    g_anim.playing     = start_playing;
    g_anim.finished    = false;
    g_anim.pumping     = false;
    g_anim.display     = display;
    image_init(&g_anim.staging);

    if (stage->keep_frames) {
        /* The frame the decode produced is the first entry of the cache. */
        g_anim.cap    = g_anim.count > 1 ? g_anim.count : 4;
        g_anim.frames = (Image*)calloc((size_t)g_anim.cap, sizeof(Image));
        g_anim.delays = (int*)calloc((size_t)g_anim.cap, sizeof(int));
        if (!g_anim.frames || !g_anim.delays) {
            free(g_anim.frames);
            free(g_anim.delays);
            g_anim.frames = NULL;
            g_anim.delays = NULL;
            g_anim.cap    = 0;
            queue_close(g_anim.ctx, g_anim.loader);
            g_anim.ctx = NULL;
            return;
        }
        for (int i = 0; i < g_anim.cap; ++i) image_init(&g_anim.frames[i]);
        g_anim.frames[0] = *display;      /* the screen already views this buffer */
        g_anim.delays[0] = stage->first_delay;
        g_anim.filled    = 1;
    } else {
        /* Streamed: the pump decodes into its own slot; the display keeps the
           buffer the decode produced. */
    }

    ResetEvent(g_quiet_event);
    g_anim.open = true;

    /* The seek bar knows the frame count from the moment the animation is
       open, not only once the pump has produced a frame. */
    if (g_anim.count > 1) ui_bar_set_seek_range(0, g_anim.count - 1);
    /* A frame that never ends has no play state: it stays until the viewer
       asks for a different one. */
    if (g_anim.delay_ms >= FRAME_DELAY_FOREVER) g_anim.playing = false;

    if (g_anim.playing) start_clock();
    loader_wake(media_loader());
}

void anim_close(void)
{
    anim_lock_prepare();

    LoaderCtx* ctx;
    bool       pumping;

    EnterCriticalSection(&g_anim_lock);
    ++g_anim.generation;
    g_anim.wanted = -1;
    g_anim.ready  = -1;
    ctx           = g_anim.ctx;
    pumping       = g_anim.pumping;
    g_anim.ctx    = NULL;
    LeaveCriticalSection(&g_anim_lock);

    /* Only the pump releases a context it is decoding with; closing it here would
       free it under the pump's feet. */
    if (ctx) {
        if (pumping) queue_close(ctx, g_anim.loader);
        else         g_anim.loader->close(ctx);
    }

    bool cached = g_anim.frames != NULL;

    if (g_anim.frames) {
        for (int i = 0; i < g_anim.cap; ++i) image_free(&g_anim.frames[i]);
        free(g_anim.frames);
        g_anim.frames = NULL;
    }
    free(g_anim.delays);
    g_anim.delays = NULL;
    g_anim.cap = g_anim.filled = 0;

    /* Cached: the cache owns the buffer the screen views. Streamed: playback
       owns both the screen buffer and the delivery slot. */
    if (g_anim.display) {
        if (!cached) image_free(g_anim.display);
        image_init(g_anim.display);
    }
    image_free(&g_anim.staging);

    stop_clock();
    memset(&g_anim, 0, sizeof(g_anim));
}

/* Anything the pump never got to: released here, on the UI thread, once the
   loader thread is gone. */
void anim_close_pending(void) { drain_closed_contexts(); }

bool anim_active(void)  { return g_anim.open; }
bool anim_playing(void) { return anim_active() && g_anim.playing; }

Clock* anim_clock(void) { return g_anim.clock; }

bool anim_playable(void)
{
    return anim_active() && frame_delay(g_anim.index) < FRAME_DELAY_FOREVER;
}

void anim_set_playing(bool playing)
{
    if (!anim_active() || playing == g_anim.playing) return;
    if (playing && !anim_playable()) return;   /* forever frames never start */

    EnterCriticalSection(&g_anim_lock);
    g_anim.playing = playing;
    if (playing) {
        if (g_anim.finished) {          /* a finished run starts over */
            g_anim.finished    = false;
            g_anim.passes_left = passes_of(g_anim.loops);
            g_anim.index       = 0;
            g_anim.wanted      = 0;
        }
        g_anim.dwell_ms = 0;
    } else {
        g_anim.wanted   = -1;
        g_anim.dwell_ms = 0;
    }
    LeaveCriticalSection(&g_anim_lock);

    if (playing) start_clock();
    else         stop_clock();
    loader_wake(media_loader());
}

void anim_toggle(void) { anim_set_playing(!g_anim.playing); }

int  test_anim_frame_count(void)  { return g_anim.count; }
int  test_anim_frame_index(void)  { return g_anim.index; }
int  test_anim_frame_delay(void)  { return anim_active() ? frame_delay(g_anim.index) : 0; }
bool test_anim_streaming(void)    { return anim_active() && g_anim.frames == NULL; }

int test_anim_playback_buffers(void)
{
    if (!anim_active()) return 0;
    return test_anim_streaming() ? 2 : g_anim.filled;
}

void anim_seek(int index)
{
    if (!anim_active()) return;
    if (index < 0) index = 0;
    if (g_anim.count > 1 && index >= g_anim.count) index = g_anim.count - 1;
    if (index == g_anim.index) return;

    EnterCriticalSection(&g_anim_lock);
    g_anim.dwell_ms  = 0;
    g_anim.finished  = false;
    g_anim.wanted    = index;
    LeaveCriticalSection(&g_anim_lock);

    loader_wake(media_loader());
}

void anim_step(int direction)
{
    if (!anim_active() || direction == 0) return;

    int next = g_anim.index + direction;
    if (next >= g_anim.count) next = 0;
    if (next < 0) next = g_anim.count - 1;

    anim_seek(next);
}

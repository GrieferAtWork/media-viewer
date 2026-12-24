#include "definc.h"

#include "anim.h"

#include "config.h"
#include "image.h"
#include "loader.h"
#include "media.h"
#include "gpu.h"
#include "posstore.h"
#include "render.h"
#include "ui_bar.h"
#include "util.h"
#include "window.h"

/* --------------------------------------------------------------------------
   The whole object is private to this file. An entry point marked [lock] is safe to
   call from any thread: it takes `_lock` itself. A helper without the mark runs
   while the caller holds it. The pump releases `_lock` while it decodes a frame and
   reads nothing there but the decode it is running.
   -------------------------------------------------------------------------- */

struct Anim {
    struct Media* _media;              /* [1..1] [const] the item this playback belongs to */
    Window*       _owner_window;       /* [1..1] [const] the window the item is shown in */
    SRWLOCK       _lock;               /* guards every field below except the two const ones */
    int           _refs;               /* [1..1] [lock(_lock)] holders: media.c, a pump pass */
    bool          _retired;            /* [lock(_lock)] the item left the screen */

    const Loader* _loader;             /* [1..1] [const] handler of the item's file */
    LoaderCtx*    _decode_context;     /* [0..1] [lock(_lock)] [owned] open decode of the file */
    bool          _decoding;           /* [lock(_lock)] a pump pass is reading a frame */

    LayerState*   _layers;             /* [0..1] [owned] [0.._layer_count] the visibility each
                                       frame of the run is composited with; only the pump
                                       replaces it, so a decode can read it unlocked */
    int           _layer_count;        /* [lock(_lock)] entries of _layers */
    LayerState*   _pending;            /* [0..1] [owned] [0.._pending_count] a visibility the
                                       UI thread queued; taken over by the next pump pass */
    int           _pending_count;      /* [lock(_lock)] entries of _pending */
    LayerState*   _reported;           /* [0..1] [owned] [0.._reported_count] the layers the
                                       last decoded frame reported, from its own array */
    int           _reported_count;     /* [lock(_lock)] entries of _reported */

    int           _frame_count;        /* [lock(_lock)] frames of the item */
    int           _declared_loops;     /* [const] loops the file declares */
    int           _passes_left;        /* [lock(_lock)] 0: forever */
    int           _current_frame;      /* [lock(_lock)] 0.._frame_count-1 */
    int           _current_delay_ms;   /* [lock(_lock)] ms _current_frame is held for */
    int           _dwell_ms;           /* [lock(_lock)] milliseconds the pump has accumulated */
    int           _requested_frame;    /* [lock(_lock)] -1: nothing asked for */
    int           _delivered_frame;    /* [lock(_lock)] -1: nothing waiting for the harvest */
    int           _delivered_delay_ms; /* [lock(_lock)] delay of that delivered frame */
    bool          _playing;            /* [lock(_lock)] frames advance with time */
    bool          _run_finished;       /* [lock(_lock)] a finite run reached its last frame */

    Image*        _display;            /* [0..1] [valid_if(!_retired)] [lock(_lock)] the item's screen
                                   Image, filled by playback: a view of a cache frame while
                                   cached, one of the two swapped frame buffers while streaming.
                                   Playback owns every buffer it puts there; a cached run
                                   re-points the view and never frees it. */
    Image         _screen_buffer;      /* [owned] [valid_if(_retired)] the display's pixels once retired */
    Image         _decode_slot;        /* [owned] the pump's own decode target */

    Image*        _cached_frames;      /* [owned] [0.._cache_capacity] [owned] frames,
                                       NULL while streaming; empty once the frame is on
                                       the device */
    int*          _cached_delays;      /* [0.._cache_capacity] [owned] delay of each cached frame */
    GpuPicture**  _cached_picture;     /* [0..1] [owned] [0.._cache_capacity] [owned] the picture
                                       each cached frame holds on the device, NULL for a
                                       frame still only in memory */
    GpuRenderer*  _gpu;                /* [0..1] the pane renderer frames live on; playback holds
                                      a reference to it while it is set */
    GpuPicture*   _slot_picture;       /* [0..1] [owned] the picture the pump's last frame went to */
    int           _cache_capacity;     /* [lock(_lock)] slots allocated in the cache */
    int           _cache_filled;       /* [lock(_lock)] frames resident in the cache */

    HANDLE        _quiet_event;        /* [0..1] [owned] manual-reset: set when the pump is idle */
};

static bool frames_are_cached(Anim* anim)   /* caller holds _lock */
{ return anim->_cached_frames != NULL; }

/* A decoded frame goes to the device the moment the decode has it: the picture is
   uploaded once and the memory copy released. `out_picture` takes over the
   reference the cache or the pump holds for it. Does nothing without a pane
   renderer. */
static void frame_to_device(Anim* anim, Image* frame, GpuPicture** out_picture)
{
    if (!anim->_gpu || !image_is_valid(frame)) return;
    void* pixels = frame->bgra;
    GpuPicture* picture = gpu_picture_from_image(anim->_gpu, frame);
    if (!picture) return;
    if (*out_picture)
        gpu_picture_destroy(anim->_gpu, *out_picture);
    *out_picture = picture;

    /* The frame's pixels now live on the device. A view of them on the screen is
       dropped with them: only the cache frees a frame. */
    if (anim->_display && anim->_display->bgra == pixels)
        image_init(anim->_display, window_app(anim->_owner_window));
}

/* The layer array the handler handed back, taken over for the screen; the
   request array belongs to the caller and is never taken. */
static void take_reported(const FrameInfo* fi, const LayerState* want,
                          LayerState** out_layers, int* out_count)
{
    app_assert(fi != NULL);
    app_assert(out_layers != NULL);
    app_assert(out_count != NULL);

    if (fi->layers && fi->layers != want) {
        *out_layers = fi->layers;
        *out_count  = fi->layer_count;
    } else {
        *out_layers = NULL;
        *out_count  = 0;
    }
}

/* How long frame `index` is held. */
static int frame_delay(Anim* anim, int index)   /* caller holds _lock */
{
    int d = frames_are_cached(anim)
            ? (index < anim->_cache_filled ? anim->_cached_delays[index]
                                           : anim->_current_delay_ms)
            : anim->_current_delay_ms;
    return d > 0 ? d : 1;
}

/* The frame after the one the pump is at; -1 when the run is over. */
static int next_frame_index(Anim* anim)   /* caller holds _lock */
{
    if (anim->_frame_count == 0 || anim->_current_frame + 1 < anim->_frame_count)
        return anim->_current_frame + 1;

    if (anim->_passes_left == 0) return 0;
    if (anim->_passes_left > 1) { --anim->_passes_left; return 0; }
    anim->_run_finished = true;
    return -1;
}

/* The number of passes left for a finite run; 0 loops forever. */
static int passes_of(const Anim* anim)
{
    if (!window_config(anim->_owner_window)->loop_animations) return 1;
    return anim->_declared_loops > 0 ? anim->_declared_loops : 0;
}

/* The last reference: nothing else can reach the object, so every buffer it
   owns goes here. Runs on the UI thread or on the loader thread, never while a
   decode is running. */
static void anim_destroy(Anim* anim)
{
    if (anim->_cached_frames) {
        for (int i = 0; i < anim->_cache_filled; ++i)
            image_fini(&anim->_cached_frames[i]);
        free(anim->_cached_frames);
    }
    if (anim->_cached_picture) {
        for (int i = 0; i < anim->_cache_filled; ++i)
            if (anim->_cached_picture[i])
                gpu_picture_destroy(anim->_gpu, anim->_cached_picture[i]);
        free(anim->_cached_picture);
    }
    if (anim->_slot_picture) gpu_picture_destroy(anim->_gpu, anim->_slot_picture);
    if (anim->_gpu) gpu_release_device(anim->_gpu);
    free(anim->_cached_delays);
    image_fini(&anim->_decode_slot);
    loader_layers_free(anim->_layers, anim->_layer_count);
    loader_layers_free(anim->_pending, anim->_pending_count);
    loader_layers_free(anim->_reported, anim->_reported_count);
    image_fini(&anim->_screen_buffer);
    if (anim->_decode_context && anim->_loader) anim->_loader->close(anim->_decode_context);
    if (anim->_quiet_event) gle_warnif(!CloseHandle(anim->_quiet_event));
    free(anim);
}

/* ------------------------------------------------------ taking the item over */

/* Grow the cache until frame `index` is in it; its delay comes out through
   `out_delay`. The layer array the handler reports comes out through
   `out_layers`/`out_count`. The loader thread only. */
static LoadStatus cache_reach(Anim* anim, int index, LoaderCtx* ctx, int* out_delay,
                              const LayerState* want, int want_count,
                              LayerState** out_layers, int* out_count)
{
    for (;;) {
        AcquireSRWLockExclusive(&anim->_lock);
        if (index < anim->_cache_filled) {
            *out_delay = anim->_cached_delays[index];
            ReleaseSRWLockExclusive(&anim->_lock);
            return LOAD_OK;
        }
        if (!ctx) {
            ReleaseSRWLockExclusive(&anim->_lock);
            return LOAD_ERROR;
        }
        if (anim->_cache_filled == anim->_cache_capacity) {
            int bigger = anim->_cache_capacity * 2;
            Image* nc = (Image*)realloc(anim->_cached_frames,
                                        (size_t)bigger * sizeof(Image));
            int*   nd = (int*)realloc(anim->_cached_delays,
                                      (size_t)bigger * sizeof(int));
            GpuPicture** nt = anim->_cached_picture ? (GpuPicture**)realloc(anim->_cached_picture,
                                                                            (size_t)bigger * sizeof(GpuPicture*)) : NULL;
            if (!nc || !nd || (anim->_cached_picture && !nt)) {
                if (nc) anim->_cached_frames  = nc;
                if (nd) anim->_cached_delays  = nd;
                anim->_cache_capacity = bigger;
                ReleaseSRWLockExclusive(&anim->_lock);
                util_set_error("out of memory for the frames of the animation");
                return LOAD_ERROR;
            }
            anim->_cached_frames  = nc;
            anim->_cached_delays  = nd;
            if (nt) {
                anim->_cached_picture = nt;
                for (int i = anim->_cache_capacity; i < bigger; ++i)
                    anim->_cached_picture[i] = NULL;
            }
            for (int i = anim->_cache_capacity; i < bigger; ++i)
                image_init(&anim->_cached_frames[i], window_app(anim->_owner_window));
            anim->_cache_capacity = bigger;
        }
        int slot = anim->_cache_filled;
        ReleaseSRWLockExclusive(&anim->_lock);

        FrameInfo fi;
        fi.index       = slot;
        fi.delay_ms    = 0;
        fi.layers      = (LayerState*)want;   /* read-only for the handler */
        fi.layer_count = want_count;
        LoadStatus st = anim->_loader->next(ctx, &anim->_cached_frames[slot],
                                           &fi, NULL, NULL);
        if (st != LOAD_OK) return st;
        take_reported(&fi, want, out_layers, out_count);

        AcquireSRWLockExclusive(&anim->_lock);
        frame_to_device(anim, &anim->_cached_frames[slot], &anim->_cached_picture[slot]);
        anim->_cached_delays[slot] = fi.delay_ms;
        anim->_cache_filled        = slot + 1;
        ReleaseSRWLockExclusive(&anim->_lock);
    }
}

/* Frame `index` reaches the pump's slot; its delay comes out through `out_delay`.
   The slot is playback's own buffer: the screen never writes into it, so the
   decode is safe even if the harvest swaps buffers while it runs. `ctx` is the
   context the pump holds, `previous` the frame the pump was at. */
static LoadStatus produce_frame(Anim* anim, int index, LoaderCtx* ctx,
                                int previous, int* out_delay,
                                const LayerState* want, int want_count,
                                LayerState** out_layers, int* out_count)
{
    if (frames_are_cached(anim))
        return cache_reach(anim, index, ctx, out_delay, want, want_count,
                           out_layers, out_count);

    if (!ctx) return LOAD_ERROR;

    FrameInfo fi;
    fi.index       = index;
    fi.delay_ms    = 0;
    fi.layers      = (LayerState*)want;   /* read-only for the handler */
    fi.layer_count = want_count;

    LoadStatus st;
    if (index == 0) {
        st = anim->_loader->first(ctx, &anim->_decode_slot, false, &fi, NULL, NULL);
    } else if (index == previous + 1) {
        st = anim->_loader->next(ctx, &anim->_decode_slot, &fi, NULL, NULL);
    } else if (anim->_loader->seek) {
        st = anim->_loader->seek(ctx, index, &anim->_decode_slot, &fi, NULL, NULL);
    } else {
        return LOAD_ERROR;
    }

    if (st == LOAD_OK) {
        *out_delay = fi.delay_ms;
        take_reported(&fi, want, out_layers, out_count);
    }
    return st;
}

/* A copy of a layer list: the pump owns what a decode is composed with. NULL
   `out_count` is 0 then. */
static LayerState* layers_copy(const LayerState* src, int count, int* out_count)
{
    app_assert(out_count != NULL);

    if (!src || count <= 0) { *out_count = 0; return NULL; }

    LayerState* copy = (LayerState*)calloc((size_t)count, sizeof(LayerState));
    if (!copy) {
        util_set_error("out of memory for the layers of the animation");
        *out_count = 0;
        return NULL;
    }
    for (int i = 0; i < count; ++i) {
        copy[i].visible      = src[i].visible;
        copy[i].file_visible = src[i].file_visible;
        copy[i].name         = src[i].name ? heap_strdup(src[i].name) : NULL;
    }
    *out_count = count;
    return copy;
}

/* ------------------------------------------------------------- the pump */

/* The visibility the UI thread queued becomes the one the run composites with.
   Only the pump touches `_layers`, so a decode can read it without the lock.
   The caller holds `_lock`. */
static void apply_pending_layers(Anim* anim)
{
    if (!anim->_pending) return;

    loader_layers_free(anim->_layers, anim->_layer_count);
    anim->_layers      = anim->_pending;
    anim->_layer_count = anim->_pending_count;
    anim->_pending     = NULL;
    anim->_pending_count = 0;
}

/* The loader thread's pump: runs while the accumulator has a frame to ask for.
   Nothing else decodes. The caller holds a reference for the whole pass. */
void anim_pump(Anim* anim)
{
    app_assert(anim != NULL);

    for (;;) {
        int target, previous, delay;

        AcquireSRWLockExclusive(&anim->_lock);
        if (anim->_retired) {
            ReleaseSRWLockExclusive(&anim->_lock);
            return;
        }
        previous = anim->_current_frame;
        if (anim->_requested_frame >= 0) {
            target = anim->_requested_frame;
            anim->_requested_frame = -1;
        } else if (!anim->_playing) {
            gle_warnif(!SetEvent(anim->_quiet_event));
            ReleaseSRWLockExclusive(&anim->_lock);
            return;
        } else if (anim->_dwell_ms < frame_delay(anim, anim->_current_frame)) {
            gle_warnif(!SetEvent(anim->_quiet_event));
            ReleaseSRWLockExclusive(&anim->_lock);
            return;
        } else {
            anim->_dwell_ms -= frame_delay(anim, anim->_current_frame);
            target = next_frame_index(anim);
            if (target < 0) {
                anim->_playing      = false;
                anim->_run_finished = true;
                gle_warnif(!SetEvent(anim->_quiet_event));
                ReleaseSRWLockExclusive(&anim->_lock);
                return;
            }
        }

        LoaderCtx* ctx = anim->_decode_context;
        apply_pending_layers(anim);
        const LayerState* want      = anim->_layers;
        int               want_count = anim->_layer_count;
        anim->_decoding = true;
        ReleaseSRWLockExclusive(&anim->_lock);

        LayerState* reported  = NULL;
        int         reported_count = 0;
        LoadStatus st = produce_frame(anim, target, ctx, previous, &delay,
                                     want, want_count, &reported, &reported_count);

        AcquireSRWLockExclusive(&anim->_lock);
        anim->_decoding = false;
        if (st == LOAD_OK) {
            anim->_delivered_delay_ms = delay;
            frame_to_device(anim, &anim->_decode_slot, &anim->_slot_picture);
        }
        loader_layers_free(anim->_reported, anim->_reported_count);
        anim->_reported       = reported;
        anim->_reported_count = reported_count;

        /* The item left the screen while the frame was being read: the decode
           wrote into buffers this object still owns, and they go with it. */
        if (anim->_retired) {
            ReleaseSRWLockExclusive(&anim->_lock);
            return;
        }

        if (st == LOAD_END) {
            /* The file is exhausted: the count is what was read. The dwell that
               asked for the missing frame is already spent, so the wrap - frame 0
               again, or the end of a finite run - is due right now. */
            anim->_frame_count = frames_are_cached(anim) ? anim->_cache_filled
                                                         : anim->_current_frame + 1;
            if (frames_are_cached(anim) && anim->_decode_context == ctx) {
                LoaderCtx* done = anim->_decode_context;
                anim->_decode_context = NULL;
                anim->_loader->close(done);
            }

            int wrap = next_frame_index(anim);
            if (wrap < 0) {
                anim->_playing      = false;
                anim->_run_finished = true;
                gle_warnif(!SetEvent(anim->_quiet_event));
                ReleaseSRWLockExclusive(&anim->_lock);
                return;
            }
            anim->_requested_frame = wrap;
            ReleaseSRWLockExclusive(&anim->_lock);
            continue;
        }

        if (st != LOAD_OK) {
            anim->_playing      = false;
            anim->_run_finished = true;
            gle_warnif(!SetEvent(anim->_quiet_event));
            ReleaseSRWLockExclusive(&anim->_lock);
            return;
        }

        /* Every frame of a cached run is resident: the decoder is done, unless
           the picture has layers, whose visibility changes ask for a re-walk. */
        if (frames_are_cached(anim) && anim->_decode_context && anim->_frame_count > 0 &&
            anim->_cache_filled >= anim->_frame_count &&
            anim->_layer_count <= 1 && anim->_reported_count <= 1) {
            LoaderCtx* done = anim->_decode_context;
            anim->_decode_context = NULL;
            anim->_loader->close(done);
        }

        anim->_current_frame    = target;
        anim->_delivered_frame  = target;
        anim->_current_delay_ms = anim->_delivered_delay_ms;

        /* Nothing paces a paused item: the UI thread is nudged before the pump
           goes quiet, so a wait for quiet also sees the message. */
        if (!anim->_playing) loader_nudge(media_loader(anim->_media), LOADER_NUDGE_FRAME);
        ReleaseSRWLockExclusive(&anim->_lock);
    }
}

/* ------------------------------------------------------------ the harvest */

/* The screen views a frame the cache owns: the view is replaced, never freed. */
static void display_view(Anim* anim, const Image* frame)
{
    *anim->_display = *frame;
}

/* The UI thread: the frame the pump produced lands on the screen. The lock is
   held. */
static bool harvest_locked(Anim* anim)
{
    if (!anim->_display) return false;

    int  index, delay, count;

    if (anim->_delivered_frame < 0) return false;

    index  = anim->_delivered_frame;
    delay  = anim->_delivered_delay_ms;
    count  = anim->_frame_count;

    if (frames_are_cached(anim)) {
        if (anim->_cached_picture && anim->_cached_picture[index]) {
            /* The item gets its own reference to the frame that is on the device. */
            GpuPicture* picture = gpu_picture_copy(anim->_gpu, anim->_cached_picture[index]);
            if (picture) media_show_picture(anim->_media, anim->_gpu, picture);
        }
        display_view(anim, &anim->_cached_frames[index]);
    } else if (anim->_slot_picture) {
        /* The pump hands its picture to the item, which owns it from now on. */
        media_show_picture(anim->_media, anim->_gpu, anim->_slot_picture);
        anim->_slot_picture = NULL;
        image_clear(anim->_display);
    } else {
        /* The pump's slot and the screen buffer swap: no pixels are copied. The
           slot now holds the buffer the screen used before, and the pump is the
           only one that writes into it. */
        Image previous = *anim->_display;
        *anim->_display    = anim->_decode_slot;
        anim->_decode_slot = previous;
    }
    anim->_delivered_frame  = -1;
    anim->_current_frame    = index;
    anim->_current_delay_ms = delay;

    /* Layers the run discovered beyond the list the item has: the item takes
       them over so the layer menu names every frame of the file. */
    if (anim->_reported && anim->_reported_count > media_layer_count(anim->_media)) {
        media_take_layers(anim->_media, anim->_reported, anim->_reported_count);
        anim->_reported       = NULL;
        anim->_reported_count = 0;
    }

    /* A frame that never ends has no play state: the pump holds it there. */
    if (delay >= FRAME_DELAY_FOREVER) anim->_playing = false;

    if (count > 1)
        ui_bar_set_seek_range(window_bar(anim->_owner_window), 0, count - 1);
    ui_bar_set_seek(window_bar(anim->_owner_window), index);
    media_frame_changed(anim->_media);
    return true;
}

bool anim_harvest(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    bool taken = harvest_locked(anim);
    ReleaseSRWLockExclusive(&anim->_lock);
    return taken;
}

/* ------------------------------------------------ creating and finishing */

/* The UI thread builds the object for one item, right after the loader thread
   handed the stage over. */
Anim* anim_create(struct Media* media, MediaStage* stage, Image* display,
                  Window* owner_window, bool start_playing)
{
    app_assert(media != NULL);
    app_assert(stage != NULL);
    app_assert(display != NULL);
    app_assert(owner_window != NULL);

    if (stage->is_thumbnail) return NULL;
    if (!loader_is_animated(stage->loader) || stage->info.frames == 1) return NULL;
    if (!stage->ctx) return NULL;

    Anim* anim = (Anim*)calloc(1, sizeof(Anim));
    if (!anim) {
        util_set_error("out of memory for the animation");
        return NULL;
    }

    InitializeSRWLock(&anim->_lock);
    anim->_media             = media;    /* the item this playback belongs to */
    anim->_owner_window      = owner_window;
    anim->_refs              = 1;      /* the owner's reference */
    anim->_quiet_event       = CreateEvent(NULL, TRUE, TRUE, NULL);
    anim->_gpu               = (config_gpu_rendering(window_config(owner_window), stage->kind,
                                                     stage->info.frames > 1) != GPU_RENDER_NONE)
                             ? render_gpu_hold(window_render(owner_window)) : NULL;
    anim->_loader            = stage->loader;
    anim->_decode_context    = stage->ctx;      /* the pump decodes with it */
    stage->ctx               = NULL;
    anim->_frame_count       = stage->info.frames;
    anim->_declared_loops    = stage->info.loops;
    anim->_passes_left       = passes_of(anim);
    anim->_current_frame     = 0;
    anim->_dwell_ms          = 0;
    anim->_current_delay_ms  = stage->first_delay;
    anim->_requested_frame   = -1;
    anim->_delivered_frame   = -1;
    anim->_delivered_delay_ms = stage->first_delay;
    anim->_playing           = start_playing;
    anim->_run_finished      = false;
    anim->_display           = display;         /* playback owns its buffer */
    image_init(&anim->_decode_slot, window_app(owner_window));

    /* The visibility the item's picture is composed with travels with every
       frame the pump reads. */
    int request_count = 0;
    anim->_layers      = layers_copy(media_layer_request(media, &request_count),
                                     request_count, &anim->_layer_count);

    if (stage->keep_frames) {
        /* The frame the decode produced is the first entry of the cache, and it
           is what the screen already views. */
        anim->_cache_capacity = anim->_frame_count > 1 ? anim->_frame_count : 4;
        anim->_cached_frames  = (Image*)calloc((size_t)anim->_cache_capacity, sizeof(Image));
        anim->_cached_delays  = (int*)calloc((size_t)anim->_cache_capacity, sizeof(int));
        anim->_cached_picture = anim->_gpu ? (GpuPicture**)calloc((size_t)anim->_cache_capacity,
                                                                  sizeof(GpuPicture*)) : NULL;
        if (!anim->_cached_frames || !anim->_cached_delays) {
            free(anim->_cached_frames);
            free(anim->_cached_delays);
            free(anim->_cached_picture);
            anim->_cached_frames  = NULL;
            anim->_cached_delays  = NULL;
            anim->_cached_picture = NULL;
            anim->_cache_capacity = 0;
            util_set_error("out of memory for the frames of the animation");
            anim_destroy(anim);
            return NULL;
        }
        for (int i = 0; i < anim->_cache_capacity; ++i)
            image_init(&anim->_cached_frames[i], window_app(owner_window));
        /* Frame 0 is the buffer the screen views: playback takes it over. */
        anim->_cached_frames[0] = *display;
        image_init(display, window_app(owner_window));
        if (anim->_cached_picture) {
            if (media_picture(media))
                anim->_cached_picture[0] = gpu_picture_copy(anim->_gpu, media_picture(media));
            if (!anim->_cached_picture[0])
                frame_to_device(anim, &anim->_cached_frames[0], &anim->_cached_picture[0]);
        }
        display_view(anim, &anim->_cached_frames[0]);
        anim->_cached_delays[0] = stage->first_delay;
        anim->_cache_filled     = 1;
    }

    /* A frame that never ends has no play state: it stays until the viewer asks
       for a different one. */
    if (anim->_current_delay_ms >= FRAME_DELAY_FOREVER) anim->_playing = false;

    if (anim->_quiet_event) gle_warnif(!ResetEvent(anim->_quiet_event));

    /* The seek bar knows the frame count from the moment the animation exists,
       not only once the pump has produced a frame. */
    if (anim->_frame_count > 1)
        ui_bar_set_seek_range(window_bar(anim->_owner_window), 0, anim->_frame_count - 1);

    /* A run this file had before resumes at the frame it stopped on. */
    const char* path = media_current_path(media);
    PosStore* store = window_posstore(anim->_owner_window);
    FramePos saved;
    if (store && path && path[0] && anim->_frame_count > 1 &&
        posstore_load_frame(store, path, &saved))
        anim_seek(anim, saved.frame_index);

    loader_wake(media_loader(anim->_media));
    return anim;
}

/* The UI thread: the item leaves the screen. The buffer the screen showed
   belongs to the object until it is freed. */
void anim_retire(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    if (!anim->_retired) {
        if (anim->_display) {
            /* A cached run views a buffer of the cache; a streamed run owns the
               screen buffer itself. */
            if (!frames_are_cached(anim)) anim->_screen_buffer = *anim->_display;
            image_init(anim->_display, window_app(anim->_owner_window));
            anim->_display = NULL;
        }
        anim->_retired         = true;
        anim->_playing         = false;
        anim->_requested_frame = -1;
    }
    ReleaseSRWLockExclusive(&anim->_lock);
}

/* Drop a reference. The last one frees the object and everything it owns. */
void anim_release(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    bool destroy = --anim->_refs == 0;
    ReleaseSRWLockExclusive(&anim->_lock);
    if (destroy)
        anim_destroy(anim);
}

Anim* anim_retain(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    ++anim->_refs;
    ReleaseSRWLockExclusive(&anim->_lock);
    return anim;
}

/* ------------------------------------------------------------- play state */

bool anim_active(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    bool open = !anim->_retired;
    ReleaseSRWLockExclusive(&anim->_lock);
    return open;
}

bool anim_playing(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    bool playing = !anim->_retired && anim->_playing;
    ReleaseSRWLockExclusive(&anim->_lock);
    return playing;
}

/* How long the frame on screen is held: ms until the pump moves to the next one. */
int anim_frame_delay_ms(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int delay = anim->_retired ? 0 : frame_delay(anim, anim->_current_frame);
    ReleaseSRWLockExclusive(&anim->_lock);
    return delay;
}

bool anim_playable(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    bool playable = !anim->_retired &&
                    frame_delay(anim, anim->_current_frame) < FRAME_DELAY_FOREVER;
    ReleaseSRWLockExclusive(&anim->_lock);
    return playable;
}

void anim_set_playing(Anim* anim, bool playing)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    if (anim->_retired || playing == anim->_playing) {
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }
    if (playing &&
        frame_delay(anim, anim->_current_frame) >= FRAME_DELAY_FOREVER) {
        /* A frame that never ends cannot be played. */
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }

    anim->_playing = playing;
    if (playing) {
        if (anim->_run_finished) {          /* a finished run starts over */
            anim->_run_finished   = false;
            anim->_passes_left    = passes_of(anim);
            anim->_current_frame  = 0;
            anim->_requested_frame = 0;
        }
        anim->_dwell_ms = 0;
    } else {
        anim->_requested_frame = -1;
        anim->_dwell_ms        = 0;
    }
    ReleaseSRWLockExclusive(&anim->_lock);

    loader_wake(media_loader(anim->_media));
}

void anim_toggle(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    bool playing = anim->_playing;
    ReleaseSRWLockExclusive(&anim->_lock);
    anim_set_playing(anim, !playing);
}

/* Time the UI thread watched pass: the accumulator advances and the pump is
   woken to decode what that time asks for. */
void anim_tick(Anim* anim, int delta_ms)   // [lock]
{
    app_assert(anim != NULL);
    if (delta_ms <= 0) return;

    AcquireSRWLockExclusive(&anim->_lock);
    if (anim->_retired || !anim->_playing) {
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }
    anim->_dwell_ms += delta_ms;
    ReleaseSRWLockExclusive(&anim->_lock);

    loader_wake(media_loader(anim->_media));
}

void anim_seek(Anim* anim, int index)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    if (anim->_retired) {
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }
    if (index < 0) index = 0;
    if (anim->_frame_count > 1 && index >= anim->_frame_count)
        index = anim->_frame_count - 1;
    if (index == anim->_current_frame) {
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }
    anim->_dwell_ms        = 0;
    anim->_run_finished    = false;
    anim->_requested_frame = index;
    ReleaseSRWLockExclusive(&anim->_lock);

    loader_wake(media_loader(anim->_media));
}

void anim_step(Anim* anim, int direction)   // [lock]
{
    app_assert(anim != NULL);
    if (direction == 0) return;

    AcquireSRWLockExclusive(&anim->_lock);
    if (anim->_retired) {
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }
    int next = anim->_current_frame + direction;
    if (next >= anim->_frame_count) next = 0;
    if (next < 0) next = anim->_frame_count - 1;
    ReleaseSRWLockExclusive(&anim->_lock);

    /* A step is a manual move: playback stops first, so the frame it asked for
       is the one that stays on screen. */
    anim_set_playing(anim, false);
    anim_seek(anim, next);
}

/* The frame playing at `ms` from the start of the run: the first one whose
   accumulated delay reaches that time. A frame held forever adds no time, and a
   time past the end lands on the last frame. */
static int frame_index_at_ms(Anim* anim, int ms)   /* caller holds _lock */
{
    if (anim->_frame_count <= 1) return 0;
    if (ms < 0) ms = 0;

    int acc = 0;
    for (int i = 0; i < anim->_frame_count; ++i) {
        if (acc >= ms) return i;
        int delay = frame_delay(anim, i);
        if (delay < FRAME_DELAY_FOREVER) acc += delay;
    }
    return anim->_frame_count - 1;
}

void anim_seek_ms(Anim* anim, int ms)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    int index = frame_index_at_ms(anim, ms);
    ReleaseSRWLockExclusive(&anim->_lock);

    anim_seek(anim, index);
}

/* The visibility every frame of the run composites with. The frame on screen is
   read again with it; frames held in the cache were composed with the previous
   one, so they are dropped. */
void anim_set_layers(Anim* anim, const LayerState* want, int count)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);

    int copied = 0;
    LayerState* copy = layers_copy(want, count, &copied);
    if (!copy && count > 0) {
        ReleaseSRWLockExclusive(&anim->_lock);
        return;
    }
    loader_layers_free(anim->_pending, anim->_pending_count);
    anim->_pending     = copy;
    anim->_pending_count = copied;

    if (!anim->_retired && anim->_current_frame >= 0) {
        if (anim->_cached_frames) {
            /* The buffer the screen views belongs to the display from here on;
               the rest of the cache goes, so the frames are read again. */
            for (int i = 0; i < anim->_cache_filled; ++i) {
                if (i == anim->_current_frame) continue;
                image_fini(&anim->_cached_frames[i]);
            }
            free(anim->_cached_frames);
            free(anim->_cached_delays);
            anim->_cached_frames  = NULL;
            anim->_cached_delays  = NULL;
            anim->_cache_capacity = 0;
            anim->_cache_filled   = 0;
        }
        anim->_requested_frame = anim->_current_frame;
    }
    ReleaseSRWLockExclusive(&anim->_lock);

    loader_wake(media_loader(anim->_media));
}

int anim_current_frame(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int index = anim->_current_frame;
    ReleaseSRWLockExclusive(&anim->_lock);
    return index;
}

int anim_frame_offset_ms(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    int total = 0;
    for (int i = 0; i < anim->_current_frame; ++i) {
        int delay = frame_delay(anim, i);
        if (delay < FRAME_DELAY_FOREVER) total += delay;
    }
    ReleaseSRWLockExclusive(&anim->_lock);
    return total;
}

int anim_frame_count(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int count = anim->_frame_count;
    ReleaseSRWLockExclusive(&anim->_lock);
    return count;
}

int anim_total_ms(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);

    AcquireSRWLockExclusive(&anim->_lock);
    int total = 0;
    for (int i = 0; i < anim->_frame_count; ++i) {
        int delay = frame_delay(anim, i);
        if (delay < FRAME_DELAY_FOREVER) total += delay;
    }
    ReleaseSRWLockExclusive(&anim->_lock);
    return total;
}

#ifndef WITHOUT_TESTS
/* true once the pump has produced every frame the run asks for and the
   delivered frame is on screen. */
bool test_anim_wait_quiet(Anim* anim, int timeout_ms)   // [lock]
{
    app_assert(anim != NULL);

    long long left = timeout_ms > 0 ? timeout_ms : 0;
    for (;;) {
        bool busy;

        AcquireSRWLockExclusive(&anim->_lock);
        if (anim->_retired) {
            ReleaseSRWLockExclusive(&anim->_lock);
            return true;
        }
        busy = anim->_decoding ||
               anim->_delivered_frame >= 0 ||
               anim->_requested_frame >= 0 ||
               (anim->_playing &&
                anim->_dwell_ms >= frame_delay(anim, anim->_current_frame));
        if (!busy) {
            ReleaseSRWLockExclusive(&anim->_lock);
            break;
        }
        gle_warnif(!ResetEvent(anim->_quiet_event));
        ReleaseSRWLockExclusive(&anim->_lock);

        if (left <= 0) return false;
        DWORD slice = left < 100 ? (DWORD)left : 100;
        gle_warnif(WaitForSingleObject(anim->_quiet_event, slice) == WAIT_FAILED);
        left -= slice;
        anim_harvest(anim);
    }
    anim_harvest(anim);
    return true;
}

/* ------------------------------------------------------------ the tests */

/* true once the pump has a frame waiting for the UI thread. The frame is not
   taken: the wait only reads the delivery slot. */
bool test_anim_wait_delivered(Anim* anim, int timeout_ms)   // [lock]
{
    app_assert(anim != NULL);

    long long left = timeout_ms > 0 ? timeout_ms : 0;
    for (;;) {
        AcquireSRWLockExclusive(&anim->_lock);
        bool waiting = anim->_retired || anim->_delivered_frame < 0;
        ReleaseSRWLockExclusive(&anim->_lock);
        if (!waiting) return true;

        if (left <= 0) return false;
        DWORD slice = left < 100 ? (DWORD)left : 100;
        gle_warnif(!ResetEvent(anim->_quiet_event));
        gle_warnif(WaitForSingleObject(anim->_quiet_event, slice) == WAIT_FAILED);
        left -= slice;
    }
}

int test_anim_frame_count(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int count = anim->_frame_count;
    ReleaseSRWLockExclusive(&anim->_lock);
    return count;
}

int test_anim_frame_index(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int index = anim->_current_frame;
    ReleaseSRWLockExclusive(&anim->_lock);
    return index;
}

int test_anim_frame_delay(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int delay = anim->_retired ? 0 : frame_delay(anim, anim->_current_frame);
    ReleaseSRWLockExclusive(&anim->_lock);
    return delay;
}

bool test_anim_streaming(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    bool streamed = !anim->_retired && anim->_cached_frames == NULL;
    ReleaseSRWLockExclusive(&anim->_lock);
    return streamed;
}

int test_anim_playback_buffers(Anim* anim)   // [lock]
{
    app_assert(anim != NULL);
    AcquireSRWLockExclusive(&anim->_lock);
    int buffers = anim->_retired
                  ? (image_is_valid(&anim->_screen_buffer) +
                     image_is_valid(&anim->_decode_slot))
                  : (anim->_cached_frames ? anim->_cache_filled
                                         : (image_is_valid(anim->_display) +
                                            image_is_valid(&anim->_decode_slot)));
    ReleaseSRWLockExclusive(&anim->_lock);
    return buffers;
}
#endif // !WITHOUT_TESTS

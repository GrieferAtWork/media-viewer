#include "definc.h"

#include "split.h"
#include "split_cache.h"

#include <string.h>

#include "window.h"
#include "config.h"
#include "vieworder.h"
#include "loaderthread.h"
#include "media.h"
#include "util.h"

/* --------------------------------------------------------------------------
 * split_cache.c - the preload cache of a display pipeline: the view-order
 * entries around the cursor, decoded ahead of time. split.c owns the unit; the
 * slots here rotate on every navigation (doc/split.md, "Preloading").
 * -------------------------------------------------------------------------- */

static void release(Media* m) { if (m) media_destroy(m); }

static bool same_path(const char* a, const char* b)
{
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

/* ------------------------------------------------------------ the cache */

/* `preload-prev-count` and `preload-next-count` are clamped to this, so one
 * cache never has more slots than it. */
#define PRELOAD_SLOT_LIMIT 64

/* Empty a slot: its media object and its path go with it. */
static void slot_clear(CachedItem* slot)
{
    app_assert(slot != NULL);
    release(slot->_media); slot->_media = NULL;
    free(slot->_path);     slot->_path  = NULL;
}

/* The cache holds exactly `count` slots. Growing or shrinking it destroys the
 * slots that fall out; a count of 0 leaves no allocation at all. */
static void cache_reserve(PreloadCache* cache, int count)
{
    app_assert(cache != NULL);
    if (cache->_count == count) return;

    CachedItem* slots = NULL;
    if (count > 0) {
        slots = (CachedItem*)calloc((size_t)count, sizeof(CachedItem));
        if (!slots) return;                       /* out of memory: the cache stays as it is */
        for (int i = 0; i < count && i < cache->_count; ++i) slots[i] = cache->_slots[i];
    }

    for (int i = count; i < cache->_count; ++i) slot_clear(&cache->_slots[i]);
    free(cache->_slots);
    cache->_slots = slots;
    cache->_count = count;
}

static const PreloadCache* cache_of(const MediaSplit* s, int dir)
{
    return (dir < 0) ? &s->_cache_prev : &s->_cache_next;
}

static PreloadCache* cache_of_mut(MediaSplit* s, int dir)
{
    return (dir < 0) ? &s->_cache_prev : &s->_cache_next;
}

/* How many cached decodes hold a worker: one whose decode is in flight, or a
 * video whose decoder and pump live in its loader thread. A decode that has
 * claimed a worker but has not got to the point of running yet holds it too. */
static int cache_running(const MediaSplit* s)
{
    int n = 0;
    for (int dir = -1; dir <= 1; dir += 2) {
        const PreloadCache* cache = cache_of(s, dir);
        for (int i = 0; i < cache->_count; ++i) {
            Media* m = cache->_slots[i]._media;
            if (m && loader_holds_worker(media_loader(m))) ++n;
        }
    }
    return n;
}

/* A media object for a slot: decoded, but not on screen. */
static Media* cache_media(MediaSplit* s, const char* path)
{
    return media_create(s->_owner_window, path, false, NULL);
}

/* A file the pipeline already owns as one of the unit's sides or as a backdrop:
 * putting it in a slot too would decode it twice. */
static bool held_by_pipeline(const MediaSplit* s, const char* path)
{
    if (!path) return false;
    if (same_path(s->_a_path, path) || same_path(s->_b_path, path)) return true;

    Media* backdrops[2] = { s->_prev_a, s->_prev_b };
    for (int i = 0; i < 2; ++i)
        if (backdrops[i] && same_path(media_current_path(backdrops[i]), path)) return true;
    return false;
}

/* A path the other cache already decodes: a wrapped order puts the same entry in
 * both windows, and one decode of it is enough. */
static bool held_by_other_cache(const MediaSplit* s, int dir, const char* path)
{
    if (!path) return false;
    const PreloadCache* other = cache_of(s, -dir);
    for (int i = 0; i < other->_count; ++i)
        if (other->_slots[i]._media && same_path(other->_slots[i]._path, path)) return true;
    return false;
}

/* The entry a slot should hold: the `i + 1`-th file `dir` steps from the cursor
 * that the pipeline does not already own. Files of the unit on screen are stepped
 * over, so the counts say how many files to decode, not how many entries to look
 * at. NULL when there is no such file, or when the other cache decodes it. */
static const char* slot_entry(const MediaSplit* s, int dir, int i)
{
    int seen  = 0;
    int total = vo_count(s->_order);

    for (int at = 0; at < total; ++at) {
        const char* want = vo_entry_at(s->_order, dir, at);
        if (!want) return NULL;
        if (held_by_pipeline(s, want)) continue;
        if (seen == i) return held_by_other_cache(s, dir, want) ? NULL : want;
        ++seen;
    }
    return NULL;
}

/* The slot of `cache` the entry `path` belongs to, -1 when it is outside the
 * window, no longer navigable, or owned by the unit on screen. */
static int cache_slot_index(const MediaSplit* s, const PreloadCache* cache, int dir, const char* path)
{
    app_assert(cache != NULL);
    if (!path) return -1;

    for (int i = 0; i < cache->_count; ++i)
        if (same_path(slot_entry(s, dir, i), path)) return i;
    return -1;
}

/* Navigation slides the window: every object a cache holds moves to the slot its
 * entry sits in, and the ones whose entry left it are destroyed. */
static void cache_align(MediaSplit* s, PreloadCache* cache, int dir)
{
    app_assert(cache != NULL);
    app_assert(cache->_count <= PRELOAD_SLOT_LIMIT);

    CachedItem taken[PRELOAD_SLOT_LIMIT];
    int n = 0;
    for (int i = 0; i < cache->_count; ++i) {
        CachedItem* slot = &cache->_slots[i];
        if (!slot->_media && !slot->_path) continue;
        taken[n++] = *slot;
        slot->_media = NULL;
        slot->_path  = NULL;
    }

    for (int i = 0; i < n; ++i) {
        int pos = cache_slot_index(s, cache, dir, taken[i]._path);
        if (pos < 0) { release(taken[i]._media); free(taken[i]._path); continue; }
        app_assert(cache->_slots[pos]._media == NULL);
        cache->_slots[pos] = taken[i];
    }
}

/* The object the cursor left has no slot: it keeps painting its pane and its
 * decode ends there. */
static void keep_as_backdrop(MediaSplit* s, Media* media)
{
    release(s->_prev_a);
    s->_prev_a = media;
    free(s->_left_path);
    s->_left_path = heap_strdup(media_current_path(media));
    loader_abandon(media_loader(media));
}

/* The object the cursor left takes the slot its entry sits in and keeps decoding
 * off screen. false when no window has a slot for it. */
static bool cache_place_retired(MediaSplit* s, Media* media)
{
    app_assert(s != NULL);
    app_assert(media != NULL);

    const char* path = media_current_path(media);
    int at   = vo_find(s->_order, path);
    int here = vo_index(s->_order);
    if (at < 0 || here < 0 || at == here) return false;

    int dir = (at < here) ? -1 : +1;
    int pos = cache_slot_index(s, cache_of(s, dir), dir, path);
    if (pos < 0) return false;

    /* Off screen from here on: the slot's decode keeps running, only its repaint
     * and its pump stop. `slot_clear` is what ends it. */
    media_set_displayed(media, false);

    free(s->_left_path);
    s->_left_path = heap_strdup(path);

    PreloadCache* cache = cache_of_mut(s, dir);
    app_assert(cache->_slots[pos]._media == NULL);
    cache->_slots[pos]._media = media;
    cache->_slots[pos]._path  = heap_strdup(path);
    return true;
}

/* The media object the caches hold for `path`, taken out of its slot and put back
 * on the screen. NULL when no slot holds it. */
Media* split_cache_take(MediaSplit* s, const char* path)
{
    app_assert(s != NULL);
    if (!path) return NULL;

    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        for (int i = 0; i < cache->_count; ++i) {
            CachedItem* slot = &cache->_slots[i];
            if (!slot->_media || !same_path(slot->_path, path)) continue;

            Media* m = slot->_media;

            /* The visibility of a layered picture belongs to the unit it was chosen
             * in: coming back to it composes the layers the way the file was last
             * left with, or the way the file describes them when nothing is stored.
             * Only when the item is painted differently than it stands is there a
             * recompose to run. */
            if (media_layers_restore(m)) {
                int count = 0;
                const LayerState* want = media_layer_request(m, &count);
                media_recompose(m, want, count);
            }

            slot->_media = NULL;
            free(slot->_path);
            slot->_path = NULL;
            media_set_displayed(m, true);
            return m;
        }
    }

    if (s->_staged._media && same_path(s->_staged._path, path)) {
        Media* m = s->_staged._media;
        s->_staged._media = NULL;
        free(s->_staged._path);
        s->_staged._path = NULL;
        media_set_displayed(m, true);
        return m;
    }
    return NULL;
}

/* The view-order entry the next navigation in `dir` lands on: the nearest entry
 * `dir` steps from the cursor that is not one of the unit's own sides. Entries the
 * caches hold or the backdrops keep are still neighbours: a step reaches them. */
const char* split_cache_neighbour(const MediaSplit* s, int dir)
{
    app_assert(s != NULL);

    for (int at = 0; at <= 2; ++at) {
        const char* want = vo_entry_at(s->_order, dir, at);
        if (!want) return NULL;
        if (!split_item_in_unit(s, want)) return want;
    }
    return NULL;
}

/* The media object either cache decodes for `path`, left where it sits. */
Media* split_cache_find(const MediaSplit* s, const char* path)
{
    app_assert(s != NULL);
    if (!path) return NULL;

    for (int dir = -1; dir <= 1; dir += 2) {
        const PreloadCache* cache = cache_of(s, dir);
        for (int i = 0; i < cache->_count; ++i)
            if (cache->_slots[i]._media && same_path(cache->_slots[i]._path, path))
                return cache->_slots[i]._media;
    }
    return NULL;
}

/* Put a media object into the free slot whose entry is `path`. */
bool split_cache_put(MediaSplit* s, const char* path, Media* media)
{
    app_assert(s != NULL);
    app_assert(media != NULL);
    if (!path) return false;

    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        int pos = cache_slot_index(s, cache, dir, path);
        if (pos >= 0 && !cache->_slots[pos]._media) {
            free(cache->_slots[pos]._path);
            cache->_slots[pos]._path = heap_strdup(path);
            cache->_slots[pos]._media = media;
            return true;
        }
    }
    return false;
}

/* Hold a media object for the navigation that lands on `path`: the slot of that
 * entry takes it when one is free, the pipeline keeps it until the next
 * navigation otherwise. */
bool split_cache_stage(MediaSplit* s, const char* path, Media* media)
{
    app_assert(s != NULL);
    app_assert(media != NULL);
    if (split_cache_put(s, path, media)) return true;

    if (s->_staged._media) media_destroy(s->_staged._media);
    free(s->_staged._path);
    s->_staged._path = heap_strdup(path);
    s->_staged._media = media;
    return true;
}

/* Bring both caches to the cursor: every held object moves to the slot its entry
 * is in, slots whose entry left the window are emptied, empty slots nearest the
 * cursor are started while the thread cap allows it, and `retired` - the side A
 * object the navigation left behind - takes the slot its entry sits in. The
 * return value is how many decodes this pass started. The UI thread is the only
 * caller. */
int split_cache_sync(MediaSplit* s, Media* retired)
{
    app_assert(s != NULL);

    int want_prev, want_next, cap;
    config_rlock(window_config(s->_owner_window));
    want_prev = window_config(s->_owner_window)->preload_prev_count;
    want_next = window_config(s->_owner_window)->preload_next_count;
    cap       = window_config(s->_owner_window)->preload_thread_limit;
    config_runlock(window_config(s->_owner_window));

    cache_reserve(&s->_cache_prev, want_prev);
    cache_reserve(&s->_cache_next, want_next);

    if (s->_cache_prev._count == 0 && s->_cache_next._count == 0) {
        if (retired) keep_as_backdrop(s, retired);
        return 0;
    }

    /* The window slides first: an object the cursor passed moves to the slot its
     * entry now sits in before the object it left takes its own. The forward
     * cache goes first, so a wrapped order's shared entry ends up in it. */
    cache_align(s, &s->_cache_next, +1);
    cache_align(s, &s->_cache_prev, -1);

    if (retired) {
        if (!cache_place_retired(s, retired)) keep_as_backdrop(s, retired);
    }

    int running = cache_running(s);
    int started = 0;

    for (int dir = 1; dir >= -1; dir -= 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        for (int i = 0; i < cache->_count; ++i) {
            CachedItem* slot = &cache->_slots[i];
            const char* want = slot_entry(s, dir, i);

            if (slot->_path && want && same_path(slot->_path, want)) {
                if (!slot->_media && cap > 0 && running < cap) {
                    slot->_media = cache_media(s, want);
                    if (slot->_media) { ++running; ++started; }
                }
                continue;
            }

            /* The entry left the window, or is gone from the order. */
            slot_clear(slot);
            if (!want) continue;

            slot->_path = heap_strdup(want);
            if (cap > 0 && running < cap) {
                slot->_media = cache_media(s, want);
                if (slot->_media) { ++running; ++started; }
            }
        }
    }

    /* A staged object is held only for the navigation that follows it; a pass that
     * did not take it means that navigation did not come. */
    release(s->_staged._media); s->_staged._media = NULL;
    free(s->_staged._path);     s->_staged._path  = NULL;

    return started;
}

/* The media painting the media pane while side A has nothing of its own: the
 * object of the unit the cursor left, held by whichever cache has room for it;
 * the backdrop the pipeline still owns otherwise. A text item is never the media
 * pane's backdrop: it belongs to the description pane. */
Media* split_cache_backdrop(const MediaSplit* s)
{
    if (s->_left_path) {
        for (int dir = -1; dir <= 1; dir += 2) {
            const PreloadCache* cache = cache_of(s, dir);
            for (int i = 0; i < cache->_count; ++i) {
                Media* m = cache->_slots[i]._media;
                if (m && same_path(cache->_slots[i]._path, s->_left_path))
                    return (media_kind(m) != KIND_TEXT) ? m : NULL;
            }
        }
    }
    return s->_prev_a;
}

/* Forget every cached decode. */
void split_cache_clear(MediaSplit* s)
{
    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        for (int i = 0; i < cache->_count; ++i) slot_clear(&cache->_slots[i]);
        free(cache->_slots);
        cache->_slots = NULL;
        cache->_count = 0;
    }

    release(s->_staged._media); s->_staged._media = NULL;
    free(s->_staged._path);     s->_staged._path  = NULL;
}

void split_preload_sync(MediaSplit* split) { split_cache_sync(split, NULL); }

/* The cached object for a file that changed or went away: its slot is emptied,
 * the next sync starts it again from the file on disk. */
bool split_cache_drop(MediaSplit* split, const char* path)
{
    app_assert(split != NULL);
    if (!path) return false;

    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(split, dir);
        for (int i = 0; i < cache->_count; ++i) {
            if (!same_path(cache->_slots[i]._path, path)) continue;
            slot_clear(&cache->_slots[i]);
            return true;
        }
    }
    return false;
}

/* Take the stages a cached decode published without letting them reach the
 * window: nothing queued is lost, and nothing counts as a change. */
void split_cache_poll(MediaSplit* s)
{
    for (int dir = -1; dir <= 1; dir += 2) {
        const PreloadCache* cache = cache_of(s, dir);
        for (int i = 0; i < cache->_count; ++i)
            if (cache->_slots[i]._media) media_poll(cache->_slots[i]._media);
    }
}

#ifndef WITHOUT_TESTS
/* The `delta`-th cached file from the cursor: its media object, its path, and how
 * many slots of each cache are filled. */
Media* test_split_cached_side(const MediaSplit* split, int delta)
{
    app_assert(split != NULL);
    app_assert(delta != 0);

    const PreloadCache* cache = cache_of(split, delta);
    int i = (delta < 0) ? -delta - 1 : delta - 1;
    if (i < 0 || i >= cache->_count) return NULL;
    return cache->_slots[i]._media;
}

const char* test_split_cached_path(const MediaSplit* split, int delta)
{
    app_assert(split != NULL);
    app_assert(delta != 0);

    const PreloadCache* cache = cache_of(split, delta);
    int i = (delta < 0) ? -delta - 1 : delta - 1;
    if (i < 0 || i >= cache->_count) return NULL;
    return cache->_slots[i]._path;
}

int test_split_cached_count(const MediaSplit* split, int* prev, int* next)
{
    app_assert(split != NULL);
    int filled[2] = { 0, 0 };

    for (int dir = -1; dir <= 1; dir += 2) {
        const PreloadCache* cache = cache_of(split, dir);
        for (int i = 0; i < cache->_count; ++i)
            if (cache->_slots[i]._media) ++filled[dir < 0 ? 0 : 1];
    }

    if (prev) *prev = filled[0];
    if (next) *next = filled[1];
    return filled[0] + filled[1];
}

int test_split_cached_running(const MediaSplit* split)
{
    app_assert(split != NULL);
    return cache_running(split);
}

bool test_split_wait_cached(const MediaSplit* split, int timeout_ms)
{
    app_assert(split != NULL);
    long long start = (long long)GetTickCount64();

    /* The sync is part of the wait: a slot starts as soon as the decode before it
     * comes to rest, which is what the UI thread's nudge does. A decode is at rest
     * only once its worker is back in the pool too; a worker stays claimed while
     * the loader still has a pump to run (a cached video's decoder lives there). */
    for (;;) {
        bool at_rest = true;
        for (int dir = -1; dir <= 1 && at_rest; dir += 2) {
            const PreloadCache* cache = cache_of(split, dir);
            for (int i = 0; i < cache->_count; ++i) {
                Media* m = cache->_slots[i]._media;
                if (!m) continue;
                LoaderThread* loader = media_loader(m);
                if (!test_loader_wait_idle(loader, 100)) { at_rest = false; break; }
                if (loader_holds_worker(loader) && !loader_pump_needed(loader)) { at_rest = false; break; }
            }
        }

        if (at_rest && split_cache_sync((MediaSplit*)split, NULL) == 0) return true;
        if ((long long)GetTickCount64() - start >= timeout_ms) return false;
    }
}
#endif // !WITHOUT_TESTS

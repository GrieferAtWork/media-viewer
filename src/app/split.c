#include "definc.h"

#include "split.h"

#include <string.h>
#include <ctype.h>

#include "window.h"
#include "ui_bar.h"
#include "config.h"
#include "util.h"
#include "media_paint.h"

/* --------------------------------------------------------------------------
   The display pipeline: the unit under the cursor (an entry and, when the order
   has one beside it, the file with the same name and a different extension), its
   separator and its panes. Each side is a Media with its own loader thread, so both
   files decode at once. A pane is painted by its own side once that side has
   something to show, otherwise by the backdrop - the media object of the unit this
   one replaced. Layouts and geometry: doc/split.md.
   -------------------------------------------------------------------------- */

/* Device px on either side of the boundary a pointer has to be within for the
   separator to be grabbed. */
#define SEPARATOR_GRAB_LOGICAL 4

/* ------------------------------------------------------------ name matching */

/* The side B of a unit: a name the split-text-pattern matches. */
static bool is_text_name(const Config* cfg, const char* path)
{
    return name_matches_patterns(cfg->split_text_pattern, path_basename(path));
}

/* The name without its extension, compared case-insensitively. */
static bool same_stem(const char* a, const char* b)
{
    const char* da = strrchr(a, '.');
    const char* db = strrchr(b, '.');
    int la = da ? (int)(da - a) : (int)strlen(a);
    int lb = db ? (int)(db - b) : (int)strlen(b);
    if (la != lb) return false;

    for (int i = 0; i < la; ++i)
        if (tolower((unsigned char)a[i]) != tolower((unsigned char)b[i])) return false;
    return true;
}

static bool same_string(const char* a, const char* b)
{
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

/* The partner of entry `index`: the resolved entry `delta` away whose name differs
   only in the extension. The pair is decided by the names, not the directories: the
   view order can mix files from several places. -1 when there is none. */
static int partner_index(const Config* cfg, ViewOrder* order, int index, int delta)
{
    int j = index + delta;
    if (j < 0 || j >= vo_count(order) || !vo_is_resolved(order, j)) return -1;

    const char* here  = vo_path_at(order, index);
    const char* other = vo_path_at(order, j);
    if (!here || !other) return -1;
    if (is_text_name(cfg, here) == is_text_name(cfg, other)) return -1;   /* both side B names, or neither */
    return same_stem(path_basename(here), path_basename(other)) ? j : -1;
}

/* ------------------------------------------------------------ the unit */

/* The two files of the unit around the entry: side B is the one whose name matches
   the split-text pattern, side A the other. An entry with no partner is side A
   alone. */
static void unit_files(const MediaSplit* s, char** a, char** b)
{
    *a = NULL;
    *b = NULL;

    int i = vo_find(s->_order, s->_item);
    if (window_config(s->_owner_window)->split_layout == SPLIT_NONE || i < 0) {
        *a = heap_strdup(s->_item);
        return;
    }

    int j = partner_index(window_config(s->_owner_window), s->_order, i, +1);
    if (j < 0) j = partner_index(window_config(s->_owner_window), s->_order, i, -1);
    if (j < 0) { *a = heap_strdup(s->_item); return; }

    const char* here  = vo_path_at(s->_order, i);
    const char* other = vo_path_at(s->_order, j);

    if (is_text_name(window_config(s->_owner_window), other)) { *a = heap_strdup(here);  *b = heap_strdup(other); }
    else                     { *a = heap_strdup(other); *b = heap_strdup(here);  }
}

static void release(Media* m) { if (m) media_destroy(m); }

/* ------------------------------------------------------------ the cache */

/* Empty a slot: its media object and its path go with it. */
static void slot_clear(CachedItem* slot)
{
    app_assert(slot != NULL);
    release(slot->_media); slot->_media = NULL;
    free(slot->_path);     slot->_path  = NULL;
}

/* The cache holds exactly `count` slots. Growing or shrinking it destroys the
   slots that fall out; a count of 0 leaves no allocation at all. */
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
   video whose decoder and pump live in its loader thread. A decode that has
   claimed a worker but has not got to the point of running yet holds it too. */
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
    return media_create(s->_owner_window, path, false);
}

/* Put `path`'s object into the nearest slot of the prev cache: the media the
   cursor left is the backdrop of the media pane until the new side has pixels. */
static void cache_put_backdrop(MediaSplit* s, Media* media, const char* path)
{
    app_assert(s != NULL);
    if (s->_cache_prev._count == 0) return;

    slot_clear(&s->_cache_prev._slots[0]);
    /* Off screen from here on: the slot's decode keeps running, only its repaint
       and its pump stop. `slot_clear` is what ends it. */
    media_set_displayed(media, false);
    s->_cache_prev._slots[0]._media = media;
    s->_cache_prev._slots[0]._path  = heap_strdup(path);
}

/* The media object the caches hold for `path`, taken out of its slot and put back
   on the screen. NULL when no slot holds it. */
static Media* cache_take(MediaSplit* s, const char* path)
{
    app_assert(s != NULL);
    if (!path) return NULL;

    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        for (int i = 0; i < cache->_count; ++i) {
            CachedItem* slot = &cache->_slots[i];
            if (!slot->_media || !same_string(slot->_path, path)) continue;

            Media* m = slot->_media;
            slot->_media = NULL;
            free(slot->_path);
            slot->_path = NULL;
            media_set_displayed(m, true);
            return m;
        }
    }
    return NULL;
}

/* Is `path` still an entry anyone can navigate to? */
static bool entry_alive(ViewOrder* order, const char* path)
{
    if (!path) return false;
    int at = vo_find(order, path);
    return at >= 0 && vo_is_resolved(order, at);
}

/* A file the pipeline already owns as a side or a backdrop: putting it in a slot
   too would decode it twice. */
static bool held_by_pipeline(const MediaSplit* s, const char* path)
{
    if (!path) return false;
    Media* sides[4] = { s->_a, s->_b, s->_prev_a, s->_prev_b };
    for (int i = 0; i < 4; ++i)
        if (sides[i] && same_string(media_current_path(sides[i]), path)) return true;
    return false;
}

/* The slot `i` of a cache should hold. Slot 0 of the prev cache keeps the media
   the cursor left - it is what the media pane shows while the new side decodes -
   as long as that file is still in the order. */
static const char* slot_entry(MediaSplit* s, int dir, int i)
{
    if (dir < 0 && i == 0) {
        CachedItem* slot = &s->_cache_prev._slots[0];
        if (slot->_media && entry_alive(s->_order, slot->_path)) return slot->_path;
    }
    return vo_entry_at(s->_order, dir, i);
}

/* Bring both caches to the cursor: slots whose entry left the window are emptied,
   empty slots nearest the cursor are started while the thread cap allows it. The
   return value is how many decodes this pass started. The UI thread is the only
   caller. */
static int cache_sync(MediaSplit* s)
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
    if (s->_cache_prev._count == 0 && s->_cache_next._count == 0) return 0;

    int running = cache_running(s);
    int started = 0;

    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        for (int i = 0; i < cache->_count; ++i) {
            CachedItem* slot = &cache->_slots[i];
            const char* want = slot_entry(s, dir, i);
            if (held_by_pipeline(s, want)) want = NULL;   /* a side or backdrop already owns it */

            if (slot->_path && want && same_string(slot->_path, want)) {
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

    return started;
}

/* The media painting the media pane while side A has nothing of its own: the
   prev cache's nearest slot when it has one, the backdrop otherwise. A text
   item is never the media pane's backdrop: it belongs to the description pane. */
static Media* backdrop_a(const MediaSplit* s)
{
    Media* slot = (s->_cache_prev._count > 0) ? s->_cache_prev._slots[0]._media : NULL;
    if (slot && media_kind(slot) != KIND_TEXT) return slot;
    return s->_prev_a;
}

/* Forget every cached decode. */
static void cache_clear(MediaSplit* s)
{
    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(s, dir);
        for (int i = 0; i < cache->_count; ++i) slot_clear(&cache->_slots[i]);
        free(cache->_slots);
        cache->_slots = NULL;
        cache->_count = 0;
    }
}

void split_preload_sync(MediaSplit* split) { cache_sync(split); }

/* The cached object for a file that changed or went away: its slot is emptied,
   the next sync starts it again from the file on disk. */
bool split_cache_drop(MediaSplit* split, const char* path)
{
    app_assert(split != NULL);
    if (!path) return false;

    for (int dir = -1; dir <= 1; dir += 2) {
        PreloadCache* cache = cache_of_mut(split, dir);
        for (int i = 0; i < cache->_count; ++i) {
            if (!same_string(cache->_slots[i]._path, path)) continue;
            slot_clear(&cache->_slots[i]);
            return true;
        }
    }
    return false;
}

/* Take the stages a cached decode published without letting them reach the
   window: nothing queued is lost, and nothing counts as a change. */
static void cache_poll(MediaSplit* s)
{
    for (int dir = -1; dir <= 1; dir += 2) {
        const PreloadCache* cache = cache_of(s, dir);
        for (int i = 0; i < cache->_count; ++i)
            if (cache->_slots[i]._media) media_poll(cache->_slots[i]._media);
    }
}

/* A side whose file is the one it already had keeps its media object - unless the
   unit is read from the start again. A changed side gets a new object; the old one
   keeps painting its pane while it has something to show, otherwise it and the
   backdrop behind that pane are gone. A side rebuilt from the same file keeps the
   zoom and pan of the object it replaces. */
static void set_pair(MediaSplit* s, const char* a, const char* b, bool restart)
{
    const char* paths[2]     = { a, b };
    const char* was_paths[2] = { s->_a_path, s->_b_path };

    /* Both sides of the new unit are taken out of the cache before anything else
       is moved: a slot holding a file the new unit needs is emptied here, so the
       object the cursor leaves behind cannot land in it instead. */
    Media* adopted[2] = { NULL, NULL };
    for (int i = 0; i < 2; ++i) {
        if (!restart && same_string(paths[i], was_paths[i])) continue;
        adopted[i] = paths[i] ? cache_take(s, paths[i]) : NULL;
        /* An adopted object is already decoded: everything it published is
           applied here, so the navigation's own repaint shows it whole. */
        if (adopted[i]) while (media_poll(adopted[i])) { }
    }

    for (int i = 0; i < 2; ++i) {
        if (!restart && same_string(paths[i], was_paths[i])) continue;
        if (!paths[i] && !was_paths[i]) continue;

        Media* old = i ? s->_b : s->_a;
        if (old) {
            /* A decode that is already at its end is applied here, so what the
               pane holds is what it really shows. */
            media_poll(old);

            /* The side being replaced leaves the screen: its position is
               remembered before the object that takes its place opens. */
            media_remember_position(old);
        }

        /* Built while the object it replaces is still alive: a side rebuilt from
           the same file takes that object's zoom, pan and zoom rule. */
        Media* made = adopted[i];
        if (!made && paths[i]) made = media_create(s->_owner_window, paths[i], true);
        if (made && old && restart) media_inherit_view(made, old);

        if (old) {
            if (paths[i] && media_item_present(old)) {
                /* The side the cursor leaves behind keeps painting its pane. */
                if (i == 0 && s->_cache_prev._count > 0) {
                    cache_put_backdrop(s, old, s->_a_path);
                } else {
                    release(i ? s->_prev_b : s->_prev_a);
                    if (i) s->_prev_b = old; else s->_prev_a = old;
                    /* It could not go into a slot: its decode ends with its pane. */
                    loader_abandon(media_loader(old));
                }
            } else {
                /* A pane the new unit does not have, and everything behind it, go
                   with the unit they came from. */
                media_destroy(old);
                release(i ? s->_prev_b : s->_prev_a);
                if (i) s->_prev_b = NULL; else s->_prev_a = NULL;
            }
        }

        if (i) s->_b = made; else s->_a = made;
    }
}

/* Re-read the order around the item. `restart` rebuilds the sides of a unit whose
   files did not change. true when the unit changed. */
static bool sync_unit(MediaSplit* s, bool restart)
{
    if (!s->_item) return false;

    char* a = NULL;
    char* b = NULL;
    unit_files(s, &a, &b);

    if (!restart && same_string(a, s->_a_path) && same_string(b, s->_b_path)) {
        free(a);
        free(b);
        cache_sync(s);
        return false;
    }

    set_pair(s, a, b, restart);
    free(s->_a_path); s->_a_path = a;
    free(s->_b_path); s->_b_path = b;
    cache_sync(s);
    return true;
}

void split_init(MediaSplit* split, Window* owner_window)
{
    app_assert(split != NULL);
    app_assert(owner_window != NULL);

    memset(split, 0, sizeof(*split));
    split->_owner_window = owner_window;
    split->_order        = window_view_order(owner_window);
}

/* Put the view-order entry `item` on the pipeline. An entry that is already part of
   the unit on screen changes nothing. */
bool split_show(MediaSplit* split, const char* item)
{
    app_assert(split != NULL);
    app_assert(item != NULL);
    app_assert(item[0] != '\0');
    if (split_item_in_unit(split, item)) return false;

    /* The entry the pipeline already holds: its files are read from the start,
       the sides on screen behind them as backdrops. */
    bool restart = same_string(item, split->_item);

    free(split->_item);
    split->_item = heap_strdup(item);
    return sync_unit(split, restart);
}

/* The unit already on the pipeline, read from the start: the same files, each
   side rebuilt from its first byte. */
void split_reload(MediaSplit* split)
{
    app_assert(split != NULL);
    sync_unit(split, true);
}

void split_fini(MediaSplit* split)
{
    app_assert(split != NULL);
    split_clear(split);
    DBG_memset(split, sizeof(MediaSplit));
}

void split_clear(MediaSplit* split)
{
    app_assert(split != NULL);

    free(split->_item);    split->_item    = NULL;
    free(split->_a_path);  split->_a_path  = NULL;
    free(split->_b_path);  split->_b_path  = NULL;
    release(split->_a);      split->_a      = NULL;
    release(split->_b);      split->_b      = NULL;
    release(split->_prev_a); split->_prev_a = NULL;
    release(split->_prev_b); split->_prev_b = NULL;
    cache_clear(split);
}

Media* split_side_a(const MediaSplit* split) { app_assert(split != NULL); return split->_a; }
Media* split_side_b(const MediaSplit* split) { app_assert(split != NULL); return split->_b; }

/* The side that paints a pane: the unit's own side once it has something to
   display, otherwise the backdrop of the unit it replaced. NULL when neither has
   anything. */
static Media* painted_side(Media* own, Media* backdrop)
{
    if (own && media_item_present(own))      return own;
    return (backdrop && media_item_present(backdrop)) ? backdrop : NULL;
}

/* The media a pane belongs to: the one on screen, or the side of the unit that is
   still decoding while the pane is empty. */
static Media* pane_item(Media* own, Media* backdrop)
{
    Media* shown = painted_side(own, backdrop);
    return shown ? shown : own;
}

Media* split_shown_a(const MediaSplit* split)
{
    app_assert(split != NULL);
    return pane_item(split->_a, backdrop_a(split));
}

Media* split_shown_b(const MediaSplit* split)
{
    app_assert(split != NULL);
    return pane_item(split->_b, split->_prev_b);
}

/* The media object whose Scintilla pane is on screen: side B's when the unit is
   shown side by side, side A's when the entry is a text file on its own. */
Media* split_shown_pane(const MediaSplit* split)
{
    app_assert(split != NULL);
    if (split_active(split)) return pane_item(split->_b, split->_prev_b);
    return pane_item(split->_a, backdrop_a(split));
}

void split_reset_buffers(MediaSplit* split)
{
    app_assert(split != NULL);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i)
        if (sides[i]) { media_scene_reset(sides[i]); media_background_reset(sides[i]); }
}

/* Re-read the unit and apply the stages the loaders published: the sides of the
   unit, the backdrops still painting a pane, and the cached decodes - whose
   stages are taken silently, they paint nothing. */
bool split_poll(MediaSplit* split)
{
    app_assert(split != NULL);

    bool harvested = sync_unit(split, false);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i)
        if (sides[i] && media_poll(sides[i])) harvested = true;

    cache_poll(split);

    return harvested;
}

/* The frame each playing side produced since the last pass lands on the screen. */
bool split_harvest_frames(MediaSplit* split)
{
    app_assert(split != NULL);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    bool changed = false;
    for (int i = 0; i < 4; ++i)
        if (sides[i] && media_harvest_frame(sides[i])) changed = true;

    return changed;
}

/* The unit exists as soon as both of its sides have a media object. */
static bool unit_exists(const MediaSplit* s)
{
    app_assert(s != NULL);
    return s->_a && s->_b;
}

bool split_active(const MediaSplit* s)
{
    app_assert(s != NULL);
    return unit_exists(s) && media_error_text(s->_b)[0] == 0;
}

const char* split_side_a_path(const MediaSplit* s) { return s->_a_path; }
const char* split_side_b_path(const MediaSplit* s) { return s->_b_path; }
const char* split_item_path(const MediaSplit* s)   { return s->_item; }

bool split_item_in_unit(const MediaSplit* s, const char* path)
{
    app_assert(s != NULL);
    app_assert(path != NULL);
    if (!unit_exists(s)) return false;
    return same_string(path, s->_a_path) || same_string(path, s->_b_path);
}

/* ------------------------------------------------------------- the panes */

/* The client area and the media area above the control-bar band. */
static void client_and_area(const MediaSplit* s, int* w, int* h, int* area_h)
{
    app_assert(s != NULL);
    *w = 0; *h = 0; *area_h = 0;

    HWND hwnd = window_handle(s->_owner_window);
    RECT client;
    if (!hwnd || !GetClientRect(hwnd, &client)) return;

    *w = client.right;
    *h = client.bottom;

    int band_top = ui_bar_composite_band(window_bar(s->_owner_window), *w, *h);
    *area_h = (band_top >= 0) ? band_top : *h;
}

static bool layout_is_horizontal(const Config* cfg)
{
    return cfg->split_layout == SPLIT_LEFT_RIGHT ||
           cfg->split_layout == SPLIT_RIGHT_LEFT;
}

static bool layout_is_vertical(const Config* cfg)
{
    return cfg->split_layout == SPLIT_TOP_BOTTOM ||
           cfg->split_layout == SPLIT_BOTTOM_TOP;
}

/* The ratio range the separator may take: `limit` mirrored around 0.5, tightened
   so the boundary sits at least one device pixel inside the media area. The grab
   zone reaches a screen pixel at either end of the range, so a separator is never
   out of reach. */
static void ratio_bounds(int span, double limit, double* lo, double* hi)
{
    app_assert(lo != NULL);
    app_assert(hi != NULL);

    if (limit < 0.0) limit = 0.0;
    if (limit > 0.5) limit = 0.5;

    *lo = limit;
    *hi = 1.0 - limit;

    if (span > 1) {
        double edge = 1.0 / (double)span;
        if (*lo < edge) *lo = edge;
        if (*hi > 1.0 - edge) *hi = 1.0 - edge;
    } else {
        *lo = 0.5;
        *hi = 0.5;
    }
    if (*hi < *lo) *hi = *lo;
}

static double clamp_ratio(const Config* cfg, double ratio, int span)
{
    double lo, hi;
    ratio_bounds(span, cfg->split_separator_limit, &lo, &hi);
    if (ratio < lo) ratio = lo;
    if (ratio > hi) ratio = hi;
    return ratio;
}

/* The pixel the separator sits on, measured along the axis the layout splits. */
static int separator_boundary(const Config* cfg, int client_w, int media_bottom)
{
    int span = layout_is_vertical(cfg) ? media_bottom : client_w;
    return (int)(clamp_ratio(cfg, cfg->split_separator, span) * (double)span + 0.5);
}

bool split_rects(const MediaSplit* s, int client_w, int media_bottom,
                 PaneRect* media, PaneRect* text)
{
    media->x = 0; media->y = 0; media->w = client_w; media->h = media_bottom;
    text->x = 0;  text->y = 0;  text->w  = 0;        text->h  = 0;

    if (!split_active(s) || client_w <= 0 || media_bottom <= 0) return false;

    int b = separator_boundary(window_config(s->_owner_window), client_w, media_bottom);

    switch (window_config(s->_owner_window)->split_layout) {
        case SPLIT_LEFT_RIGHT:
            media->w = b;  text->x = b; text->w = client_w - b; text->h = media_bottom;
            break;
        case SPLIT_RIGHT_LEFT:
            text->x = 0;   text->w = b; text->h = media_bottom;
            media->x = b;  media->w = client_w - b;
            break;
        case SPLIT_TOP_BOTTOM:
            media->h = b;  text->y = b; text->h = media_bottom - b; text->w = client_w;
            break;
        case SPLIT_BOTTOM_TOP:
            text->y = 0;   text->h = b; text->w = client_w;
            media->y = b;  media->h = media_bottom - b;
            break;
        default:
            return false;
    }
    return true;
}

/* ------------------------------------------------------------ the separator */

bool split_separator_grab(const MediaSplit* s, int x, int y)
{
    int w, h, area_h;
    client_and_area(s, &w, &h, &area_h);
    if (!split_active(s) || w <= 0 || h <= 0 || area_h <= 0) return false;

    int b = separator_boundary(window_config(s->_owner_window), w, area_h);
    int grab = dpi_scale(SEPARATOR_GRAB_LOGICAL, window_dpi(s->_owner_window));

    if (layout_is_horizontal(window_config(s->_owner_window)))
        return y >= 0 && y < area_h && x >= b - grab && x <= b + grab;

    return x >= 0 && x < w && y >= b - grab && y <= b + grab;
}

/* The pointer shape over the separator: the resize cursor of the axis the layout
   splits along. */
HCURSOR split_separator_cursor(const MediaSplit* s)
{
    switch (window_config(s->_owner_window)->split_layout) {
        case SPLIT_TOP_BOTTOM:
        case SPLIT_BOTTOM_TOP: {
            HCURSOR c = LoadCursor(NULL, IDC_SIZENS);
            gle_warnif(!c);
            return c;
        }
        default: {
            HCURSOR c = LoadCursor(NULL, IDC_SIZEWE);
            gle_warnif(!c);
            return c;
        }
    }
}

void split_separator_drag(MediaSplit* s, int x, int y)
{
    int w, h, area_h;
    client_and_area(s, &w, &h, &area_h);
    if (!split_active(s) || w <= 0 || h <= 0 || area_h <= 0) return;

    int span = layout_is_horizontal(window_config(s->_owner_window)) ? w : area_h;

    int at = layout_is_horizontal(window_config(s->_owner_window)) ? x : y;
    if (at < 0) at = 0;
    if (at > span) at = span;

    char* b = heap_format("%g", clamp_ratio(window_config(s->_owner_window), (double)at / (double)span, span));
    if (b) {
        config_set(window_config(s->_owner_window), "split-separator", b);
        free(b);
    }
}

/* Place the separator where the media pane's shape equals the media's own aspect
   ratio, so the bars around the media are as small as the range allows. The ratio
   is clamped to the configured limits before it is stored. */
void split_separator_auto(MediaSplit* s)
{
    app_assert(s != NULL);

    int w, h, area_h;
    client_and_area(s, &w, &h, &area_h);
    if (!split_active(s) || w <= 0 || h <= 0 || area_h <= 0) return;

    Media* media = split_shown_a(s);
    if (!media) return;

    int mw, mh;
    media_natural_size(media, &mw, &mh);
    if (mw <= 0 || mh <= 0) return;

    int span = layout_is_horizontal(window_config(s->_owner_window)) ? w : area_h;

    /* The pane whose area matches the media: `span * ratio` is its distance from
       the edge the span is measured from; the layouts with the media on the far
       side take the complement. */
    double pane = layout_is_horizontal(window_config(s->_owner_window)) ? (double)area_h * mw / (double)mh
                                         : (double)w * mh / (double)mw;
    double ratio = pane / (double)span;
    if (window_config(s->_owner_window)->split_layout == SPLIT_RIGHT_LEFT ||
        window_config(s->_owner_window)->split_layout == SPLIT_BOTTOM_TOP) ratio = 1.0 - ratio;

    double limit = window_config(s->_owner_window)->split_separator_limit;
    if (window_config(s->_owner_window)->split_separator_auto_limit > limit)
        limit = window_config(s->_owner_window)->split_separator_auto_limit;

    double lo, hi;
    ratio_bounds(span, limit, &lo, &hi);
    if (ratio < lo) ratio = lo;
    if (ratio > hi) ratio = hi;

    char* text = heap_format("%g", ratio);
    if (text) {
        config_set(window_config(s->_owner_window), "split-separator", text);
        free(text);
    }
}

void split_media_pointer(const MediaSplit* s, int x, int y, int* local_x, int* local_y)
{
    int w = 0, h = 0, area_h = 0;
    client_and_area(s, &w, &h, &area_h);

    PaneRect pane, text;
    split_rects(s, w, area_h, &pane, &text);

    int lx = x - pane.x, ly = y - pane.y;
    if (lx < 0) lx = 0;
    if (lx >= pane.w) lx = pane.w - 1;
    if (ly < 0) ly = 0;
    if (ly >= pane.h) ly = pane.h - 1;
    if (lx < 0) lx = 0;
    if (ly < 0) ly = 0;

    if (local_x) *local_x = lx;
    if (local_y) *local_y = ly;
}

/* ------------------------------------------------------------ composite */

/* A side with something to display takes its pane, and the backdrop behind that
   pane is released. A pane the unit does not have is not waiting for anything. */
static void adopt_panes(MediaSplit* s)
{
    if (!s->_a || media_item_present(s->_a)) { release(s->_prev_a); s->_prev_a = NULL; }
    if (!s->_b || media_item_present(s->_b)) { release(s->_prev_b); s->_prev_b = NULL; }
}

/* The media area with nothing in it: the control-bar band and the display
   background, viewport centred. */
static void blank_area(const Config* cfg, unsigned char* dst, int world_w, int world_h, int client_w,
                       int client_h, int media_bottom, int* view_x, int* view_y)
{
    int vx = (world_w - client_w) / 2;
    int vy = (world_h - client_h) / 2;
    *view_x = vx;
    *view_y = vy;

    unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;
    paint_band(vb, world_w, client_w, media_bottom, client_h, cfg);
    paint_area_background(vb, world_w, client_w, media_bottom, 0, 0, 0, 0, cfg);
}

bool split_composite(MediaSplit* s, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h, int media_bottom)
{
    app_assert(s != NULL);

    adopt_panes(s);

    PaneRect media, text;
    if (!split_rects(s, client_w, media_bottom, &media, &text)) {
        /* Not side by side: side A fills the whole area and no pane is placed. */
        media.x = 0; media.y = 0; media.w = client_w; media.h = media_bottom;
        text.x = 0;  text.y = 0;  text.w = 0;         text.h = 0;
    }

    Media* a = painted_side(s->_a, backdrop_a(s));
    Media* b = painted_side(s->_b, s->_prev_b);

    if (b) media_place_pane(b, &text);

    bool painted = a && media_composite(a, dc, dst, world_w, world_h, view_x, view_y,
                                       client_w, client_h, media_bottom, &media);

    if (!painted) {
        /* Nothing fills the media area. While one of the unit's files is still
           decoding it is painted with the loading text; otherwise render.c puts
           the status text here. */
        bool overlay = (s->_a && media_overlay_wanted(s->_a)) ||
                       (s->_b && media_overlay_wanted(s->_b));
        if (!overlay) return false;
        blank_area(window_config(s->_owner_window), dst, world_w, world_h, client_w, client_h, media_bottom, view_x, view_y);
    }

    /* A pane held by the unit this one replaced carries the loading text of the
       side that has to fill it. */
    if (s->_a && a != s->_a) media_draw_loading(s->_a, dc, &media, *view_x, *view_y);
    if (s->_b && b != s->_b) media_draw_loading(s->_b, dc, &text, *view_x, *view_y);

    return true;
}

#ifndef WITHOUT_TESTS
bool test_split_wait_idle(const MediaSplit* split, int timeout_ms)
{
    app_assert(split != NULL);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i) {
        LoaderThread* loader = sides[i] ? media_loader(sides[i]) : NULL;
        if (loader && !loader_wait_idle(loader, timeout_ms)) return false;
    }
    return true;
}

/* The self-test suite's harvest: every decode the pipeline holds is waited for and
   its stages applied before the call returns. */
void test_split_wait_loaded(MediaSplit* split)
{
    app_assert(split != NULL);
    sync_unit(split, false);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i) {
        Media* m = sides[i];
        if (!m) continue;
        test_media_wait_loaded(m, 4000);
        LoaderThread* loader = media_loader(m);
        while (test_loader_pending_stages(loader) > 0) media_poll(m);
    }
}

const char* test_split_side_b_error(const MediaSplit* split)
{
    app_assert(split != NULL);
    return split->_b ? media_error_text(split->_b) : "";
}

bool test_split_has_no_backdrop(const MediaSplit* split)
{
    app_assert(split != NULL);
    return !split->_prev_a && !split->_prev_b;
}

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
       comes to rest, which is what the UI thread's nudge does. */
    for (;;) {
        bool at_rest = true;
        for (int dir = -1; dir <= 1 && at_rest; dir += 2) {
            const PreloadCache* cache = cache_of(split, dir);
            for (int i = 0; i < cache->_count; ++i) {
                Media* m = cache->_slots[i]._media;
                if (m && !loader_wait_idle(media_loader(m), 100)) { at_rest = false; break; }
            }
        }

        if (at_rest && cache_sync((MediaSplit*)split) == 0) return true;
        if ((long long)GetTickCount64() - start >= timeout_ms) return false;
    }
}
#endif // !WITHOUT_TESTS

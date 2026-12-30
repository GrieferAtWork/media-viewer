#include "definc.h"
#include "application_windows.h"

#include "split.h"

#include <string.h>

#include "window.h"
#include "ui_bar.h"
#include "config.h"
#include "util.h"
#include "media_paint.h"
#include "split_cache.h"

/* --------------------------------------------------------------------------
 * The display pipeline: the unit under the cursor (an entry and, when the order
 * has one beside it, the file with the same name and a different extension), its
 * separator and its panes. Each side is a Media with its own loader thread, so both
 * files decode at once. A pane is painted by its own side once that side has
 * something to show, otherwise by the backdrop - the media object of the unit this
 * one replaced. Layouts and geometry: doc/split.md.
 * -------------------------------------------------------------------------- */

/* Device px on either side of the boundary a pointer has to be within for the
 * separator to be grabbed. */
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
    return la == lb && _strnicmp(a, b, (size_t)la) == 0;
}

static bool same_string(const char* a, const char* b)
{
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

/* The partner of entry `index`: the resolved entry `delta` away whose name differs
 * only in the extension. The pair is decided by the names, not the directories: the
 * view order can mix files from several places. -1 when there is none. */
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
 * the split-text pattern, side A the other. An entry with no partner is side A
 * alone. */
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


/* A side whose file is the one it already had keeps its media object - unless the
 * unit is read from the start again. A changed side gets a new object; the old one
 * keeps painting its pane while it has something to show, otherwise it is gone
 * and the backdrop behind that pane stays until the new side has something of its
 * own. A side rebuilt from the same file keeps the zoom and pan of the object it
 * replaces. */
static void set_pair(MediaSplit* s, char* a, char* b, bool restart)
{
    const char* paths[2] = { a, b };
    char* was_paths[2]   = { s->_a_path, s->_b_path };
    Media* retired = NULL;

    /* The pipeline owns the unit's files from here on: the preload sync at the end
     * must see them as files the unit holds, and a side's media object only knows
     * its path once its loader has published a stage. The strings of the unit this
     * one replaces are released once its sides have been settled. */
    s->_a_path = a;
    s->_b_path = b;

    for (int i = 0; i < 2; ++i) {
        if (!restart && same_string(paths[i], was_paths[i])) continue;
        if (!paths[i] && !was_paths[i]) continue;

        /* A file the new unit needs leaves its slot here, before the sync at the
         * end, so the object the cursor leaves behind cannot take that slot
         * instead. An adopted object is already decoded: everything it published
         * is applied here, so the navigation's own repaint shows it whole. */
        Media* made = paths[i] ? split_cache_take(s, paths[i]) : NULL;
        if (made) while (media_poll(made)) { }

        Media* old = i ? s->_b : s->_a;
        if (old) {
            /* A decode that is already at its end is applied here, so what the
             * pane holds is what it really shows. */
            media_poll(old);

            /* The side being replaced leaves the screen: its position and its
             * layer visibility are remembered before the object that takes its
             * place opens. */
            media_remember_position(old);
            media_remember_layers(old);
        }

        /* Built while the object it replaces is still alive: a side rebuilt from
         * the same file takes that object's zoom, pan, zoom rule and layer
         * visibility. An object taken from the cache has already decoded, so only
         * its view is taken over. */
        if (!made && paths[i])
            made = media_create(s->_owner_window, paths[i], true, restart ? old : NULL);
        if (made && old && restart) media_inherit_view(made, old);

        if (old) {
            if (paths[i] && media_item_present(old)) {
                /* The side the cursor leaves behind keeps painting its pane: the
                 * sync that follows puts the media side into the slot its entry is
                 * in, where its decode carries on. */
                if (i == 0) retired = old;
                else {
                    release(s->_prev_b);
                    s->_prev_b = old;
                    /* It could not go into a slot: its decode ends with its pane. */
                    loader_abandon(media_loader(old));
                }
            } else {
                /* A pane the new unit does not have goes with the unit it came
                 * from. The backdrop behind a pane the new side cannot paint yet
                 * stays: it is what that pane shows until the new side has
                 * something of its own. */
                media_destroy(old);
                if (made && media_item_present(made)) {
                    release(i ? s->_prev_b : s->_prev_a);
                    if (i) s->_prev_b = NULL; else s->_prev_a = NULL;
                }
            }
        }

        if (i) s->_b = made; else s->_a = made;
    }

    for (int i = 0; i < 2; ++i) free(was_paths[i]);

    split_cache_sync(s, retired);
}

/* Re-read the order around the item. `restart` rebuilds the sides of a unit whose
 * files did not change. true when the unit changed. */
static bool sync_unit(MediaSplit* s, bool restart)
{
    if (!s->_item) return false;

    char* a = NULL;
    char* b = NULL;
    unit_files(s, &a, &b);

    if (!restart && same_string(a, s->_a_path) && same_string(b, s->_b_path)) {
        free(a);
        free(b);
        split_cache_sync(s, NULL);
        return false;
    }

    set_pair(s, a, b, restart);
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
 * the unit on screen changes nothing. */
bool split_show(MediaSplit* split, const char* item)
{
    app_assert(split != NULL);
    app_assert(item != NULL);
    app_assert(item[0] != '\0');
    if (split_item_in_unit(split, item)) return false;

    /* The entry the pipeline already holds: its files are read from the start,
     * the sides on screen behind them as backdrops. */
    bool restart = same_string(item, split->_item);

    free(split->_item);
    split->_item = heap_strdup(item);
    return sync_unit(split, restart);
}

/* The unit already on the pipeline, read from the start: the same files, each
 * side rebuilt from its first byte. */
void split_reload(MediaSplit* split)
{
    app_assert(split != NULL);
    sync_unit(split, true);
}

/* The layered sides of the unit on screen composed again with the visibility their
 * items carry. Their contexts stay open: no file is read. */
void split_recompose(MediaSplit* split)
{
    app_assert(split != NULL);
    Media* sides[2] = { split->_a, split->_b };

    for (int i = 0; i < 2; ++i) {
        if (!sides[i]) continue;
        int count = 0;
        const LayerState* want = media_layer_request(sides[i], &count);
        if (count > 0) media_recompose(sides[i], want, count);
    }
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
    free(split->_left_path); split->_left_path = NULL;
    release(split->_a);      split->_a      = NULL;
    release(split->_b);      split->_b      = NULL;
    release(split->_prev_a); split->_prev_a = NULL;
    release(split->_prev_b); split->_prev_b = NULL;
    split_cache_clear(split);
}

Media* split_side_a(const MediaSplit* split) { app_assert(split != NULL); return split->_a; }
Media* split_side_b(const MediaSplit* split) { app_assert(split != NULL); return split->_b; }

/* The side that paints a pane: the unit's own side once it has something to
 * display, otherwise the backdrop of the unit it replaced. NULL when neither has
 * anything. */
static Media* painted_side(Media* own, Media* backdrop)
{
    if (own && media_item_present(own))      return own;
    return (backdrop && media_item_present(backdrop)) ? backdrop : NULL;
}

/* The media a pane belongs to: the one on screen, or the side of the unit that is
 * still decoding while the pane is empty. */
static Media* pane_item(Media* own, Media* backdrop)
{
    Media* shown = painted_side(own, backdrop);
    return shown ? shown : own;
}

Media* split_shown_a(const MediaSplit* split)
{
    app_assert(split != NULL);
    return pane_item(split->_a, split_cache_backdrop(split));
}

Media* split_shown_b(const MediaSplit* split)
{
    app_assert(split != NULL);
    return pane_item(split->_b, split->_prev_b);
}

/* The media object whose Scintilla pane is on screen: side B's when the unit is
 * shown side by side, side A's when the entry is a text file on its own. */
Media* split_shown_pane(const MediaSplit* split)
{
    app_assert(split != NULL);
    if (split_active(split)) return pane_item(split->_b, split->_prev_b);
    return pane_item(split->_a, split_cache_backdrop(split));
}

void split_reset_buffers(MediaSplit* split)
{
    app_assert(split != NULL);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i)
        if (sides[i]) { media_scene_reset(sides[i]); media_background_reset(sides[i]); }
}

/* Re-read the unit and apply the stages the loaders published: the sides of the
 * unit, the backdrops still painting a pane, and the cached decodes - whose
 * stages are taken silently, they paint nothing. */
bool split_poll(MediaSplit* split)
{
    app_assert(split != NULL);

    bool harvested = sync_unit(split, false);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i)
        if (sides[i] && media_poll(sides[i])) harvested = true;

    split_cache_poll(split);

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

/* The client area, the control-bar band, and the display area beside it. */
static void client_and_areas(const MediaSplit* s, BarAreas* areas)
{
    app_assert(s != NULL);
    app_assert(areas != NULL);
    areas->client_w = 0; areas->client_h = 0;
    areas->band = (RECT){0, 0, 0, 0};
    areas->display = (RECT){0, 0, 0, 0};

    HWND hwnd = window_handle(s->_owner_window);
    RECT client;
    if (!hwnd || !app_GetClientRect(window_app(s->_owner_window), hwnd, &client)) return;

    ui_bar_composite_band(window_bar(s->_owner_window), client.right, client.bottom, areas);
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
 * so the boundary sits at least one device pixel inside the display area. The grab
 * zone reaches a screen pixel at either end of the range, so a separator is never
 * out of reach. */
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

/* A ratio inside the bounds `limit` allows for an area `span` wide along the axis. */
static double clamp_ratio(const Config* cfg, double ratio, int span, double limit)
{
    app_assert(cfg != NULL);

    double lo, hi;
    ratio_bounds(span, limit, &lo, &hi);
    if (ratio < lo) ratio = lo;
    if (ratio > hi) ratio = hi;
    return ratio;
}

/* The pixel the separator sits on, measured along the axis the layout splits. */
static int separator_boundary(const Config* cfg, int area_w, int area_h)
{
    int span = layout_is_vertical(cfg) ? area_h : area_w;
    return (int)(clamp_ratio(cfg, cfg->split_separator, span, cfg->split_separator_limit)
                 * (double)span + 0.5);
}

bool split_rects(const MediaSplit* s, const BarAreas* areas,
                 PaneRect* media, PaneRect* text)
{
    app_assert(areas != NULL);
    int area_w = areas->display.right - areas->display.left;
    int area_h = areas->display.bottom - areas->display.top;

    media->x = areas->display.left; media->y = areas->display.top;
    media->w = area_w;            media->h = area_h;
    text->x = 0;  text->y = 0;  text->w  = 0;        text->h  = 0;

    if (!split_active(s) || area_w <= 0 || area_h <= 0) return false;

    const Config* cfg = window_config(s->_owner_window);
    int b = separator_boundary(cfg, area_w, area_h);

    /* Both panes start as the whole display area; the layout cuts the separator
     * out of it. */
    text->x = media->x; text->y = media->y; text->w = area_w; text->h = area_h;

    switch (cfg->split_layout) {
        case SPLIT_LEFT_RIGHT:
            media->w = b;  text->x = media->x + b; text->w = area_w - b;
            break;
        case SPLIT_RIGHT_LEFT:
            text->w = b;   media->x = media->x + b; media->w = area_w - b;
            break;
        case SPLIT_TOP_BOTTOM:
            media->h = b;  text->y = media->y + b; text->h = area_h - b;
            break;
        case SPLIT_BOTTOM_TOP:
            text->h = b;   media->y = media->y + b; media->h = area_h - b;
            break;
        default:
            return false;
    }
    return true;
}

/* ------------------------------------------------------------ the separator */

bool split_separator_grab(const MediaSplit* s, int x, int y)
{
    BarAreas areas;
    client_and_areas(s, &areas);
    int area_w = areas.display.right - areas.display.left;
    int area_h = areas.display.bottom - areas.display.top;
    if (!split_active(s) || area_w <= 0 || area_h <= 0) return false;

    const Config* cfg = window_config(s->_owner_window);
    int b = separator_boundary(cfg, area_w, area_h);
    int grab = dpi_scale(SEPARATOR_GRAB_LOGICAL, window_dpi(s->_owner_window));

    if (layout_is_horizontal(cfg))
        return y >= areas.display.top && y < areas.display.bottom &&
               x >= areas.display.left + b - grab && x <= areas.display.left + b + grab;

    return x >= areas.display.left && x < areas.display.right &&
           y >= areas.display.top + b - grab && y <= areas.display.top + b + grab;
}

/* The pointer shape over the separator: the resize cursor of the axis the layout
 * splits along. */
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
    BarAreas areas;
    client_and_areas(s, &areas);
    int area_w = areas.display.right - areas.display.left;
    int area_h = areas.display.bottom - areas.display.top;
    if (!split_active(s) || area_w <= 0 || area_h <= 0) return;

    Config* cfg = window_config(s->_owner_window);
    bool horizontal = layout_is_horizontal(cfg);
    int span = horizontal ? area_w : area_h;
    int at = (horizontal ? x : y) - (horizontal ? areas.display.left : areas.display.top);
    if (at < 0) at = 0;
    if (at > span) at = span;

    char* b = heap_format("%g", clamp_ratio(cfg, (double)at / (double)span, span,
                                           cfg->split_separator_limit));
    if (b) {
        config_set(cfg, "split-separator", b);
        free(b);
    }
}

/* Place the separator where the media pane's shape equals the media's own aspect
 * ratio, so the bars around the media are as small as the range allows. The ratio
 * is clamped to the configured limits before it is stored. */
void split_separator_auto(MediaSplit* s)
{
    app_assert(s != NULL);

    BarAreas areas;
    client_and_areas(s, &areas);
    int area_w = areas.display.right - areas.display.left;
    int area_h = areas.display.bottom - areas.display.top;
    if (!split_active(s) || area_w <= 0 || area_h <= 0) return;

    Media* media = split_shown_a(s);
    if (!media) return;

    int mw, mh;
    media_natural_size(media, &mw, &mh);
    if (mw <= 0 || mh <= 0) return;

    Config* cfg = window_config(s->_owner_window);
    int span = layout_is_horizontal(cfg) ? area_w : area_h;

    /* The ratio of the pane whose shape matches the media, measured along the
     * split axis from the edge `split_rects` counts from; the layouts with the
     * media on the far side take the complement. */
    double ratio = layout_is_horizontal(cfg) ? (double)area_h * mw / ((double)mh * area_w)
                                            : (double)area_w * mh / ((double)mw * area_h);
    if (cfg->split_layout == SPLIT_RIGHT_LEFT || cfg->split_layout == SPLIT_BOTTOM_TOP)
        ratio = 1.0 - ratio;

    double limit = cfg->split_separator_limit;
    if (cfg->split_separator_auto_limit > limit) limit = cfg->split_separator_auto_limit;

    char* text = heap_format("%g", clamp_ratio(cfg, ratio, span, limit));
    if (text) {
        config_set(cfg, "split-separator", text);
        free(text);
    }
}

void split_media_pointer(const MediaSplit* s, int x, int y, int* local_x, int* local_y)
{
    BarAreas areas;
    client_and_areas(s, &areas);

    PaneRect pane, text;
    split_rects(s, &areas, &pane, &text);

    app_assert(local_x != NULL);
    app_assert(local_y != NULL);

    int lx = x - pane.x, ly = y - pane.y;
    if (lx < 0) lx = 0;
    if (lx >= pane.w) lx = pane.w - 1;
    if (ly < 0) ly = 0;
    if (ly >= pane.h) ly = pane.h - 1;
    if (lx < 0) lx = 0;   /* an empty pane has no inside */
    if (ly < 0) ly = 0;

    *local_x = lx;
    *local_y = ly;
}

/* ------------------------------------------------------------ composite */

/* A side with something to display takes its pane, and the backdrop behind that
 * pane is released. A pane the unit does not have is not waiting for anything. */
static void adopt_panes(MediaSplit* s)
{
    if (!s->_a || media_item_present(s->_a)) { release(s->_prev_a); s->_prev_a = NULL; }
    if (!s->_b || media_item_present(s->_b)) { release(s->_prev_b); s->_prev_b = NULL; }
}

/* The display area with nothing in it: the control-bar band and the display
 * background, viewport centred. */
static void blank_display_area(const Config* cfg, pixel_bgra* dst, int world_w, int world_h,
                       const BarAreas* areas, int* view_x, int* view_y)
{
    int client_w = areas->client_w, client_h = areas->client_h;
    int vx = (world_w - client_w) / 2;
    int vy = (world_h - client_h) / 2;
    *view_x = vx;
    *view_y = vy;

    pixel_bgra* vb = dst + (size_t)vy * (size_t)world_w + (size_t)vx;
    paint_band(vb + (size_t)areas->band.top * (size_t)world_w +
               (size_t)areas->band.left, world_w,
               areas->band.right - areas->band.left,
               areas->band.bottom - areas->band.top, cfg);
    paint_display_background(vb + (size_t)areas->display.top * (size_t)world_w +
                          (size_t)areas->display.left, world_w,
                          areas->display.right - areas->display.left,
                          areas->display.bottom - areas->display.top, 0, 0, 0, 0, cfg);
}

bool split_composite(MediaSplit* s, HDC dc, pixel_bgra* dst, int world_w, int world_h,
                     int* view_x, int* view_y, const BarAreas* areas)
{
    app_assert(s != NULL);
    app_assert(areas != NULL);

    adopt_panes(s);

    /* Without a unit side by side `split_rects` leaves the media pane as the whole
     * area and no pane to place. */
    PaneRect media, text;
    split_rects(s, areas, &media, &text);

    Media* a = painted_side(s->_a, split_cache_backdrop(s));
    Media* b = painted_side(s->_b, s->_prev_b);

    if (b) media_place_pane(b, &text);

    /* A pan that took the media out of its pane stands the view-order neighbour
     * beside it, in the strips the media does not cover. The neighbour's picture is
     * ready before the media is composed, so the device draws it in the same frame
     * as the media; the CPU paints it when the media has no device of its own. */
    PanNav* nav = window_pannav(s->_owner_window);
    bool preview = pannav_preview(nav, areas, &media, b ? &text : NULL);
    bool preview_pane = preview && pannav_place_preview(nav, areas);

    GpuPreview pv;
    memset(&pv, 0, sizeof pv);
    GpuRenderer* gpu = (preview && !preview_pane) ?
                       render_gpu_visible(window_render(s->_owner_window)) : NULL;
    bool preview_device = gpu && pannav_gpu_preview(nav, gpu, &pv);

    bool painted = a && media_composite(a, dc, dst, world_w, world_h, view_x, view_y,
                                        areas->client_w, areas->client_h, areas, &media,
                                        preview_device ? &pv : NULL);

    if (!painted) {
        /* Nothing fills the display area. While one of the unit's files is still
         * decoding it is painted with the loading text; otherwise render.c puts
         * the status text here. */
        bool overlay = (s->_a && media_overlay_wanted(s->_a)) ||
                       (s->_b && media_overlay_wanted(s->_b));
        if (!overlay) return false;
        blank_display_area(window_config(s->_owner_window), dst, world_w, world_h, areas, view_x, view_y);
    }

    /* A pane held by the unit this one replaced carries the loading text of the
     * side that has to fill it. */
    if (s->_a && a != s->_a) media_draw_loading(s->_a, dc, &media, *view_x, *view_y);
    if (s->_b && b != s->_b) media_draw_loading(s->_b, dc, &text, *view_x, *view_y);

    if (preview && !preview_pane && !preview_device) {
        /* The neighbour is painted on the display background beside the media rect,
         * so that cached background no longer describes the area: the pass that
         * stops painting a preview has to repaint it. */
        if (a) media_background_reset(a);
        pannav_paint(nav, dc, dst, world_w, *view_x, *view_y, &media, areas);
    }

    /* The name ink was made for this pass; the renderer holds its own copy. */
    if (pv.name) gpu_picture_destroy(gpu, (GpuPicture*)pv.name);

    return true;
}

#ifndef WITHOUT_TESTS
bool test_split_wait_idle(const MediaSplit* split, int timeout_ms)
{
    app_assert(split != NULL);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i) {
        LoaderThread* loader = sides[i] ? media_loader(sides[i]) : NULL;
        if (loader && !test_loader_wait_idle(loader, timeout_ms)) return false;
    }
    return true;
}

/* The self-test suite's harvest: every decode the pipeline holds is waited for and
 * its stages applied before the call returns. */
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


#endif // !WITHOUT_TESTS

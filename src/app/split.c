#include "definc.h"
//

#include "split.h"

#include <string.h>
#include <ctype.h>

#include "window.h"
#include "ui_bar.h"
#include "config.h"
#include "util.h"
#include "media_paint.h"

/* --------------------------------------------------------------------------
   One pipeline, one unit: the entry the cursor is on and, when the order has one
   directly beside it, the file with the same name and a different extension. Each
   side of the unit is a Media of its own, decoding its own file on its own loader
   thread, so both files decode at the same time. Side A is shown in the media pane,
   side B in the other one; which names count as side B is the split-text-pattern
   config key. With the layout set to "none" there is no unit and the entry alone is
   side A.

   Every pane is filled by its own side as soon as that side has something to show.
   While it is still decoding, the pane keeps the media object of the unit this one
   replaced - the backdrop - and carries its "Loading..." text. A pane the unit has
   no side for has no backdrop.

   | layout       | media pane | side B's pane | separator measured from |
   |--------------|------------|---------------|-------------------------|
   | left-right   | left       | right         | left edge of the area    |
   | right-left   | right      | left          | left edge of the area    |
   | top-bottom   | top        | bottom        | top edge of the area     |
   | bottom-top   | bottom     | top           | top edge of the area     |
   -------------------------------------------------------------------------- */

/* Device px on either side of the boundary a pointer has to be within for the
   separator to be grabbed. */
#define SEPARATOR_GRAB_LOGICAL 4

struct MediaSplit {
    ViewOrder* _order;        /* [1..1] the order the unit is read from           */
    Media*     _a;            /* [0..1] the media object of side A                */
    Media*     _b;            /* [0..1] the media object of side B                */
    Media*     _prev_a;       /* [0..1] side A of the unit this one replaced, still
                              painting the media pane until _a has something to show */
    Media*     _prev_b;       /* [0..1] likewise for the pane of side B           */
    char*      _item;         /* [0..1] the view-order entry on the pipeline, NULL
                               until split_show puts one on it            */
    char*      _a_path;       /* [0..1] the file _a decodes                       */
    char*      _b_path;       /* [0..1] the file _b decodes                       */
};

/* ------------------------------------------------------------ name matching */

/* The side B of a unit: a name the split-text-pattern matches. */
static bool is_text_name(const char* path)
{
    return name_matches_patterns(config()->split_text_pattern, path_basename(path));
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
   only in the extension. -1 when there is none. */
static int partner_index(ViewOrder* order, int index, int delta)
{
    int j = index + delta;
    if (j < 0 || j >= vo_count(order) || !test_vo_is_resolved(order, j)) return -1;

    const char* here  = vo_path_at(order, index);
    const char* other = vo_path_at(order, j);
    if (!here || !other) return -1;
    if (is_text_name(here) == is_text_name(other)) return -1;   /* both side B names, or neither */
    return same_stem(here, other) ? j : -1;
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
    if (config()->split_layout == SPLIT_NONE || i < 0) {
        *a = heap_strdup(s->_item);
        return;
    }

    int j = partner_index(s->_order, i, +1);
    if (j < 0) j = partner_index(s->_order, i, -1);
    if (j < 0) { *a = heap_strdup(s->_item); return; }

    const char* here  = vo_path_at(s->_order, i);
    const char* other = vo_path_at(s->_order, j);

    if (is_text_name(other)) { *a = heap_strdup(here);  *b = heap_strdup(other); }
    else                     { *a = heap_strdup(other); *b = heap_strdup(here);  }
}

static void release(Media* m) { if (m) media_destroy(m); }

/* The pipeline shows the unit (a, b). A side whose file is the one it already had
   keeps its media object - unless the unit is being read from the start again. A
   changed side gets a new one: the object it had keeps painting its pane when it
   has something to show, otherwise it and the backdrop behind that pane are gone. */
static void set_pair(MediaSplit* s, HWND window, const char* a, const char* b, bool restart)
{
    const char* paths[2]     = { a, b };
    const char* was_paths[2] = { s->_a_path, s->_b_path };

    for (int i = 0; i < 2; ++i) {
        if (!restart && same_string(paths[i], was_paths[i])) continue;
        if (!paths[i] && !was_paths[i]) continue;

        Media* old = i ? s->_b : s->_a;
        if (old) {
            /* A decode that is already at its end is applied here, so what the
               pane holds is what it really shows. */
            media_poll(old);
            if (paths[i] && media_item_present(old)) {
                /* The side the cursor leaves behind keeps painting its pane. */
                release(i ? s->_prev_b : s->_prev_a);
                if (i) s->_prev_b = old; else s->_prev_a = old;
                loader_abandon(media_loader(old));
            } else {
                /* A pane the new unit does not have, and everything behind it, go
                   with the unit they came from. */
                media_destroy(old);
                release(i ? s->_prev_b : s->_prev_a);
                if (i) s->_prev_b = NULL; else s->_prev_a = NULL;
            }
        }

        Media* made = paths[i] ? media_create(window, paths[i]) : NULL;
        if (i) s->_b = made; else s->_a = made;
    }
}

/* Re-read the order around the item. `restart` rebuilds the sides of a unit whose
   files did not change. true when the unit changed. */
static bool sync_unit(MediaSplit* s, HWND window, bool restart)
{
    if (!s->_item) return false;

    char* a = NULL;
    char* b = NULL;
    unit_files(s, &a, &b);

    if (!restart && same_string(a, s->_a_path) && same_string(b, s->_b_path)) {
        free(a);
        free(b);
        return false;
    }

    set_pair(s, window, a, b, restart);
    free(s->_a_path); s->_a_path = a;
    free(s->_b_path); s->_b_path = b;
    return true;
}

MediaSplit* split_create(HWND window, ViewOrder* order)
{
    if (!window || !order) {
        util_set_error("a pipeline needs a window and an order");
        return NULL;
    }

    MediaSplit* s = (MediaSplit*)heap_alloc(sizeof(MediaSplit));
    if (!s) { util_set_error("split_create: out of memory"); return NULL; }

    memset(s, 0, sizeof(*s));
    s->_order = order;
    return s;
}

/* Put the view-order entry `item` on the pipeline. An entry that is already part of
   the unit on screen changes nothing. */
void split_show(MediaSplit* split, const char* item)
{
    if (!split || !item || !item[0]) return;
    if (split_item_in_unit(split, item)) return;

    /* The entry the pipeline already holds: its files are read from the start, the
       sides on screen behind them as backdrops. */
    bool restart = same_string(item, split->_item);

    free(split->_item);
    split->_item = heap_strdup(item);
    sync_unit(split, window_handle(), restart);
}

void split_destroy(MediaSplit* split)
{
    if (!split) return;

    free(split->_item);    split->_item    = NULL;
    free(split->_a_path);  split->_a_path  = NULL;
    free(split->_b_path);  split->_b_path  = NULL;
    media_destroy(split->_a);      split->_a      = NULL;
    media_destroy(split->_b);      split->_b      = NULL;
    media_destroy(split->_prev_a); split->_prev_a = NULL;
    media_destroy(split->_prev_b); split->_prev_b = NULL;
    free(split);
}

Media* split_side_a(const MediaSplit* split) { return split ? split->_a : NULL; }
Media* split_side_b(const MediaSplit* split) { return split ? split->_b : NULL; }

/* The side that paints a pane: the unit's own side once it has something to
   display, otherwise the backdrop of the unit it replaced. NULL when neither has
   anything. */
static Media* painted_side(Media* own, Media* backdrop)
{
    if (media_item_present(own))      return own;
    return media_item_present(backdrop) ? backdrop : NULL;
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
    return split ? pane_item(split->_a, split->_prev_a) : NULL;
}

Media* split_shown_b(const MediaSplit* split)
{
    return split ? pane_item(split->_b, split->_prev_b) : NULL;
}

/* The media object whose Scintilla pane is on screen: side B's when the unit is
   shown side by side, side A's when the entry is a text file on its own. */
Media* split_shown_pane(const MediaSplit* split)
{
    if (!split) return NULL;
    if (split_active(split)) return pane_item(split->_b, split->_prev_b);
    return pane_item(split->_a, split->_prev_a);
}

void split_reset_scenes(MediaSplit* split)
{
    if (!split) return;

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i) media_scene_reset(sides[i]);
}

/* Re-read the unit and harvest the decodes of every media object the pipeline
   holds: its own sides and the backdrops still painting a pane. */
bool split_poll(MediaSplit* split)
{
    if (!split) return false;

    bool harvested = sync_unit(split, window_handle(), false);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i)
        if (media_poll(sides[i])) harvested = true;

    return harvested;
}

bool test_split_wait_idle(const MediaSplit* split, int timeout_ms)
{
    if (!split) return true;

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i) {
        LoaderThread* loader = media_loader(sides[i]);
        if (loader && !loader_wait_idle(loader, timeout_ms)) return false;
    }
    return true;
}

/* The self-test suite's harvest: every decode the pipeline holds is waited for and
   its stages applied before the call returns. */
void test_split_wait_loaded(MediaSplit* split)
{
    if (!split) return;
    sync_unit(split, window_handle(), false);

    Media* sides[4] = { split->_a, split->_b, split->_prev_a, split->_prev_b };
    for (int i = 0; i < 4; ++i) {
        Media* m = sides[i];
        if (!m) continue;
        test_media_wait_loaded(m, 4000);
        while (test_loader_pending_stages(media_loader(m)) > 0) media_poll(m);
    }
}

/* The unit exists as soon as both of its sides have a media object. */
static bool unit_exists(const MediaSplit* s)
{
    return s && s->_a && s->_b;
}

bool split_active(const MediaSplit* s)
{
    return unit_exists(s) && media_error_text(s->_b)[0] == 0;
}

const char* split_side_a_path(const MediaSplit* s) { return s->_a_path; }
const char* split_side_b_path(const MediaSplit* s) { return s->_b_path; }
const char* split_item_path(const MediaSplit* s)   { return s->_item; }

bool split_item_in_unit(const MediaSplit* s, const char* path)
{
    if (!path || !unit_exists(s)) return false;
    return same_string(path, s->_a_path) || same_string(path, s->_b_path);
}

/* ------------------------------------------------------------- the panes */

/* The client area and the media area above the control-bar band. */
static void client_and_area(int* w, int* h, int* area_h)
{
    *w = 0; *h = 0; *area_h = 0;

    RECT client;
    HWND hwnd = window_handle();
    if (!hwnd || !GetClientRect(hwnd, &client)) return;

    *w = client.right;
    *h = client.bottom;

    int band_top = ui_bar_composite_band(*w, *h);
    *area_h = (band_top >= 0) ? band_top : *h;
}

static double clamped_ratio(void)
{
    double r = config()->split_separator;
    if (r < 0.0) r = 0.0;
    if (r > 1.0) r = 1.0;
    return r;
}

/* The pixel the separator sits on, measured along the axis the layout splits. */
static int separator_boundary(int client_w, int media_bottom)
{
    double r = clamped_ratio();
    int span = (config()->split_layout == SPLIT_TOP_BOTTOM ||
                config()->split_layout == SPLIT_BOTTOM_TOP) ? media_bottom : client_w;
    return (int)(r * (double)span + 0.5);
}

bool split_rects(const MediaSplit* s, int client_w, int media_bottom,
                 PaneRect* media, PaneRect* text)
{
    media->x = 0; media->y = 0; media->w = client_w; media->h = media_bottom;
    text->x = 0;  text->y = 0;  text->w  = 0;        text->h  = 0;

    if (!split_active(s) || client_w <= 0 || media_bottom <= 0) return false;

    int b = separator_boundary(client_w, media_bottom);

    switch (config()->split_layout) {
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
    client_and_area(&w, &h, &area_h);
    if (!split_active(s) || w <= 0 || h <= 0 || area_h <= 0) return false;

    int b = separator_boundary(w, area_h);
    int grab = dpi_scale(SEPARATOR_GRAB_LOGICAL, window_dpi());

    if (config()->split_layout == SPLIT_LEFT_RIGHT ||
        config()->split_layout == SPLIT_RIGHT_LEFT)
        return y >= 0 && y < area_h && x >= b - grab && x <= b + grab;

    return x >= 0 && x < w && y >= b - grab && y <= b + grab;
}

/* The pointer shape over the separator: the resize cursor of the axis the layout
   splits along. */
HCURSOR split_separator_cursor(const MediaSplit* s)
{
    switch (config()->split_layout) {
        case SPLIT_TOP_BOTTOM:
        case SPLIT_BOTTOM_TOP: return LoadCursor(NULL, IDC_SIZENS);
        default:               return LoadCursor(NULL, IDC_SIZEWE);
    }
}

void split_separator_drag(MediaSplit* s, int x, int y)
{
    int w, h, area_h;
    client_and_area(&w, &h, &area_h);
    if (!split_active(s) || w <= 0 || h <= 0 || area_h <= 0) return;

    bool horizontal = config()->split_layout == SPLIT_LEFT_RIGHT ||
                      config()->split_layout == SPLIT_RIGHT_LEFT;
    int span = horizontal ? w : area_h;

    int at = horizontal ? x : y;
    if (at < 0) at = 0;
    if (at > span) at = span;

    char* b = heap_format("%g", (double)at / (double)span);
    if (b) {
        config_set("split-separator", b);
        free(b);
    }
}

void split_media_pointer(const MediaSplit* s, int x, int y, int* local_x, int* local_y)
{
    int w = 0, h = 0, area_h = 0;
    client_and_area(&w, &h, &area_h);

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
static void blank_area(unsigned char* dst, int world_w, int world_h, int client_w,
                       int client_h, int media_bottom, int* view_x, int* view_y)
{
    int vx = (world_w - client_w) / 2;
    int vy = (world_h - client_h) / 2;
    *view_x = vx;
    *view_y = vy;

    const Config* c = config();
    unsigned char* vb = dst + (size_t)vy * (size_t)world_w * 4 + (size_t)vx * 4;
    paint_band(vb, world_w, client_w, media_bottom, client_h, c);
    paint_area_background(vb, world_w, client_w, media_bottom, 0, 0, 0, 0, c);
}

bool split_composite(MediaSplit* s, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h, int media_bottom)
{
    if (!s) return false;

    adopt_panes(s);

    PaneRect media, text;
    if (!split_rects(s, client_w, media_bottom, &media, &text)) {
        /* Not side by side: side A fills the whole area and no pane is placed. */
        media.x = 0; media.y = 0; media.w = client_w; media.h = media_bottom;
        text.x = 0;  text.y = 0;  text.w = 0;         text.h = 0;
    }

    Media* a = painted_side(s->_a, s->_prev_a);
    Media* b = painted_side(s->_b, s->_prev_b);

    media_place_pane(b, &text);

    bool painted = a && media_composite(a, dc, dst, world_w, world_h, view_x, view_y,
                                       client_w, client_h, media_bottom, &media);

    if (!painted) {
        /* Nothing fills the media area. While one of the unit's files is still
           decoding it is painted with the loading text; otherwise render.c puts
           the status text here. */
        if (!media_overlay_wanted(s->_a) && !media_overlay_wanted(s->_b)) return false;
        blank_area(dst, world_w, world_h, client_w, client_h, media_bottom, view_x, view_y);
    }

    /* A pane held by the unit this one replaced carries the loading text of the
       side that has to fill it. */
    if (a != s->_a) media_draw_loading(s->_a, dc, &media, *view_x, *view_y);
    if (b != s->_b) media_draw_loading(s->_b, dc, &text, *view_x, *view_y);

    return true;
}

const char* test_split_side_b_error(const MediaSplit* split)
{
    return split ? media_error_text(split->_b) : "";
}

bool test_split_has_no_backdrop(const MediaSplit* split)
{
    return split && !split->_prev_a && !split->_prev_b;
}

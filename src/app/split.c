#include "definc.h"
//

#include "split.h"

#include <string.h>
#include <ctype.h>

#include "window.h"
#include "ui_bar.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   One pipeline, one item: the media object for the entry the cursor is on, plus
   the description file of the same name beside it in the view order when there
   is one - the media in one pane of the media area, the description in the other.
   Which names count as descriptions is the split-text-pattern config key; with
   the layout set to "none" there is no unit at all.

   Each side is a Media of its own, decoding its own file on its own loader
   thread, so both files decode at the same time. The order fills in lazily, so
   the unit is re-read on every composite pass and a side that appears or goes
   away gets its own media object then.

   | layout       | media pane | text pane | separator measured from |
   |--------------|------------|-----------|-------------------------|
   | left-right   | left       | right     | left edge of the area    |
   | right-left   | right      | left      | left edge of the area    |
   | top-bottom   | top        | bottom    | top edge of the area     |
   | bottom-top   | bottom     | top       | top edge of the area     |
   -------------------------------------------------------------------------- */

/* Device px on either side of the boundary a pointer has to be within for the
   separator to be grabbed. */
#define SEPARATOR_GRAB_LOGICAL 4

struct MediaSplit {
    ViewOrder* _order;          /* [1..1] the order the unit is read from     */
    Media*     _media;          /* [0..1] the media object of the media side  */
    Media*     _text;           /* [0..1] the media object of the description side */
    char*      _item;           /* [1..1] the view-order entry this pipeline shows */
    char*      _media_path;     /* [0..1] the file _media decodes             */
    char*      _text_path;      /* [0..1] the file _text decodes              */
};

/* ------------------------------------------------------------ name matching */

/* The description side of a unit: a name the split-text-pattern matches. */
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

/* --------------------------------------------------------------- the unit */

static bool same_string(const char* a, const char* b)
{
    if (!a || !b) return a == b;
    return strcmp(a, b) == 0;
}

/* The partner of entry `index`: the resolved entry `delta` away whose name
   differs only in the .txt extension. -1 when there is none. */
static int partner_index(ViewOrder* order, int index, int delta)
{
    int j = index + delta;
    if (j < 0 || j >= vo_count(order) || !test_vo_is_resolved(order, j)) return -1;

    const char* here  = vo_path_at(order, index);
    const char* other = vo_path_at(order, j);
    if (!here || !other) return -1;
    if (is_text_name(here) == is_text_name(other)) return -1;   /* both text, or neither */
    return same_stem(here, other) ? j : -1;
}

/* Re-read the order around the item and give each side of the unit its own media
   object. true when the unit changed. */
static bool sync_unit(MediaSplit* s, HWND window)
{
    char* media = NULL;
    char* text  = NULL;

    if (config()->split_layout != SPLIT_NONE) {
        int i = vo_find(s->_order, s->_item);
        if (i >= 0) {
            /* The neighbour ahead of the entry first, then the one behind it. */
            int j = partner_index(s->_order, i, +1);
            if (j < 0) j = partner_index(s->_order, i, -1);

            if (j >= 0) {
                const char* other = vo_path_at(s->_order, j);
                if (is_text_name(other)) { media = heap_strdup(s->_item); text = heap_strdup(other); }
                else                     { media = heap_strdup(other);  text = heap_strdup(s->_item); }
            }
        }
    }

    /* With no partner the item is the only side of the pipeline. */
    if (!media && !text) {
        if (is_text_name(s->_item)) text  = heap_strdup(s->_item);
        else                        media = heap_strdup(s->_item);
    }

    bool changed = false;

    if (!same_string(media, s->_media_path)) {
        free(s->_media_path); s->_media_path = media;
        if (s->_media) media_destroy(s->_media);
        s->_media = s->_media_path ? media_create(window, s->_media_path) : NULL;
        changed = true;
    } else {
        free(media);
    }

    if (!same_string(text, s->_text_path)) {
        free(s->_text_path); s->_text_path = text;
        if (s->_text) media_destroy(s->_text);
        s->_text = s->_text_path ? media_create(window, s->_text_path) : NULL;
        changed = true;
    } else {
        free(text);
    }

    return changed;
}

MediaSplit* split_create(HWND window, ViewOrder* order, const char* item)
{
    if (!window || !order || !item || !item[0]) {
        util_set_error("a pipeline needs a window, an order and an item");
        return NULL;
    }

    MediaSplit* s = (MediaSplit*)heap_alloc(sizeof(MediaSplit));
    if (!s) { util_set_error("split_create: out of memory"); return NULL; }

    memset(s, 0, sizeof(*s));
    s->_order = order;
    s->_item  = heap_strdup(item);

    sync_unit(s, window);

    if (!s->_media && !s->_text) {
        split_destroy(s);
        return NULL;
    }
    return s;
}

void split_destroy(MediaSplit* split)
{
    if (!split) return;

    free(split->_item);      split->_item = NULL;
    free(split->_media_path); split->_media_path = NULL;
    free(split->_text_path);  split->_text_path  = NULL;
    media_destroy(split->_media); split->_media = NULL;
    media_destroy(split->_text);  split->_text  = NULL;
    free(split);
}

Media* split_media(MediaSplit* split)      { return split ? split->_media : NULL; }
Media* split_text_media(MediaSplit* split) { return split ? split->_text  : NULL; }

bool split_refresh(MediaSplit* split)
{
    if (!split) return false;
    return sync_unit(split, window_handle());
}

/* The unit exists as soon as both of its files have their own media object. */
static bool unit_exists(const MediaSplit* s)
{
    return s && s->_media && s->_text;
}

bool split_active(const MediaSplit* s)
{
    return unit_exists(s) && media_error_text(s->_text)[0] == 0;
}

bool split_has_media(const MediaSplit* s) { return s && s->_media != NULL; }

const char* split_media_path(const MediaSplit* s) { return s->_media_path; }
const char* split_text_path(const MediaSplit* s)  { return s->_text_path; }
const char* split_item_path(const MediaSplit* s)  { return s->_item; }

bool split_item_in_unit(const MediaSplit* s, const char* path)
{
    if (!path || !unit_exists(s)) return false;
    return same_string(path, s->_media_path) || same_string(path, s->_text_path);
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

    char* text = heap_format("%g", (double)at / (double)span);
    if (text) {
        config_set("split-separator", text);
        free(text);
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

bool split_composite(MediaSplit* s, HDC dc, unsigned char* dst, int world_w, int world_h,
                     int* view_x, int* view_y, int client_w, int client_h, int media_bottom)
{
    if (!s) return false;
    PaneRect media, text;
    if (!split_rects(s, client_w, media_bottom, &media, &text)) {
        /* Not side by side: the media fills the whole area and no pane is placed. */
        media.x = 0; media.y = 0; media.w = client_w; media.h = media_bottom;
        text.x = 0;  text.y = 0;  text.w = 0;         text.h = 0;
    }
    media_place_pane(s->_text, &text);

    /* A pipeline with no media side is the description itself: the text item
       fills the whole area. */
    Media* item = s->_media ? s->_media : s->_text;
    return media_composite(item, dc, dst, world_w, world_h,
                           view_x, view_y, client_w, client_h, media_bottom, &media);
}

const char* test_split_text_error(const MediaSplit* split)
{
    return split ? media_error_text(split->_text) : "";
}

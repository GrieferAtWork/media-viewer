#include "definc.h"
//

#include "split.h"

#include <string.h>
#include <ctype.h>

#include "window.h"
#include "ui_bar.h"
#include "config.h"
#include "media.h"        /* media_view_order(): the order this unit is read from */
#include "vieworder.h"
#include "util.h"

/* --------------------------------------------------------------------------
   One unit, two panes.

   The unit is the view-order entry the cursor is on plus the description file of
   the same name that sits directly before or after it - a name the
   split-text-pattern matches. A pair is a unit only while the layout is not
   "none"; the order fills in lazily, so the unit is re-read on every composite
   pass.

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

static char*  g_item;        /* the view-order entry the cursor is on */
static char*  g_media;       /* the non-text file of the unit          */
static char*  g_text;        /* the .txt of the unit                   */
static TextDoc g_doc;        /* the description, once decoded          */
static char*  g_doc_error;   /* why the .txt is not on screen          */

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
static int partner_index(int index, int delta)
{
    int j = index + delta;
    if (j < 0 || j >= vo_count(media_view_order()) || !test_vo_is_resolved(media_view_order(), j)) return -1;

    const char* here  = vo_path_at(media_view_order(), index);
    const char* other = vo_path_at(media_view_order(), j);
    if (!here || !other) return -1;
    if (is_text_name(here) == is_text_name(other)) return -1;   /* both text, or neither */
    return same_stem(here, other) ? j : -1;
}

/* Re-read the order around the cursor. true when the unit changed. */
static bool find_unit(void)
{
    char* media = NULL;
    char* text  = NULL;

    if (g_item && config()->split_layout != SPLIT_NONE) {
        int i = vo_find(media_view_order(), g_item);
        if (i >= 0) {
            /* The neighbour ahead of the entry first, then the one behind it. */
            int j = partner_index(i, +1);
            if (j < 0) j = partner_index(i, -1);

            if (j >= 0) {
                const char* other = vo_path_at(media_view_order(), j);
                if (is_text_name(other)) { media = heap_strdup(g_item); text = heap_strdup(other); }
                else                     { media = heap_strdup(other);  text = heap_strdup(g_item); }
            }
        }
    }

    bool changed = !same_string(media, g_media) || !same_string(text, g_text);
    if (changed) {
        free(g_media); g_media = media;
        free(g_text);  g_text  = text;
    } else {
        free(media);
        free(text);
    }
    return changed;
}

static void drop_text(void)
{
    free(g_doc.data);
    g_doc.data = NULL;
    g_doc.len  = 0;
    free(g_doc_error);
    g_doc_error = NULL;
}

void split_set_item(const char* path)
{
    char* copy = path ? heap_strdup(path) : NULL;
    free(g_item);
    g_item = copy;
    drop_text();
    find_unit();
}

bool split_refresh(void) { return find_unit(); }

/* The unit exists as soon as both of its files are adjacent in the order. */
static bool unit_exists(void)
{
    return g_media && g_text && config()->split_layout != SPLIT_NONE;
}

bool split_active(void)
{
    return unit_exists() && !g_doc_error;
}

const char* split_media_path(void) { return g_media; }
const char* split_text_path(void)  { return g_text; }
const char* split_item_path(void)  { return g_item; }

bool split_item_in_unit(const char* path)
{
    if (!path || !unit_exists()) return false;
    return same_string(path, g_media) || same_string(path, g_text);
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

bool split_rects(int client_w, int media_bottom, PaneRect* media, PaneRect* text)
{
    media->x = 0; media->y = 0; media->w = client_w; media->h = media_bottom;
    text->x = 0;  text->y = 0;  text->w  = 0;        text->h  = 0;

    if (!split_active() || client_w <= 0 || media_bottom <= 0) return false;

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

bool split_separator_grab(int x, int y)
{
    int w, h, area_h;
    client_and_area(&w, &h, &area_h);
    if (!split_active() || w <= 0 || h <= 0 || area_h <= 0) return false;

    int b = separator_boundary(w, area_h);
    int grab = dpi_scale(SEPARATOR_GRAB_LOGICAL, window_dpi());

    if (config()->split_layout == SPLIT_LEFT_RIGHT ||
        config()->split_layout == SPLIT_RIGHT_LEFT)
        return y >= 0 && y < area_h && x >= b - grab && x <= b + grab;

    return x >= 0 && x < w && y >= b - grab && y <= b + grab;
}

/* The pointer shape over the separator: the resize cursor of the axis the layout
   splits along. */
HCURSOR split_separator_cursor(void)
{
    switch (config()->split_layout) {
        case SPLIT_TOP_BOTTOM:
        case SPLIT_BOTTOM_TOP: return LoadCursor(NULL, IDC_SIZENS);
        default:               return LoadCursor(NULL, IDC_SIZEWE);
    }
}

void split_separator_drag(int x, int y)
{
    int w, h, area_h;
    client_and_area(&w, &h, &area_h);
    if (!split_active() || w <= 0 || h <= 0 || area_h <= 0) return;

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

void split_media_pointer(int x, int y, int* local_x, int* local_y)
{
    int w, h, area_h;
    client_and_area(&w, &h, &area_h);

    PaneRect pane, text;
    split_rects(w, area_h, &pane, &text);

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

/* ---------------------------------------------------------- the description */

void split_set_text(TextDoc doc)
{
    drop_text();
    g_doc = doc;
}

void split_set_text_error(char* error)
{
    drop_text();
    g_doc_error = error ? error
                        : heap_strdup("the description could not be read");
}

const TextDoc* split_text_doc(void)
{
    return g_doc.data ? &g_doc : NULL;
}

const char* test_split_text_error(void)
{
    return g_doc_error ? g_doc_error : "";
}

void split_shutdown(void)
{
    drop_text();
    free(g_item);  g_item  = NULL;
    free(g_media); g_media = NULL;
    free(g_text);  g_text  = NULL;
}

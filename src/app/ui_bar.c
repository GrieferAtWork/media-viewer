#include "definc.h"
//

#include "ui_bar.h"

#include <string.h>
#include <uxtheme.h>
#include "window.h"
#include "input.h"
#include "config.h"
#include "util.h"
#include "media.h"
#include "vieworder.h"
#include "transform.h"
#include "icons.h"

/* --------------------------------------------------------------------------
   The control bar: real GDI child windows (buttons and scrollbars), so the
   accessibility layer works and the harness can click them with BM_CLICK.
   Geometry comes from config() and is scaled to the window's DPI.

   Every control is created once with the window. Which of them are visible,
   enabled and where they sit is recomputed on every composite pass: the band
   is the only thing that changes, so the layout is always the one that fits.

   Buttons are BS_OWNERDRAW: Windows still owns the control (its window text is
   the accessible name, BM_CLICK works), while the frame and the command glyph
   are painted by this module - the themed button face plus the glyph of the
   command the button carries, in an ink that reads against that face.
   -------------------------------------------------------------------------- */

/* Theme part and state ids of the "Button" class; uxtheme.h does not name them. */
#define BUTTON_PART         1
#define BUTTON_NORMAL       1
#define BUTTON_HOT          2
#define BUTTON_PRESSED      3
#define BUTTON_DISABLED     4

/* Logical pixels of clearance between a glyph and the button's frame. */
#define BAR_ICON_MARGIN_LOGICAL 2

enum BarSlot {
    SLOT_PREV,
    SLOT_NEXT,
    SLOT_FULLSCREEN,
    SLOT_PLAYPAUSE,
    SLOT_SEEK,
    SLOT_ZOOMFIT,
    SLOT_ZOOMIN,
    SLOT_ZOOMOUT,
    SLOT_VOLUME,
    SLOT_COUNT
};

/* Left to right, the order the controls appear in the band. */
static const char* g_slot_ids[SLOT_COUNT] = {
    "prev", "next", "fullscreen", "playpause", "seek",
    "zoomfit", "zoomin", "zoomout", "volume"
};

/* Scrollbar controls take at least this much (logical) width; below it they are
   dropped from the band rather than squeezed to an unusable thumb. */
#define SEEK_MIN_LOGICAL 24

/* Buttons are shrunk to fit a narrow window, but never below this (logical)
   width: past it they are dropped from the band instead. */
#define BUTTON_MIN_LOGICAL 24

typedef struct BarCtl {
    HWND  hwnd;
    int   control_id;
    int   is_scrollbar;
    Command cmd;
    int   shown;        /* laid out in the band by the last composite */
    int   enabled;      /* buttons: clicking them does something     */
    int   hot;          /* the pointer is over this button           */
    int   x, y, w, h;   /* geometry the last layout gave it          */
    char* label;        /* the button's accessible name              */
    int   min, max, pos;/* scrollbars: range and thumb position      */
} BarCtl;

static BarCtl g_bar[SLOT_COUNT];
static HANDLE   g_bar_theme       = NULL;   /* the "Button" theme class  */
static WNDPROC  g_stock_button_proc = NULL; /* BUTTON's own window proc  */

static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static int g_master_visible = 1;   /* fullscreen toggling drives this       */
static int g_media_loaded   = 0;   /* set by the media model                */
static int g_media_animated = 0;
static int g_media_audio    = 0;
static int g_playing        = 0;

/* A scroll bar control is driven by its SBM_* messages: the SetScrollRange/
   SetScrollPos wrappers do not reach a control, and SBM_SETPOS repaints it only when
   its redraw flag is set. The control is touched only when the range or the thumb
   really moved, and every move is redrawn - otherwise the drawn thumb keeps showing
   a position the bar's model has already left behind. */
static void scrollbar_set(BarCtl* c, int min, int max, int pos)
{
    if (!c || !c->hwnd) return;
    if (max < min) max = min;
    if (pos < min) pos = min;
    if (pos > max) pos = max;

    if (c->min == min && c->max == max && c->pos == pos) return;

    SendMessageW(c->hwnd, SBM_SETRANGE, (WPARAM)min, (LPARAM)max);
    SendMessageW(c->hwnd, SBM_SETPOS,   (WPARAM)pos, TRUE);

    c->min = min;
    c->max = max;
    c->pos = pos;
}

/* Does the config rule allow the bar with the media the user is looking at? */
static int config_allows_bar(void)
{
    switch (config()->bar_visibility) {
        case BAR_NEVER:            return 0;
        case BAR_ALWAYS:           return 1;
        default:                   /* BAR_VIDEO_ANIMATION */
            /* No media loaded yet: the bar is the shell of the window. */
            return g_media_loaded ? g_media_animated : 1;
    }
}

int ui_bar_is_visible(void)
{
    return (g_master_visible && config_allows_bar()) ? 1 : 0;
}

/* A new item plays according to the autoplay config; the bar's button shows
   that state, and the clock (from Phase 8 on) follows the same flag. */
static void reset_play_state(void)
{
    g_playing = config()->autoplay ? 1 : 0;
}

void ui_bar_media_loaded(int loaded)
{
    g_media_loaded = loaded ? 1 : 0;
}

/* A new media item starts in the state the autoplay config asks for. The media
   model calls this only when the file on screen really changed: a preview of
   the same file promoted to the full media keeps what the user chose. */
void ui_bar_restart_play_state(void)
{
    reset_play_state();
}

void ui_bar_media_animated(int animated) { g_media_animated = animated ? 1 : 0; }
void ui_bar_media_has_audio(int audio)   { g_media_audio    = audio ? 1 : 0; }

int ui_bar_has_audio(void) { return g_media_audio; }

int ui_bar_height(void)
{
    if (!ui_bar_is_visible()) return 0;
    return dpi_scale(config()->bar_height, window_dpi());
}

/* A window smaller than the band still renders: the band is clamped instead
   of drawn outside the client area. */
int ui_bar_band_height(int client_h)
{
    int h = ui_bar_height();
    if (h > client_h) h = client_h;
    return h < 0 ? 0 : h;
}

int ui_bar_band_top(int client_h)
{
    int band = ui_bar_band_height(client_h);
    if (band <= 0) return -1;
    return client_h - band;
}

void ui_bar_set_visible(int visible)
{
    g_master_visible = visible ? 1 : 0;
}

/* The master switch alone, without the config rule or the media kind: this is
   what fullscreen saves and restores, so a temporary hide never overwrites the
   rule that decides visibility afterwards. */
int ui_bar_master_visible(void)
{
    return g_master_visible;
}

int ui_bar_playing(void) { return g_playing; }

/* Only animated media can be played or paused: a still image has no state to
   change, so Play/Pause is a no-op there. */
int ui_bar_playable(void) { return g_media_animated; }

void ui_bar_set_playing(int playing)
{
    g_playing = playing ? 1 : 0;
}

int ui_bar_toggle_play_pause(void)
{
    if (!g_media_animated) return g_playing;
    g_playing = g_playing ? 0 : 1;
    return g_playing;
}

void ui_bar_set_seek_range(int min_pos, int max_pos)
{
    /* A reversed range is normalised, so the bar's own position and the thumb
       on the scrollbar can never end up describing different values. */
    if (max_pos < min_pos) { int t = min_pos; min_pos = max_pos; max_pos = t; }

    BarCtl* s = &g_bar[SLOT_SEEK];
    scrollbar_set(s, min_pos, max_pos, s->pos);
}

void ui_bar_set_seek(int pos)
{
    BarCtl* s = &g_bar[SLOT_SEEK];
    scrollbar_set(s, s->min, s->max, pos);
}

int ui_bar_seek_position(void) { return g_bar[SLOT_SEEK].pos; }

void ui_bar_set_volume(int percent)     /* 0..100 */
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    scrollbar_set(&g_bar[SLOT_VOLUME], 0, 100, percent);
}

/* Discrete volume actions. A step moves the thumb by UI_BAR_VOLUME_STEP percent,
   clamped to the 0..100 range; mute silences the track and a second mute restores
   full volume. Both return the resulting volume. */
int ui_bar_volume_step(int delta_percent)
{
    ui_bar_set_volume(ui_bar_volume() + delta_percent);
    return ui_bar_volume();
}

int ui_bar_toggle_mute(void)
{
    ui_bar_set_volume(ui_bar_volume() > 0 ? 0 : 100);
    return ui_bar_volume();
}

int ui_bar_volume(void) { return g_bar[SLOT_VOLUME].pos; }

/* The media decides which controls exist at all. */
static int slot_wants(int slot)
{
    if (!ui_bar_is_visible()) return 0;

    switch (slot) {
        case SLOT_PREV:
        case SLOT_NEXT:
        case SLOT_FULLSCREEN:
            return 1;
        case SLOT_PLAYPAUSE:
        case SLOT_SEEK:
            return g_media_animated;
        case SLOT_ZOOMFIT:
        case SLOT_ZOOMIN:
        case SLOT_ZOOMOUT:
            /* Zooming a wall of text is meaningless: no zoom controls for it. */
            return media_kind() != KIND_TEXT;
        case SLOT_VOLUME:
            return g_media_audio;
        default:
            return 0;
    }
}

/* Prev and Next are only useful where a neighbour exists; the loop config is
   part of that answer (vieworder.c), and an unloaded view-order has none. */
static int slot_enabled(int slot)
{
    switch (slot) {
        case SLOT_PREV: return vo_has_prev();
        case SLOT_NEXT: return vo_has_next();
        default:        return 1;
    }
}

static void set_label(BarCtl* c, const char* text)
{
    if (!c->hwnd || !text) return;
    if (c->label && strcmp(c->label, text) == 0) return;
    free(c->label);
    c->label = heap_strdup(text);

    wchar_t* wide = wide_from_utf8(text);
    if (wide) {
        SendMessageW(c->hwnd, WM_SETTEXT, 0, (WPARAM)wide);
        free(wide);
    }
}

static const char* zoom_button_label(void)
{
    static char custom[32];
    switch (transform_mode()) {
        case ZOOM_FIT:     return "Fit";
        case ZOOM_FILL:    return "Fill";
        case ZOOM_HUNDRED: return "100%";
        default:
            /* Zooming with the wheel or +/- leaves a custom ratio; the button
               then says what it is, and clicking it cycles back to Fit. */
            snprintf(custom, sizeof(custom), "%d%%", transform_zoom_percent());
            return custom;
        }
}

static void update_labels(void)
{
    set_label(&g_bar[SLOT_PREV],      "Prev");
    set_label(&g_bar[SLOT_NEXT],      "Next");
    set_label(&g_bar[SLOT_FULLSCREEN],"Fullscreen");
    set_label(&g_bar[SLOT_PLAYPAUSE], g_playing ? "Pause" : "Play");
    set_label(&g_bar[SLOT_ZOOMFIT],   zoom_button_label());
    set_label(&g_bar[SLOT_ZOOMIN],    "+");
    set_label(&g_bar[SLOT_ZOOMOUT],   "-");
}

void ui_bar_create(void)
{
    HWND parent = window_handle();
    if (!parent) return;

    int dpi = (int)window_dpi();
    int w   = dpi_scale(config()->button_w, dpi);
    int h   = dpi_scale(config()->button_h, dpi);

    for (int i = 0; i < SLOT_COUNT; ++i) {
        BarCtl* c = &g_bar[i];
        if (c->hwnd && IsWindow(c->hwnd)) continue;   /* already created */

        const char* id = g_slot_ids[i];
        c->is_scrollbar = (i == SLOT_SEEK || i == SLOT_VOLUME);
        c->cmd = CMD_NONE;
        c->shown   = 0;
        c->enabled = 1;
        c->x = c->y = c->w = c->h = 0;
        c->min = c->max = c->pos = 0;

        int cid = ui_control_alloc_id(id);
        c->control_id = cid;   /* later re-registrations need the numeric id */

        if (c->is_scrollbar) {
            c->hwnd = CreateWindowExW(0, L"SCROLLBAR", NULL,
                                      WS_CHILD | WS_VISIBLE | SBS_HORZ,
                                      0, 0, w, h, parent,
                                      (HMENU)(UINT_PTR)cid, NULL, NULL);
            if (!c->hwnd) {
                util_set_error("could not create the %s control (error %lu)",
                               id, (unsigned long)GetLastError());
                continue;
            }
            /* A scroll bar control starts with an empty range (0..0); the range
               and the thumb are set when the media decides they are needed. */
            c->min = c->max = c->pos = 0;
        } else {
            switch (i) {
                case SLOT_PREV:       c->cmd = CMD_PREV;         break;
                case SLOT_NEXT:       c->cmd = CMD_NEXT;         break;
                case SLOT_FULLSCREEN: c->cmd = CMD_TOGGLE_FULLSCREEN; break;
                case SLOT_PLAYPAUSE:  c->cmd = CMD_PLAY_PAUSE;   break;
                case SLOT_ZOOMFIT:    c->cmd = CMD_ZOOM_CYCLE;   break;
                case SLOT_ZOOMIN:     c->cmd = CMD_ZOOM_IN;      break;
                default:              c->cmd = CMD_ZOOM_OUT;     break;
            }

            c->hwnd = CreateWindowExW(0, L"BUTTON", L"",
                                      WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                      0, 0, w, h, parent,
                                      (HMENU)(UINT_PTR)cid, NULL, NULL);
            if (!c->hwnd) {
                util_set_error("could not create the %s control (error %lu)",
                               id, (unsigned long)GetLastError());
                continue;
            }
            /* Owner-drawn buttons do not track the pointer themselves; the hot
               state comes from a subclass of the stock BUTTON window proc. */
            if (!g_stock_button_proc)
                g_stock_button_proc = (WNDPROC)GetWindowLongPtrW(c->hwnd, GWLP_WNDPROC);
            if (g_stock_button_proc)
                SetWindowLongPtrW(c->hwnd, GWLP_WNDPROC,
                                  (LONG_PTR)bar_button_proc);

            ui_register_control(id, c->hwnd, cid, c->cmd);
        }
    }

    reset_play_state();
    ui_bar_set_volume(100);
}

/* Is the control flagged shown? IsWindowVisible() also requires every ancestor
   to be visible, which is false for a child of a window the harness never
   shows - so the style bit is the reliable test. */
static int control_is_shown(HWND h)
{
    if (!h) return 0;
    return (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
}

int ui_bar_control_shown(const char* id)
{
    if (!id) return 0;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (strcmp(g_slot_ids[i], id) == 0) return control_is_shown(g_bar[i].hwnd);
    return 0;
}

int ui_bar_control_enabled(const char* id)
{
    HWND h = ui_bar_control(id);
    return (h && IsWindow(h) && IsWindowEnabled(h)) ? 1 : 0;
}

/* --------------------------------------------------------------------------
   Painting a button.

   Windows owns the control - the frame and the glyph are drawn here. The face
   comes from the "Button" theme class in the state the control is in; the
   glyph comes from the command's embedded icon, in an ink that reads against
   that face. A button without a glyph (or on a system where the theme call
   fails) still gets a plain face and frame.
   -------------------------------------------------------------------------- */

static BarCtl* bar_find_by_id(const char* id)
{
    if (!id) return NULL;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (strcmp(g_slot_ids[i], id) == 0) return &g_bar[i];
    return NULL;
}

static BarCtl* bar_find_by_hwnd(HWND h)
{
    if (!h) return NULL;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (g_bar[i].hwnd == h) return &g_bar[i];
    return NULL;
}

static BarCtl* bar_find_by_control_id(UINT control_id)
{
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (g_bar[i].hwnd && (UINT)g_bar[i].control_id == control_id)
            return &g_bar[i];
    return NULL;
}

static HANDLE bar_theme(void)
{
    if (!g_bar_theme) g_bar_theme = OpenThemeData(window_handle(), L"Button");
    return g_bar_theme;
}

static int button_theme_state(const BarCtl* c, const DRAWITEMSTRUCT* dis)
{
    if (dis->itemState & (ODS_DISABLED | ODS_GRAYED)) return BUTTON_DISABLED;
    if (dis->itemState & ODS_SELECTED)                return BUTTON_PRESSED;
    if (c && c->hot)                                  return BUTTON_HOT;
    return BUTTON_NORMAL;
}

/* The glyph of a button: centred, with margin_logical logical pixels clear of
   the frame. Returns 0 when the box is too small for a glyph. */
static int glyph_box(int w, int h, int* gx, int* gy, int* gs)
{
    int s = icon_square_size(w, h, BAR_ICON_MARGIN_LOGICAL, window_dpi());
    if (s <= 0) return 0;
    if (gx) *gx = (w - s) / 2;
    if (gy) *gy = (h - s) / 2;
    if (gs) *gs = s;
    return 1;
}

static void paint_button_face(HDC dc, const RECT* r, int state)
{
    HANDLE theme = bar_theme();
    if (theme && DrawThemeBackground(theme, dc, BUTTON_PART, state, r, NULL) == S_OK)
        return;

    COLORREF face = GetSysColor(COLOR_3DFACE);
    if (state == BUTTON_PRESSED)       face = GetSysColor(COLOR_3DSHADOW);
    else if (state == BUTTON_DISABLED) face = GetSysColor(COLOR_3DLIGHT);

    HBRUSH br = CreateSolidBrush(face);
    FillRect(dc, r, br);
    DeleteObject(br);

    HBRUSH frame = CreateSolidBrush(GetSysColor(COLOR_3DSHADOW));
    FrameRect(dc, r, frame);
    DeleteObject(frame);
}

void ui_bar_draw_item(const DRAWITEMSTRUCT* dis)
{
    if (!dis || dis->hDC == NULL) return;

    BarCtl* c = bar_find_by_control_id(dis->CtlID);
    if (!c || c->is_scrollbar) return;

    RECT r = dis->rcItem;
    int w = r.right - r.left;
    int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    paint_button_face(dis->hDC, &r, button_theme_state(c, dis));
    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dis->hDC, &r);

    int gx, gy, gs;
    if (c->cmd != CMD_NONE && glyph_box(w, h, &gx, &gy, &gs))
        icon_draw_contrast(dis->hDC, c->cmd, r.left + gx, r.top + gy, gs);
}

/* Where a control's glyph sits inside its own box, in device pixels. */
int ui_bar_control_glyph(const char* id, int* gx, int* gy, int* gs)
{
    BarCtl* c = bar_find_by_id(id);
    if (!c || !c->shown || c->is_scrollbar) return 0;
    return glyph_box(c->w, c->h, gx, gy, gs);
}

/* Paint one control into a freshly allocated RGBA buffer. This is the same
   drawing code WM_DRAWITEM runs, executed against an off-screen DC, so a test
   can look at the pixels of a button the window never had to show. */
int ui_bar_render_control(const char* id, unsigned char** rgba, int* w, int* h)
{
    BarCtl* c = bar_find_by_id(id);
    if (!rgba || !w || !h) return 0;
    if (!c || !c->hwnd || !c->shown || c->is_scrollbar) return 0;
    if (c->w <= 0 || c->h <= 0) return 0;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = c->w;
    bmi.bmiHeader.biHeight      = -c->h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    HBITMAP dib = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!dib || !bits) { if (dib) DeleteObject(dib); return 0; }

    HDC dc = CreateCompatibleDC(NULL);
    HBITMAP old = SelectObject(dc, dib);

    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType      = ODT_BUTTON;
    dis.CtlID        = (UINT)c->control_id;
    dis.itemAction   = ODA_DRAWENTIRE;
    dis.hwndItem     = c->hwnd;
    dis.hDC          = dc;
    dis.rcItem.left  = 0;
    dis.rcItem.top   = 0;
    dis.rcItem.right = c->w;
    dis.rcItem.bottom = c->h;
    dis.itemState    = c->enabled ? 0 : ODS_DISABLED;

    ui_bar_draw_item(&dis);

    unsigned char* out = (unsigned char*)heap_alloc((size_t)c->w * (size_t)c->h * 4);
    if (out) {
        for (int i = 0; i < c->w * c->h; ++i) {
            const unsigned char* p = (const unsigned char*)bits + (size_t)i * 4;
            out[i * 4 + 0] = p[2];
            out[i * 4 + 1] = p[1];
            out[i * 4 + 2] = p[0];
            out[i * 4 + 3] = 255;
        }
    }

    SelectObject(dc, old);
    DeleteDC(dc);
    DeleteObject(dib);

    if (!out) return 0;
    *rgba = out;
    *w = c->w;
    *h = c->h;
    return 1;
}

/* An owner-drawn button has no built-in pointer tracking, so the hot state is
   recorded here and the frame is repainted when the pointer leaves. */
static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_MOUSEMOVE) {
        BarCtl* c = bar_find_by_hwnd(hwnd);
        if (c && !c->hot) {
            c->hot = 1;
            TRACKMOUSEEVENT tme;
            tme.cbSize      = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags     = TME_LEAVE;
            tme.hwndTrack   = hwnd;
            tme.dwHoverTime = HOVER_DEFAULT;
            TrackMouseEvent(&tme);
        }
    } else if (msg == WM_MOUSELEAVE) {
        BarCtl* c = bar_find_by_hwnd(hwnd);
        if (c && c->hot) {
            c->hot = 0;
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }
    return CallWindowProcW(g_stock_button_proc, hwnd, msg, wp, lp);
}

void ui_bar_repaint(void)
{
    for (int i = 0; i < SLOT_COUNT; ++i) {
        BarCtl* c = &g_bar[i];
        if (!c->hwnd || !control_is_shown(c->hwnd)) continue;
        if (c->is_scrollbar) continue;   /* drawn by the system, not by us */
        RedrawWindow(c->hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

static void hide_all_controls(void)
{
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (!g_bar[i].hwnd) continue;
        g_bar[i].shown = 0;
        ShowWindow(g_bar[i].hwnd, SW_HIDE);
        if (!g_bar[i].is_scrollbar)
            ui_register_control(g_slot_ids[i], g_bar[i].hwnd,
                                g_bar[i].control_id, CMD_NONE);
    }
}

/* Laid out by the composite, so controls always match the band currently
   painted in the client area. */
int ui_bar_composite_band(int client_w, int client_h)
{
    int band_h  = ui_bar_band_height(client_h);
    int band_top = band_h > 0 ? client_h - band_h : -1;

    if (band_top < 0) { hide_all_controls(); return -1; }

    int dpi = (int)window_dpi();
    int bw  = dpi_scale(config()->button_w, dpi);
    int bh  = dpi_scale(config()->button_h, dpi);
    int pad = dpi_scale(config()->bar_pad, dpi);

    /* A control taller than the band cannot sit inside it: the band stays empty. */
    if (bh > band_h) { hide_all_controls(); return band_top; }
    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;

    int min_bw = dpi_scale(BUTTON_MIN_LOGICAL, dpi);
    int min_sb = dpi_scale(SEEK_MIN_LOGICAL, dpi);
    if (min_bw < 1) min_bw = 1;
    if (min_sb < 1) min_sb = 1;

    int inner = client_w - 2 * pad;
    if (inner < 1) inner = 1;
    if (bw > inner) bw = inner;

    int shown[SLOT_COUNT];
    for (int i = 0; i < SLOT_COUNT; ++i) shown[i] = slot_wants(i);

    /* Narrow windows shrink buttons first; when even the minimum width cannot
       hold every control, the ones at the end of the band are dropped. */
    for (;;) {
        int buttons = 0, slots = 0, sb = 0;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i]) continue;
            ++slots;
            if (g_bar[i].is_scrollbar) ++sb; else ++buttons;
        }
        if (!slots) break;

        int pads = pad * (slots - 1);
        if (buttons > 0) {
            int fit = (inner - pads - min_sb * sb) / buttons;
            if (fit >= bw) break;          /* everything fits as configured */
            if (fit >= min_bw) { bw = fit; break; }
        } else if (inner - pads >= min_sb * sb) {
            break;
        }

        for (int i = SLOT_COUNT - 1; i >= 0; --i)
            if (shown[i]) { shown[i] = 0; break; }
    }

    int buttons = 0, slots = 0, sb_total = 0;
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (!shown[i]) continue;
        ++slots;
        if (g_bar[i].is_scrollbar) ++sb_total; else ++buttons;
    }

    int fixed = buttons * bw + (slots > 0 ? pad * (slots - 1) : 0);
    int leftover = inner - fixed;
    if (leftover < 0) leftover = 0;

    int sb_widths[SLOT_COUNT];
    memset(sb_widths, 0, sizeof(sb_widths));
    if (sb_total > 0) {
        int each = leftover / sb_total;
        int extra = leftover - each * sb_total;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i] || !g_bar[i].is_scrollbar) continue;
            sb_widths[i] = each;
            if (extra > 0) { sb_widths[i] += 1; --extra; }
        }
    }

    int band_y = band_top + (band_h - bh) / 2;

    int x = pad;
    for (int i = 0; i < SLOT_COUNT; ++i) {
        BarCtl* c = &g_bar[i];
        if (!c->hwnd) continue;

        if (!shown[i]) {
            c->shown = 0;
            ShowWindow(c->hwnd, SW_HIDE);
            if (!c->is_scrollbar)
                ui_register_control(g_slot_ids[i], c->hwnd, c->control_id, CMD_NONE);
            continue;
        }

        int w = c->is_scrollbar ? sb_widths[i] : bw;
        if (w < 1) w = 1;
        int en = c->is_scrollbar ? 1 : slot_enabled(i);

        /* Move/resize only when the geometry actually changed: a control that
           already sits where it belongs is not touched every frame. */
        if (c->x != x || c->y != band_y || c->w != w || c->h != bh) {
            SetWindowPos(c->hwnd, NULL, x, band_y, w, bh, SWP_NOZORDER);
            c->x = x; c->y = band_y; c->w = w; c->h = bh;
        }

        ShowWindow(c->hwnd, SW_SHOW);
        EnableWindow(c->hwnd, en);
        c->shown   = 1;
        c->enabled = en;

        if (!c->is_scrollbar)
            ui_register_control(g_slot_ids[i], c->hwnd, c->control_id,
                                en ? c->cmd : CMD_NONE);

        x += w + pad;
    }

    update_labels();
    scrollbar_set(&g_bar[SLOT_SEEK],   g_bar[SLOT_SEEK].min,
                  g_bar[SLOT_SEEK].max, g_bar[SLOT_SEEK].pos);
    scrollbar_set(&g_bar[SLOT_VOLUME], 0, 100, g_bar[SLOT_VOLUME].pos);

    return band_top;
}

HWND ui_bar_control(const char* id)
{
    if (!id) return NULL;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (strcmp(g_slot_ids[i], id) == 0) return g_bar[i].hwnd;
    return NULL;
}

int ui_bar_control_geometry(const char* id, int* x, int* y, int* w, int* h)
{
    if (!id) return 0;
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (strcmp(g_slot_ids[i], id) != 0) continue;
        if (!g_bar[i].shown) return 0;
        if (x) *x = g_bar[i].x;
        if (y) *y = g_bar[i].y;
        if (w) *w = g_bar[i].w;
        if (h) *h = g_bar[i].h;
        return 1;
    }
    return 0;
}

void ui_bar_shutdown(void)
{
    /* Destroying the parent window destroys its child controls, so only the
       objects we created ourselves need releasing. The registry must lose the
       handle too: an id that still points at a destroyed HWND would silently
       "succeed" on the next click. */
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (g_bar[i].hwnd) ui_forget_control(g_slot_ids[i]);
        free(g_bar[i].label);
        g_bar[i].hwnd = NULL;
        g_bar[i].label = NULL;
        g_bar[i].shown = 0;
        g_bar[i].enabled = 1;
        g_bar[i].hot = 0;
        g_bar[i].min = g_bar[i].max = g_bar[i].pos = 0;
    }

    if (g_bar_theme) { CloseThemeData(g_bar_theme); g_bar_theme = NULL; }

    g_master_visible = 1;
    g_media_loaded   = 0;
    g_media_animated = 0;
    g_media_audio    = 0;
    g_playing        = 0;
}

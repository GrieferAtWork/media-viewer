#include "definc.h"
//


#include "ui_bar.h"

#include <string.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include "window.h"
#include "input.h"
#include "config.h"
#include "util.h"
#include "media.h"
#include "render.h"
#include "vieworder.h"
#include "transform.h"
#include "icons.h"
#include "anim.h"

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

/* Logical pixels of clearance between a glyph and the button's frame. */
#define BAR_ICON_MARGIN_LOGICAL 2

/* Slider controls (the seek trackbar, the volume scroll bar) take at least this
   much (logical) width; below it they are dropped from the band. */
#define SEEK_MIN_LOGICAL 24

/* Buttons are shrunk to fit a narrow window, but never below this (logical)
   width: past it they are dropped from the band instead. */
#define BUTTON_MIN_LOGICAL 24

typedef struct BarCtl {
    HWND  hwnd;
    int   control_id;
    bool  is_slider;     /* drawn by the system: a track bar                 */
    Command cmd;
    bool  hot;           /* the pointer is over this button             */
    int   x, y, w, h;    /* geometry the last layout gave it            */
    char* label;         /* the button's accessible name                */
    int   min, max, pos; /* sliders: range and thumb position              */
    bool  configured;    /* the range/thumb was pushed into the control    */
    HDC   face_dc;       /* off-screen face of a button, painted whole  */
    HBITMAP face_bmp;
    int   face_w, face_h;
    int   stamp;         /* appearance the face was last painted for    */
} BarCtl;

static BarCtl g_bar[SLOT_COUNT];
static HANDLE   g_bar_theme       = NULL;   /* the "Button" theme class  */
static WNDPROC  g_stock_button_proc = NULL; /* BUTTON's own window proc  */
static WNDPROC  g_stock_slider_proc = NULL; /* track bar's own window proc */

static bool     g_seek_dragging     = false; /* a seek drag is in progress   */
static bool     g_seek_drag_playing = false; /* play state the drag paused   */

static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static LRESULT CALLBACK bar_slider_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static bool g_master_visible  = true;   /* fullscreen toggling drives this       */
static bool g_media_audio     = false;

/* Shown = the WS_VISIBLE style bit. IsWindowVisible() also checks ancestors. */
static bool control_is_shown(HWND h)
{
    if (!h) return false;
    return (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
}

/* What a button's drawn face depends on: its size, whether it is on the band,
   enabled and hovered. Everything else is painted by the control itself. */
static int control_stamp(const BarCtl* c)
{
    return (control_is_shown(c->hwnd) ? 1 : 0)
         | (IsWindowEnabled(c->hwnd) ? 2 : 0)
         | (c->hot ? 4 : 0)
         | (c->w << 8)
         | (c->h << 20);
}

/* Sliders are track bars, driven by their own TBM_* messages. The bar's model
   keeps the range and the thumb position at all times - the control may not
   exist yet - and is pushed into the control whenever the two disagree. */
static void slider_set(BarCtl* c, int min, int max, int pos)
{
    if (!c) return;
    if (max < min) max = min;
    if (pos < min) pos = min;
    if (pos > max) pos = max;

    if (c->configured && c->min == min && c->max == max && c->pos == pos) return;

    c->min = min;
    c->max = max;
    c->pos = pos;

    if (!c->hwnd) return;

    SendMessageW(c->hwnd, TBM_SETRANGE, FALSE, MAKELONG(min, max));
    SendMessageW(c->hwnd, TBM_SETPOS,   TRUE,  (LPARAM)pos);

    c->configured = true;
}

/* Does the config rule allow the bar with the media the user is looking at? */
static bool config_allows_bar(void)
{
    switch (config()->bar_visibility) {
        case BAR_NEVER:            return false;
        case BAR_ALWAYS:           return true;
        default:                   /* BAR_VIDEO_ANIMATION */
            /* Nothing on screen yet: the bar is the shell of the window. */
            return media_item_present(render_media()) ? media_is_animated(render_media()) : true;
    }
}

bool ui_bar_is_visible(void)
{
    return g_master_visible && config_allows_bar();
}

void test_ui_bar_media_has_audio(bool audio) { g_media_audio = audio; }

bool ui_bar_has_audio(void) { return g_media_audio; }

/* A new item starts its seek bar at the first frame. */
void ui_bar_restart_play_state(void)
{
    g_bar[SLOT_SEEK].pos = 0;
}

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

void ui_bar_set_visible(bool visible)
{
    g_master_visible = visible;
}

/* The master switch alone, without the config rule or the media kind: this is
   what fullscreen saves and restores, so a temporary hide never overwrites the
   rule that decides visibility afterwards. */
bool ui_bar_master_visible(void)
{
    return g_master_visible;
}

/* The play state is the media's own: playback owns it, everything else has
   nothing to play. */
bool ui_bar_playing(void)
{
    switch (media_kind(render_media())) {
        case KIND_IMAGE: return anim_playing(media_anim(render_media()));
        case KIND_VIDEO: return false;   /* video playback is not implemented */
        default:         return false;   /* text, stills, nothing loaded      */
    }
}

/* Only animated media whose frames end can be played or paused: a still image
   has no state to change, and a frame that never ends cannot be started. */
bool ui_bar_playable(void) { return media_is_animated(render_media()) && anim_playable(media_anim(render_media())); }

bool ui_bar_toggle_play_pause(void)
{
    if (!ui_bar_playable()) return false;
    anim_toggle(media_anim(render_media()));
    return anim_playing(media_anim(render_media()));
}

void ui_bar_set_seek_range(int min_pos, int max_pos)
{
    /* A reversed range is normalised. */
    if (max_pos < min_pos) { int t = min_pos; min_pos = max_pos; max_pos = t; }

    BarCtl* s = &g_bar[SLOT_SEEK];
    slider_set(s, min_pos, max_pos, s->pos);
}

void ui_bar_set_seek(int pos)
{
    BarCtl* s = &g_bar[SLOT_SEEK];
    slider_set(s, s->min, s->max, pos);
}

int test_ui_bar_seek_position(void) { return g_bar[SLOT_SEEK].pos; }

static bool     g_volume_muted      = false; /* soft override over the level  */

void ui_bar_set_volume(int percent)     /* 0..100 */
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    g_volume_muted = false;   /* an adjusted level is audible again */
    slider_set(&g_bar[SLOT_VOLUME], 0, 100, percent);
}

/* Discrete volume actions. A step moves the thumb by UI_BAR_VOLUME_STEP percent,
   clamped to the 0..100 range; mute silences the track and a second mute brings
   the level back. Both return the resulting effective volume. */
int ui_bar_volume_step(int delta_percent)
{
    ui_bar_set_volume(ui_bar_volume() + delta_percent);
    return ui_bar_effective_volume();
}

int ui_bar_toggle_mute(void)
{
    g_volume_muted = !g_volume_muted;
    return ui_bar_effective_volume();
}

int  ui_bar_volume(void)        { return g_bar[SLOT_VOLUME].pos; }
bool test_ui_bar_volume_muted(void)  { return g_volume_muted; }
int  ui_bar_effective_volume(void)
{
    return g_volume_muted ? 0 : g_bar[SLOT_VOLUME].pos;
}

/* The media decides which controls exist at all. */
static bool slot_wants(BarSlot slot)
{
    if (!ui_bar_is_visible()) return false;

    switch (slot) {
        case SLOT_PREV:
        case SLOT_NEXT:
        case SLOT_FULLSCREEN:
            return true;
        case SLOT_PLAYPAUSE:
            return ui_bar_playable();
        case SLOT_SEEK:
            return media_is_animated(render_media());
        case SLOT_ZOOMFIT:
        case SLOT_ZOOMIN:
        case SLOT_ZOOMOUT:
            /* Zooming a wall of text is meaningless: no zoom controls for it. */
            return media_kind(render_media()) != KIND_TEXT;
        case SLOT_VOLUME:
            return g_media_audio;
        default:
            return false;
    }
}

/* Prev and Next are only useful where a neighbour exists; the loop config is
   part of that answer (vieworder.c), and an unloaded view-order has none. The
   zoom buttons need media on screen that actually shows something. */
static bool slot_enabled(BarSlot slot)
{
    switch (slot) {
        case SLOT_PREV: return vo_has_prev(window_view_order());
        case SLOT_NEXT: return vo_has_next(window_view_order());
        case SLOT_ZOOMFIT:
        case SLOT_ZOOMIN:
        case SLOT_ZOOMOUT: return media_can_display(render_media());
        default:        return true;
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
    const Transform* view = media_view(render_media());
    if (!view) return "Fit";             /* nothing on screen: the button is disabled */
    switch (transform_mode(view)) {
        case ZOOM_FIT:     return "Fit";
        case ZOOM_FILL:    return "Fill";
        case ZOOM_HUNDRED: return "100%";
        case ZOOM_AUTO_FIT: return "Auto-fit";
        default:
            /* Zooming with the wheel or +/- leaves a custom ratio; the button
               then says what it is, and clicking it cycles back to Fit. */
            snprintf(custom, sizeof(custom), "%d%%", transform_zoom_percent(view));
            return custom;
        }
}

static void update_labels(void)
{
    set_label(&g_bar[SLOT_PREV],      "Prev");
    set_label(&g_bar[SLOT_NEXT],      "Next");
    set_label(&g_bar[SLOT_FULLSCREEN],"Fullscreen");
    set_label(&g_bar[SLOT_PLAYPAUSE], ui_bar_playing() ? "Pause" : "Play");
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

    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        BarCtl* c = &g_bar[i];
        if (c->hwnd && IsWindow(c->hwnd)) continue;   /* already created */

        c->is_slider = (i == SLOT_SEEK || i == SLOT_VOLUME);
        c->cmd = CMD_NONE;
        c->hot = false;
        c->x = c->y = c->w = c->h = 0;
        c->face_dc = NULL;
        c->face_bmp = NULL;
        c->face_w = c->face_h = 0;
        c->stamp = 0;

        c->control_id = i + 1;   /* WM_COMMAND reports this id when it is clicked */

        if (c->is_slider) {
            /* Both sliders are track bars: pressing anywhere on the track pulls
               the thumb to that spot and the control's own drag follows the
               pointer. */
            const DWORD style = WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS;

            c->hwnd = CreateWindowExW(0, TRACKBAR_CLASSW, NULL, style,
                                      0, 0, w, h, parent,
                                      (HMENU)(UINT_PTR)c->control_id, NULL, NULL);
            if (!c->hwnd) {
                util_set_error("could not create a band control (error %lu)",
                               (unsigned long)GetLastError());
                continue;
            }
            /* The press of a click is retargeted onto the thumb (see
               slider_start_drag); everything else stays with the stock proc. */
            if (!g_stock_slider_proc)
                g_stock_slider_proc = (WNDPROC)GetWindowLongPtrW(c->hwnd, GWLP_WNDPROC);
            if (g_stock_slider_proc)
                SetWindowLongPtrW(c->hwnd, GWLP_WNDPROC, (LONG_PTR)bar_slider_proc);

            /* Arrow keys step the volume by the same amount as the menu. */
            if (i == SLOT_VOLUME)
                SendMessageW(c->hwnd, TBM_SETLINESIZE, (WPARAM)UI_BAR_VOLUME_STEP, 0);

            /* Whatever the media decided before the control existed is pushed
               into it now. */
            slider_set(c, c->min, c->max, c->pos);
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
                                      (HMENU)(UINT_PTR)c->control_id, NULL, NULL);
            if (!c->hwnd) {
                util_set_error("could not create a band control (error %lu)",
                               (unsigned long)GetLastError());
                continue;
            }
            /* Owner-drawn buttons do not track the pointer themselves; the hot
               state comes from a subclass of the stock BUTTON window proc. */
            if (!g_stock_button_proc)
                g_stock_button_proc = (WNDPROC)GetWindowLongPtrW(c->hwnd, GWLP_WNDPROC);
            if (g_stock_button_proc)
                SetWindowLongPtrW(c->hwnd, GWLP_WNDPROC,
                                  (LONG_PTR)bar_button_proc);
        }
    }

    ui_bar_set_volume(100);
}

bool test_ui_bar_control_shown(BarSlot slot)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    return control_is_shown(g_bar[slot].hwnd);
}

bool test_ui_bar_control_enabled(BarSlot slot)
{
    HWND h = ui_bar_control(slot);
    return h && IsWindow(h) && IsWindowEnabled(h);
}

/* --------------------------------------------------------------------------
   Painting a button.

   Windows owns the control - the frame and the glyph are drawn here. The face
   comes from the "Button" theme class in the state the control is in; the
   glyph comes from the command's embedded icon, in an ink that reads against
   that face, dimmed towards it when the control is disabled. A button without a
   glyph (or on a system where the theme call fails) still gets a plain face
   and frame.
   -------------------------------------------------------------------------- */

static BarCtl* bar_find_by_hwnd(HWND h)
{
    if (!h) return NULL;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (g_bar[i].hwnd == h) return &g_bar[i];
    return NULL;
}

static BarCtl* bar_slot_of_id(UINT control_id)
{
    if (control_id < 1 || control_id > (UINT)SLOT_COUNT) return NULL;
    return &g_bar[control_id - 1];
}

/* The command a click on a bar control runs: nothing for a hidden or disabled
   slot, and nothing for an id that is not a bar slot. */
Command ui_bar_command_for_id(int control_id)
{
    BarCtl* c = bar_slot_of_id((UINT)control_id);
    if (!c || !control_is_shown(c->hwnd) || !IsWindowEnabled(c->hwnd)) return CMD_NONE;
    return c->cmd;
}

static HANDLE bar_theme(void)
{
    if (!g_bar_theme) g_bar_theme = OpenThemeData(window_handle(), L"Button");
    return g_bar_theme;
}

static int button_theme_state(const BarCtl* c, const DRAWITEMSTRUCT* dis)
{
    if (dis->itemState & (ODS_DISABLED | ODS_GRAYED)) return PBS_DISABLED;
    if (dis->itemState & ODS_SELECTED)                return PBS_PRESSED;
    if (c && c->hot)                                  return PBS_HOT;
    return PBS_NORMAL;
}

/* The glyph of a button: centred, with margin_logical logical pixels clear of
   the frame. Returns false when the box is too small for a glyph. */
static bool glyph_box(int w, int h, int* gx, int* gy, int* gs)
{
    int s = icon_square_size(w, h, BAR_ICON_MARGIN_LOGICAL, window_dpi());
    if (s <= 0) return false;
    if (gx) *gx = (w - s) / 2;
    if (gy) *gy = (h - s) / 2;
    if (gs) *gs = s;
    return true;
}

static void paint_button_face(HDC dc, const RECT* r, int state)
{
    HANDLE theme = bar_theme();
    if (theme && DrawThemeBackground(theme, dc, BP_PUSHBUTTON, state, r, NULL) == S_OK)
        return;

    COLORREF face = GetSysColor(COLOR_3DFACE);
    if (state == PBS_PRESSED)       face = GetSysColor(COLOR_3DSHADOW);
    else if (state == PBS_DISABLED) face = GetSysColor(COLOR_3DLIGHT);

    HBRUSH br = CreateSolidBrush(face);
    FillRect(dc, r, br);
    DeleteObject(br);

    HBRUSH frame = CreateSolidBrush(GetSysColor(COLOR_3DSHADOW));
    FrameRect(dc, r, frame);
    DeleteObject(frame);
}

/* The face of a button is painted into an off-screen bitmap the size of the
   control and copied in one Blt: a repaint never shows the erase between the
   old and the new face. */
static HDC button_face_dc(HDC target, BarCtl* c, int w, int h)
{
    if (!c->face_dc) c->face_dc = CreateCompatibleDC(target);
    if (!c->face_dc) return NULL;
    if (c->face_bmp && c->face_w == w && c->face_h == h) return c->face_dc;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;          /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 24;
    bmi.bmiHeader.biSizeImage   = (DWORD)((size_t)w * (size_t)h * 3u);

    HBITMAP bmp = CreateDIBSection(target, &bmi, DIB_RGB_COLORS, NULL, NULL, 0);
    if (!bmp) return NULL;
    if (c->face_bmp) DeleteObject(c->face_bmp);
    c->face_bmp = bmp;
    SelectObject(c->face_dc, bmp);
    c->face_w = w;
    c->face_h = h;
    return c->face_dc;
}

static void paint_button(HDC dc, int w, int h, BarCtl* c, const DRAWITEMSTRUCT* dis)
{
    RECT r = { 0, 0, w, h };
    int state = button_theme_state(c, dis);

    paint_button_face(dc, &r, state);
    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dc, &r);

    int gx, gy, gs;
    if (c->cmd != CMD_NONE && glyph_box(w, h, &gx, &gy, &gs))
        icon_draw_contrast(dc, c->cmd, gx, gy, gs,
                           state == PBS_DISABLED ? DISABLED_INK_DIM : 0);
}

void ui_bar_draw_item(const DRAWITEMSTRUCT* dis)
{
    if (!dis || dis->hDC == NULL) return;

    BarCtl* c = bar_slot_of_id(dis->CtlID);
    if (!c || c->is_slider) return;

    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    HDC face = button_face_dc(dis->hDC, c, w, h);
    if (face) {
        paint_button(face, w, h, c, dis);
        BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, face, 0, 0, SRCCOPY);
    } else {
        paint_button(dis->hDC, w, h, c, dis);
    }
    c->stamp = control_stamp(c);
}

/* Where a control's glyph sits inside its own box, in device pixels. */
bool test_ui_bar_control_glyph(BarSlot slot, int* gx, int* gy, int* gs)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    BarCtl* c = &g_bar[slot];
    if (!control_is_shown(c->hwnd) || c->is_slider) return false;
    return glyph_box(c->w, c->h, gx, gy, gs);
}

/* An owner-drawn button has no built-in pointer tracking, so the hot state is
   recorded here and the frame is repainted when the pointer leaves. The second
   press of a double-click is handed to the stock control as a plain press, so
   the button answers its release - never the press - with a click. */
static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    /* The face is painted in one piece over the whole button. */
    if (msg == WM_ERASEBKGND) return 1;

    if (msg == WM_LBUTTONDBLCLK)
        return CallWindowProcW(g_stock_button_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);

    if (msg == WM_MOUSEMOVE) {
        BarCtl* c = bar_find_by_hwnd(hwnd);
        if (c && !c->hot) {
            c->hot = true;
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
            c->hot = false;
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }
    return CallWindowProcW(g_stock_button_proc, hwnd, msg, wp, lp);
}

/* A press on the track of a track bar pages the thumb instead of pulling it to
   the pointer. Starting the press on the thumb itself makes the drag follow the
   pointer, so the click lands where it was clicked. */
static void slider_start_drag(HWND hwnd, int x, int y)
{
    RECT thumb;
    SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);

    LONG cx = thumb.left + (thumb.right - thumb.left) / 2;
    LONG cy = thumb.top  + (thumb.bottom - thumb.top)  / 2;

    CallWindowProcW(g_stock_slider_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, cy));
    CallWindowProcW(g_stock_slider_proc, hwnd, WM_MOUSEMOVE,   MK_LBUTTON, MAKELPARAM(x, y));
}

static LRESULT CALLBACK bar_slider_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    if (msg == WM_LBUTTONDOWN) {
        slider_start_drag(hwnd, LOWORD(lp), HIWORD(lp));
        return 0;
    }
    return CallWindowProcW(g_stock_slider_proc, hwnd, msg, wp, lp);
}

/* --------------------------------------------------------------------------
   The seek bar is a track bar: the control moves its own thumb, the
   notifications land here. A drag pauses playback while the thumb is held -
   the frame under the pointer is the frame on screen - and the play state the
   drag interrupted returns when the track ends.
   -------------------------------------------------------------------------- */

bool ui_bar_seek_scroll(int request, int position)
{
    BarCtl* s = &g_bar[SLOT_SEEK];

    switch (request) {
        /* The pointer dragged the thumb: the code carries the thumb position. */
        case TB_THUMBTRACK:
            if (!g_seek_dragging) {
                g_seek_dragging     = true;
                g_seek_drag_playing = anim_playing(media_anim(render_media()));
                anim_set_playing(media_anim(render_media()), false);
            }
            anim_seek(media_anim(render_media()), position);
            return true;

        case TB_THUMBPOSITION:
            anim_seek(media_anim(render_media()), position);
            return true;

        /* Line, page, Home and End are applied by the control itself: the
           position it settled on is read back. */
        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
            anim_seek(media_anim(render_media()), (int)SendMessageW(s->hwnd, TBM_GETPOS, 0, 0));
            return true;

        case TB_ENDTRACK:
            if (g_seek_dragging) {
                g_seek_dragging     = false;
                anim_set_playing(media_anim(render_media()), g_seek_drag_playing);
            }
            SetFocus(window_handle());   /* the keyboard shortcuts live there */
            return true;

        default:
            return false;
    }
}

/* The volume bar: the same notifications, no play state to hold. */
bool ui_bar_volume_scroll(int request, int position)
{
    switch (request) {
        case TB_THUMBTRACK:
        case TB_THUMBPOSITION:
            ui_bar_set_volume(position);
            return true;

        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
            ui_bar_set_volume((int)SendMessageW(g_bar[SLOT_VOLUME].hwnd, TBM_GETPOS, 0, 0));
            return true;

        default:
            return false;
    }
}

void ui_bar_repaint(void)
{
    for (int i = 0; i < SLOT_COUNT; ++i) {
        BarCtl* c = &g_bar[i];
        if (!c->hwnd || !control_is_shown(c->hwnd)) continue;
        if (c->is_slider) continue;   /* drawn by the system, not by us */

        int stamp = control_stamp(c);
        if (stamp == c->stamp) continue;   /* nothing about it changed */
        c->stamp = stamp;
        RedrawWindow(c->hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

static void hide_all_controls(void)
{
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (g_bar[i].hwnd && control_is_shown(g_bar[i].hwnd))
            ShowWindow(g_bar[i].hwnd, SW_HIDE);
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
    int min_slider = dpi_scale(SEEK_MIN_LOGICAL, dpi);
    if (min_bw < 1) min_bw = 1;
    if (min_slider < 1) min_slider = 1;

    int inner = client_w - 2 * pad;
    if (inner < 1) inner = 1;
    if (bw > inner) bw = inner;

    bool shown[SLOT_COUNT];
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) shown[i] = slot_wants(i);

    /* Narrow windows shrink buttons first; when even the minimum width cannot
       hold every control, the ones at the end of the band are dropped. */
    for (;;) {
        int buttons = 0, slots = 0, sliders = 0;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i]) continue;
            ++slots;
            if (g_bar[i].is_slider) ++sliders; else ++buttons;
        }
        if (!slots) break;

        int pads = pad * (slots - 1);
        if (buttons > 0) {
            int fit = (inner - pads - min_slider * sliders) / buttons;
            if (fit >= bw) break;          /* everything fits as configured */
            if (fit >= min_bw) { bw = fit; break; }
        } else if (inner - pads >= min_slider * sliders) {
            break;
        }

        for (int i = SLOT_COUNT - 1; i >= 0; --i)
            if (shown[i]) { shown[i] = false; break; }
    }

    int buttons = 0, slots = 0, slider_total = 0;
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (!shown[i]) continue;
        ++slots;
        if (g_bar[i].is_slider) ++slider_total; else ++buttons;
    }

    int fixed = buttons * bw + (slots > 0 ? pad * (slots - 1) : 0);
    int leftover = inner - fixed;
    if (leftover < 0) leftover = 0;

    int slider_widths[SLOT_COUNT];
    memset(slider_widths, 0, sizeof(slider_widths));
    if (slider_total > 0) {
        int each = leftover / slider_total;
        int extra = leftover - each * slider_total;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i] || !g_bar[i].is_slider) continue;
            slider_widths[i] = each;
            if (extra > 0) { slider_widths[i] += 1; --extra; }
        }
    }

    int band_y = band_top + (band_h - bh) / 2;

    int x = pad;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        BarCtl* c = &g_bar[i];
        if (!c->hwnd) continue;

        if (!shown[i]) {
            if (control_is_shown(c->hwnd)) ShowWindow(c->hwnd, SW_HIDE);
            continue;
        }

        int w = c->is_slider ? slider_widths[i] : bw;
        if (w < 1) w = 1;
        bool en = c->is_slider ? true : slot_enabled(i);

        /* Controls are moved or resized only when the geometry differs. */
        if (c->x != x || c->y != band_y || c->w != w || c->h != bh) {
            SetWindowPos(c->hwnd, NULL, x, band_y, w, bh, SWP_NOZORDER);
            c->x = x; c->y = band_y; c->w = w; c->h = bh;
        }

        if (!control_is_shown(c->hwnd)) ShowWindow(c->hwnd, SW_SHOW);
        if (IsWindowEnabled(c->hwnd) != en) EnableWindow(c->hwnd, en);

        x += w + pad;
    }

    update_labels();
    slider_set(&g_bar[SLOT_SEEK],   g_bar[SLOT_SEEK].min,
                  g_bar[SLOT_SEEK].max, g_bar[SLOT_SEEK].pos);
    slider_set(&g_bar[SLOT_VOLUME], 0, 100, g_bar[SLOT_VOLUME].pos);

    return band_top;
}

HWND ui_bar_control(BarSlot slot)
{
    if (slot < 0 || slot >= SLOT_COUNT) return NULL;
    return g_bar[slot].hwnd;
}

bool test_ui_bar_control_geometry(BarSlot slot, int* x, int* y, int* w, int* h)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    BarCtl* c = &g_bar[slot];
    if (!control_is_shown(c->hwnd)) return false;
    if (x) *x = c->x;
    if (y) *y = c->y;
    if (w) *w = c->w;
    if (h) *h = c->h;
    return true;
}

void ui_bar_shutdown(void)
{
    /* Destroying the parent window destroys its child controls, so only the
       objects we created ourselves need releasing. */
    for (int i = 0; i < SLOT_COUNT; ++i) {
        free(g_bar[i].label);
        if (g_bar[i].face_bmp) DeleteObject(g_bar[i].face_bmp);
        if (g_bar[i].face_dc)  DeleteDC(g_bar[i].face_dc);
        g_bar[i].hwnd     = NULL;
        g_bar[i].label    = NULL;
        g_bar[i].face_bmp = NULL;
        g_bar[i].face_dc  = NULL;
        g_bar[i].face_w = g_bar[i].face_h = 0;
        g_bar[i].stamp = 0;
        g_bar[i].hot = false;
        g_bar[i].min = g_bar[i].max = g_bar[i].pos = 0;
    }

    if (g_bar_theme) { CloseThemeData(g_bar_theme); g_bar_theme = NULL; }

    g_master_visible = true;
    g_media_audio    = false;
    g_volume_muted   = false;
}

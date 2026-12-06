#include "definc.h"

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
   The control bar: real GDI child windows (buttons, track bars), so accessibility
   works and the harness can click them with BM_CLICK. Geometry comes from config(),
   scaled to the window's DPI. Controls are created once and laid out by each
   composite pass. Buttons are BS_OWNERDRAW: the system owns the control, this
   module paints its face and glyph. Layout rules: doc/rendering.md.
   -------------------------------------------------------------------------- */

/* Logical pixels of clearance between a glyph and the button's frame. */
#define BAR_ICON_MARGIN_LOGICAL 2

/* Slider controls (the seek trackbar, the volume scroll bar) take at least this
   much (logical) width; below it they are dropped from the band. */
#define SEEK_MIN_LOGICAL 24

/* Buttons are shrunk to fit a narrow window, but never below this (logical)
   width: past it they are dropped from the band instead. */
#define BUTTON_MIN_LOGICAL 24

/* Shown = the WS_VISIBLE style bit. IsWindowVisible() also checks ancestors. */
static bool control_is_shown(HWND h)
{
    if (!h) return false;
    return (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
}

/* What a button's drawn face depends on: its size, whether it is on the band,
   enabled and hovered. Everything else is painted by the control itself. */
static int control_stamp(const UIBarControl* c)
{
    return (control_is_shown(c->_hwnd) ? 1 : 0)
         | (IsWindowEnabled(c->_hwnd) ? 2 : 0)
         | (c->_hot ? 4 : 0)
         | (c->_w << 8)
         | (c->_h << 20);
}

/* Sliders are track bars driven by their own TBM_* messages. The bar's model
   holds range and thumb at all times - the control may not exist yet - and is
   pushed into the control whenever the two disagree. */
static void slider_set(UIBarControl* c, int min, int max, int pos)
{
    app_assert(c != NULL);
    if (max < min) max = min;
    if (pos < min) pos = min;
    if (pos > max) pos = max;

    if (c->_configured && c->_min == min && c->_max == max && c->_pos == pos) return;

    int old_min = c->_configured ? c->_min : 0;
    int old_max = c->_configured ? c->_max : 0;

    c->_min = min;
    c->_max = max;
    c->_pos = pos;

    if (c->_hwnd) {
        /* The range widens before it narrows: a track bar rejects a minimum
           above its current maximum, and the other way round. */
        if (min < old_min) SendMessageW(c->_hwnd, TBM_SETRANGEMIN, TRUE, (LPARAM)min);
        if (max > old_max) SendMessageW(c->_hwnd, TBM_SETRANGEMAX, TRUE, (LPARAM)max);
        if (min > old_min) SendMessageW(c->_hwnd, TBM_SETRANGEMIN, TRUE, (LPARAM)min);
        if (max < old_max) SendMessageW(c->_hwnd, TBM_SETRANGEMAX, TRUE, (LPARAM)max);
        SendMessageW(c->_hwnd, TBM_SETPOS,   TRUE, (LPARAM)pos);
    }

    c->_configured = true;
}

/* Does the config rule allow the bar with the media the user is looking at? */
static bool config_allows_bar(const UIBar* bar)
{
    switch (config()->bar_visibility) {
        case BAR_NEVER:            return false;
        case BAR_ALWAYS:           return true;
        default:                   /* BAR_VIDEO_ANIMATION */
            /* Nothing on screen yet: the bar is the shell of the window. */
            Render* r = window_render(bar->_owner_window);
            Media* item = render_media(r);
            if (!item || !media_item_present(item)) return true;
            return media_is_animated(item);
    }
}

/* The playback object of the media on screen, NULL when there is none or it is
   not a video. */
static Video* bar_video(UIBar* bar)
{
    Media* item = render_media(window_render(bar->_owner_window));
    return item ? media_video(item) : NULL;
}

bool ui_bar_is_visible(UIBar* bar)
{
    return bar->_master_visible && config_allows_bar(bar);
}

/* The media on screen has a volume to set when it is a video with a sound
   stream: the control follows the item, not whatever played before it. */
bool ui_bar_has_audio(UIBar* bar)
{
    app_assert(bar != NULL);

    Video* video = bar_video(bar);
    return video != NULL && video_has_audio(video);
}

/* A new item starts its seek bar at the first frame. */
void ui_bar_restart_play_state(UIBar* bar)
{
    bar->_controls[SLOT_SEEK]._pos = 0;
}

int ui_bar_height(UIBar* bar)
{
    if (!ui_bar_is_visible(bar)) return 0;
    return dpi_scale(config()->bar_height, window_dpi(bar->_owner_window));
}

/* A window smaller than the band still renders: the band is clamped instead
   of drawn outside the client area. */
int ui_bar_band_height(UIBar* bar, int client_h)
{
    int h = ui_bar_height(bar);
    if (h > client_h) h = client_h;
    return h < 0 ? 0 : h;
}

int ui_bar_band_top(UIBar* bar, int client_h)
{
    int band = ui_bar_band_height(bar, client_h);
    if (band <= 0) return -1;
    return client_h - band;
}

void ui_bar_set_visible(UIBar* bar, bool visible)
{
    bar->_master_visible = visible;
}

/* The master switch alone, without the config rule or media kind: fullscreen
   saves and restores this, so a temporary hide cannot overwrite the rule. */
bool ui_bar_master_visible(UIBar* bar)
{
    return bar->_master_visible;
}

/* The play state is the media's own: playback owns it, everything else has
   nothing to play. */
bool ui_bar_playing(UIBar* bar)
{
    Media* item = render_media(window_render(bar->_owner_window));
    if (!item) return false;
    switch (media_kind(item)) {
        case KIND_IMAGE: {
            Anim* anim = media_anim(item);
            return anim && anim_playing(anim);
        }
        case KIND_VIDEO: {
            Video* video = media_video(item);
            return video && video_playing(video);
        }
        default:        return false;   /* text, stills, nothing loaded      */
    }
}

/* Only media whose frames can be started and stopped is playable. */
bool ui_bar_playable(UIBar* bar)
{
    Media* item = render_media(window_render(bar->_owner_window));
    if (!item) return false;

    Video* video = media_video(item);
    if (video) return video_ready(video) && !video_failed(video);

    return media_is_animated(item) && anim_playable(media_anim(item));
}

bool ui_bar_toggle_play_pause(UIBar* bar)
{
    if (!ui_bar_playable(bar)) return false;

    Media* item = render_media(window_render(bar->_owner_window));
    Video* video = media_video(item);
    if (video) {
        video_toggle(video);
        return video_playing(video);
    }

    Anim* anim = media_anim(item);
    anim_toggle(anim);
    return anim_playing(anim);
}

void ui_bar_set_seek_range(UIBar* bar, int min_pos, int max_pos)
{
    /* A reversed range is normalised. */
    if (max_pos < min_pos) { int t = min_pos; min_pos = max_pos; max_pos = t; }

    UIBarControl* s = &bar->_controls[SLOT_SEEK];
    slider_set(s, min_pos, max_pos, s->_pos);

    /* A video's range counts milliseconds: a line is a tenth of a second, a page
       a whole one. An animation's range counts frames, where the default of 1
       already fits. */
    if (s->_hwnd && bar_video(bar)) {
        SendMessageW(s->_hwnd, TBM_SETLINESIZE, TRUE, 100);
        SendMessageW(s->_hwnd, TBM_SETPAGESIZE, TRUE, 1000);
    }
}

void ui_bar_set_seek(UIBar* bar, int pos)
{
    UIBarControl* s = &bar->_controls[SLOT_SEEK];
    slider_set(s, s->_min, s->_max, pos);
}

void ui_bar_set_volume(UIBar* bar, int percent)     /* 0..100 */
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    bar->_volume_muted = false;   /* an adjusted level is audible again */
    slider_set(&bar->_controls[SLOT_VOLUME], 0, 100, percent);

    /* The media on screen hears it, when it has sound. */
    Video* video = bar_video(bar);
    if (video) video_set_volume(video, percent);
}

/* Discrete volume actions: a step moves the thumb by UI_BAR_VOLUME_STEP percent,
   clamped to 0..100; mute silences the track, a second mute restores it. Both
   return the resulting volume. */
int ui_bar_volume_step(UIBar* bar, int delta_percent)
{
    ui_bar_set_volume(bar, ui_bar_volume(bar) + delta_percent);
    return ui_bar_effective_volume(bar);
}

int ui_bar_toggle_mute(UIBar* bar)
{
    bar->_volume_muted = !bar->_volume_muted;
    int level = ui_bar_effective_volume(bar);

    Video* video = bar_video(bar);
    if (video) video_set_volume(video, level);

    return level;
}

int  ui_bar_volume(UIBar* bar)             { return bar->_controls[SLOT_VOLUME]._pos; }
int  ui_bar_effective_volume(UIBar* bar)
{
    return bar->_volume_muted ? 0 : bar->_controls[SLOT_VOLUME]._pos;
}

/* The media decides which controls exist at all. */
static bool slot_wants(UIBar* bar, BarSlot slot)
{
    if (!ui_bar_is_visible(bar)) return false;

    Media* item = render_media(window_render(bar->_owner_window));

    switch (slot) {
        case SLOT_PREV:
        case SLOT_NEXT:
        case SLOT_FULLSCREEN:
            return true;
        case SLOT_PLAYPAUSE:
            return ui_bar_playable(bar);
        case SLOT_SEEK:
            return item && media_is_animated(item);
        case SLOT_ZOOMFIT:
        case SLOT_ZOOMIN:
        case SLOT_ZOOMOUT:
            /* Zooming a wall of text is meaningless: no zoom controls for it. */
            return item && media_kind(item) != KIND_TEXT;
        case SLOT_VOLUME:
            return ui_bar_has_audio(bar);
        default:
            return false;
    }
}

/* Prev/Next need a neighbour (vieworder.c decides, loop config included); zoom
   buttons need media that actually shows something. */
static bool slot_enabled(UIBar* bar, BarSlot slot)
{
    switch (slot) {
        case SLOT_PREV: return vo_has_prev(window_view_order(bar->_owner_window));
        case SLOT_NEXT: return vo_has_next(window_view_order(bar->_owner_window));
        case SLOT_ZOOMFIT:
        case SLOT_ZOOMIN:
        case SLOT_ZOOMOUT: {
            Media* item = render_media(window_render(bar->_owner_window));
            return item && media_can_display(item);
        }
        default:        return true;
    }
}

static void set_label(UIBarControl* c, const char* text)
{
    if (!c->_hwnd || !text) return;
    if (c->_label && strcmp(c->_label, text) == 0) return;
    free(c->_label);
    c->_label = heap_strdup(text);

    wchar_t* wide = wide_from_utf8(text);
    if (wide) {
        SendMessageW(c->_hwnd, WM_SETTEXT, 0, (WPARAM)wide);
        free(wide);
    }
}

/* The zoom button's label: the mode the media is in, or the percentage a wheel
   or +/- left behind. `scratch` holds a custom percentage. */
static const char* zoom_button_label(const UIBar* bar, char* scratch, size_t scratch_size)
{
    Media* item = render_media(window_render(bar->_owner_window));
    const Transform* view = item ? media_view(item) : NULL;
    if (!view) return "Fit";             /* nothing on screen: the button is disabled */
    switch (transform_mode(view)) {
        case ZOOM_FIT:     return "Fit";
        case ZOOM_FILL:    return "Fill";
        case ZOOM_HUNDRED: return "100%";
        case ZOOM_AUTO_FIT: return "Auto-fit";
        default:
            snprintf(scratch, scratch_size, "%d%%", transform_zoom_percent(view));
            return scratch;
        }
}

static void update_labels(UIBar* bar)
{
    char zoom_label[32];

    set_label(&bar->_controls[SLOT_PREV],      "Prev");
    set_label(&bar->_controls[SLOT_NEXT],      "Next");
    set_label(&bar->_controls[SLOT_FULLSCREEN],"Fullscreen");
    set_label(&bar->_controls[SLOT_PLAYPAUSE], ui_bar_playing(bar) ? "Pause" : "Play");
    set_label(&bar->_controls[SLOT_ZOOMFIT],
              zoom_button_label(bar, zoom_label, sizeof(zoom_label)));
    set_label(&bar->_controls[SLOT_ZOOMIN],    "+");
    set_label(&bar->_controls[SLOT_ZOOMOUT],   "-");
}

/* Subclasses of the stock control procs: they run for the instance recorded in
   each control window's GWLP_USERDATA. */
static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static LRESULT CALLBACK bar_slider_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

void ui_bar_init(UIBar* bar, Window* owner_window)
{
    app_assert(bar != NULL);
    app_assert(owner_window != NULL);

    /* The caller's storage: everything is decided here, nothing is inherited. */
    memset(bar, 0, sizeof(*bar));
    bar->_master_visible = true;
    bar->_owner_window   = owner_window;

    HWND parent = window_handle(owner_window);
    app_assert(parent != NULL);

    int dpi = (int)window_dpi(owner_window);
    int w   = dpi_scale(config()->button_w, dpi);
    int h   = dpi_scale(config()->button_h, dpi);

    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (c->_hwnd && IsWindow(c->_hwnd)) continue;   /* already created */

        c->_is_slider = (i == SLOT_SEEK || i == SLOT_VOLUME);
        c->_command   = CMD_NONE;
        c->_hot       = false;
        c->_x = c->_y = c->_w = c->_h = 0;
        c->_face_dc   = NULL;
        c->_face_bmp  = NULL;
        c->_face_w = c->_face_h = 0;
        c->_face_stamp = 0;

        c->_control_id = i + 1;   /* WM_COMMAND reports this id when it is clicked */

        if (c->_is_slider) {
            /* Both sliders are track bars: pressing anywhere on the track pulls
               the thumb to that spot and the control's own drag follows the
               pointer. */
            const DWORD style = WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS;

            c->_hwnd = CreateWindowExW(0, TRACKBAR_CLASSW, NULL, style,
                                       0, 0, w, h, parent,
                                       (HMENU)(UINT_PTR)c->_control_id, NULL, NULL);
            if (!c->_hwnd) {
                util_set_error("could not create a band control (error %lu)",
                               (unsigned long)GetLastError());
                continue;
            }
            /* The press of a click is retargeted onto the thumb (see
               slider_start_drag); everything else stays with the stock proc. */
            if (!bar->_stock_slider_proc)
                bar->_stock_slider_proc = (WNDPROC)GetWindowLongPtrW(c->_hwnd, GWLP_WNDPROC);
            SetWindowLongPtrW(c->_hwnd, GWLP_USERDATA, (LONG_PTR)bar);
            if (bar->_stock_slider_proc)
                SetWindowLongPtrW(c->_hwnd, GWLP_WNDPROC, (LONG_PTR)bar_slider_proc);

            /* Arrow keys step the volume by the same amount as the menu. */
            if (i == SLOT_VOLUME)
                SendMessageW(c->_hwnd, TBM_SETLINESIZE, (WPARAM)UI_BAR_VOLUME_STEP, 0);

            /* Whatever the media decided before the control existed is pushed
               into it now. */
            slider_set(c, c->_min, c->_max, c->_pos);
        } else {
            switch (i) {
                case SLOT_PREV:       c->_command = CMD_PREV;         break;
                case SLOT_NEXT:       c->_command = CMD_NEXT;         break;
                case SLOT_FULLSCREEN: c->_command = CMD_TOGGLE_FULLSCREEN; break;
                case SLOT_PLAYPAUSE:  c->_command = CMD_PLAY_PAUSE;   break;
                case SLOT_ZOOMFIT:    c->_command = CMD_ZOOM_CYCLE;   break;
                case SLOT_ZOOMIN:     c->_command = CMD_ZOOM_IN;      break;
                default:              c->_command = CMD_ZOOM_OUT;     break;
            }

            c->_hwnd = CreateWindowExW(0, L"BUTTON", L"",
                                       WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                       0, 0, w, h, parent,
                                       (HMENU)(UINT_PTR)c->_control_id, NULL, NULL);
            if (!c->_hwnd) {
                util_set_error("could not create a band control (error %lu)",
                               (unsigned long)GetLastError());
                continue;
            }
            /* Owner-drawn buttons do not track the pointer themselves; the hot
               state comes from a subclass of the stock BUTTON window proc. */
            if (!bar->_stock_button_proc)
                bar->_stock_button_proc = (WNDPROC)GetWindowLongPtrW(c->_hwnd, GWLP_WNDPROC);
            SetWindowLongPtrW(c->_hwnd, GWLP_USERDATA, (LONG_PTR)bar);
            if (bar->_stock_button_proc)
                SetWindowLongPtrW(c->_hwnd, GWLP_WNDPROC,
                                  (LONG_PTR)bar_button_proc);
        }
    }

    ui_bar_set_volume(bar, 100);
}

/* --------------------------------------------------------------------------
   Painting a button: Windows owns the control, the frame and glyph are drawn
   here. The face comes from the "Button" theme class in the control's state, the
   glyph from the command's icon in ink that reads against that face, dimmed when
   disabled. A button without a glyph still gets a plain face and frame.
   -------------------------------------------------------------------------- */

static UIBarControl* bar_find_by_hwnd(UIBar* bar, HWND h)
{
    if (!h) return NULL;
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (bar->_controls[i]._hwnd == h) return &bar->_controls[i];
    return NULL;
}

static UIBarControl* bar_slot_of_id(UIBar* bar, UINT control_id)
{
    if (control_id < 1 || control_id > (UINT)SLOT_COUNT) return NULL;
    return &bar->_controls[control_id - 1];
}

/* The instance a band control belongs to: recorded on the control's own window
   when the bar created it. */
static UIBar* bar_of_control_window(HWND hwnd)
{
    return (UIBar*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
}

/* The command a click on a bar control runs: nothing for a hidden or disabled
   slot, and nothing for an id that is not a bar slot. */
Command ui_bar_command_for_id(UIBar* bar, int control_id)
{
    UIBarControl* c = bar_slot_of_id(bar, (UINT)control_id);
    if (!c || !control_is_shown(c->_hwnd) || !IsWindowEnabled(c->_hwnd)) return CMD_NONE;
    return c->_command;
}

static HANDLE bar_theme(UIBar* bar)
{
    if (!bar->_theme)
        bar->_theme = OpenThemeData(window_handle(bar->_owner_window), L"Button");
    return bar->_theme;
}

static int button_theme_state(const UIBarControl* c, const DRAWITEMSTRUCT* dis)
{
    if (dis->itemState & (ODS_DISABLED | ODS_GRAYED)) return PBS_DISABLED;
    if (dis->itemState & ODS_SELECTED)                return PBS_PRESSED;
    if (c && c->_hot)                                 return PBS_HOT;
    return PBS_NORMAL;
}

/* The glyph of a button: centred, with margin_logical logical pixels clear of
   the frame. Returns false when the box is too small for a glyph. */
static bool glyph_box(const UIBar* bar, int w, int h, int* gx, int* gy, int* gs)
{
    int s = icon_square_size(w, h, BAR_ICON_MARGIN_LOGICAL,
                            window_dpi(bar->_owner_window));
    if (s <= 0) return false;
    if (gx) *gx = (w - s) / 2;
    if (gy) *gy = (h - s) / 2;
    if (gs) *gs = s;
    return true;
}

static void paint_button_face(UIBar* bar, HDC dc, const RECT* r, int state)
{
    HANDLE theme = bar_theme(bar);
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
static HDC button_face_dc(HDC target, UIBarControl* c, int w, int h)
{
    if (!c->_face_dc) c->_face_dc = CreateCompatibleDC(target);
    if (!c->_face_dc) return NULL;
    if (c->_face_bmp && c->_face_w == w && c->_face_h == h) return c->_face_dc;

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
    if (c->_face_bmp) DeleteObject(c->_face_bmp);
    c->_face_bmp = bmp;
    SelectObject(c->_face_dc, bmp);
    c->_face_w = w;
    c->_face_h = h;
    return c->_face_dc;
}

static void paint_button(UIBar* bar, HDC dc, int w, int h,
                         UIBarControl* c, const DRAWITEMSTRUCT* dis)
{
    RECT r = { 0, 0, w, h };
    int state = button_theme_state(c, dis);

    paint_button_face(bar, dc, &r, state);
    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dc, &r);

    int gx, gy, gs;
    if (c->_command != CMD_NONE && glyph_box(bar, w, h, &gx, &gy, &gs))
        icon_draw_contrast(dc, c->_command, gx, gy, gs,
                           state == PBS_DISABLED ? DISABLED_INK_DIM : 0);
}

void ui_bar_draw_item(UIBar* bar, const DRAWITEMSTRUCT* dis)
{
    app_assert(bar != NULL);
    app_assert(dis != NULL);
    if (dis->hDC == NULL) return;

    UIBarControl* c = bar_slot_of_id(bar, dis->CtlID);
    if (!c || c->_is_slider) return;

    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    HDC face = button_face_dc(dis->hDC, c, w, h);
    if (face) {
        paint_button(bar, face, w, h, c, dis);
        BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, face, 0, 0, SRCCOPY);
    } else {
        paint_button(bar, dis->hDC, w, h, c, dis);
    }
    c->_face_stamp = control_stamp(c);
}

/* An owner-drawn button has no built-in pointer tracking, so the hot state is
   recorded here and the face repainted when the pointer leaves. The second press
   of a double-click goes to the stock control as a plain press, so the button
   answers its release - never the press - with a click. */
static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    UIBar* bar = bar_of_control_window(hwnd);
    if (!bar || !bar->_stock_button_proc) return DefWindowProcW(hwnd, msg, wp, lp);

    /* The face is painted in one piece over the whole button. */
    if (msg == WM_ERASEBKGND) return 1;

    if (msg == WM_LBUTTONDBLCLK)
        return CallWindowProcW(bar->_stock_button_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);

    if (msg == WM_MOUSEMOVE) {
        UIBarControl* c = bar_find_by_hwnd(bar, hwnd);
        if (c && !c->_hot) {
            c->_hot = true;
            TRACKMOUSEEVENT tme;
            tme.cbSize      = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags     = TME_LEAVE;
            tme.hwndTrack   = hwnd;
            tme.dwHoverTime = HOVER_DEFAULT;
            TrackMouseEvent(&tme);
        }
    } else if (msg == WM_MOUSELEAVE) {
        UIBarControl* c = bar_find_by_hwnd(bar, hwnd);
        if (c && c->_hot) {
            c->_hot = false;
            RedrawWindow(hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }
    return CallWindowProcW(bar->_stock_button_proc, hwnd, msg, wp, lp);
}

/* A press on the track of a track bar pages the thumb instead of pulling it to
   the pointer. Starting the press on the thumb itself makes the drag follow the
   pointer, so the click lands where it was clicked. */
static void slider_start_drag(UIBar* bar, HWND hwnd, int x, int y)
{
    RECT thumb;
    SendMessageW(hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);

    LONG cx = thumb.left + (thumb.right - thumb.left) / 2;
    LONG cy = thumb.top  + (thumb.bottom - thumb.top)  / 2;

    CallWindowProcW(bar->_stock_slider_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, cy));
    CallWindowProcW(bar->_stock_slider_proc, hwnd, WM_MOUSEMOVE,   MK_LBUTTON, MAKELPARAM(x, y));
}

static LRESULT CALLBACK bar_slider_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    UIBar* bar = bar_of_control_window(hwnd);
    if (!bar || !bar->_stock_slider_proc) return DefWindowProcW(hwnd, msg, wp, lp);

    if (msg == WM_LBUTTONDOWN) {
        slider_start_drag(bar, hwnd, LOWORD(lp), HIWORD(lp));
        return 0;
    }
    return CallWindowProcW(bar->_stock_slider_proc, hwnd, msg, wp, lp);
}

/* --------------------------------------------------------------------------
   The seek bar is a track bar: the control moves its own thumb, the
   notifications land here. Holding the thumb pauses playback; releasing it
   restores the play state the drag interrupted.
   -------------------------------------------------------------------------- */

/* A video seek counts milliseconds, an animation seek counts frames. */
static void seek_media(Video* video, Anim* anim, int position)
{
    if (video) video_seek(video, position);
    else       anim_seek(anim, position);
}

/* The thumb position a WM_HSCROLL carries is the high word of wParam: 16 bits.
   A thumb past 65535 - a video longer than 65.5 seconds - arrives truncated, so
   the position is always read from the control itself. */
bool ui_bar_seek_scroll(UIBar* bar, int request)
{
    UIBarControl* s = &bar->_controls[SLOT_SEEK];
    Media* item = render_media(window_render(bar->_owner_window));
    Video* video = item ? media_video(item) : NULL;
    Anim* anim = video ? NULL : media_anim(item);
    if (!video && !anim) return false;

    int position = s->_hwnd ? (int)SendMessageW(s->_hwnd, TBM_GETPOS, 0, 0) : 0;

    switch (request) {
        /* The pointer dragged the thumb: the control already holds its position. */
        case TB_THUMBTRACK:
            if (!bar->_seek_dragging) {
                bar->_seek_dragging     = true;
                bar->_seek_drag_playing = video ? video_playing(video) : anim_playing(anim);
                if (video) video_set_playing(video, false);
                else       anim_set_playing(anim, false);
            }
            seek_media(video, anim, position);
            return true;

        case TB_THUMBPOSITION:
            seek_media(video, anim, position);
            return true;

        /* Line, page, Home and End are applied by the control itself. */
        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
            seek_media(video, anim, position);
            return true;

        case TB_ENDTRACK:
            if (bar->_seek_dragging) {
                bar->_seek_dragging = false;
                if (video) video_set_playing(video, bar->_seek_drag_playing);
                else       anim_set_playing(anim, bar->_seek_drag_playing);
            }
            SetFocus(window_handle(bar->_owner_window));   /* the keyboard shortcuts live there */
            return true;

        default:
            return false;
    }
}

/* The volume bar: the same notifications, no play state to hold. */
bool ui_bar_volume_scroll(UIBar* bar, int request, int position)
{
    switch (request) {
        case TB_THUMBTRACK:
        case TB_THUMBPOSITION:
            ui_bar_set_volume(bar, position);
            return true;

        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
            ui_bar_set_volume(bar, (int)SendMessageW(bar->_controls[SLOT_VOLUME]._hwnd, TBM_GETPOS, 0, 0));
            return true;

        default:
            return false;
    }
}

void ui_bar_repaint(UIBar* bar)
{
    for (int i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (!c->_hwnd || !control_is_shown(c->_hwnd)) continue;
        if (c->_is_slider) continue;   /* drawn by the system, not by us */

        int stamp = control_stamp(c);
        if (stamp == c->_face_stamp) continue;   /* nothing about it changed */
        c->_face_stamp = stamp;
        RedrawWindow(c->_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

static void hide_all_controls(UIBar* bar)
{
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (bar->_controls[i]._hwnd && control_is_shown(bar->_controls[i]._hwnd))
            ShowWindow(bar->_controls[i]._hwnd, SW_HIDE);
}

/* Laid out by the composite, so controls always match the band currently
   painted in the client area. */
int ui_bar_composite_band(UIBar* bar, int client_w, int client_h)
{
    int band_h   = ui_bar_band_height(bar, client_h);
    int band_top = band_h > 0 ? client_h - band_h : -1;

    if (band_top < 0) { hide_all_controls(bar); return -1; }

    int dpi = (int)window_dpi(bar->_owner_window);
    int bw  = dpi_scale(config()->button_w, dpi);
    int bh  = dpi_scale(config()->button_h, dpi);
    int pad = dpi_scale(config()->bar_pad, dpi);

    /* A control taller than the band cannot sit inside it: the band stays empty. */
    if (bh > band_h) { hide_all_controls(bar); return band_top; }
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
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) shown[i] = slot_wants(bar, i);

    /* Narrow windows shrink buttons first; when even the minimum width cannot
       hold every control, the ones at the end of the band are dropped. */
    for (;;) {
        int buttons = 0, slots = 0, sliders = 0;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i]) continue;
            ++slots;
            if (bar->_controls[i]._is_slider) ++sliders; else ++buttons;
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
        if (bar->_controls[i]._is_slider) ++slider_total; else ++buttons;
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
            if (!shown[i] || !bar->_controls[i]._is_slider) continue;
            slider_widths[i] = each;
            if (extra > 0) { slider_widths[i] += 1; --extra; }
        }
    }

    int band_y = band_top + (band_h - bh) / 2;

    int x = pad;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (!c->_hwnd) continue;

        if (!shown[i]) {
            if (control_is_shown(c->_hwnd)) ShowWindow(c->_hwnd, SW_HIDE);
            continue;
        }

        int w = c->_is_slider ? slider_widths[i] : bw;
        if (w < 1) w = 1;
        bool en = c->_is_slider ? true : slot_enabled(bar, i);

        /* Controls are moved or resized only when the geometry differs. */
        if (c->_x != x || c->_y != band_y || c->_w != w || c->_h != bh) {
            SetWindowPos(c->_hwnd, NULL, x, band_y, w, bh, SWP_NOZORDER);
            c->_x = x; c->_y = band_y; c->_w = w; c->_h = bh;
        }

        if (!control_is_shown(c->_hwnd)) ShowWindow(c->_hwnd, SW_SHOW);
        if (IsWindowEnabled(c->_hwnd) != en) EnableWindow(c->_hwnd, en);

        x += w + pad;
    }

    update_labels(bar);
    slider_set(&bar->_controls[SLOT_SEEK],   bar->_controls[SLOT_SEEK]._min,
                                 bar->_controls[SLOT_SEEK]._max,
                                 bar->_controls[SLOT_SEEK]._pos);
    slider_set(&bar->_controls[SLOT_VOLUME], 0, 100, bar->_controls[SLOT_VOLUME]._pos);

    return band_top;
}

HWND ui_bar_control(UIBar* bar, BarSlot slot)
{
    if (slot < 0 || slot >= SLOT_COUNT) return NULL;
    return bar->_controls[slot]._hwnd;
}

void ui_bar_fini(UIBar* bar)
{
    app_assert(bar != NULL);
    /* Destroying the parent window destroys its child controls, so only the
       objects this bar created itself need releasing. */
    for (int i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        free(c->_label);
        if (c->_face_bmp) DeleteObject(c->_face_bmp);
        if (c->_face_dc)  DeleteDC(c->_face_dc);
    }

    if (bar->_theme) CloseThemeData(bar->_theme);

    DBG_memset(bar, sizeof(UIBar));
}

#ifndef WITHOUT_TESTS
int test_ui_bar_seek_position(UIBar* bar) { return bar->_controls[SLOT_SEEK]._pos; }

bool test_ui_bar_volume_muted(UIBar* bar)  { return bar->_volume_muted; }

bool test_ui_bar_control_shown(UIBar* bar, BarSlot slot)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    return control_is_shown(bar->_controls[slot]._hwnd);
}

bool test_ui_bar_control_enabled(UIBar* bar, BarSlot slot)
{
    HWND h = ui_bar_control(bar, slot);
    return h && IsWindow(h) && IsWindowEnabled(h);
}

/* Where a control's glyph sits inside its own box, in device pixels. */
bool test_ui_bar_control_glyph(UIBar* bar, BarSlot slot, int* gx, int* gy, int* gs)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    UIBarControl* c = &bar->_controls[slot];
    if (!control_is_shown(c->_hwnd) || c->_is_slider) return false;
    return glyph_box(bar, c->_w, c->_h, gx, gy, gs);
}

bool test_ui_bar_control_geometry(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    UIBarControl* c = &bar->_controls[slot];
    if (!control_is_shown(c->_hwnd)) return false;
    if (x) *x = c->_x;
    if (y) *y = c->_y;
    if (w) *w = c->_w;
    if (h) *h = c->_h;
    return true;
}
#endif // !WITHOUT_TESTS

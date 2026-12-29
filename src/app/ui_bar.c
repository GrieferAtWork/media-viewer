#include "definc.h"
#include "application_windows.h"

#include "ui_bar.h"

#include <string.h>
#include <commctrl.h>
#include "dynlib/uxtheme.h"
#include "window.h"
#include "input.h"
#include "config.h"
#include "util.h"
#include "media.h"
#include "render.h"
#include "vieworder.h"
#include "transform.h"
#include "anim.h"
#include "video.h"
#include "ui_layer_menu.h"

/* --------------------------------------------------------------------------
 * The control bar: real GDI child windows (buttons, track bars), so accessibility
 * works and the harness can click them with BM_CLICK. Geometry comes from the app's Config,
 * scaled to the window's DPI. Controls are created once and laid out by each
 * composite pass. Buttons are BS_OWNERDRAW: the system owns the control, this
 * module paints its face, glyph or letters. Layout rules: doc/rendering.md.
 * -------------------------------------------------------------------------- */

/* Slider controls (the seek trackbar, the volume scroll bar) take at least this
 * much (logical) width; below it they are dropped from the band. */
#define SEEK_MIN_LOGICAL 24

/* Buttons are shrunk to fit a narrow window, but never below this (logical)
 * width: past it they are dropped from the band instead. */
#define BUTTON_MIN_LOGICAL 24

/* Clear space (logical px) between the time label's text and its frame. */
#define LABEL_PAD_LOGICAL 6

/* Sliders are track bars driven by their own TBM_* messages. The bar's model
 * holds range and thumb at all times - the control may not exist yet - and is
 * pushed into the control whenever the two disagree. */

/* A bar aligned to its far end counts a slider from that end: the control's
 * thumb sits at the near end when the model's value is at the far one. */
static int slider_display(const UIBarControl* c, int pos)
{
    return c->_mirrored ? c->_min + (c->_max - pos) : pos;
}

static int slider_model(const UIBarControl* c, int shown_pos)
{
    return c->_mirrored ? c->_min + (c->_max - shown_pos) : shown_pos;
}

static void slider_set(UIBar* bar, UIBarControl* c, int min, int max, int pos)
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
         * above its current maximum, and the other way round. */
        if (min < old_min) app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETRANGEMIN, TRUE, (LPARAM)min);
        if (max > old_max) app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETRANGEMAX, TRUE, (LPARAM)max);
        if (min > old_min) app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETRANGEMIN, TRUE, (LPARAM)min);
        if (max < old_max) app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETRANGEMAX, TRUE, (LPARAM)max);
        app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETPOS,   TRUE, (LPARAM)slider_display(c, pos));
    }

    c->_configured = true;
}

/* Does the config rule allow the bar with the media the user is looking at?
 * Fullscreen uses its own rule; both rules share the same three modes. */
static bool config_allows_bar(const UIBar* bar)
{
    const Config* cfg = window_config(bar->_owner_window);
    BarVisibility mode = window_is_fullscreen(bar->_owner_window)
                       ? cfg->fullscreen_bar_visibility
                       : cfg->bar_visibility;

    switch (mode) {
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
 * not a video. */
static Video* bar_video(UIBar* bar)
{
    Media* item = render_media(window_render(bar->_owner_window));
    return item ? media_video(item) : NULL;
}

/* Effective visibility: the config rule (fullscreen has its own) AND media kind. */
bool ui_bar_is_visible(UIBar* bar)
{
    return config_allows_bar(bar);
}

/* The media on screen has a volume to set when it is a video with a sound
 * stream: the control follows the item, not whatever played before it. */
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

int ui_bar_thickness(UIBar* bar)
{
    if (!ui_bar_is_visible(bar)) return 0;
    return dpi_scale(window_config(bar->_owner_window)->bar_thickness,
                     window_dpi(bar->_owner_window));
}

#ifndef WITHOUT_TESTS
bool test_ui_bar_is_vertical(UIBar* bar)
{
    app_assert(bar != NULL);
    BarPosition p = window_config(bar->_owner_window)->bar_position;
    return p == BAR_POS_LEFT || p == BAR_POS_RIGHT;
}
#endif // !WITHOUT_TESTS

/* The band clamped to the client area, and the display area left over for media. */
void ui_bar_band_rect(UIBar* bar, int client_w, int client_h, RECT* band, RECT* display)
{
    app_assert(bar != NULL);
    app_assert(band != NULL);
    app_assert(display != NULL);

    int cw = client_w > 0 ? client_w : 0;
    int ch = client_h > 0 ? client_h : 0;
    int thick = ui_bar_thickness(bar);

    if (thick <= 0 || cw <= 0 || ch <= 0) {
        *band = (RECT){0, 0, 0, 0};
        *display = (RECT){0, 0, cw, ch};
        return;
    }

    switch (window_config(bar->_owner_window)->bar_position) {
        case BAR_POS_TOP:
            if (thick > ch) thick = ch;
            *band    = (RECT){0, 0, cw, thick};
            *display = (RECT){0, thick, cw, ch};
            break;
        case BAR_POS_LEFT:
            if (thick > cw) thick = cw;
            *band    = (RECT){0, 0, thick, ch};
            *display = (RECT){thick, 0, cw, ch};
            break;
        case BAR_POS_RIGHT:
            if (thick > cw) thick = cw;
            *band    = (RECT){cw - thick, 0, cw, ch};
            *display = (RECT){0, 0, cw - thick, ch};
            break;
        default:   /* BAR_POS_BOTTOM */
            if (thick > ch) thick = ch;
            *band    = (RECT){0, ch - thick, cw, ch};
            *display = (RECT){0, 0, cw, ch - thick};
            break;
    }
}

bool ui_bar_band_contains(UIBar* bar, int x, int y, int client_w, int client_h)
{
    RECT band, display;
    ui_bar_band_rect(bar, client_w, client_h, &band, &display);
    return band.right > band.left && band.bottom > band.top &&
           x >= band.left && x < band.right && y >= band.top && y < band.bottom;
}

/* The play state is the media's own: playback owns it, everything else has
 * nothing to play. */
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
        default:        return false;   /* text, stills, nothing loaded */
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
    return ui_bar_set_playing(bar, !ui_bar_playing(bar));
}

/* Start or stop the run of the media on screen; false when there is nothing to
 * play. Returns the play state afterwards. */
bool ui_bar_set_playing(UIBar* bar, bool playing)
{
    if (!ui_bar_playable(bar)) return false;

    Media* item = render_media(window_render(bar->_owner_window));
    Video* video = media_video(item);
    if (video) {
        video_set_playing(video, playing);
        return video_playing(video);
    }

    Anim* anim = media_anim(item);
    anim_set_playing(anim, playing);
    return anim_playing(anim);
}

void ui_bar_set_seek_range(UIBar* bar, int min_pos, int max_pos)
{
    /* A reversed range is normalised. */
    if (max_pos < min_pos) { int t = min_pos; min_pos = max_pos; max_pos = t; }

    UIBarControl* s = &bar->_controls[SLOT_SEEK];
    slider_set(bar, s, min_pos, max_pos, s->_pos);

    /* A video's range counts milliseconds: a line is a tenth of a second, a page
     * a whole one. An animation's range counts frames, where the default of 1
     * already fits. */
    if (s->_hwnd && bar_video(bar)) {
        app_SendMessageW(window_app(bar->_owner_window), s->_hwnd, TBM_SETLINESIZE, TRUE, 100);
        app_SendMessageW(window_app(bar->_owner_window), s->_hwnd, TBM_SETPAGESIZE, TRUE, 1000);
    }
}

void ui_bar_set_seek(UIBar* bar, int pos)
{
    UIBarControl* s = &bar->_controls[SLOT_SEEK];
    slider_set(bar, s, s->_min, s->_max, pos);
}

void ui_bar_set_volume(UIBar* bar, int percent)     /* 0..100 */
{
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    bar->_volume_muted = false;   /* an adjusted level is audible again */
    slider_set(bar, &bar->_controls[SLOT_VOLUME], 0, 100, percent);

    /* The media on screen hears it, when it has sound. */
    Video* video = bar_video(bar);
    if (video) video_set_volume(video, percent);
}

/* Discrete volume actions: a step moves the thumb by UI_BAR_VOLUME_STEP percent,
 * clamped to 0..100; mute silences the track, a second mute restores it. Both
 * return the resulting volume. */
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

/* --------------------------------------------------------------------------
 * The time label: the lettered control beside the seek bar. An animation reads
 * "frame / total frames" with 1-based frame numbers, the frame padded to the
 * width of the total so the label never changes length mid-run. Anything else
 * reads "mm:ss / mm:ss". Before the slash sits the current position or, marked
 * with a leading '-', what the run still has, whichever `time-label-mode` selects.
 * Nothing playable, no label.
 * -------------------------------------------------------------------------- */

/* The label's text for the media on screen. */
static void time_label_text(UIBar* bar, char* out, size_t out_size)
{
    app_assert(out != NULL);
    app_assert(out_size > 0);

    Media* item  = render_media(window_render(bar->_owner_window));
    Video* video = item ? media_video(item) : NULL;
    Anim*  anim  = video ? NULL : (item ? media_anim(item) : NULL);

    bool remaining = (window_config(bar->_owner_window)->time_label_mode == TIME_LABEL_REMAINING);

    if (anim) {
        int total = anim_frame_count(anim);
        if (total < 0) total = 0;

        int frame = anim_current_frame(anim) + 1;
        if (frame < 1)   frame = 1;
        if (frame > total) frame = total;

        int first = remaining ? total - frame : frame;
        if (first < 0) first = 0;

        int digits = 1;
        for (int t = total / 10; t > 0; t /= 10) ++digits;

        snprintf(out, out_size, "%s%0*d / %d", remaining ? "-" : "", digits, first, total);
        return;
    }

    int at_ms = 0, total_ms = 0;
    if (video) {
        at_ms    = video_position_ms(video);
        total_ms = video_duration_ms(video);
    }

    if (total_ms < 0) total_ms = 0;

    int first = remaining ? total_ms - at_ms : at_ms;
    if (first < 0) first = 0;

    snprintf(out, out_size, "%s%02d:%02d / %02d:%02d",
             remaining ? "-" : "",
             first / 60000, (first / 1000) % 60,
             total_ms / 60000, (total_ms / 1000) % 60);
}

void ui_bar_toggle_time_mode(UIBar* bar)
{
    app_assert(bar != NULL);

    bool showing_current = (window_config(bar->_owner_window)->time_label_mode == TIME_LABEL_CURRENT);
    config_set(window_config(bar->_owner_window), "time-label-mode",
               showing_current ? "remaining" : "current");

    /* The label is lettered, so the band has to be laid out again. */
    ui_invalidate(window_render(bar->_owner_window));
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
        case SLOT_TIME:
            /* A run with a length to show: a multi-resolution icon has a seek
             * bar for its entries but nothing that plays. */
            return ui_bar_playable(bar);
        case SLOT_ZOOMFIT:
        case SLOT_ZOOMIN:
        case SLOT_ZOOMOUT:
            /* Zooming a wall of text is meaningless: no zoom controls for it. */
            return item && media_kind(item) != KIND_TEXT;
        case SLOT_VOLUME:
            return ui_bar_has_audio(bar);
        case SLOT_LAYERS:
            /* Only media whose picture is built from layers has a layer list. */
            return item && media_layer_count(item) > 0;
        default:
            return false;
    }
}

/* Prev/Next need a neighbour (vieworder.c decides, loop config included); zoom
 * buttons need media that actually shows something. */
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

static void set_label(UIBar* bar, UIBarControl* c, const char* text)
{
    if (!c->_hwnd || !text) return;
    if (c->_label && strcmp(c->_label, text) == 0) return;
    free(c->_label);
    c->_label = heap_strdup(text);

    unsigned int hash = 0;
    for (const char* p = c->_label; p && *p; ++p) hash = hash * 131u + (unsigned char)*p;
    c->_label_hash = hash;

    wchar_t* wide = wide_from_utf8(text);
    if (wide) {
        app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, WM_SETTEXT, 0, (WPARAM)wide);
        free(wide);
    }
}

/* The zoom button's label: the mode the media is in, or the percentage a wheel
 * or +/- left behind. `scratch` holds a custom percentage. */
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

    set_label(bar, &bar->_controls[SLOT_PREV],      "Prev");
    set_label(bar, &bar->_controls[SLOT_NEXT],      "Next");
    set_label(bar, &bar->_controls[SLOT_FULLSCREEN],"Fullscreen");
    set_label(bar, &bar->_controls[SLOT_PLAYPAUSE], ui_bar_playing(bar) ? "Pause" : "Play");
    set_label(bar, &bar->_controls[SLOT_ZOOMFIT],
              zoom_button_label(bar, zoom_label, sizeof(zoom_label)));
    set_label(bar, &bar->_controls[SLOT_ZOOMIN],    "+");
    set_label(bar, &bar->_controls[SLOT_ZOOMOUT],   "-");
    set_label(bar, &bar->_controls[SLOT_LAYERS],    "Layers");
}

/* Subclasses of the stock control procs: they run for the instance recorded in
 * each control window's GWLP_USERDATA. */
static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);
static LRESULT CALLBACK bar_slider_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* Create (or recreate) a slot's track bar: horizontal along a top/bottom bar,
 * vertical along a side bar. The old control is destroyed when its orientation
 * no longer matches the bar. */
static void create_band_slider(UIBar* bar, UIBarControl* c, HWND parent,
                               int w, int h, bool vertical)
{
    const DWORD style = WS_CHILD | WS_VISIBLE |
                        (vertical ? TBS_VERT : TBS_HORZ) | TBS_NOTICKS;

    c->_hwnd = app_CreateWindowExW(window_app(bar->_owner_window), 0, TRACKBAR_CLASSW, NULL, style,
                               0, 0, w, h, parent,
                               (HMENU)(UINT_PTR)c->_control_id, NULL, NULL);
    if (!c->_hwnd) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create a band control (error %s)", why);
        free(why);
        return;
    }
    /* The press of a click is retargeted onto the thumb (see
     * slider_start_drag); everything else stays with the stock proc. */
    if (!bar->_stock_slider_proc)
        bar->_stock_slider_proc = (WNDPROC)app_GetWindowLongPtrW(window_app(bar->_owner_window), c->_hwnd, GWLP_WNDPROC);
    gle_warnif(!app_SetWindowLongPtrW(window_app(bar->_owner_window), c->_hwnd, GWLP_USERDATA, (LONG_PTR)bar));
    if (bar->_stock_slider_proc)
        gle_warnif(!app_SetWindowLongPtrW(window_app(bar->_owner_window), c->_hwnd, GWLP_WNDPROC, (LONG_PTR)bar_slider_proc));

    c->_vertical = vertical;
    c->_configured = false;

    /* Arrow keys step the volume by the same amount as the menu. */
    if (c->_control_id == UI_BAR_CONTROL_ID(SLOT_VOLUME))
        app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETLINESIZE, (WPARAM)UI_BAR_VOLUME_STEP, 0);

    /* A video seek counts milliseconds: a line is a tenth of a second, a page a
     * whole one. */
    if (c->_control_id == UI_BAR_CONTROL_ID(SLOT_SEEK) && bar_video(bar)) {
        app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETLINESIZE, TRUE, 100);
        app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETPAGESIZE, TRUE, 1000);
    }

    /* Whatever the media decided before the control existed is pushed into it. */
    slider_set(bar, c, c->_min, c->_max, c->_pos);
}

void ui_bar_init(UIBar* bar, Window* owner_window)
{
    app_assert(bar != NULL);
    app_assert(owner_window != NULL);

    /* The caller's storage: everything is decided here, nothing is inherited. */
    memset(bar, 0, sizeof(*bar));
    bar->_owner_window   = owner_window;

    HWND parent = window_handle(owner_window);
    app_assert(parent != NULL);

    int dpi = (int)window_dpi(owner_window);
    const Config* cfg = window_config(bar->_owner_window);
    int w   = dpi_scale(cfg->button_w, dpi);
    int h   = dpi_scale(cfg->button_h, dpi);

    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (c->_hwnd && app_IsWindow(window_app(bar->_owner_window), c->_hwnd)) continue;   /* already created */

        c->_is_slider = (i == SLOT_SEEK || i == SLOT_VOLUME);
        c->_is_text   = (i == SLOT_TIME);
        c->_command   = CMD_NONE;
        c->_hot       = false;
        c->_x = c->_y = c->_w = c->_h = 0;
        c->_label_hash = 0;
        c->_face_dc   = NULL;
        c->_face_bmp  = NULL;
        c->_face_w = c->_face_h = 0;
        c->_face_stamp = 0;

        c->_control_id = i + 1;   /* WM_COMMAND reports this id when it is clicked */

        if (c->_is_slider) {
            /* Both sliders are track bars: pressing anywhere on the track pulls
             * the thumb to that spot and the control's own drag follows the
             * pointer. */
            create_band_slider(bar, c, parent, w, h,
                               window_config(bar->_owner_window)->bar_position == BAR_POS_LEFT ||
                               window_config(bar->_owner_window)->bar_position == BAR_POS_RIGHT);
            if (!c->_hwnd) continue;
        } else {
            switch (i) {
                case SLOT_PREV:       c->_command = CMD_PREV;         break;
                case SLOT_NEXT:       c->_command = CMD_NEXT;         break;
                case SLOT_FULLSCREEN: c->_command = CMD_TOGGLE_FULLSCREEN; break;
                case SLOT_PLAYPAUSE:  c->_command = CMD_PLAY_PAUSE;   break;
                case SLOT_TIME:       c->_command = CMD_TIME_LABEL_MODE; break;
                case SLOT_ZOOMFIT:    c->_command = CMD_ZOOM_CYCLE;   break;
                case SLOT_ZOOMIN:     c->_command = CMD_ZOOM_IN;      break;
                case SLOT_ZOOMOUT:    c->_command = CMD_ZOOM_OUT;     break;
                case SLOT_LAYERS:     c->_command = CMD_LAYERS;       break;
                default:              c->_command = CMD_NONE;         break;
            }

            c->_hwnd = app_CreateWindowExW(window_app(bar->_owner_window), 0, L"BUTTON", L"",
                                       WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                       0, 0, w, h, parent,
                                       (HMENU)(UINT_PTR)c->_control_id, NULL, NULL);
            if (!c->_hwnd) {
                char* why = win_error_text(GetLastError());
                util_set_error("could not create a band control (error %s)", why);
                free(why);
                continue;
            }
            /* Owner-drawn buttons do not track the pointer themselves; the hot
             * state comes from a subclass of the stock BUTTON window proc. */
            if (!bar->_stock_button_proc)
                bar->_stock_button_proc = (WNDPROC)app_GetWindowLongPtrW(window_app(bar->_owner_window), c->_hwnd, GWLP_WNDPROC);
            gle_warnif(!app_SetWindowLongPtrW(window_app(bar->_owner_window), c->_hwnd, GWLP_USERDATA, (LONG_PTR)bar));
            if (bar->_stock_button_proc)
                gle_warnif(!app_SetWindowLongPtrW(window_app(bar->_owner_window), c->_hwnd, GWLP_WNDPROC,
                                             (LONG_PTR)bar_button_proc));
        }
    }

    ui_bar_set_volume(bar, 100);
}

/* --------------------------------------------------------------------------
 * Painting a button: Windows owns the control, the frame and glyph are drawn
 * here. The face comes from the "Button" theme class in the control's state, the
 * glyph from the command's icon in ink that reads against that face, dimmed when
 * disabled. A button without a glyph still gets a plain face and frame.
 * -------------------------------------------------------------------------- */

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
 * when the bar created it. */
static UIBar* bar_of_control_window(HWND hwnd)
{
    return (UIBar*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
}

/* The command a click on a bar control runs: nothing for a hidden or disabled
 * slot, and nothing for an id that is not a bar slot. */
Command ui_bar_command_for_id(UIBar* bar, int control_id)
{
    UIBarControl* c = bar_slot_of_id(bar, (UINT)control_id);
    if (!c || !control_is_shown(c->_hwnd) || !app_IsWindowEnabled(window_app(bar->_owner_window), c->_hwnd)) return CMD_NONE;
    return c->_command;
}

bool ui_bar_control_box(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h)
{
    app_assert(bar != NULL);
    if (slot < 0 || slot >= SLOT_COUNT) return false;

    const UIBarControl* c = &bar->_controls[slot];
    if (!control_is_shown(c->_hwnd)) return false;

    if (x) *x = c->_x;
    if (y) *y = c->_y;
    if (w) *w = c->_w;
    if (h) *h = c->_h;
    return true;
}

/* An owner-drawn button has no built-in pointer tracking, so the hot state is
 * recorded here and the face repainted when the pointer leaves. The second press
 * of a double-click goes to the stock control as a plain press, so the button
 * answers its release - never the press - with a click. */
static LRESULT CALLBACK bar_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    UIBar* bar = bar_of_control_window(hwnd);
    if (!bar || !bar->_stock_button_proc) return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    /* The face is painted in one piece over the whole button. */
    if (msg == WM_ERASEBKGND) return 1;

    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        LayerMenu* list = window_layer_menu(bar->_owner_window);
        UIBarControl* c = bar_find_by_hwnd(bar, hwnd);

        if (c && c->_command == CMD_LAYERS &&
            control_is_shown(c->_hwnd) && app_IsWindowEnabled(window_app(bar->_owner_window), c->_hwnd)) {
            /* The press toggles the list. Opening it hands the press to the list:
             * the pointer carries it onto an entry and releases there. The window
             * takes the capture, so the pointer keeps reporting moves over the list. */
            bool held = !layer_menu_is_open(list);
            layer_menu_toggle(list, c->_x + LOWORD(lp), c->_y + HIWORD(lp), held);
            if (held) {
                HWND parent = window_handle(bar->_owner_window);
                if (parent) gle_warnif(!app_SetCapture(window_app(bar->_owner_window), parent));
            }
            return 0;
        }

        /* A press on any other control is a click outside the list. */
        if (layer_menu_is_open(list)) layer_menu_close(list);

        if (msg == WM_LBUTTONDBLCLK)
            return app_CallWindowProcW(window_app(bar->_owner_window), bar->_stock_button_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);
    }

    /* The middle button on the layer button puts every layer back to the
     * visibility the file gives it. */
    if (msg == WM_MBUTTONDOWN) {
        UIBarControl* c = bar_find_by_hwnd(bar, hwnd);
        if (c && c->_command == CMD_LAYERS &&
            control_is_shown(c->_hwnd) && app_IsWindowEnabled(window_app(bar->_owner_window), c->_hwnd)) {
            layer_menu_close(window_layer_menu(bar->_owner_window));
            input_execute_command(bar->_owner_window, CMD_RESET_LAYERS);
            return 0;
        }
    }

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
            app_RedrawWindow(window_app(bar->_owner_window), hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
        }
    }
    return app_CallWindowProcW(window_app(bar->_owner_window), bar->_stock_button_proc, hwnd, msg, wp, lp);
}

/* A press on the track of a track bar pages the thumb instead of pulling it to
 * the pointer. Starting the press on the thumb itself makes the drag follow the
 * pointer, so the click lands where it was clicked. That grab press reports
 * TB_THUMBTRACK at the position the thumb already holds: it is marked as the
 * grab's so the media is not seeked back to where it is. */
static void slider_start_drag(UIBar* bar, HWND hwnd, int x, int y)
{
    RECT thumb;
    app_SendMessageW(window_app(bar->_owner_window), hwnd, TBM_GETTHUMBRECT, 0, (LPARAM)&thumb);

    LONG cx = thumb.left + (thumb.right - thumb.left) / 2;
    LONG cy = thumb.top  + (thumb.bottom - thumb.top)  / 2;

    bar->_slider_grab = true;
    app_CallWindowProcW(window_app(bar->_owner_window), bar->_stock_slider_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(cx, cy));
    bar->_slider_grab = false;

    app_CallWindowProcW(window_app(bar->_owner_window), bar->_stock_slider_proc, hwnd, WM_MOUSEMOVE,   MK_LBUTTON, MAKELPARAM(x, y));
}

static LRESULT CALLBACK bar_slider_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    UIBar* bar = bar_of_control_window(hwnd);
    if (!bar || !bar->_stock_slider_proc)
        return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    /* A double-click is a press as well: the thumb is grabbed again. */
    if (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONDBLCLK) {
        LayerMenu* list = window_layer_menu(bar->_owner_window);
        if (layer_menu_is_open(list)) layer_menu_close(list);
        slider_start_drag(bar, hwnd, LOWORD(lp), HIWORD(lp));
        return 0;
    }
    return app_CallWindowProcW(window_app(bar->_owner_window), bar->_stock_slider_proc, hwnd, msg, wp, lp);
}

/* --------------------------------------------------------------------------
 * The seek bar is a track bar: the control moves its own thumb, the
 * notifications land here. Holding the thumb pauses playback; releasing it
 * restores the play state the drag interrupted.
 * -------------------------------------------------------------------------- */

/* The thumb position a WM_HSCROLL carries is the high word of wParam: 16 bits.
 * A thumb past 65535 - a video longer than 65.5 seconds - arrives truncated, so
 * the position is always read from the control itself. */
bool ui_bar_seek_scroll(UIBar* bar, int request)
{
    UIBarControl* s = &bar->_controls[SLOT_SEEK];
    Media* item = render_media(window_render(bar->_owner_window));
    if (!item || media_position_ms(item) < 0) return false;

    int position = s->_hwnd ? (int)app_SendMessageW(window_app(bar->_owner_window), s->_hwnd, TBM_GETPOS, 0, 0) : 0;
    position = slider_model(s, position);

    switch (request) {
        /* The pointer dragged the thumb: the control already holds its position. */
        case TB_THUMBTRACK:
            if (!bar->_seek_dragging) {
                bar->_seek_dragging     = true;
                bar->_seek_drag_playing = ui_bar_playing(bar);
                ui_bar_set_playing(bar, false);
            }
            if (!bar->_slider_grab) media_seek(item, position);
            return true;

        case TB_THUMBPOSITION:
            if (!bar->_slider_grab) media_seek(item, position);
            return true;

        /* Line, page, Home and End are applied by the control itself. */
        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
            if (!bar->_slider_grab) media_seek(item, position);
            return true;

        case TB_ENDTRACK:
            if (bar->_seek_dragging) {
                bar->_seek_dragging = false;
                ui_bar_set_playing(bar, bar->_seek_drag_playing);
            }
            gle_warnif(!app_SetFocus(window_app(bar->_owner_window), window_handle(bar->_owner_window)));   /* the keyboard shortcuts live there */
            return true;

        default:
            return false;
    }
}

/* The volume bar: the same notifications, no play state to hold. */
bool ui_bar_volume_scroll(UIBar* bar, int request, int position)
{
    UIBarControl* v = &bar->_controls[SLOT_VOLUME];

    /* The grab press reports the level the thumb already holds. */
    if (bar->_slider_grab) return true;

    switch (request) {
        case TB_THUMBTRACK:
        case TB_THUMBPOSITION:
            ui_bar_set_volume(bar, slider_model(v, position));
            return true;

        case TB_LINEUP:
        case TB_LINEDOWN:
        case TB_PAGEUP:
        case TB_PAGEDOWN:
        case TB_TOP:
        case TB_BOTTOM:
            ui_bar_set_volume(bar, slider_model(v, (int)app_SendMessageW(window_app(bar->_owner_window), v->_hwnd, TBM_GETPOS, 0, 0)));
            return true;

        default:
            return false;
    }
}

static void hide_all_controls(UIBar* bar)
{
    for (int i = 0; i < SLOT_COUNT; ++i)
        if (bar->_controls[i]._hwnd && control_is_shown(bar->_controls[i]._hwnd))
            app_ShowWindow(window_app(bar->_owner_window), bar->_controls[i]._hwnd, SW_HIDE);
}

/* Laid out by the composite, so controls always match the band currently
 * painted in the client area. */
void ui_bar_composite_band(UIBar* bar, int client_w, int client_h, BarAreas* areas)
{
    app_assert(bar != NULL);
    app_assert(areas != NULL);

    ui_bar_band_rect(bar, client_w, client_h, &areas->band, &areas->display);
    areas->client_w = client_w;
    areas->client_h = client_h;

    if (areas->band.right <= areas->band.left || areas->band.bottom <= areas->band.top) {
        hide_all_controls(bar);
        return;
    }

    int dpi = (int)window_dpi(bar->_owner_window);
    const Config* cfg = window_config(bar->_owner_window);
    BarPosition pos = cfg->bar_position;
    bool vertical = (pos == BAR_POS_LEFT || pos == BAR_POS_RIGHT);
    bool from_end = (cfg->bar_align == BAR_ALIGN_END);

    /* The button box is always width x height, whichever way the bar runs. */
    int bw  = dpi_scale(cfg->button_w, dpi);
    int bh  = dpi_scale(cfg->button_h, dpi);
    int pad = dpi_scale(cfg->bar_pad, dpi);

    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;

    int along  = vertical ? bh : bw;   /* a control's extent along the bar */
    int across = vertical ? bw : bh;   /* its extent across the bar */

    int min_bw = dpi_scale(BUTTON_MIN_LOGICAL, dpi);
    int min_slider = dpi_scale(SEEK_MIN_LOGICAL, dpi);
    if (min_bw < 1) min_bw = 1;
    if (min_slider < 1) min_slider = 1;

    int axis  = vertical ? client_h : client_w;
    int thick = vertical ? areas->band.right - areas->band.left
                         : areas->band.bottom - areas->band.top;

    int inner = axis - 2 * pad;
    if (inner < 1) inner = 1;
    if (along > inner) along = inner;

    /* A bar filled from its far end counts its sliders from that end too, and a
     * side bar's track bars run along the bar. */
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (!c->_is_slider) continue;
        if (c->_mirrored != from_end) {
            c->_mirrored = from_end;
            if (c->_hwnd)
                app_SendMessageW(window_app(bar->_owner_window), c->_hwnd, TBM_SETPOS, TRUE, (LPARAM)slider_display(c, c->_pos));
        }
        if (!c->_hwnd || c->_vertical == vertical) continue;
        gle_warnif(!app_DestroyWindow(window_app(bar->_owner_window), c->_hwnd));
        c->_hwnd = NULL;
        c->_configured = false;
        create_band_slider(bar, c, window_handle(bar->_owner_window), bw, bh, vertical);
    }

    bool shown[SLOT_COUNT];
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) shown[i] = slot_wants(bar, i);

    /* The time label keeps the length of its lettering; the buttons share the
     * rest. Rotated for a side bar, that length is still the width of the text. */
    char   label_text[64];
    int    label_w = 0;
    if (shown[SLOT_TIME]) {
        time_label_text(bar, label_text, sizeof(label_text));
        set_label(bar, &bar->_controls[SLOT_TIME], label_text);
        label_w = ui_bar_label_text_width(bar, label_text)
                + 2 * dpi_scale(LABEL_PAD_LOGICAL, dpi);
        if (label_w < min_bw) label_w = min_bw;
    }

    /* Narrow windows shrink buttons first; when even the minimum length cannot
     * hold every control, the ones at the end of the band are dropped. */
    for (;;) {
        int buttons = 0, slots = 0, sliders = 0;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i]) continue;
            ++slots;
            if (bar->_controls[i]._is_slider)      ++sliders;
            else if (i != SLOT_TIME)               ++buttons;
        }
        if (!slots) break;

        /* The layer button stands at the far end of the band, kept apart from
         * the controls that fill it. */
        int gap   = shown[SLOT_LAYERS] ? dpi_scale(UI_BAR_LAYER_GAP_LOGICAL, dpi) : 0;
        int pads  = pad * (slots - 1);
        int taken = pads + label_w + gap;
        if (buttons > 0) {
            int fit = (inner - taken - min_slider * sliders) / buttons;
            if (fit >= along) break;          /* everything fits as configured */
            if (fit >= min_bw) { along = fit; break; }
        } else if (inner - taken >= min_slider * sliders) {
            break;
        }

        for (int i = SLOT_COUNT - 1; i >= 0; --i) {
            if (!shown[i]) continue;
            shown[i] = false;
            if (i == SLOT_TIME) label_w = 0;
            break;
        }
    }

    int buttons = 0, slots = 0, slider_total = 0;
    for (int i = 0; i < SLOT_COUNT; ++i) {
        if (!shown[i]) continue;
        ++slots;
        if (bar->_controls[i]._is_slider) ++slider_total;
        else if (i != SLOT_TIME)          ++buttons;
    }

    int fixed = buttons * along + label_w + (slots > 0 ? pad * (slots - 1) : 0);
    int leftover = inner - fixed;
    if (leftover < 0) leftover = 0;

    int slider_lens[SLOT_COUNT];
    memset(slider_lens, 0, sizeof(slider_lens));
    if (slider_total > 0) {
        int each = leftover / slider_total;
        int extra = leftover - each * slider_total;
        for (int i = 0; i < SLOT_COUNT; ++i) {
            if (!shown[i] || !bar->_controls[i]._is_slider) continue;
            slider_lens[i] = each;
            if (extra > 0) { slider_lens[i] += 1; --extra; }
        }

        /* The volume bar has a configured ceiling along the bar; the length it
         * gives back goes to the seek bar. */
        if (shown[SLOT_VOLUME]) {
            int cap = dpi_scale(cfg->volume_slider_max_w, dpi);
            if (cap < 1) cap = 1;
            if (slider_lens[SLOT_VOLUME] > cap) {
                int freed = slider_lens[SLOT_VOLUME] - cap;
                slider_lens[SLOT_VOLUME] = cap;
                if (shown[SLOT_SEEK]) slider_lens[SLOT_SEEK] += freed;
            }
        }
    }

    /* Controls are centred across the band; one wider than the band is kept and
     * held to the edge the bar sits on, hanging into the display area. */
    int perp_edge = (pos == BAR_POS_BOTTOM) ? areas->band.top : areas->band.left;
    int perp = perp_edge + (thick - across) / 2;
    if (perp < 0) perp = 0;
    if (pos == BAR_POS_BOTTOM && perp + across > client_h) perp = client_h - across;
    if (pos == BAR_POS_RIGHT  && perp + across > client_w) perp = client_w - across;

    int cursor = from_end ? axis - pad : pad;
    for (BarSlot i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (!c->_hwnd) continue;

        if (!shown[i] || i == SLOT_LAYERS) {
            if (!shown[i] && control_is_shown(c->_hwnd)) app_ShowWindow(window_app(bar->_owner_window), c->_hwnd, SW_HIDE);
            continue;
        }

        int len = c->_is_slider ? slider_lens[i]
                : (i == SLOT_TIME ? label_w : along);
        if (len < 1) len = 1;
        bool en = c->_is_slider ? true : slot_enabled(bar, i);

        int along_pos = from_end ? cursor - len : cursor;
        cursor += from_end ? -(len + pad) : (len + pad);

        int x = vertical ? perp : along_pos;
        int y = vertical ? along_pos : perp;
        int w = vertical ? across : len;
        int h = vertical ? len : across;

        /* Controls are moved or resized only when the geometry differs. */
        if (c->_x != x || c->_y != y || c->_w != w || c->_h != h) {
            gle_warnif(!app_SetWindowPos(window_app(bar->_owner_window), c->_hwnd, NULL, x, y, w, h, SWP_NOZORDER));
            c->_x = x; c->_y = y; c->_w = w; c->_h = h;
        }

        if (!control_is_shown(c->_hwnd)) app_ShowWindow(window_app(bar->_owner_window), c->_hwnd, SW_SHOW);
        if (app_IsWindowEnabled(window_app(bar->_owner_window), c->_hwnd) != en) app_EnableWindow(window_app(bar->_owner_window), c->_hwnd, en);
    }

    /* The layer button stands at the end of the band opposite the controls that
     * fill it, with the gap kept between them. */
    if (shown[SLOT_LAYERS]) {
        UIBarControl* c = &bar->_controls[SLOT_LAYERS];
        int len = along;
        if (len < 1) len = 1;

        int along_pos = from_end ? pad : axis - pad - len;
        if (along_pos < 0) along_pos = 0;
        if (along_pos + len > axis) along_pos = axis - len;
        if (along_pos < 0) along_pos = 0;

        int x = vertical ? perp : along_pos;
        int y = vertical ? along_pos : perp;
        int w = vertical ? across : len;
        int h = vertical ? len : across;

        if (c->_x != x || c->_y != y || c->_w != w || c->_h != h) {
            gle_warnif(!app_SetWindowPos(window_app(bar->_owner_window), c->_hwnd, NULL, x, y, w, h, SWP_NOZORDER));
            c->_x = x; c->_y = y; c->_w = w; c->_h = h;
        }

        if (!control_is_shown(c->_hwnd)) app_ShowWindow(window_app(bar->_owner_window), c->_hwnd, SW_SHOW);
        if (app_IsWindowEnabled(window_app(bar->_owner_window), c->_hwnd)) app_EnableWindow(window_app(bar->_owner_window), c->_hwnd, true);
    }

    update_labels(bar);
    slider_set(bar, &bar->_controls[SLOT_SEEK],   bar->_controls[SLOT_SEEK]._min,
                                 bar->_controls[SLOT_SEEK]._max,
                                 bar->_controls[SLOT_SEEK]._pos);
    slider_set(bar, &bar->_controls[SLOT_VOLUME], 0, 100, bar->_controls[SLOT_VOLUME]._pos);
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
     * objects this bar created itself need releasing. */
    for (int i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        free(c->_label);
        if (c->_face_bmp) gle_warnif(!DeleteObject(c->_face_bmp));
        if (c->_face_dc)  gle_warnif(!DeleteDC(c->_face_dc));
    }

    if (bar->_theme) {
        LibUxtheme* ux = uxtheme_require();   /* bound: the theme was opened through it */
        app_assert(ux != NULL);
        ux->CloseThemeData(bar->_theme);
        bar->_theme = NULL;
    }
    if (bar->_text_font) gle_warnif(!DeleteObject(bar->_text_font));
    if (bar->_zoom_font) gle_warnif(!DeleteObject(bar->_zoom_font));
    free(bar->_zoom_font_name);
    free(bar->_text_font_name);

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
    return h && app_IsWindow(window_app(bar->_owner_window), h) && app_IsWindowEnabled(window_app(bar->_owner_window), h);
}

/* Where a control's glyph sits inside its own box, in device pixels. */
bool test_ui_bar_control_glyph(UIBar* bar, BarSlot slot, int* gx, int* gy, int* gs)
{
    if (slot < 0 || slot >= SLOT_COUNT) return false;
    UIBarControl* c = &bar->_controls[slot];
    if (!control_is_shown(c->_hwnd) || c->_is_slider) return false;
    if (c->_command == CMD_ZOOM_CYCLE) {
        char text[16];
        if (!ui_bar_zoom_mode_boxes(bar, c->_w, c->_h, text, sizeof(text),
                                    gx, gy, gs, NULL, NULL, NULL, NULL))
            return false;
        return gs && *gs > 0;
    }
    return ui_bar_glyph_box(bar, c->_w, c->_h, gx, gy, gs);
}

/* The zoom-mode button's face: its glyph (icon resource id) and, for a custom
 * zoom level, the number lettered beside it. Returns 0 when the button carries
 * no glyph. Boxes are device pixels inside the control's own box. */
int test_ui_bar_zoom_boxes(UIBar* bar, int* gx, int* gy, int* gs,
                           int* tx, int* ty, int* tw, int* th,
                           char* text, size_t text_cap)
{
    if (text && text_cap) text[0] = '\0';

    UIBarControl* c = &bar->_controls[SLOT_ZOOMFIT];
    if (!control_is_shown(c->_hwnd) || c->_is_slider) return 0;
    return ui_bar_zoom_mode_boxes(bar, c->_w, c->_h, text, text_cap,
                                  gx, gy, gs, tx, ty, tw, th);
}

bool test_ui_bar_control_geometry(UIBar* bar, BarSlot slot, int* x, int* y, int* w, int* h)
{
    return ui_bar_control_box(bar, slot, x, y, w, h);
}

void test_ui_bar_press(UIBar* bar, BarSlot slot, int client_x, int client_y)
{
    app_assert(bar != NULL);
    if (slot < 0 || slot >= SLOT_COUNT) return;

    UIBarControl* c = &bar->_controls[slot];
    if (!control_is_shown(c->_hwnd)) return;

    int lx = client_x - c->_x;
    int ly = client_y - c->_y;
    if (lx < 0) lx = 0;
    if (ly < 0) ly = 0;
    gle_warnif(!app_PostMessageW(window_app(bar->_owner_window), c->_hwnd, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(lx, ly)));
}

void test_ui_bar_middle_press(UIBar* bar, BarSlot slot, int client_x, int client_y)
{
    app_assert(bar != NULL);
    if (slot < 0 || slot >= SLOT_COUNT) return;

    UIBarControl* c = &bar->_controls[slot];
    if (!control_is_shown(c->_hwnd)) return;

    int lx = client_x - c->_x;
    int ly = client_y - c->_y;
    if (lx < 0) lx = 0;
    if (ly < 0) ly = 0;
    gle_warnif(!app_PostMessageW(window_app(bar->_owner_window), c->_hwnd, WM_MBUTTONDOWN, 0, MAKELONG(lx, ly)));
}
#endif // !WITHOUT_TESTS

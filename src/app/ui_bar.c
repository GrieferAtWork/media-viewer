#include "definc.h"
//

#include "ui_bar.h"

#include <string.h>
#include "window.h"
#include "input.h"
#include "config.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The control bar: real GDI child windows (buttons), so the accessibility
   layer works and the harness can click them with BM_CLICK. Geometry and
   fonts come from config() and are scaled to the window's DPI.
   -------------------------------------------------------------------------- */

static HWND  g_fullscreen_btn = NULL;
static HFONT g_bar_font       = NULL;
static int   g_bar_font_size  = 0;
static char* g_bar_font_name  = NULL;

static int   g_master_visible = 1;   /* fullscreen toggling drives this       */
static int   g_media_loaded   = 0;   /* set by the loader (Phase 5+)          */
static int   g_media_animated = 0;

static HFONT ensure_bar_font(void)
{
    const Config* c = config();
    int size = dpi_scale(c->ui_font_size, window_dpi());
    const char* name = c->ui_font_name ? c->ui_font_name : "Segoe UI";

    if (g_bar_font && g_bar_font_size == size && g_bar_font_name &&
        strcmp(g_bar_font_name, name) == 0)
        return g_bar_font;

    if (g_bar_font) DeleteObject(g_bar_font);

    wchar_t* wide = wide_from_utf8(name);
    g_bar_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                             wide ? wide : L"Segoe UI");
    free(wide);

    g_bar_font_size = size;
    free(g_bar_font_name);
    g_bar_font_name = heap_strdup(name);
    return g_bar_font;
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

void ui_bar_media_loaded(int loaded)   { g_media_loaded   = loaded ? 1 : 0; }
void ui_bar_media_animated(int animated) { g_media_animated = animated ? 1 : 0; }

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

void ui_bar_create(void)
{
    HWND parent = window_handle();
    if (!parent) return;

    int dpi = (int)window_dpi();
    int w   = dpi_scale(config()->button_w, dpi);
    int h   = dpi_scale(config()->button_h, dpi);

    int cid = ui_control_alloc_id("fullscreen");

    g_fullscreen_btn = CreateWindowExW(0, L"BUTTON", L"Fullscreen",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       0, 0, w, h, parent,
                                       (HMENU)(UINT_PTR)cid, NULL, NULL);
    if (!g_fullscreen_btn) {
        util_set_error("could not create the fullscreen control (error %lu)",
                       GetLastError());
        return;
    }

    g_bar_font = ensure_bar_font();
    if (g_bar_font)
        SendMessageW(g_fullscreen_btn, WM_SETFONT, (WPARAM)g_bar_font, TRUE);

    ui_register_control("fullscreen", g_fullscreen_btn, cid, CMD_TOGGLE_FULLSCREEN);
}

static void sync_control_visibility(int band_h)
{
    if (!g_fullscreen_btn) return;

    int visible = ui_bar_is_visible();
    int fits    = band_h >= dpi_scale(config()->button_h, window_dpi());

    ShowWindow(g_fullscreen_btn, (visible && fits) ? SW_SHOW : SW_HIDE);
}

/* Is the control flagged shown? IsWindowVisible() also requires every ancestor
   to be visible, which is false for a child of a window the harness never
   shows - so the style bit is the reliable test. */
static int control_is_shown(HWND h)
{
    if (!h) return 0;
    return (GetWindowLongPtrW(h, GWL_STYLE) & WS_VISIBLE) != 0;
}

void ui_bar_repaint(void)
{
    if (g_fullscreen_btn && control_is_shown(g_fullscreen_btn)) {
        SendMessageW(g_fullscreen_btn, WM_SETFONT, (WPARAM)ensure_bar_font(), TRUE);
        RedrawWindow(g_fullscreen_btn, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

/* Laid out by the composite, so controls always match the band currently
   painted in the client area. */
int ui_bar_composite_band(int client_w, int client_h)
{
    int band_h = ui_bar_band_height(client_h);
    int band_top = band_h > 0 ? client_h - band_h : -1;

    sync_control_visibility(band_h);

    if (band_top < 0) return -1;

    int dpi = (int)window_dpi();
    int w   = dpi_scale(config()->button_w, dpi);
    int h   = dpi_scale(config()->button_h, dpi);
    int pad = dpi_scale(config()->bar_pad, dpi);

    /* Never draw outside the band or the client area. */
    if (h > band_h) h = band_h;
    if (w > client_w - 2 * pad) w = client_w - 2 * pad;
    if (w < 1) w = 1;
    if (h < 1) h = 1;
    if (pad > (client_w - w) / 2) pad = (client_w - w) / 2;

    int y_off = (band_h - h) / 2;

    if (g_fullscreen_btn) {
        SendMessageW(g_fullscreen_btn, WM_SETFONT, (WPARAM)ensure_bar_font(), TRUE);
        SetWindowPos(g_fullscreen_btn, NULL, pad, band_top + y_off, w, h,
                     SWP_NOZORDER);
    }

    return band_top;
}

HWND ui_bar_control(const char* id)
{
    if (id && strcmp(id, "fullscreen") == 0) return g_fullscreen_btn;
    return NULL;
}

void ui_bar_shutdown(void)
{
    /* Destroying the parent window destroys its child controls, so only the
       objects we created ourselves need releasing. The registry must lose the
       handle too: an id that still points at a destroyed HWND would silently
       "succeed" on the next click. */
    if (g_fullscreen_btn) ui_forget_control("fullscreen");
    if (g_bar_font) { DeleteObject(g_bar_font); g_bar_font = NULL; }
    free(g_bar_font_name);
    g_bar_font_name = NULL;
    g_bar_font_size = 0;
    g_fullscreen_btn = NULL;
    g_master_visible = 1;
    g_media_loaded   = 0;
    g_media_animated = 0;
}

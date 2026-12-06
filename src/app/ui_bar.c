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
static int   g_visible        = 1;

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
    g_bar_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, wide ? wide : L"Segoe UI");
    free(wide);

    g_bar_font_size = size;
    free(g_bar_font_name);
    g_bar_font_name = heap_strdup(name);
    return g_bar_font;
}

int ui_bar_height(void)
{
    if (!g_visible) return 0;
    return dpi_scale(config()->bar_height, window_dpi());
}

int ui_bar_is_visible(void) { return g_visible; }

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
        util_set_error("could not create the fullscreen control (error %lu)", GetLastError());
        return;
    }

    g_bar_font = ensure_bar_font();
    if (g_bar_font)
        SendMessageW(g_fullscreen_btn, WM_SETFONT, (WPARAM)g_bar_font, TRUE);

    ui_register_control("fullscreen", g_fullscreen_btn, cid, CMD_FULLSCREEN);
}

void ui_bar_set_visible(int visible)
{
    g_visible = visible ? 1 : 0;
    if (g_fullscreen_btn)
        ShowWindow(g_fullscreen_btn, g_visible ? SW_SHOW : SW_HIDE);
}

void ui_bar_layout(int client_w, int client_top)
{
    (void)client_w;
    if (!g_fullscreen_btn) return;

    int dpi = (int)window_dpi();
    int w   = dpi_scale(config()->button_w, dpi);
    int h   = dpi_scale(config()->button_h, dpi);
    int bar = dpi_scale(config()->bar_height, dpi);
    int pad = dpi_scale(config()->bar_pad, dpi);

    /* Buttons sit centred in the band; config guarantees the band is tall
       enough for a padded row, so this never clips. */
    int y_off = (bar - h) / 2;
    if (y_off < 0) y_off = 0;

    SetWindowPos(g_fullscreen_btn, NULL, pad, client_top + y_off, w, h, 0);
}

void ui_bar_repaint(void)
{
    if (g_fullscreen_btn && g_visible) {
        SendMessageW(g_fullscreen_btn, WM_SETFONT, (WPARAM)ensure_bar_font(), TRUE);
        RedrawWindow(g_fullscreen_btn, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

HWND ui_bar_control(const char* id)
{
    if (id && strcmp(id, "fullscreen") == 0) return g_fullscreen_btn;
    return NULL;
}

void ui_bar_shutdown(void)
{
    /* Destroying the parent window destroys its child controls, so only the
       objects we created ourselves need releasing. */
    if (g_bar_font) { DeleteObject(g_bar_font); g_bar_font = NULL; }
    free(g_bar_font_name);
    g_bar_font_name = NULL;
    g_bar_font_size = 0;
    g_fullscreen_btn = NULL;
    g_visible = 1;
}

#include "definc.h"
//

#include "ui_bar.h"

#include <string.h>
#include "window.h"
#include "input.h"
#include "settings.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The control bar: real GDI child windows (buttons), so the accessibility
   layer works and the harness can click them with BM_CLICK. Geometry and
   fonts come from settings() and are scaled to the window's DPI.
   -------------------------------------------------------------------------- */

static HWND  g_fullscreen_btn = NULL;
static HFONT g_bar_font       = NULL;
static int   g_visible        = 1;

int ui_bar_height(void)
{
    if (!g_visible) return 0;
    return dpi_scale(settings()->bar_height, window_dpi());
}

int ui_bar_is_visible(void) { return g_visible; }

void ui_bar_create(void)
{
    HWND parent = window_handle();
    if (!parent) return;

    int dpi = (int)window_dpi();
    int w   = dpi_scale(settings()->button_w, dpi);
    int h   = dpi_scale(settings()->button_h, dpi);

    int cid = ui_control_alloc_id("fullscreen");

    g_fullscreen_btn = CreateWindowExW(0, L"BUTTON", L"Fullscreen",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       0, 0, w, h, parent,
                                       (HMENU)(UINT_PTR)cid, NULL, NULL);
    if (!g_fullscreen_btn) {
        util_set_error("could not create the fullscreen control (error %lu)", GetLastError());
        return;
    }

    g_bar_font = CreateFontW(-dpi_scale(settings()->ui_font_size, dpi),
                             0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI");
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
    int w   = dpi_scale(settings()->button_w, dpi);
    int h   = dpi_scale(settings()->button_h, dpi);
    int bar = dpi_scale(settings()->bar_height, dpi);
    int pad = dpi_scale(settings()->bar_pad, dpi);

    /* Buttons sit centred in the band; settings guarantees the band is tall
       enough for a padded row, so this never clips. */
    int y_off = (bar - h) / 2;
    if (y_off < 0) y_off = 0;

    SetWindowPos(g_fullscreen_btn, NULL, pad, client_top + y_off, w, h, 0);
}

void ui_bar_repaint(void)
{
    if (g_fullscreen_btn && g_visible)
        RedrawWindow(g_fullscreen_btn, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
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
    g_fullscreen_btn = NULL;
    g_visible = 1;
}

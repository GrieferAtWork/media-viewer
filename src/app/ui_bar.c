#include "ui_bar.h"

#include <string.h>
#include "window.h"
#include "input.h"
#include "util.h"

/* Bar geometry is expressed in logical (96 dpi) units and scaled to the
   window's actual DPI, so controls stay crisp on high-DPI displays. */

#define BAR_HEIGHT_LOGICAL 36
#define PAD_LOGICAL        8

static HWND g_fullscreen_btn = NULL;
static int  g_visible        = 1;

int ui_bar_height(void)
{
    if (!g_visible) return 0;
    return dpi_scale(BAR_HEIGHT_LOGICAL, window_dpi());
}

int ui_bar_is_visible(void) { return g_visible; }

void ui_bar_create(void)
{
    HWND parent = window_handle();
    if (!parent) return;

    int dpi  = (int)window_dpi();
    int w    = dpi_scale(120, dpi);
    int h    = dpi_scale(24,  dpi);

    int cid = ui_control_alloc_id("fullscreen");

    g_fullscreen_btn = CreateWindowExW(0, L"BUTTON", L"Fullscreen",
                                       WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
                                       0, 0, w, h, parent,
                                       (HMENU)(UINT_PTR)cid, NULL, NULL);
    if (g_fullscreen_btn) {
        HFONT font = CreateFontW(-14, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, L"Segoe UI");
        if (font) SendMessageW(g_fullscreen_btn, WM_SETFONT, (WPARAM)font, TRUE);
        ui_register_control("fullscreen", g_fullscreen_btn, cid, CMD_FULLSCREEN);
    }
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
    int w   = dpi_scale(120, dpi);
    int h   = dpi_scale(24,  dpi);
    int pad = dpi_scale(PAD_LOGICAL, dpi);

    SetWindowPos(g_fullscreen_btn, NULL, pad, client_top + pad, w, h, 0);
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

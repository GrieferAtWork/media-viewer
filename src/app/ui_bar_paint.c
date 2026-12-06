#include "definc.h"

#include "ui_bar.h"

#include <string.h>
#include <uxtheme.h>
#include <vsstyle.h>
#include "window.h"
#include "config.h"
#include "util.h"
#include "icons.h"

/* --------------------------------------------------------------------------
   ui_bar_paint.c - the face of every band button: the theme frame, the command
   glyph, the lettering of the time label. Part of the control-bar module;
   ui_bar.c owns the controls and their layout.
   -------------------------------------------------------------------------- */

/* Logical pixels of clearance between a glyph and the button's frame. */
#define BAR_ICON_MARGIN_LOGICAL 2

/* The theme class of the window's buttons, opened once per bar. */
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

/* Everything a face was painted for: its size, whether it is on the band,
   enabled, hovered, and - for a lettered button - the text it carries. */
static unsigned long long control_stamp(const UIBarControl* c)
{
    return (unsigned long long)(control_is_shown(c->_hwnd) ? 1 : 0)
         | (unsigned long long)(IsWindowEnabled(c->_hwnd) ? 2 : 0)
         | (unsigned long long)(c->_hot ? 4 : 0)
         | ((unsigned long long)c->_w << 8)
         | ((unsigned long long)c->_h << 20)
         | ((unsigned long long)c->_label_hash << 32);
}

/* The ink that reads against the face already painted on `dc`: the display
   background ink on a light face, the bar text ink on a dark one, dimmed
   `dim` percent towards the face when the control is disabled. */
static COLORREF face_ink(HDC dc, int w, int h, int dim)
{
    const Config* cfg = config();

    long long sum = 0;
    int samples = 0;
    for (int y = 0; y < h; y += 3)
        for (int x = 0; x < w; x += 3) {
            COLORREF f = GetPixel(dc, x, y);
            sum += (GetRValue(f) * 299 + GetGValue(f) * 587 + GetBValue(f) * 114) / 1000;
            ++samples;
        }
    int face = samples ? (int)(sum / samples) : 128;

    int ir, ig, ib;
    if (face >= 128) { ir = cfg->display_bg[0]; ig = cfg->display_bg[1]; ib = cfg->display_bg[2]; }
    else            { ir = cfg->text_fg[0];    ig = cfg->text_fg[1];    ib = cfg->text_fg[2];    }

    int ink = (ir * 299 + ig * 587 + ib * 114) / 1000;
    if (ink - face < 64 && face - ink < 64) {
        if (face >= 128) { ir = 0;   ig = 0;   ib = 0;   }
        else             { ir = 255; ig = 255; ib = 255; }
    }

    if (dim > 0) {
        int d = dim > 100 ? 100 : dim;
        ir = (ir * (100 - d) + face * d) / 100;
        ig = (ig * (100 - d) + face * d) / 100;
        ib = (ib * (100 - d) + face * d) / 100;
    }

    return RGB(ir, ig, ib);
}

bool ui_bar_glyph_box(const UIBar* bar, int w, int h, int* gx, int* gy, int* gs)
{
    int s = icon_square_size(w, h, BAR_ICON_MARGIN_LOGICAL,
                            window_dpi(bar->_owner_window));
    if (s <= 0) return false;
    if (gx) *gx = (w - s) / 2;
    if (gy) *gy = (h - s) / 2;
    if (gs) *gs = s;
    return true;
}

HFONT ui_bar_label_font(UIBar* bar)
{
    const char* name = config()->ui_font_name ? config()->ui_font_name : "Segoe UI";
    int size = dpi_scale(config()->ui_font_size, (UINT)window_dpi(bar->_owner_window));

    if (bar->_text_font && bar->_text_font_size == size &&
        bar->_text_font_name && strcmp(bar->_text_font_name, name) == 0)
        return bar->_text_font;

    if (bar->_text_font) DeleteObject(bar->_text_font);

    wchar_t* wide = wide_from_utf8(name);
    bar->_text_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                  wide ? wide : L"Segoe UI");
    free(wide);

    free(bar->_text_font_name);
    bar->_text_font_name = heap_strdup(name);
    bar->_text_font_size = size;
    return bar->_text_font;
}

int ui_bar_label_text_width(UIBar* bar, const char* text)
{
    if (!text || !text[0]) return 0;

    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 0;

    HFONT old = SelectObject(dc, ui_bar_label_font(bar));
    SIZE sz;
    int w = 0;
    if (GetTextExtentPoint32A(dc, text, (int)strlen(text), &sz)) w = sz.cx;
    if (old) SelectObject(dc, old);
    DeleteDC(dc);

    return w;
}

/* The time label: its text centred on the face. */
static void paint_label_text(UIBar* bar, HDC dc, int w, int h,
                             const UIBarControl* c, int state)
{
    if (!c->_label || !c->_label[0]) return;

    HFONT font = ui_bar_label_font(bar);
    if (!font) return;

    wchar_t* wide = wide_from_utf8(c->_label);
    if (!wide) return;

    HFONT old = SelectObject(dc, font);
    SIZE sz;
    if (GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz)) {
        int x = (w - sz.cx) / 2; if (x < 0) x = 0;
        int y = (h - sz.cy) / 2; if (y < 0) y = 0;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, face_ink(dc, w, h, state == PBS_DISABLED ? DISABLED_INK_DIM : 0));
        TextOutW(dc, x, y, wide, (int)wcslen(wide));
    }
    if (old) SelectObject(dc, old);
    free(wide);
}

static void paint_button(UIBar* bar, HDC dc, int w, int h,
                         UIBarControl* c, const DRAWITEMSTRUCT* dis)
{
    RECT r = { 0, 0, w, h };
    int state = button_theme_state(c, dis);

    paint_button_face(bar, dc, &r, state);
    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dc, &r);

    if (c->_is_text) {
        paint_label_text(bar, dc, w, h, c, state);
        return;
    }

    int gx, gy, gs;
    if (c->_command != CMD_NONE && ui_bar_glyph_box(bar, w, h, &gx, &gy, &gs))
        icon_draw_contrast(dc, c->_command, gx, gy, gs,
                           state == PBS_DISABLED ? DISABLED_INK_DIM : 0);
}

void ui_bar_draw_item(UIBar* bar, const DRAWITEMSTRUCT* dis)
{
    app_assert(bar != NULL);
    app_assert(dis != NULL);
    if (dis->hDC == NULL) return;

    if (dis->CtlID < 1 || dis->CtlID > (UINT)SLOT_COUNT) return;
    UIBarControl* c = &bar->_controls[dis->CtlID - 1];
    if (c->_is_slider) return;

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

void ui_bar_repaint(UIBar* bar)
{
    for (int i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (!c->_hwnd || c->_is_slider) continue;
        if (control_stamp(c) == c->_face_stamp) continue;
        RedrawWindow(c->_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

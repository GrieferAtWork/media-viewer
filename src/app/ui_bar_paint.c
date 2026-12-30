#include "definc.h"
#include "application_windows.h"

#include "ui_bar.h"

#include <string.h>
#include <stdlib.h>
#include <vsstyle.h>
#include "dynlib/uxtheme.h"
#include "window.h"
#include "config.h"
#include "util.h"
#include "icons.h"
#include "icon_ids.h"
#include "media.h"
#include "render.h"
#include "transform.h"

/* --------------------------------------------------------------------------
 * ui_bar_paint.c - the face of every band button: the theme frame, the command
 * glyph, the lettering of the time label and the zoom-mode button's glyph with
 * its zoom number. Part of the control-bar module; ui_bar.c owns the controls
 * and their layout.
 * -------------------------------------------------------------------------- */

/* Logical pixels of clearance between a glyph and the button's frame. */
#define BAR_ICON_MARGIN_LOGICAL 2

/* Logical clearance between the zoom-mode glyph and its number. */
#define ZOOM_TEXT_GAP_LOGICAL 2

/* Smallest glyph left beside a number before the text is dropped. */
#define ZOOM_GLYPH_MIN_LOGICAL 10

/* A custom zoom level is lettered in half the UI font, never smaller
 * than this (logical px). */
#define ZOOM_TEXT_FONT_DIV 2
#define ZOOM_TEXT_FONT_MIN 8

/* The theme class of the window's buttons, opened once per bar. NULL when
 * uxtheme.dll cannot be bound or has no "Button" class. */
static HANDLE bar_theme(LibUxtheme* ux, UIBar* bar)
{
    if (!bar->_theme)
        bar->_theme = ux->OpenThemeData(window_handle(bar->_owner_window), L"Button");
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
    LibUxtheme* ux = uxtheme_require();
    if (ux) {
        HANDLE theme = bar_theme(ux, bar);
        if (theme) {
            app_assert(ux != NULL);
            if (ux->DrawThemeBackground(theme, dc, BP_PUSHBUTTON, state, r, NULL) == S_OK)
                return;
        }
    }

    COLORREF face = GetSysColor(COLOR_3DFACE);
    if (state == PBS_PRESSED)       face = GetSysColor(COLOR_3DSHADOW);
    else if (state == PBS_DISABLED) face = GetSysColor(COLOR_3DLIGHT);

    HBRUSH br = CreateSolidBrush(face);
    gle_warnif(!br);
    gle_warnif(!FillRect(dc, r, br));
    gle_warnif(!DeleteObject(br));

    HBRUSH frame = CreateSolidBrush(GetSysColor(COLOR_3DSHADOW));
    gle_warnif(!frame);
    FrameRect(dc, r, frame);
    gle_warnif(!DeleteObject(frame));
}

/* The face of a button is painted into an off-screen bitmap the size of the
 * control and copied in one Blt: a repaint never shows the erase between the
 * old and the new face. */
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
    if (c->_face_bmp) {
        gle_warnif(!DeleteObject(c->_face_bmp));
        c->_face_bmp = NULL;
        DBG_memset(&c->_face_w, sizeof c->_face_w);
        DBG_memset(&c->_face_h, sizeof c->_face_h);
    }
    c->_face_bmp = bmp;
    gle_warnif(SelectObject(c->_face_dc, bmp) == HGDI_ERROR);
    c->_face_w = w;
    c->_face_h = h;
    return c->_face_dc;
}

/* true when the layer button's glyph carries the top-right mark: the picture on
 * screen is composited with a visibility its file does not give. */
bool ui_bar_layer_marked(UIBar* bar)
{
    app_assert(bar != NULL);
    if (bar->_controls[SLOT_LAYERS]._command != CMD_LAYERS) return false;

    Media* item = render_media(window_render(bar->_owner_window));
    return item && media_layers_differ_from_file(item);
}

/* The glyph of the play/pause button: the action a click on it takes. */
int ui_bar_play_pause_glyph(UIBar* bar)
{
    app_assert(bar != NULL);
    return ui_bar_playing(bar) ? CMD_ICON_PAUSE : CMD_ICON_PLAY;
}

/* Everything a face was painted for: its size, whether it is on the band,
 * enabled, hovered, and - for a lettered button - the text it carries. The
 * layer button adds whether its glyph carries the differ-from-file mark, the
 * play/pause button the play state its glyph shows. */
static unsigned long long control_stamp(UIBar* bar, const UIBarControl* c)
{
    return (unsigned long long)(control_is_shown(c->_hwnd) ? 1 : 0)
         | (unsigned long long)(app_IsWindowEnabled(window_app(bar->_owner_window), c->_hwnd) ? 2 : 0)
         | (unsigned long long)(c->_hot ? 4 : 0)
         | ((unsigned long long)((c->_command == CMD_LAYERS && ui_bar_layer_marked(bar)) ? 8 : 0))
         | ((unsigned long long)((c->_command == CMD_PLAY_PAUSE && ui_bar_playing(bar)) ? 16 : 0))
         | ((unsigned long long)c->_w << 8)
         | ((unsigned long long)c->_h << 20)
         | ((unsigned long long)c->_label_hash << 32);
}

/* The ink that reads against the face already painted on `dc`: the display
 * background ink on a light face, the bar text ink on a dark one, dimmed
 * `dim` percent towards the face when the control is disabled. */
static COLORREF face_ink_rect(const Config* cfg, HDC dc, int x, int y, int w, int h,
                              int dim)
{
    long long sum = 0;
    int samples = 0;
    for (int yy = y; yy < y + h; yy += 3)
        for (int xx = x; xx < x + w; xx += 3) {
            COLORREF f = GetPixel(dc, xx, yy);
            sum += (GetRValue(f) * 299 + GetGValue(f) * 587 + GetBValue(f) * 114) / 1000;
            ++samples;
        }
    int face = samples ? (int)(sum / samples) : 128;

    int ir, ig, ib;
    if (face >= 128) { ir = color_bgr_getr(cfg->display_bg); ig = color_bgr_getg(cfg->display_bg); ib = color_bgr_getb(cfg->display_bg); }
    else             { ir = color_bgr_getr(cfg->text_fg);    ig = color_bgr_getg(cfg->text_fg);    ib = color_bgr_getb(cfg->text_fg);    }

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

static COLORREF face_ink(const Config* cfg, HDC dc, int w, int h, int dim)
{
    return face_ink_rect(cfg, dc, 0, 0, w, h, dim);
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
    const Config* cfg = window_config(bar->_owner_window);
    const char* name = cfg->ui_font_name ? cfg->ui_font_name : "Segoe UI";
    int size = dpi_scale(cfg->ui_font_size, (UINT)window_dpi(bar->_owner_window));

    if (bar->_text_font && bar->_text_font_size == size &&
        bar->_text_font_name && strcmp(bar->_text_font_name, name) == 0)
        return bar->_text_font;

    if (bar->_text_font) gle_warnif(!DeleteObject(bar->_text_font));

    wchar_t* wide = wide_from_utf8(name);
    bar->_text_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                  wide ? wide : L"Segoe UI");
    free(wide);
    if (bar->_text_font) bar->_text_font_size = size;
    else DBG_memset(&bar->_text_font_size, sizeof bar->_text_font_size);

    free(bar->_text_font_name);
    bar->_text_font_name = heap_strdup(name);
    return bar->_text_font;
}

int ui_bar_label_text_width(UIBar* bar, const char* text)
{
    if (!text || !text[0]) return 0;

    HDC dc = CreateCompatibleDC(NULL);
    if (!dc) return 0;

    HFONT old = SelectObject(dc, ui_bar_label_font(bar));
    gle_warnif(old == HGDI_ERROR);
    SIZE sz;
    int w = 0;
    if (GetTextExtentPoint32A(dc, text, (int)strlen(text), &sz)) w = sz.cx;
    if (old) gle_warnif(SelectObject(dc, old) == HGDI_ERROR);
    gle_warnif(!DeleteDC(dc));

    return w;
}

HFONT ui_bar_zoom_font(UIBar* bar)
{
    const Config* cfg = window_config(bar->_owner_window);
    const char* name = cfg->ui_font_name ? cfg->ui_font_name : "Segoe UI";
    int logical = cfg->ui_font_size / ZOOM_TEXT_FONT_DIV;
    if (logical < ZOOM_TEXT_FONT_MIN) logical = ZOOM_TEXT_FONT_MIN;
    int size = dpi_scale(logical, (UINT)window_dpi(bar->_owner_window));

    if (bar->_zoom_font && bar->_zoom_font_size == size &&
        bar->_zoom_font_name && strcmp(bar->_zoom_font_name, name) == 0)
        return bar->_zoom_font;

    if (bar->_zoom_font) gle_warnif(!DeleteObject(bar->_zoom_font));

    wchar_t* wide = wide_from_utf8(name);
    bar->_zoom_font = CreateFontW(-size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                                  wide ? wide : L"Segoe UI");
    free(wide);
    if (bar->_zoom_font) bar->_zoom_font_size = size;
    else DBG_memset(&bar->_zoom_font_size, sizeof bar->_zoom_font_size);

    free(bar->_zoom_font_name);
    bar->_zoom_font_name = heap_strdup(name);
    return bar->_zoom_font;
}

/* The glyph of the rule the media on screen is under; `text` gets the number of
 * a custom level, without the percent sign the glyph already carries. Without
 * media on screen there is no glyph. */
static int zoom_mode_glyph(const UIBar* bar, char* text, size_t text_cap)
{
    if (text && text_cap) text[0] = '\0';

    Media* item = render_media(window_render(bar->_owner_window));
    if (!item) return CMD_NONE;

    const Transform* view = media_view(item);
    ZoomMode mode = transform_mode(view);
    if (mode == ZOOM_CUSTOM && text && text_cap)
        snprintf(text, text_cap, "%d", transform_zoom_percent(view));

    return icon_id_for_zoom_mode(mode);
}

int ui_bar_zoom_mode_boxes(UIBar* bar, int w, int h,
                           char* text, size_t text_cap,
                           int* gx, int* gy, int* gs,
                           int* tx, int* ty, int* tw, int* th)
{
    app_assert(bar != NULL);

    char level[16];
    int glyph = zoom_mode_glyph(bar, level, sizeof(level));
    if (!glyph) return 0;

    UINT dpi = (UINT)window_dpi(bar->_owner_window);
    int margin = dpi_scale(BAR_ICON_MARGIN_LOGICAL, dpi);
    int gap    = dpi_scale(ZOOM_TEXT_GAP_LOGICAL, dpi);
    int size   = icon_square_size(w, h, BAR_ICON_MARGIN_LOGICAL, dpi);
    if (size <= 0) return 0;

    int t_w = 0, t_h = 0;
    if (level[0]) {
        HDC probe = CreateCompatibleDC(NULL);
        if (probe) {
            HFONT font = ui_bar_zoom_font(bar);
            HFONT old = NULL;
            if (font) {
                old = SelectObject(probe, font);
                gle_warnif(old == HGDI_ERROR);
            }
            SIZE sz;
            if (old && GetTextExtentPoint32A(probe, level, (int)strlen(level), &sz)) {
                t_w = sz.cx;
                t_h = sz.cy;
            }
            if (old) gle_warnif(SelectObject(probe, old) == HGDI_ERROR);
            gle_warnif(!DeleteDC(probe));
        }
        if (t_h > h) { t_w = 0; t_h = 0; }   /* the number does not fit the height */
    }

    int left = (w - size) / 2;
    if (t_w > 0) {
        int room = w - 2 * margin - gap - t_w;
        if (room >= size) {
            left = margin;                                  /* both fit as they are */
        } else if (room >= dpi_scale(ZOOM_GLYPH_MIN_LOGICAL, dpi)) {
            size = room;                                    /* the glyph shrinks */
            left = margin;
        } else {
            t_w = 0; t_h = 0;                               /* no room: glyph alone */
        }
    }

    if (gx) *gx = left;
    if (gy) *gy = (h - size) / 2;
    if (gs) *gs = size;
    if (tx) *tx = t_w ? left + size + gap : 0;
    if (ty) *ty = t_w ? (h - t_h) / 2 : 0;
    if (tw) *tw = t_w;
    if (th) *th = t_h;

    if (text && text_cap)
        snprintf(text, text_cap, t_w ? "%s" : "", level);

    return glyph;
}

/* The lettering of a label turned 90 degrees: the text is rendered upright into
 * a buffer of its own extent, rotated and inked pixel by pixel onto the face.
 * On the left bar it turns counter-clockwise, on the right clockwise, so the
 * bottom edge of the text faces the media. */
static void paint_rotated_label(UIBar* bar, HDC dc, const wchar_t* text, COLORREF ink,
                                int tw, int th, int w, int h, bool ccw)
{
    if (tw <= 0 || th <= 0) return;

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = tw;
    bmi.bmiHeader.biHeight      = -th;          /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biSizeImage   = (DWORD)((size_t)tw * (size_t)th * 4u);

    HDC text_dc = CreateCompatibleDC(dc);
    if (!text_dc) return;

    /* The upright text is rendered on its own DC: CreateDIBSection selects the
     * new bitmap into the DC it is handed, so it must not be the face's. */
    unsigned char* bits = NULL;
    HBITMAP bmp = CreateDIBSection(text_dc, &bmi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
    if (!bmp || !bits) { gle_warnif(!DeleteDC(text_dc)); return; }
    if (SelectObject(text_dc, bmp) == HGDI_ERROR) {
        gle_warnif(!DeleteObject(bmp));
        gle_warnif(!DeleteDC(text_dc));
        return;
    }

    HFONT stock = SelectObject(text_dc, ui_bar_label_font(bar));
    (void)stock;

    HBRUSH white = CreateSolidBrush(RGB(255, 255, 255));
    RECT full = {0, 0, tw, th};
    gle_warnif(!FillRect(text_dc, &full, white));
    gle_warnif(!DeleteObject(white));
    gle_warnif(SetTextColor(text_dc, RGB(0, 0, 0)) == CLR_INVALID);
    gle_warnif(!SetBkMode(text_dc, OPAQUE));
    gle_warnif(!TextOutW(text_dc, 0, 0, text, (int)wcslen(text)));
    gle_warnif(!GdiFlush());   /* the bit pointer is only valid once drawing has settled */

    int dw = th, dh = tw;                       /* the box the turned text needs */
    int x0 = (w - dw) / 2; if (x0 < 0) x0 = 0;
    int y0 = (h - dh) / 2; if (y0 < 0) y0 = 0;

    for (int dy = 0; dy < dh; ++dy) {
        for (int dx = 0; dx < dw; ++dx) {
            int sx, sy;
            if (ccw) { sx = tw - 1 - dy; sy = dx;          }   /* left:  counter-clockwise */
            else     { sx = dy;          sy = th - 1 - dx; }   /* right: clockwise */
            if (bits[(size_t)sy * (size_t)tw * 4 + (size_t)sx * 4 + 2] < 128)
                gle_warnif(!SetPixel(dc, x0 + dx, y0 + dy, ink));
        }
    }

    gle_warnif(!DeleteDC(text_dc));
    gle_warnif(!DeleteObject(bmp));
}

/* The time label: its text centred on the face, turned along the bar for a
 * left or right bar. */
static void paint_label_text(UIBar* bar, HDC dc, int w, int h,
                             const UIBarControl* c, int state)
{
    if (!c->_label || !c->_label[0]) return;

    HFONT font = ui_bar_label_font(bar);
    if (!font) return;

    wchar_t* wide = wide_from_utf8(c->_label);
    if (!wide) return;

    HFONT old = SelectObject(dc, font);
    gle_warnif(old == HGDI_ERROR);
    SIZE sz;
    if (GetTextExtentPoint32W(dc, wide, (int)wcslen(wide), &sz)) {
        COLORREF ink = face_ink(window_config(bar->_owner_window), dc, w, h,
                                   state == PBS_DISABLED ? DISABLED_INK_DIM : 0);
        BarPosition pos = window_config(bar->_owner_window)->bar_position;

        if (pos == BAR_POS_LEFT || pos == BAR_POS_RIGHT) {
            paint_rotated_label(bar, dc, wide, ink, sz.cx, sz.cy, w, h, pos == BAR_POS_LEFT);
        } else {
            int x = (w - sz.cx) / 2; if (x < 0) x = 0;
            int y = (h - sz.cy) / 2; if (y < 0) y = 0;
            gle_warnif(!SetBkMode(dc, TRANSPARENT));
            gle_warnif(SetTextColor(dc, ink) == CLR_INVALID);
            gle_warnif(!TextOutW(dc, x, y, wide, (int)wcslen(wide)));
        }
    }
    if (old) gle_warnif(SelectObject(dc, old) == HGDI_ERROR);
    free(wide);
}

/* The zoom-mode button: the glyph of the rule the media is under, with the
 * number of a custom level lettered to its right. */
static void paint_zoom_mode(UIBar* bar, HDC dc, int w, int h, int state)
{
    char level[16];
    int gx, gy, gs, tx, ty, tw, th;
    int glyph = ui_bar_zoom_mode_boxes(bar, w, h, level, sizeof(level),
                                       &gx, &gy, &gs, &tx, &ty, &tw, &th);
    if (!glyph) return;

    int dim = state == PBS_DISABLED ? DISABLED_INK_DIM : 0;
    icon_draw_contrast_id(window_config(bar->_owner_window), dc, glyph, gx, gy, gs, dim);

    if (tw > 0) {
        HFONT font = ui_bar_zoom_font(bar);
        if (font) {
            HFONT old = SelectObject(dc, font);
            gle_warnif(old == HGDI_ERROR);
            gle_warnif(!SetBkMode(dc, TRANSPARENT));
            gle_warnif(SetTextColor(dc, face_ink_rect(window_config(bar->_owner_window), dc, tx, ty, tw, th, dim)) == CLR_INVALID);
            gle_warnif(!TextOutA(dc, tx, ty, level, (int)strlen(level)));
            if (old) gle_warnif(SelectObject(dc, old) == HGDI_ERROR);
        }
    }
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

    if (c->_command == CMD_ZOOM_CYCLE) {
        paint_zoom_mode(bar, dc, w, h, state);
        return;
    }

    int gx, gy, gs;
    if (c->_command != CMD_NONE && ui_bar_glyph_box(bar, w, h, &gx, &gy, &gs)) {
        int dim = state == PBS_DISABLED ? DISABLED_INK_DIM : 0;
        if (c->_command == CMD_PLAY_PAUSE)
            icon_draw_contrast_id(window_config(bar->_owner_window), dc,
                                  ui_bar_play_pause_glyph(bar), gx, gy, gs, dim);
        else
            icon_draw_contrast(window_config(bar->_owner_window), dc, c->_command, gx, gy, gs, dim);
        if (c->_command == CMD_LAYERS && ui_bar_layer_marked(bar)) icon_draw_layer_mark(dc, gx, gy, gs);
    }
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
        gle_warnif(!BitBlt(dis->hDC, dis->rcItem.left, dis->rcItem.top, w, h, face, 0, 0, SRCCOPY));
    } else {
        paint_button(bar, dis->hDC, w, h, c, dis);
    }
    c->_face_stamp = control_stamp(bar, c);
}

void ui_bar_repaint(UIBar* bar)
{
    for (int i = 0; i < SLOT_COUNT; ++i) {
        UIBarControl* c = &bar->_controls[i];
        if (!c->_hwnd || c->_is_slider) continue;
        if (control_stamp(bar, c) == c->_face_stamp) continue;
        app_RedrawWindow(window_app(bar->_owner_window), c->_hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW);
    }
}

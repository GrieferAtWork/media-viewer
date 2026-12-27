#include "definc.h"
#include "application_windows.h"

#include "media_overlay.h"

#include <string.h>
#include <stdlib.h>
#include <vsstyle.h>

#include "window.h"
#include "render.h"
#include "config.h"
#include "gpu.h"
#include "util.h"
#include "ui_menu.h"
#include "input.h"
#include "icons.h"
#include "dynlib/uxtheme.h"

/* --------------------------------------------------------------------------
 * What the display area shows while its media is not on screen: the "Loading..."
 * overlay of a decode in flight - drawn over a preview standing in for that
 * media, or over an area with no pixels at all - or the error text of a failed
 * load with the two controls that stand under it: one for opening the file
 * externally, one for reading it again. Both are owner-drawn push buttons
 * lettered with the glyph of the command they run, like the band's buttons.
 * Both are drawn into the composite buffer at the origin and size of the area
 * they cover.
 * -------------------------------------------------------------------------- */

void media_overlay_init(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    memset(overlay, 0, sizeof(MediaOverlay));
}

void media_overlay_fini(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    if (overlay->_open_externally_button && app_IsWindow(mainthread_try_getapp(), overlay->_open_externally_button))
        gle_warnif(!app_DestroyWindow(mainthread_try_getapp(), overlay->_open_externally_button));
    if (overlay->_retry_button && app_IsWindow(mainthread_try_getapp(), overlay->_retry_button))
        gle_warnif(!app_DestroyWindow(mainthread_try_getapp(), overlay->_retry_button));
    if (overlay->_button_theme) {
        LibUxtheme* ux = uxtheme_require();
        if (ux) gle_warnif(ux->CloseThemeData(overlay->_button_theme) != S_OK);
        overlay->_button_theme = NULL;
    }
    DBG_memset(overlay, sizeof(MediaOverlay));
}

void media_overlay_hide_error_buttons(MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    if (overlay->_open_externally_button && app_IsWindow(mainthread_try_getapp(), overlay->_open_externally_button))
        app_ShowWindow(mainthread_try_getapp(), overlay->_open_externally_button, SW_HIDE);
    if (overlay->_retry_button && app_IsWindow(mainthread_try_getapp(), overlay->_retry_button))
        app_ShowWindow(mainthread_try_getapp(), overlay->_retry_button, SW_HIDE);
}

static LRESULT CALLBACK overlay_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

/* The controls are real windows, so a handle is only usable while the window it
 * belongs to still exists. */
static HWND ensure_button(MediaOverlay* overlay, HWND* slot, Window* window,
                          Command cmd, const char* what)
{
    if (*slot && app_IsWindow(window_app(window), *slot)) return *slot;
    *slot = NULL;   /* the parent window is gone */

    HWND parent = window_handle(window);
    if (!parent) return NULL;

    /* The id is the command itself, tagged as a menu id: a click on this button
     * dispatches that command through the same path as a menu entry. The control
     * is owner-drawn, so its face and glyph are painted by this module. */
    *slot = app_CreateWindowExW(window_app(window), 0, L"BUTTON", L"",
                            WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                            0, 0, 1, 1, parent,
                            (HMENU)(UINT_PTR)(MENU_COMMAND_BASE + cmd),
                            NULL, overlay);
    if (!*slot) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not create the %s control (error %s)", what, why);
        free(why);
        return NULL;
    }

    /* An owner-drawn button has no built-in pointer tracking: the hot state is
     * recorded by a subclass of the stock BUTTON window proc. */
    if (!overlay->_stock_button_proc)
        overlay->_stock_button_proc = (WNDPROC)app_GetWindowLongPtrW(window_app(window), *slot, GWLP_WNDPROC);
    if (overlay->_stock_button_proc) {
        gle_warnif(!app_SetWindowLongPtrW(window_app(window), *slot, GWLP_USERDATA, (LONG_PTR)overlay));
        gle_warnif(!app_SetWindowLongPtrW(window_app(window), *slot, GWLP_WNDPROC,
                                     (LONG_PTR)overlay_button_proc));
    }

    return *slot;
}

/* The overlay a control's window belongs to: recorded on the control when it is
 * created. */
static MediaOverlay* overlay_of_button_window(HWND hwnd)
{
    return (MediaOverlay*)app_GetWindowLongPtrW(mainthread_try_getapp(), hwnd, GWLP_USERDATA);
}

static LRESULT CALLBACK overlay_button_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
{
    MediaOverlay* overlay = overlay_of_button_window(hwnd);
    if (!overlay || !overlay->_stock_button_proc)
        return app_DefWindowProcW(mainthread_try_getapp(), hwnd, msg, wp, lp);

    /* The face is painted in one piece over the whole control. */
    if (msg == WM_ERASEBKGND) return 1;

    /* The second press of a double-click reaches the control as a plain press, so
     * its release dispatches a click. */
    if (msg == WM_LBUTTONDBLCLK)
        return app_CallWindowProcW(mainthread_try_getapp(), overlay->_stock_button_proc, hwnd, WM_LBUTTONDOWN, MK_LBUTTON, lp);

    bool* hot = (hwnd == overlay->_open_externally_button) ? &overlay->_open_hot
                                                           : &overlay->_retry_hot;

    if (msg == WM_MOUSEMOVE) {
        if (!*hot) {
            *hot = true;
            TRACKMOUSEEVENT tme;
            tme.cbSize      = sizeof(TRACKMOUSEEVENT);
            tme.dwFlags     = TME_LEAVE;
            tme.hwndTrack   = hwnd;
            tme.dwHoverTime = HOVER_DEFAULT;
            gle_warnif(!TrackMouseEvent(&tme));
        }
    } else if (msg == WM_MOUSELEAVE) {
        if (*hot) {
            *hot = false;
            gle_warnif(!app_RedrawWindow(mainthread_try_getapp(), hwnd, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW));
        }
    }

    return app_CallWindowProcW(mainthread_try_getapp(), overlay->_stock_button_proc, hwnd, msg, wp, lp);
}

/* --------------------------------------------------------------------------
 * Painting an error-view control: the system owns the control, the face and the
 * glyph are drawn here. The face is the "Button" theme in the control's state,
 * the glyph the icon of the command the control runs, in ink that reads against
 * that face and dimmed when the control is disabled - the same recipe the
 * control-bar buttons use.
 * -------------------------------------------------------------------------- */

static int overlay_theme_state(const MediaOverlay* overlay, const DRAWITEMSTRUCT* dis)
{
    if (dis->itemState & (ODS_DISABLED | ODS_GRAYED)) return PBS_DISABLED;
    if (dis->itemState & ODS_SELECTED)               return PBS_PRESSED;
    if (dis->hwndItem == overlay->_open_externally_button ? overlay->_open_hot
                                                          : overlay->_retry_hot) return PBS_HOT;
    return PBS_NORMAL;
}

static void paint_button_face(MediaOverlay* overlay, Window* window, HDC dc,
                              const RECT* r, int state)
{
    LibUxtheme* ux = uxtheme_require();
    if (ux) {
        if (!overlay->_button_theme)
            overlay->_button_theme = ux->OpenThemeData(window_handle(window), L"Button");
        if (overlay->_button_theme &&
            ux->DrawThemeBackground(overlay->_button_theme, dc, BP_PUSHBUTTON, state, r, NULL) == S_OK)
            return;
    }

    COLORREF face = GetSysColor(COLOR_3DFACE);
    if (state == PBS_PRESSED)       face = GetSysColor(COLOR_3DSHADOW);
    else if (state == PBS_DISABLED) face = GetSysColor(COLOR_3DLIGHT);

    HBRUSH fill = CreateSolidBrush(face);
    app_assert(fill != NULL);
    gle_warnif(!FillRect(dc, r, fill));
    gle_warnif(!DeleteObject(fill));

    HBRUSH frame = CreateSolidBrush(GetSysColor(COLOR_3DSHADOW));
    app_assert(frame != NULL);
    gle_warnif(!FrameRect(dc, r, frame));
    gle_warnif(!DeleteObject(frame));
}

void media_overlay_draw_button(MediaOverlay* overlay, Window* window,
                               const DRAWITEMSTRUCT* dis)
{
    app_assert(overlay != NULL);
    app_assert(dis != NULL);
    app_assert(window != NULL);
    if (!dis->hDC) return;

    int w = dis->rcItem.right - dis->rcItem.left;
    int h = dis->rcItem.bottom - dis->rcItem.top;
    if (w <= 0 || h <= 0) return;

    RECT face = { 0, 0, w, h };
    int state = overlay_theme_state(overlay, dis);

    paint_button_face(overlay, window, dis->hDC, &face, state);
    if (dis->itemState & ODS_FOCUS) DrawFocusRect(dis->hDC, &face);

    Command cmd = (Command)(dis->CtlID - MENU_COMMAND_BASE);
    if (cmd <= 0 || cmd >= CMD_COUNT) return;

    int gs = icon_square_size(w, h, ERROR_ICON_MARGIN_LOGICAL, (UINT)window_dpi(window));
    if (gs <= 0) return;

    icon_draw_contrast(window_config(window), dis->hDC, cmd,
                       (w - gs) / 2, (h - gs) / 2, gs,
                       state == PBS_DISABLED ? DISABLED_INK_DIM : 0);
}

typedef struct TextLine { int start; int end; } TextLine;

/* Width of wide[from .. to-1] with the font currently selected in dc. */
static int text_width(HDC dc, const wchar_t* wide, int from, int to)
{
    SIZE ext;
    gle_warnif(!GetTextExtentPoint32W(dc, wide + from, to - from, &ext));
    return ext.cx;
}

/* Greedy word wrap: whole words stay on a line as long as they fit; a word
 * wider than the area on its own is cut after the last character that still
 * fits. Returns the number of lines. Each pass places at least one character,
 * so both loops are bounded by `len`. */
static int wrap_lines(const Config* cfg, const wchar_t* wide, int len, HDC dc,
                        int max_width, TextLine* lines)
{
    int n = 0;
    int i = 0;                     /* first character not yet placed on a line */

    while (i < len && n < len) {
        /* Separators before a new line: spaces inside it, newlines between
         * lines. */
        while (i < len && (wide[i] == L' ' || wide[i] == L'\n')) ++i;
        if (i >= len) break;

        int line_start = i;
        int line_end   = i;        /* one past the last character of this line */

        while (i < len) {
            /* The spaces between the words of this line. */
            while (i < len && wide[i] == L' ') ++i;
            if (i >= len || wide[i] == L'\n') break;

            /* A word is never empty: the body runs before the separator test, so
             * the first pass already leaves word_end past i, and each further
             * pass advances it by one. At most len - i passes are possible. */
            int word_end = i;
            do {
                ++word_end;
            } while (word_end < len && wide[word_end] != L' ' && wide[word_end] != L'\n');

            if (text_width(dc, wide, line_start, word_end) <= max_width) {
                line_end = word_end;
                i = word_end;      /* at least one character consumed */
                continue;
            }

            if (line_end > line_start) break;   /* the word starts the next line */

            /* The line is empty and this word alone is too wide: keep the
             * longest prefix that fits, at least one glyph. */
            int cut = line_start;
            while (cut < word_end && text_width(dc, wide, line_start, cut + 1) <= max_width)
                ++cut;
            line_end = cut > line_start ? cut : line_start + 1;
            break;
        }

        if (line_end <= line_start) line_end = line_start + 1;   /* never taken */

        lines[n].start = line_start;
        lines[n].end   = line_end;
        ++n;
        i = line_end;
    }

    return n;
}

/* The error text of a failed load, drawn centred in the area. `controls` decides
 * whether the "Open Externally" and "Retry" buttons under it are put on screen:
 * they belong to the item that is on screen, so an item painting as a backdrop
 * leaves them hidden. `ox`/`oy` is the area's position in the picture `dc` paints,
 * `client_x`/`client_y` its position in the window's client area: the controls are
 * real windows and are placed in client coordinates. */
void media_overlay_draw_error(MediaOverlay* overlay, Window* window, HDC dc,
                              int area_w, int area_h, int ox, int oy, int client_x, int client_y,
                              const char* error_text, bool controls)
{
    app_assert(overlay != NULL);
    app_assert(error_text != NULL);

    const Config* c = window_config(window);
    int dpi  = (int)window_dpi(window);
    int pad  = dpi_scale(c->bar_pad, dpi);

    wchar_t* wide = wide_from_utf8(error_text);
    if (!wide) return;

    int len = (int)wcslen(wide);
    if (len <= 0) { free(wide); return; }

    /* The font is selected before anything is measured: the wrap, the line
     * height and the drawn glyphs have to use the same font. */
    gle_warnif(SelectObject(dc, render_text_font(window_render(window))) == HGDI_ERROR);
    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(c->text_fg),
                                    color_bgr_getg(c->text_fg),
                                    color_bgr_getb(c->text_fg))) == CLR_INVALID);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    int max_line = area_w - 2 * pad;
    if (max_line < 8) max_line = 8;

    TextLine* lines = (TextLine*)malloc((size_t)(len + 1) * sizeof(TextLine));
    if (!lines) { free(wide); return; }

    int line_count = wrap_lines(c, wide, len, dc, max_line, lines);
    if (line_count <= 0) {
        free(lines);
        free(wide);
        return;
    }

    SIZE measure;
    gle_warnif(!GetTextExtentPoint32W(dc, L"W", 1, &measure));
    int line_h  = measure.cy;
    int gap     = line_h / 2;
    int block_h = line_count * line_h + (line_count - 1) * gap;

    int bw = dpi_scale(c->button_w, dpi);
    int bh = dpi_scale(c->button_h, dpi);
    int bgap = dpi_scale(ERROR_BUTTON_GAP_LOGICAL, dpi);
    if (2 * bw + bgap > area_w) bw = (area_w - bgap) / 2;
    if (bw > area_w) bw = area_w;
    if (bh > area_h) bh = area_h;
    if (bw < 1) bw = 1;
    if (bh < 1) bh = 1;

    int block_top = (area_h - block_h - gap - bh) / 2;
    if (block_top < 0) block_top = 0;

    /* Text and the buttons never leave the display area. */
    gle_warnif(!SelectClipRgn(dc, NULL));
    gle_warnif(!IntersectClipRect(dc, ox, oy, ox + area_w, oy + area_h));

    for (int i = 0; i < line_count; ++i) {
        int ext = text_width(dc, wide, lines[i].start, lines[i].end);
        int x = (area_w - ext) / 2;
        if (x < 0) x = 0;
        gle_warnif(!TextOutW(dc, ox + x, oy + block_top + i * (line_h + gap), wide + lines[i].start,
                            lines[i].end - lines[i].start));
    }

    int button_top = block_top + block_h + gap;
    if (button_top + bh > area_h) button_top = area_h - bh;
    if (button_top < 0) button_top = 0;

    /* The pair is centred as a whole: the glyph that opens the file externally,
     * then the glyph that reads it again. The controls are child windows, so their
     * boxes are client coordinates: the area's own origin is added. */
    int row_left = (area_w - (2 * bw + bgap)) / 2;
    if (row_left < 0) row_left = 0;

    if (!controls) {
        media_overlay_hide_error_buttons(overlay);
    } else {
        HWND open  = ensure_button(overlay, &overlay->_open_externally_button, window,
                                   CMD_OPEN_EXTERNALLY, "open-externally");
        HWND retry = ensure_button(overlay, &overlay->_retry_button, window,
                                   CMD_RELOAD, "retry");

        if (open && app_IsWindow(window_app(window), open)) {
            gle_warnif(!app_SetWindowPos(window_app(window), open, NULL, client_x + row_left, client_y + button_top, bw, bh, SWP_NOZORDER));
            app_ShowWindow(window_app(window), open, SW_SHOW);
        }
        if (retry && app_IsWindow(window_app(window), retry)) {
            gle_warnif(!app_SetWindowPos(window_app(window), retry, NULL, client_x + row_left + bw + bgap, client_y + button_top, bw, bh, SWP_NOZORDER));
            app_ShowWindow(window_app(window), retry, SW_SHOW);
        }
    }

    gle_warnif(!SelectClipRgn(dc, NULL));

    free(lines);
    free(wide);
}

/* The ink of the overlay's shadow: the extreme that stands farthest from the
 * configured text colour, so the glyphs stay readable on a background that
 * matches that colour (a previous media whose pixels are the text colour). */
color_bgr media_overlay_shadow_color(const Config* cfg)
{
    int lum = (color_bgr_getr(cfg->text_fg) * 299 +
               color_bgr_getg(cfg->text_fg) * 587 +
               color_bgr_getb(cfg->text_fg) * 114) / 1000;
    return lum >= 128 ? color_bgr_of(0, 0, 0) : color_bgr_of(255, 255, 255);
}

/* The shadow sits one device pixel down and to the right of the glyphs. */
void media_overlay_draw_loading(Window* window, HDC dc, int area_w, int area_h,
                                  int ox, int oy)
{
    const Config* c = window_config(window);
    static const wchar_t text[] = OVERLAY_LOADING_TEXT;
    int len = (int)wcslen(text);

    gle_warnif(SelectObject(dc, render_text_font(window_render(window))) == HGDI_ERROR);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    SIZE ext;
    gle_warnif(!GetTextExtentPoint32W(dc, text, len, &ext));

    int x = ox + (area_w - ext.cx) / 2;
    int y = oy + (area_h - ext.cy) / 2;

    gle_warnif(!SelectClipRgn(dc, NULL));
    gle_warnif(!IntersectClipRect(dc, ox, oy, ox + area_w, oy + area_h));

    color_bgr shadow = media_overlay_shadow_color(c);
    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(shadow),
                                    color_bgr_getg(shadow),
                                    color_bgr_getb(shadow))) == CLR_INVALID);
    gle_warnif(!TextOutW(dc, x + 1, y + 1, text, len));

    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(c->text_fg),
                                    color_bgr_getg(c->text_fg),
                                    color_bgr_getb(c->text_fg))) == CLR_INVALID);
    gle_warnif(!TextOutW(dc, x, y, text, len));
    gle_warnif(!SelectClipRgn(dc, NULL));
}

/* A centred overlay for the media pane: the text lettered by GDI into a picture
 * no bigger than the glyphs. The same run painted over black gives the ink
 * premultiplied by its coverage; painted over white it gives the coverage, since
 * a texel of coverage a over ground b reads a*ink + (1-a)*b. */
GpuPicture* media_overlay_picture(Window* window, GpuRenderer* gpu,
                                  const wchar_t* wide, bool shadow)
{
    app_assert(window != NULL);
    app_assert(gpu != NULL);
    if (!wide || !wide[0]) return NULL;

    const Config* c = window_config(window);
    color_bgr ink   = c->text_fg;
    color_bgr shade = shadow ? media_overlay_shadow_color(c) : ink;
    int len         = (int)wcslen(wide);

    HDC base = app_GetDC(window_app(window), window_handle(window));
    if (!base) return NULL;
    HDC dc = CreateCompatibleDC(base);
    app_ReleaseDC(window_app(window), window_handle(window), base);
    if (!dc) return NULL;

    GpuPicture* picture = NULL;

    gle_warnif(SelectObject(dc, render_text_font(window_render(window))) == HGDI_ERROR);
    gle_warnif(!SetBkMode(dc, TRANSPARENT));

    SIZE ext;
    if (GetTextExtentPoint32W(dc, wide, len, &ext) && ext.cx > 0 && ext.cy > 0) {
        int w = ext.cx + (shadow ? 1 : 0);   /* the shadow sits one device pixel down and right */
        int h = ext.cy + (shadow ? 1 : 0);

        BITMAPINFO bmi;
        memset(&bmi, 0, sizeof bmi);
        bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth       = w;
        bmi.bmiHeader.biHeight      = -h;           /* top-down */
        bmi.bmiHeader.biPlanes      = 1;
        bmi.bmiHeader.biBitCount    = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        pixel_bgra* bits = NULL;
        HBITMAP dib = CreateDIBSection(dc, &bmi, DIB_RGB_COLORS, (void**)&bits, NULL, 0);
        if (dib && bits && SelectObject(dc, dib) != HGDI_ERROR) {
            size_t count = (size_t)w * (size_t)h;
            pixel_bgra* dark = (pixel_bgra*)malloc(count * sizeof(pixel_bgra));
            if (dark) {
                for (int pass = 0; pass < 2; ++pass) {
                    pixel_bgra ground = pass ? pixel_bgra_of(255, 255, 255, 255)
                                            : pixel_bgra_of(0, 0, 0, 255);
                    for (size_t i = 0; i < count; ++i) bits[i] = ground;

                    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(shade),
                                                   color_bgr_getg(shade),
                                                   color_bgr_getb(shade))) == CLR_INVALID);
                    if (shadow) gle_warnif(!TextOutW(dc, 1, 1, wide, len));

                    gle_warnif(SetTextColor(dc, RGB(color_bgr_getr(ink),
                                                   color_bgr_getg(ink),
                                                   color_bgr_getb(ink))) == CLR_INVALID);
                    gle_warnif(!TextOutW(dc, 0, 0, wide, len));

                    if (!pass) {
                        memcpy(dark, bits, count * sizeof(pixel_bgra));
                    } else {
                        for (size_t i = 0; i < count; ++i) {
                            int a = pixel_bgra_getb(dark[i]) - pixel_bgra_getb(bits[i]) + 255;
                            int g = pixel_bgra_getg(dark[i]) - pixel_bgra_getg(bits[i]) + 255;
                            int r = pixel_bgra_getr(dark[i]) - pixel_bgra_getr(bits[i]) + 255;
                            if (a < 0) a = 0;
                            if (a > 255) a = 255;
                            if (g < 0) g = 0;
                            if (g > 255) g = 255;
                            if (r < 0) r = 0;
                            if (r > 255) r = 255;
                            int cover = a > g ? (a > r ? a : r) : (g > r ? g : r);
                            dark[i] = pixel_bgra_of(pixel_bgra_getb(dark[i]),
                                                   pixel_bgra_getg(dark[i]),
                                                   pixel_bgra_getr(dark[i]),
                                                   (uint8_t)cover);
                        }
                        picture = gpu_picture_create(gpu, dark, w, h);
                    }
                }
            }
            free(dark);
            gle_warnif(!DeleteObject(dib));
        }
    }

    gle_warnif(!DeleteDC(dc));
    return picture;
}

#ifndef WITHOUT_TESTS
HWND test_media_open_button(const MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    return overlay->_open_externally_button;
}

HWND test_media_retry_button(const MediaOverlay* overlay)
{
    app_assert(overlay != NULL);
    return overlay->_retry_button;
}
#endif // !WITHOUT_TESTS

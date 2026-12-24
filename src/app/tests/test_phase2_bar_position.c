#include "../definc.h"

#include "test_phase2_shell.h"
#include "test_core.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../util.h"
#include "../media.h"
#include "../anim.h"
#include "../transform.h"

/* --------------------------------------------------------------------------
   Phase 2, the bar's placement: which edge the band sits on, how thick it is
   across that edge, which end the controls fill from, and what that does to the
   sliders and the lettering of the time label.
   -------------------------------------------------------------------------- */

static void bar_on(Window* win)
{
    config_set(window_config(win), "control-bar-visibility", "always");
    ui_invalidate(window_render(win));
    test_input_pump(win);
}

/* --------------------------------------------------------------- T2.28 */

/* The band hugs the configured edge and the display area is the client area left
   over: a bottom/top band costs rows, a left/right band costs columns. */
static void t2_28_the_band_sits_on_the_configured_edge(Window* win)
{
    Config* cfg = window_config(win);
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x30, 0x20, 0x10));
    test_config_set_colour(cfg, "bar-background", color_bgr_of(0x11, 0xAB, 0xF0));
    bar_on(win);
    window_set_size(win, 600, 400);

    static const struct { const char* key; BarPosition want; } positions[] = {
        { "bottom", BAR_POS_BOTTOM }, { "top", BAR_POS_TOP },
        { "left",   BAR_POS_LEFT   }, { "right", BAR_POS_RIGHT },
    };

    for (size_t i = 0; i < countof(positions); ++i) {
        config_set(cfg, "bar-position", positions[i].key);
        ui_invalidate(window_render(win));
        test_input_pump(win);

        int cw = 0, ch = 0;
        window_get_client_size(win, &cw, &ch);
        int thick = ui_bar_thickness(window_bar(win));
        if (thick < 1) continue;

        BarAreas areas;
        test_client_areas(win, &areas);

        RECT band, media;
        switch (positions[i].want) {
            case BAR_POS_TOP:    band = (RECT){0, 0, cw, thick};        media = (RECT){0, thick, cw, ch}; break;
            case BAR_POS_LEFT:   band = (RECT){0, 0, thick, ch};        media = (RECT){thick, 0, cw, ch}; break;
            case BAR_POS_RIGHT:  band = (RECT){cw - thick, 0, cw, ch};  media = (RECT){0, 0, cw - thick, ch}; break;
            default:             band = (RECT){0, ch - thick, cw, ch};  media = (RECT){0, 0, cw, ch - thick}; break;
        }

        expect(areas.band.left == band.left && areas.band.top == band.top &&
               areas.band.right == band.right && areas.band.bottom == band.bottom,
               "the %s band is (%d,%d)-(%d,%d), expected (%d,%d)-(%d,%d)",
               positions[i].key, areas.band.left, areas.band.top, areas.band.right, areas.band.bottom,
               band.left, band.top, band.right, band.bottom);
        expect(areas.display.left == media.left && areas.display.top == media.top &&
               areas.display.right == media.right && areas.display.bottom == media.bottom,
               "the display area beside a %s band is (%d,%d)-(%d,%d), expected (%d,%d)-(%d,%d)",
               positions[i].key, areas.display.left, areas.display.top, areas.display.right, areas.display.bottom,
               media.left, media.top, media.right, media.bottom);

        Frame* f = test_frame_capture(win, window_render(win));
        if (!f) continue;
        expect_region_is(f, band.left, band.top, band.right - 1, band.bottom - 1,
                         color_bgr_aspixel(cfg->bar_bg, 255),
                         "the band is not painted with the bar colour");

        /* The row or column the display area starts with, right beside the band,
           is display background: the placeholder text sits in the middle. */
        switch (positions[i].want) {
            case BAR_POS_TOP:
                expect_region_is(f, media.left, media.top, media.right - 1, media.top,
                                 color_bgr_aspixel(cfg->display_bg, 255),
                                 "the row below the band is not display background");
                break;
            case BAR_POS_LEFT:
                expect_region_is(f, media.left, media.top, media.left, media.bottom - 1,
                                 color_bgr_aspixel(cfg->display_bg, 255),
                                 "the column right of the band is not display background");
                break;
            case BAR_POS_RIGHT:
                expect_region_is(f, media.right - 1, media.top, media.right - 1, media.bottom - 1,
                                 color_bgr_aspixel(cfg->display_bg, 255),
                                 "the column left of the band is not display background");
                break;
            default:
                expect_region_is(f, media.left, media.bottom - 1, media.right - 1, media.bottom - 1,
                                 color_bgr_aspixel(cfg->display_bg, 255),
                                 "the row above the band is not display background");
                break;
        }
        test_frame_free(f);
    }

    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
}

/* --------------------------------------------------------------- T2.29 */

/* `bar-thickness` is measured across the bar: a side bar gets that many columns,
   and a thickness bigger than the client leaves no display area at all. */
static void t2_29_thickness_is_measured_across_the_bar(Window* win)
{
    Config* cfg = window_config(win);
    bar_on(win);

    config_set(cfg, "bar-position", "left");
    config_set_int(cfg, "bar-thickness", 80);
    window_set_size(win, 600, 400);
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int thick = dpi_scale(80, window_dpi(win));
    expect(test_band_width(win) == thick, "a left bar 80 logical px thick is %d columns wide",
           test_band_width(win));
    expect(test_band_height(win) == ch, "the left band is %d rows tall instead of the whole client",
           test_band_height(win));

    BarAreas areas;
    test_client_areas(win, &areas);
    expect(areas.display.left == thick, "the media starts at column %d, not %d",
           areas.display.left, thick);

    /* Thicker than the client: the band fills the window, there is no display area. */
    config_set_int(cfg, "bar-thickness", 100000);
    ui_invalidate(window_render(win));
    test_input_pump(win);
    window_get_client_size(win, &cw, &ch);
    test_client_areas(win, &areas);
    expect(areas.band.left == 0 && areas.band.right == cw,
           "a band thicker than the client does not fill it");
    expect(areas.display.right <= areas.display.left, "the band left a display area to paint");

    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
}

/* --------------------------------------------------------------- T2.30 */

/* Without fillers the controls stack from the configured end: `start` is the
   left/top end, `end` the right/bottom one, in the same slot order either way. */
static void t2_30_controls_fill_from_the_configured_end(Window* win)
{
    Config* cfg = window_config(win);
    bar_on(win);
    window_set_size(win, 800, 400);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);

    config_set(cfg, "bar-position", "bottom");
    config_set(cfg, "bar-align", "start");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    int px, py, pw, ph;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, &px, &py, &pw, &ph),
           "the Prev button is not on the band");
    int pad = dpi_scale(cfg->bar_pad, window_dpi(win));
    expect(px == pad, "a start-aligned bar puts Prev at column %d instead of %d", px, pad);

    int nx, ny, nw, nh;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_NEXT, &nx, &ny, &nw, &nh),
           "the Next button is not on the band");
    expect(nx > px, "Prev sits to the right of Next in a start-aligned bar");

    config_set(cfg, "bar-align", "end");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, &px, &py, &pw, &ph),
           "the Prev button vanished when the bar filled from the end");
    expect(px + pw == cw - pad, "an end-aligned bar ends Prev at column %d, not %d",
           px + pw - 1, cw - pad - 1);
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_NEXT, &nx, &ny, &nw, &nh),
           "the Next button vanished when the bar filled from the end");
    expect(nx < px, "Prev sits to the left of Next in an end-aligned bar");

    /* A side bar stacks along its rows the same way. */
    config_set(cfg, "bar-position", "left");
    config_set(cfg, "bar-align", "end");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    window_get_client_size(win, &cw, &ch);
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_PREV, &px, &py, &pw, &ph),
           "the Prev button is not on the side band");
    expect(py + ph == ch - pad, "an end-aligned side bar ends Prev at row %d, not %d",
           py + ph - 1, ch - pad - 1);

    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
}

/* --------------------------------------------------------------- T2.31 */

/* A side bar's track bars are vertical: their style carries TBS_VERT, their box
   is taller than wide, and their notifications arrive as WM_VSCROLL. */
static void t2_31_a_side_bar_seeks_vertically(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "anim4.gif", 800, 800);
    bar_on(win);

    config_set(cfg, "bar-position", "left");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    expect(ui_bar_is_vertical(window_bar(win)), "a left bar is not reported as vertical");

    int x, y, w, h;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_SEEK, &x, &y, &w, &h),
           "the seek bar has no geometry");
    expect(h > w, "the seek bar is %dx%d instead of running along the band", w, h);

    HWND seek = ui_bar_control(window_bar(win), SLOT_SEEK);
    expect(seek != NULL, "the seek bar is missing");
    expect((GetWindowLongPtrW(seek, GWL_STYLE) & TBS_VERT) != 0,
           "the seek track bar is horizontal on a side bar");

    Anim* anim = media_anim(render_media(window_render(win)));
    anim_set_playing(anim, false);
    test_input_pump(win);

    int raw = 3;
    gle_warnif(!SendMessageW(seek, TBM_SETPOS, TRUE, (LPARAM)raw));
    gle_warnif(!PostMessageW(window_handle(win), WM_VSCROLL,
                             MAKEWPARAM(TB_THUMBPOSITION, raw), (LPARAM)seek));
    test_input_pump(win);
    expect(test_anim_wait_quiet(anim, 2000), "the seek to frame %d never settled", raw);
    expect(test_anim_frame_index(anim) == raw,
           "a WM_VSCROLL of %d left the animation on frame %d", raw, test_anim_frame_index(anim));

    /* A side bar keeps its buttons upright: the glyph and the zoom-level number
       sit in the same boxes they do on a bottom bar. */
    int gx, gy, gs, tx, ty, tw, th;
    char text[16];
    test_ui_bar_zoom_boxes(window_bar(win), &gx, &gy, &gs, &tx, &ty, &tw, &th, text, sizeof(text));
    int up_x, up_y, up_w, up_h;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_ZOOMFIT, &up_x, &up_y, &up_w, &up_h),
           "the zoom button is not on the side band");

    config_set(cfg, "bar-position", "bottom");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    int bx, by, bs, btx, bty, btw, bth;
    char btext[16];
    test_ui_bar_zoom_boxes(window_bar(win), &bx, &by, &bs, &btx, &bty, &btw, &bth, btext, sizeof(btext));
    expect(gx == bx && gy == by && gs == bs && tw == btw && th == bth,
           "the zoom face is (%d,%d)%d with text %dx%d on a side bar, (%d,%d)%d with text %dx%d on a bottom bar",
           gx, gy, gs, tw, th, bx, by, bs, btw, bth);
    expect(strcmp(text, btext) == 0, "the zoom number reads \"%s\" on a side bar, \"%s\" on a bottom bar",
           text, btext);

    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
    test_frame_free(f);
}

/* --------------------------------------------------------------- T2.32 */

/* An end-aligned bar counts its sliders from that end: the thumb at the far end
   of the control is position 0, so the control holds the mirror of the model. */
static void t2_32_an_end_aligned_bar_seeks_from_that_end(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "anim4.gif", 800, 400);
    bar_on(win);
    config_set(cfg, "bar-align", "end");
    ui_invalidate(window_render(win));
    test_input_pump(win);

    UIBar* bar = window_bar(win);
    const UIBarControl* s = &bar->_controls[SLOT_SEEK];
    HWND seek = ui_bar_control(bar, SLOT_SEEK);
    expect(seek != NULL, "the seek bar is missing");

    int shown = (int)SendMessageW(seek, TBM_GETPOS, 0, 0);
    expect(shown == s->_min + (s->_max - s->_pos),
           "the mirrored seek control holds %d, the bar counts %d of %d..%d",
           shown, s->_pos, s->_min, s->_max);

    Anim* anim = media_anim(render_media(window_render(win)));
    anim_set_playing(anim, false);
    test_input_pump(win);

    gle_warnif(!SendMessageW(seek, TBM_SETPOS, TRUE, (LPARAM)s->_min));
    gle_warnif(!PostMessageW(window_handle(win), WM_HSCROLL,
                             MAKEWPARAM(TB_THUMBPOSITION, s->_min), (LPARAM)seek));
    test_input_pump(win);
    expect(test_anim_wait_quiet(anim, 2000), "the seek to the far end never settled");
    expect(test_anim_frame_index(anim) == s->_max,
           "the thumb at the far end seeked to frame %d instead of the last %d",
           test_anim_frame_index(anim), s->_max);

    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
    test_frame_free(f);
}

/* --------------------------------------------------------------- T2.33 */

/* The lettering of the time label turns with the bar: counter-clockwise on the
   left, clockwise on the right, so its bottom edge faces the media. The glyph
   boxes of the other buttons do not move. */

typedef struct Surface {
    HDC             dc;    /* [0..1] [owned] the surface the face is painted on */
    HBITMAP         dib;   /* [0..1] [owned] the bitmap it selects */
    unsigned char*  bits;  /* [1..1] [0..w*h*4] top-down B,G,R,A */
    int w, h;
} Surface;

static bool face_surface(int w, int h, Surface* s)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    s->w = w; s->h = h;
    s->dc = CreateCompatibleDC(NULL);
    if (!s->dc) return false;
    s->dib = CreateDIBSection(s->dc, &bmi, DIB_RGB_COLORS, (void**)&s->bits, NULL, 0);
    if (!s->dib || !s->bits) return false;
    if (SelectObject(s->dc, s->dib) == HGDI_ERROR) return false;
    return true;
}

static void face_close(Surface* s)
{
    if (s->dib) gle_warnif(!DeleteObject(s->dib));
    if (s->dc)  gle_warnif(!DeleteDC(s->dc));
    s->dib = NULL; s->dc = NULL; s->bits = NULL;
}

static int face_lum(const Surface* s, int x, int y)
{
    const unsigned char* p = s->bits + ((size_t)y * (size_t)s->w + (size_t)x) * 4;
    return (p[2] * 299 + p[1] * 587 + p[0] * 114) / 1000;
}

/* Paint the time label's face and record the ink of its lettering as a mask
   cropped to its bounding box: pixels that differ from the face behind them,
   ignoring the button frame four device pixels in from every edge. */
static bool label_mask(Window* win, unsigned char* mask, int cap, int* mw, int* mh)
{
    const int inset = 4;
    int w = 0, h = 0;
    if (!test_ui_bar_control_geometry(window_bar(win), SLOT_TIME, NULL, NULL, &w, &h))
        return false;
    if (w <= 2 * inset || h <= 2 * inset) return false;

    Surface s;
    memset(&s, 0, sizeof(s));
    if (!face_surface(w, h, &s)) { face_close(&s); return false; }

    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType      = ODT_BUTTON;
    dis.CtlID        = (UINT)UI_BAR_CONTROL_ID(SLOT_TIME);
    dis.itemAction   = ODA_DRAWENTIRE;
    dis.hwndItem     = ui_bar_control(window_bar(win), SLOT_TIME);
    dis.hDC          = s.dc;
    dis.rcItem.right  = w;
    dis.rcItem.bottom = h;

    ui_bar_draw_item(window_bar(win), &dis);
    gle_warnif(!GdiFlush());   /* the face's BitBlt must settle before the bits are read */

    unsigned char ink[256 * 256];
    memset(ink, 0, sizeof(ink));
    if (w * h > (int)sizeof(ink)) { face_close(&s); return false; }

    int x0 = w, y0 = h, x1 = -1, y1 = -1;
    for (int y = inset; y < h - inset; ++y) {
        for (int x = inset; x < w - inset; ++x) {
            /* Ink is the dark lettering on the light face, the same criterion the
               turned rendering uses to pick its source pixels. */
            int on = face_lum(&s, x, y) < 128;
            ink[(size_t)y * (size_t)w + (size_t)x] = (unsigned char)on;
            if (!on) continue;
            if (x < x0) x0 = x;
            if (x > x1) x1 = x;
            if (y < y0) y0 = y;
            if (y > y1) y1 = y;
        }
    }

    face_close(&s);
    if (x1 < x0 || y1 < y0) return false;

    int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
    if (bw * bh > cap) return false;
    for (int y = 0; y < bh; ++y)
        for (int x = 0; x < bw; ++x)
            mask[(size_t)y * (size_t)bw + (size_t)x] = ink[(size_t)(y0 + y) * (size_t)w + (size_t)(x0 + x)];
    *mw = bw; *mh = bh;
    return true;
}

static int mask_ink_near(const unsigned char* m, int w, int h, int x, int y)
{
    for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx)
            if (x + dx >= 0 && x + dx < w && y + dy >= 0 && y + dy < h &&
                m[(size_t)(y + dy) * (size_t)w + (size_t)(x + dx)]) return 1;
    return 0;
}

/* `src` (sw x sh) turned counter-clockwise / clockwise, compared with `dst`.
   Both masks are cropped to their ink, so the boxes may differ by a pixel; the
   comparison is neighbourhood-tolerant, since the two renderings anti-alias
   their edges against slightly different backgrounds. */
static int mask_rotate_diff(const unsigned char* src, int sw, int sh,
                            const unsigned char* dst, int dw, int dh, bool ccw)
{
    if (abs(dw - sh) > 2 || abs(dh - sw) > 2) return -1;

    int best = 1 << 30;
    for (int ox = -1; ox <= 1; ++ox) {
        for (int oy = -1; oy <= 1; ++oy) {
            int diff = 0;
            for (int dy = 0; dy < dh; ++dy) {
                for (int dx = 0; dx < dw; ++dx) {
                    int sx = ccw ? sw - 1 - (dy + oy) : (dy + oy);
                    int sy = ccw ? (dx + ox) : sh - 1 - (dx + ox);
                    int a = (sx < 0 || sx >= sw || sy < 0 || sy >= sh)
                                ? 0 : mask_ink_near(src, sw, sh, sx, sy);
                    if (a != mask_ink_near(dst, dw, dh, dx, dy)) ++diff;
                }
            }
            if (diff < best) best = diff;
        }
    }
    return best;
}

static void t2_33_the_time_label_turns_with_the_bar(Window* win)
{
    require_fixture_anim4_gif();
    Config* cfg = window_config(win);
    Frame* f = test_scene(win, "anim4.gif", 800, 400);
    bar_on(win);

    static unsigned char upright[256 * 256], left[256 * 256], right[256 * 256];
    int uw = 0, uh = 0, lw = 0, lh = 0, rw = 0, rh = 0;

    config_set(cfg, "bar-position", "bottom");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(label_mask(win, upright, (int)sizeof(upright), &uw, &uh),
           "the time label has no lettering on a bottom bar");
    expect(uw > uh, "the upright label is %d wide and %d tall", uw, uh);

    config_set(cfg, "bar-position", "left");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(label_mask(win, left, (int)sizeof(left), &lw, &lh),
           "the time label has no lettering on a left bar");
    expect(lh > lw, "the label on a left bar is %dx%d: it did not turn", lw, lh);
    expect(abs(lw - uh) <= 2 && abs(lh - uw) <= 2,
           "the turned label measures %dx%d instead of the upright %dx%d swapped", lw, lh, uh, uw);
    int ccw = mask_rotate_diff(upright, uw, uh, left, lw, lh, true);
    int cw  = mask_rotate_diff(upright, uw, uh, left, lw, lh, false);
    expect(ccw >= 0 && cw > ccw * 2,
           "the left label reads %d pixels counter-clockwise and %d clockwise: no clear turn",
           ccw, cw);

    config_set(cfg, "bar-position", "right");
    ui_invalidate(window_render(win));
    test_input_pump(win);
    expect(label_mask(win, right, (int)sizeof(right), &rw, &rh),
           "the time label has no lettering on a right bar");
    ccw = mask_rotate_diff(upright, uw, uh, right, rw, rh, true);
    cw  = mask_rotate_diff(upright, uw, uh, right, rw, rh, false);
    expect(cw >= 0 && ccw > cw * 2,
           "the right label reads %d pixels counter-clockwise and %d clockwise: no clear turn",
           ccw, cw);

    config_reset(cfg);
    config_set(cfg, "gpu-rendering", "false");   /* the pane is on by default */
    test_frame_free(f);
}

/* ------------------------------------------------------------ registration */

const Test phase2_bar_position_tests[] = {
    INTEGRATION_TEST("T2.28", "the band sits on the configured edge",       t2_28_the_band_sits_on_the_configured_edge),
    INTEGRATION_TEST("T2.29", "the thickness is measured across the bar",   t2_29_thickness_is_measured_across_the_bar),
    INTEGRATION_TEST("T2.30", "controls fill from the configured end",      t2_30_controls_fill_from_the_configured_end),
    INTEGRATION_TEST("T2.31", "a side bar seeks vertically",                t2_31_a_side_bar_seeks_vertically),
    INTEGRATION_TEST("T2.32", "an end-aligned bar counts from that end",    t2_32_an_end_aligned_bar_seeks_from_that_end),
    INTEGRATION_TEST("T2.33", "the time label turns with the bar",          t2_33_the_time_label_turns_with_the_bar),
    TEST_TABLE_END,
};

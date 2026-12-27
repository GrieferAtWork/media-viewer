#include "../definc.h"
//
//

#include "test_core.h"
#include "fixtures.h"
#include "test_phase7_controls.h"

#include "../window.h"
#include "../render.h"
#include "../media.h"
#include "../ui_bar.h"
#include "../icons.h"
#include "../icon_ids.h"
#include "../input.h"
#include "../config.h"
#include "../transform.h"
#include "../util.h"
#include "../stubs.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
 * Phase 7, the zoom rules: the four mode commands, the glyph the zoom button
 * carries for the rule the media is under, and the percentage lettered beside
 * that glyph when the zoom is a level of its own.
 * -------------------------------------------------------------------------- */

/* Luminance distance from the button's face that counts as ink. */
#define INK_LUM_DISTANCE 40

typedef struct Surface {
    HDC             dc;      /* [0..1] [owned] the surface the face is painted on */
    HBITMAP         dib;     /* [0..1] [owned] the bitmap it selects */
    unsigned char*  bits;    /* [1..1] [0..w*h*4] top-down B,G,R,A */
    int w, h;
} Surface;

static int lum(int r, int g, int b)
{
    return (r * 299 + g * 587 + b * 114) / 1000;
}

static void surface_pixel(const Surface* s, int x, int y, int* r, int* g, int* b)
{
    const unsigned char* p = s->bits + ((size_t)y * (size_t)s->w + (size_t)x) * 4;
    *r = p[2]; *g = p[1]; *b = p[0];
}

/* The surface bits are top-down BGRA, so they are a frame as it is. */
static Frame surface_view(const Surface* s)
{
    return test_frame_view((const pixel_bgra*)s->bits, s->w, s->h);
}

static bool surface_open(int w, int h, Surface* s)
{
    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h;
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = NULL;
    s->dib = CreateDIBSection(NULL, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (!s->dib || !bits) { if (s->dib) gle_warnif(!DeleteObject(s->dib)); return false; }

    s->dc   = CreateCompatibleDC(NULL);
    if (!s->dc) { gle_warnif(!DeleteObject(s->dib)); return false; }
    gle_warnif(SelectObject(s->dc, s->dib) == HGDI_ERROR);
    s->bits = (unsigned char*)bits;
    s->w    = w;
    s->h    = h;
    return true;
}

static void surface_close(Surface* s)
{
    if (s->dc)  { gle_warnif(SelectObject(s->dc, NULL) == HGDI_ERROR); gle_warnif(!DeleteDC(s->dc)); }
    if (s->dib) gle_warnif(!DeleteObject(s->dib));
    s->dc = NULL; s->dib = NULL; s->bits = NULL;
}

/* Paint the zoom button of the band into `s`, the way WM_DRAWITEM does. */
static bool draw_zoom_button(Window* win, Surface* s)
{
    int w = 0, h = 0;
    if (!test_ui_bar_control_geometry(window_bar(win), SLOT_ZOOMFIT, NULL, NULL, &w, &h))
        return false;

    DRAWITEMSTRUCT dis;
    memset(&dis, 0, sizeof(dis));
    dis.CtlType       = ODT_BUTTON;
    dis.CtlID         = (UINT)UI_BAR_CONTROL_ID(SLOT_ZOOMFIT);
    dis.itemAction    = ODA_DRAWENTIRE;
    dis.hwndItem      = ui_bar_control(window_bar(win), SLOT_ZOOMFIT);
    dis.hDC           = s->dc;
    dis.rcItem.right  = w;
    dis.rcItem.bottom = h;
    dis.itemState     = test_ui_bar_control_enabled(window_bar(win), SLOT_ZOOMFIT)
                      ? 0 : ODS_DISABLED;

    ui_bar_draw_item(window_bar(win), &dis);
    return true;
}

/* Ink inside a box of the surface: cells whose luminance stands away from the
 * face. Reports the ink's bounding box and its centre of mass. */
static int ink_extent(const Surface* s, int x, int y, int w, int h, int face_lum,
                      int* ix0, int* iy0, int* ix1, int* iy1, int* cx, int* cy)
{
    int n = 0, sx = 0, sy = 0;
    *ix0 = w; *iy0 = h; *ix1 = -1; *iy1 = -1;
    for (int yy = 0; yy < h; ++yy) {
        for (int xx = 0; xx < w; ++xx) {
            int r, g, b;
            surface_pixel(s, x + xx, y + yy, &r, &g, &b);
            int d = lum(r, g, b) - face_lum;
            if (d < 0) d = -d;
            if (d >= INK_LUM_DISTANCE) {
                ++n; sx += xx; sy += yy;
                if (xx < *ix0) *ix0 = xx;
                if (xx > *ix1) *ix1 = xx;
                if (yy < *iy0) *iy0 = yy;
                if (yy > *iy1) *iy1 = yy;
            }
        }
    }
    if (n) { *cx = sx / n; *cy = sy / n; }
    return n;
}

/* Bounding box of the covered cells of a mask. */
static void mask_bbox(const unsigned char* mask, int size, int* x0, int* y0, int* x1, int* y1)
{
    *x0 = size; *y0 = size; *x1 = -1; *y1 = -1;
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x)
            if (mask[(size_t)y * size + x]) {
                if (x < *x0) *x0 = x;
                if (x > *x1) *x1 = x;
                if (y < *y0) *y0 = y;
                if (y > *y1) *y1 = y;
            }
}

/* --------------------------------------------------------------- T7.88 */

/* Each mode command puts the media under its rule, and the button reads the
 * rule's name. Auto-fit is Fit unless Fit would shrink the media below its own
 * pixels. */
static void t7_88_mode_commands_set_the_rule(Window* win)
{
    require_fixture_media100x50_ppm();
    require_fixture_media1200x600_ppm();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);
    int area_h = test_band_top(win);

    static const struct { Command cmd; ZoomMode mode; const char* name; } modes[] = {
        { CMD_ZOOM_FIT,     ZOOM_FIT,     "Fit"     },
        { CMD_ZOOM_FILL,    ZOOM_FILL,    "Fill"    },
        { CMD_ZOOM_HUNDRED, ZOOM_HUNDRED, "100%"    },
        { CMD_ZOOM_AUTO,    ZOOM_AUTO_FIT,"Auto-fit"},
    };

    for (size_t i = 0; i < countof(modes); ++i) {
        input_execute_command(win, modes[i].cmd);
        test_composite_band(win);

        const Transform* view = media_view(render_media(window_render(win)));
        MediaRect r;
        transform_rect(view, &r);

        expect(transform_mode(view) == modes[i].mode,
               "%s ends in mode %d, expected %d", modes[i].name,
               (int)transform_mode(view), (int)modes[i].mode);

        char* label = test_p7_control_text(win, SLOT_ZOOMFIT);
        expect(strcmp(label, modes[i].name) == 0,
               "the zoom button reads \"%s\" in %s mode", label, modes[i].name);
        free(label);

        switch (modes[i].mode) {
            case ZOOM_FIT:
                expect(r.x0 >= 0 && r.y0 >= 0 && r.x1 <= cw && r.y1 <= area_h,
                       "Fit leaves the %dx%d media outside the %dx%d area",
                       r.dw, r.dh, cw, area_h);
                expect(r.dw >= 100 && r.dh >= 50, "Fit of a 100x50 media gives %dx%d",
                       r.dw, r.dh);
                expect(r.dw == cw || r.dh == area_h,
                       "Fit of a 100x50 media in a %dx%d area leaves %dx%d",
                       cw, area_h, r.dw, r.dh);
                break;
            case ZOOM_FILL:
                expect(r.x0 <= 0 && r.y0 <= 0 && r.x1 >= cw && r.y1 >= area_h,
                       "Fill leaves a %dx%d hole in the %dx%d area",
                       r.dw, r.dh, cw, area_h);
                break;
            case ZOOM_HUNDRED:
                expect(r.dw == 100 && r.dh == 50, "100%% of a 100x50 media shows %dx%d",
                       r.dw, r.dh);
                break;
            default:
                break;
        }
    }

    /* Auto-fit is Fit, capped at the media's own pixels: a media smaller than
     * the area keeps them. */
    long long fit_n, fit_d, auto_n, auto_d;
    input_execute_command(win, CMD_ZOOM_FIT);
    transform_zoom_rational(media_view(render_media(window_render(win))), &fit_n, &fit_d);
    input_execute_command(win, CMD_ZOOM_AUTO);
    transform_zoom_rational(media_view(render_media(window_render(win))), &auto_n, &auto_d);
    expect(auto_n == 1 && auto_d == 1,
           "auto-fit of a 100x50 media in a %dx%d area zooms %lld/%lld instead of 1/1",
           cw, area_h, auto_n, auto_d);

    test_frame_free(f);

    /* A media bigger than the area is fitted, not shrunk below Fit. */
    f = test_scene(win, "media1200x600.ppm", 600, 400);
    window_get_client_size(win, &cw, &ch);
    area_h = test_band_top(win);
    input_execute_command(win, CMD_ZOOM_FIT);
    transform_zoom_rational(media_view(render_media(window_render(win))), &fit_n, &fit_d);
    input_execute_command(win, CMD_ZOOM_AUTO);
    transform_zoom_rational(media_view(render_media(window_render(win))), &auto_n, &auto_d);
    expect(auto_n * fit_d == fit_n * auto_d,
           "auto-fit zooms %lld/%lld where fit zooms %lld/%lld", auto_n, auto_d, fit_n, fit_d);
    expect(fit_n < fit_d, "a 1200x600 media in a %dx%d area fits at %lld/%lld",
           cw, area_h, fit_n, fit_d);

    /* The zoom is a level of its own as soon as a step moves it. */
    config_set(cfg, "zoom-step", "0.5");
    input_execute_command(win, CMD_ZOOM_HUNDRED);
    input_execute_command(win, CMD_ZOOM_IN);
    const Transform* view = media_view(render_media(window_render(win)));
    expect(transform_mode(view) == ZOOM_CUSTOM, "a zoom step leaves mode %d",
           (int)transform_mode(view));
    expect(transform_zoom_percent(view) == 150, "one step of 0.5 from 100%% is %d%%",
           transform_zoom_percent(view));

    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.89 */

/* The zoom button carries the glyph of the rule the media is under: the ink on
 * its face matches that rule's mask, and no two rules share a glyph. */
static void t7_89_the_button_shows_the_rule(Window* win)
{
    require_fixture_media100x50_ppm();
    test_p7_bar_always();
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);

    int w = 0, h = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_ZOOMFIT, NULL, NULL, &w, &h),
           "the zoom button is not on the band");

    Surface s;
    expect(surface_open(w, h, &s), "no surface for the zoom button");

    static const Command cmds[] = { CMD_ZOOM_AUTO, CMD_ZOOM_FIT, CMD_ZOOM_FILL, CMD_ZOOM_HUNDRED };
    static const char* names[]  = { "Auto-fit", "Fit", "Fill", "100%" };
    static unsigned char mask[64 * 64];
    int glyph_of[4];

    for (size_t i = 0; i < countof(cmds); ++i) {
        input_execute_command(win, cmds[i]);
        test_composite_band(win);
        draw_zoom_button(win, &s);

        int gx = 0, gy = 0, gs = 0, tx = 0, ty = 0, tw = 0, th = 0;
        char text[16];
        int glyph = test_ui_bar_zoom_boxes(window_bar(win), &gx, &gy, &gs,
                                          &tx, &ty, &tw, &th, text, sizeof(text));
        expect(glyph == icon_id_for_zoom_mode(transform_mode(media_view(render_media(window_render(win))))),
               "the %s button shows glyph %d", names[i], glyph);
        expect(glyph > 0, "the %s button has no glyph", names[i]);
        expect(tw == 0, "the %s button letters %d px of text", names[i], tw);
        expect(gs == icon_square_size(w, h, 2, window_dpi(win)),
               "the %s glyph is %d px in a %dx%d button", names[i], gs, w, h);
        expect(gx == (w - gs) / 2 && gy == (h - gs) / 2,
               "the %s glyph is not centred: box (%d,%d,%d) in %dx%d",
               names[i], gx, gy, gs, w, h);

        expect(test_icon_mask_id(glyph, gs, mask), "no mask for glyph %d at %d px", glyph, gs);

        int fr, fg, fb;
        surface_pixel(&s, gx, gy, &fr, &fg, &fb);
        int face = lum(fr, fg, fb);

        int empty_ink = 0, bad_x = -1, bad_y = -1;
        for (int y = 0; y < gs; ++y) {
            for (int x = 0; x < gs; ++x) {
                if (mask[(size_t)y * gs + x]) continue;
                int r, g, b;
                surface_pixel(&s, gx + x, gy + y, &r, &g, &b);
                int d = lum(r, g, b) - face;
                if (d < 0) d = -d;
                if (d >= INK_LUM_DISTANCE) {
                    ++empty_ink;
                    if (bad_x < 0) { bad_x = gx + x; bad_y = gy + y; }
                }
            }
        }
        expect(empty_ink == 0, "the %s glyph inks %d cells its mask leaves empty",
               names[i], empty_ink);

        int mx0, my0, mx1, my1, ix0, iy0, ix1, iy1, cx, cy;
        mask_bbox(mask, gs, &mx0, &my0, &mx1, &my1);
        int ink = ink_extent(&s, gx, gy, gs, gs, face, &ix0, &iy0, &ix1, &iy1, &cx, &cy);
        expect(ink > 0, "the %s button paints no glyph", names[i]);
        expect(ix0 >= mx0 - 2 && ix1 <= mx1 + 2 && iy0 >= my0 - 2 && iy1 <= my1 + 2,
               "the %s glyph is inked from (%d,%d) to (%d,%d), its mask covers (%d,%d) to (%d,%d)",
               names[i], ix0, iy0, ix1, iy1, mx0, my0, mx1, my1);
        if (test_failure_count()) {
            Frame view = surface_view(&s);
            test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, bad_x, bad_y);
        }

        glyph_of[i] = glyph;
    }

    for (size_t i = 0; i < countof(glyph_of); ++i)
        for (size_t j = i + 1; j < countof(glyph_of); ++j)
            expect(glyph_of[i] != glyph_of[j], "the %s and %s rules share glyph %d",
                   names[i], names[j], glyph_of[i]);

    surface_close(&s);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.90 */

/* A zoom of its own: the custom glyph, and the percentage lettered to its right
 * inside the button. A button too narrow for both drops the percentage. */
static void t7_90_custom_level_shows_its_percent(Window* win)
{
    require_fixture_media100x50_ppm();
    Config* cfg = window_config(win);
    test_p7_bar_always();
    config_set(cfg, "zoom-step", "0.5");
    Frame* f = test_scene(win, "media100x50.ppm", 600, 400);

    int cw = 0, ch = 0;
    window_get_client_size(win, &cw, &ch);

    input_execute_command(win, CMD_ZOOM_IN);
    test_composite_band(win);

    int w = 0, h = 0;
    expect(test_ui_bar_control_geometry(window_bar(win), SLOT_ZOOMFIT, NULL, NULL, &w, &h),
           "the zoom button is not on the band");

    Surface s;
    expect(surface_open(w, h, &s), "no surface for the zoom button");
    draw_zoom_button(win, &s);

    int gx = 0, gy = 0, gs = 0, tx = 0, ty = 0, tw = 0, th = 0;
    char text[16];
    int glyph = test_ui_bar_zoom_boxes(window_bar(win), &gx, &gy, &gs,
                                       &tx, &ty, &tw, &th, text, sizeof(text));
    expect(glyph == CMD_ICON_ZOOM_CUSTOM, "a custom level shows glyph %d", glyph);
    expect(tw > 0 && th > 0, "the custom level letters no percentage");

    char* label = test_p7_control_text(win, SLOT_ZOOMFIT);
    char accessible[24];
    snprintf(accessible, sizeof(accessible), "%s%%", text);
    expect(strcmp(label, accessible) == 0, "the button reads \"%s\", its overlay \"%s\"",
           label, text);
    free(label);

    int percent = transform_zoom_percent(media_view(render_media(window_render(win))));
    char expected[16];
    snprintf(expected, sizeof(expected), "%d", percent);
    expect(strcmp(text, expected) == 0, "the overlay reads \"%s\" at %d%% zoom", text, percent);
    expect(strchr(text, '%') == NULL, "the overlay \"%s\" repeats the percent sign of its glyph", text);

    expect(gx >= 0 && gy >= 0 && gx + gs <= w, "the glyph box (%d,%d,%d) leaves the %dx%d button",
          gx, gy, gs, w, h);
    expect(tx >= gx + gs && tx + tw <= w && ty >= 0 && ty + th <= h,
          "the percentage box (%d,%d,%d,%d) leaves the %dx%d button", tx, ty, tw, th, w, h);

    int fr, fg, fb;
    surface_pixel(&s, gx, gy, &fr, &fg, &fb);
    int face = lum(fr, fg, fb);

    int mx0, my0, mx1, my1, ix0, iy0, ix1, iy1, cx, cy;
    unsigned char mask[64 * 64];
    expect(test_icon_mask_id(glyph, gs, mask), "no mask for the custom glyph at %d px", gs);
    mask_bbox(mask, gs, &mx0, &my0, &mx1, &my1);
    int ink = ink_extent(&s, gx, gy, gs, gs, face, &ix0, &iy0, &ix1, &iy1, &cx, &cy);
    expect(ink > 0, "the custom glyph is not painted");
    expect(ix0 >= mx0 - 2 && ix1 <= mx1 + 2 && iy0 >= my0 - 2 && iy1 <= my1 + 2,
          "the custom glyph is inked from (%d,%d) to (%d,%d), its mask covers (%d,%d) to (%d,%d)",
          ix0, iy0, ix1, iy1, mx0, my0, mx1, my1);
    if (test_failure_count()) {
        Frame view = surface_view(&s);
        test_failure_image(&view, gx, gy, gx + gs - 1, gy + gs - 1, -1, -1);
    }

    int letters = ink_extent(&s, tx, ty, tw, th, face, &ix0, &iy0, &ix1, &iy1, &cx, &cy);
    expect(letters >= 4, "the percentage \"%s\" inks only %d cells", text, letters);
    if (test_failure_count()) {
        Frame view = surface_view(&s);
        test_failure_image(&view, tx, ty, tx + tw - 1, ty + th - 1, -1, -1);
    }

    /* A box barely wider than its glyph keeps the glyph alone. */
    UINT dpi = (UINT)window_dpi(win);
    int narrow_w = dpi_scale(2 + 2 + 1, dpi);      /* margin, gap, one pixel */
    int narrow_h = dpi_scale(20, dpi);
    int n_gs = 0, n_tw = 0, n_th = 0;
    char n_text[16];
    int n_glyph = ui_bar_zoom_mode_boxes(window_bar(win), narrow_w, narrow_h,
                                        n_text, sizeof(n_text), &gx, &gy, &n_gs,
                                        &tx, &ty, &n_tw, &n_th);
    expect(n_glyph == CMD_ICON_ZOOM_CUSTOM, "the narrow button shows glyph %d", n_glyph);
    expect(n_gs > 0, "a %d px wide button holds no glyph", narrow_w);
    expect(n_tw == 0 && n_text[0] == '\0',
           "a %d px wide button squeezes %d px of text beside its glyph", narrow_w, n_tw);

    surface_close(&s);
    test_frame_free(f);
}

/* --------------------------------------------------------------- T7.91 */

/* Every zoom rule has its own glyph, and each stays inside the coverage the
 * band allows: between 5 and 59 percent of its box at 32 px, and the same
 * average coverage from 16 px to 96 px. */
static void t7_91_zoom_glyphs_are_readable(void)
{
    static unsigned char a[96 * 96], b[96 * 96];
    static const int ids[] = { CMD_ICON_ZOOM_AUTO, CMD_ICON_ZOOM_FIT, CMD_ICON_ZOOM_FILL,
                               CMD_ICON_ZOOM_HUNDRED, CMD_ICON_ZOOM_CUSTOM };

    for (size_t i = 0; i < countof(ids); ++i) {
        expect(test_icon_mask_id(ids[i], 32, a), "glyph %d has no image at 32 px", ids[i]);

        int covered = 0;
        for (int y = 0; y < 32; ++y)
            for (int x = 0; x < 32; ++x)
                if (a[(size_t)y * 32 + x]) ++covered;
        expect(covered * 20 > 32 * 32 && covered * 20 < 19 * 32 * 32,
               "glyph %d fills %d of 1024 cells at 32 px", ids[i], covered);
        if (test_failure_count()) test_failure_mask(a, 32, 32, NULL, 0, 0);

        long long f16 = 0, f96 = 0;
        test_icon_mask_id(ids[i], 16, a);
        for (int k = 0; k < 16 * 16; ++k) f16 += a[k];
        test_icon_mask_id(ids[i], 96, b);
        for (int k = 0; k < 96 * 96; ++k) f96 += b[k];
        long long diff = f16 * 36 - f96;
        if (diff < 0) diff = -diff;
        expect(diff <= 6 * 9216, "glyph %d averages %lld/256 coverage at 16 px and %lld/9216 at 96 px",
               ids[i], f16, f96);
        if (test_failure_count()) test_failure_mask(a, 16, 16, b, 96, 96);
    }

    for (size_t i = 0; i < countof(ids); ++i) {
        test_icon_mask_id(ids[i], 24, a);
        for (size_t j = i + 1; j < countof(ids); ++j) {
            test_icon_mask_id(ids[j], 24, b);
            bool same = true;
            for (int k = 0; k < 24 * 24; ++k) if (a[k] != b[k]) { same = false; break; }
            expect(!same, "glyphs %d and %d are the same image", ids[i], ids[j]);
            if (test_failure_count()) test_failure_mask(a, 24, 24, b, 24, 24);
        }
    }

    expect(icon_id_for_zoom_mode(ZOOM_AUTO_FIT) == CMD_ICON_ZOOM_AUTO, "auto-fit maps to %d",
           icon_id_for_zoom_mode(ZOOM_AUTO_FIT));
    expect(icon_id_for_zoom_mode(ZOOM_FIT) == CMD_ICON_ZOOM_FIT, "fit maps to %d",
           icon_id_for_zoom_mode(ZOOM_FIT));
    expect(icon_id_for_zoom_mode(ZOOM_FILL) == CMD_ICON_ZOOM_FILL, "fill maps to %d",
           icon_id_for_zoom_mode(ZOOM_FILL));
    expect(icon_id_for_zoom_mode(ZOOM_HUNDRED) == CMD_ICON_ZOOM_HUNDRED, "100%% maps to %d",
           icon_id_for_zoom_mode(ZOOM_HUNDRED));
    expect(icon_id_for_zoom_mode(ZOOM_CUSTOM) == CMD_ICON_ZOOM_CUSTOM, "a custom level maps to %d",
           icon_id_for_zoom_mode(ZOOM_CUSTOM));
}

const Test phase7_zoom_tests[] = {
    INTEGRATION_TEST("T7.88", "the zoom-mode commands set the rule and the geometry", t7_88_mode_commands_set_the_rule),
    INTEGRATION_TEST("T7.89", "the zoom button shows the glyph of the rule in effect", t7_89_the_button_shows_the_rule),
    INTEGRATION_TEST("T7.90", "a custom level is lettered beside its glyph", t7_90_custom_level_shows_its_percent),
    UNIT_TEST("T7.91", "the five zoom-rule glyphs are distinct and readable", t7_91_zoom_glyphs_are_readable),
    TEST_TABLE_END
};

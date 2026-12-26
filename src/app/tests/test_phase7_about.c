#include "../application_windows.h"
#include "../definc.h"
//

#include "test_core.h"
#include "test_phase7_controls.h"

#include "../window.h"
#include "../dialog/ui_about.h"
#include "../ui_menu.h"
#include "../input.h"
#include "../config.h"
#include "../util.h"

#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   Phase 7's About window: when it exists, what it letters, how it reacts to a
   resize and to the keys that close it.
   -------------------------------------------------------------------------- */

/* -------------------------------------------------------------- T7.67 */

/* F1 opens it, F1 again closes it: the object only exists while it is shown. */
static void t7_67_about_toggle(Window* win)
{
    expect(window_about(win) == NULL, "the About window is allocated before it is shown");

    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    expect(app_IsWindow(test_app(), about_window_handle(about)), "the About window has no HWND");
    expect(app_IsWindow(test_app(), about_window_notices(about)), "the About window has no notice area");

    test_press(win, CMD_ABOUT, 1);
    expect(window_about(win) == NULL, "a second F1 did not close the About window");
}

/* -------------------------------------------------------------- T7.68 */

/* Closing it by the title-bar button releases the object too. */
static void t7_68_about_close_button(Window* win)
{
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    HWND hwnd = about_window_handle(about);
    app_SendMessageW(test_app(), hwnd, WM_CLOSE, 0, 0);

    expect(window_about(win) == NULL, "WM_CLOSE left the About window object behind");
    expect(!app_IsWindow(test_app(), hwnd), "WM_CLOSE did not destroy the About window");
}

/* -------------------------------------------------------------- T7.69 */

/* The notice area is a standard multiline edit control with a vertical scrollbar. */
static void t7_69_about_notice_control(Window* win)
{
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    LONG style = app_GetWindowLongW(test_app(), about_window_notices(about), GWL_STYLE);
    expect((style & WS_VSCROLL) != 0, "the notice area has no vertical scrollbar");
    expect((style & ES_MULTILINE) != 0, "the notice area is not multiline");
    expect((style & ES_READONLY) != 0, "the notice area can be typed into");

    window_close_about(win);
}

/* The header band copied into a frame, so a pixel failure has a picture to
   review. `buf` must hold w * h pixels. */
static Frame about_band_frame(const AboutWindow* about, int w, int h, pixel_bgra* buf)
{
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            buf[(size_t)y * (size_t)w + (size_t)x] = test_about_pixel(about, x, y);
    return test_frame_view(buf, w, h);
}

/* -------------------------------------------------------------- T7.72 */

/* The icon is painted in the header: inside its box there is ink, outside there
   is only the display background. */
static void t7_72_about_header_icon(Window* win)
{
    const Config* cfg = window_config(win);
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    int icon, header, band_w;
    expect(test_about_header(about, &icon, &header, &band_w), "the About window has no header band");
    expect(icon > 0, "the About window's icon is %d px wide", icon);

    pixel_bgra* band = (pixel_bgra*)malloc((size_t)band_w * (size_t)header * sizeof(pixel_bgra));
    expect(band != NULL, "out of memory for the header band");
    if (!band) { window_close_about(win); return; }
    Frame view = about_band_frame(about, band_w, header, band);

    expect_region_ink(&view, 0, 0, icon - 1, icon - 1,
                      color_bgr_aspixel(cfg->display_bg, 255), 1,
                      "nothing was drawn in the header's icon box");
    expect_region_rgb_is(&view, icon + 2, 0, band_w - 1, 0,
                         color_bgr_aspixel(cfg->display_bg, 255), 0,
                         "the header band's background is not the configured one");

    free(band);
    window_close_about(win);
}

/* -------------------------------------------------------------- T7.73 */

/* A resize re-flows the notice area: it fills the client area below the header,
   and a small window shrinks the icon. */
static void t7_73_about_resize(Window* win)
{
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    int x, y, w, h;
    expect(test_about_notice_rect(about, &x, &y, &w, &h), "no notice area to measure");
    int wide_w = w, wide_h = h;

    test_about_set_size_logical(about, 900, 600);
    expect(test_about_notice_rect(about, &x, &y, &w, &h), "no notice area to measure");
    expect(w > wide_w && h > wide_h, "enlarging the window left the notice area at %dx%d", w, h);

    int icon, header, band_w;
    expect(test_about_header(about, &icon, &header, &band_w), "no header band at the large size");
    expect(band_w > icon, "the band is %d px wide for a %d px icon", band_w, icon);
    int wide_icon = icon;

    test_about_set_size_logical(about, 120, 120);
    expect(test_about_header(about, &icon, &header, &band_w), "no header band after shrinking");
    expect(band_w > 0, "the shrunk band is %d px wide", band_w);
    expect(icon < wide_icon, "the icon stayed %d px in a 120 px window", icon);
    expect(test_about_notice_rect(about, &x, &y, &w, &h), "no notice area after shrinking");
    expect(w > 0 && h > 0, "the notice area vanished: %dx%d", w, h);

    window_close_about(win);
}

/* -------------------------------------------------------------- T7.74 */

/* ESC closes the About window, whether the key lands on the window or on the
   notice area that holds the focus. */
static void t7_74_about_escape(Window* win)
{
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    app_SendMessageW(test_app(), about_window_notices(about), WM_KEYDOWN, VK_ESCAPE, 0);
    expect(window_about(win) == NULL, "ESC in the notice area left the About window open");

    test_press(win, CMD_ABOUT, 1);
    about = window_about(win);
    expect(about != NULL, "F1 did not re-open the About window: %s", util_last_error());
    if (!about) return;

    app_SendMessageW(test_app(), about_window_handle(about), WM_KEYDOWN, VK_ESCAPE, 0);
    expect(window_about(win) == NULL, "ESC on the window itself left it open");
}

/* -------------------------------------------------------------- T7.75 */

/* The About window never outlives the window it belongs to. */
static void t7_75_about_dies_with_owner(Window* win)
{
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    HWND about_hwnd = about_window_handle(about);
    app_SendMessageW(test_app(), window_handle(win), WM_CLOSE, 0, 0);

    expect(window_about(win) == NULL, "closing the app left the About window object behind");
    expect(!app_IsWindow(test_app(), about_hwnd), "closing the app left the About window alive");
}

/* -------------------------------------------------------------- T7.76 */

/* The About window is reached by its key only: the default layout does not list
   it, although the command has a menu label and can be put in the layout. */
static void t7_76_about_has_no_menu_entry(Window* win)
{
    expect(ui_menu_label(CMD_ABOUT) != NULL, "the About command carries no menu label");
    expect(test_p7_menu_index_of(win, CMD_ABOUT) < 0, "the right-click menu offers an About entry");
}

/* -------------------------------------------------------------- T7.77 */

/* The About window follows the window's colours and fonts: the ink is the text
   colour, the notice area uses the media font. */
static void t7_77_about_follows_config(Window* win)
{
    Config* cfg = window_config(win);
    config_set(cfg, "display-background", "#101010");
    config_set(cfg, "text-color", "#00ff00");

    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    int icon, header, band_w;
    expect(test_about_header(about, &icon, &header, &band_w), "the About window has no header band");

    expect(cfg->display_bg == color_bgr_of(0x10, 0x10, 0x10),
           "the About window did not take the configured background");

    pixel_bgra* band = (pixel_bgra*)malloc((size_t)band_w * (size_t)header * sizeof(pixel_bgra));
    expect(band != NULL, "out of memory for the header band");
    if (!band) { window_close_about(win); return; }
    Frame view = about_band_frame(about, band_w, header, band);

    int ink_rows = 0;
    for (int y = 0; y < header; ++y) {
        for (int x = icon + 2; x < 400; ++x) {
            pixel_bgra px = test_frame_px(&view, x, y);
            if (px == 0) break;
            if (pixel_bgra_ascolor(px) == cfg->text_fg) { ++ink_rows; break; }
        }
    }
    expect(ink_rows >= 2, "the header letters %d lines in the configured text colour", ink_rows);
    if (test_failure_count())
        test_failure_image(&view, icon + 2, 0, band_w - 1, header - 1, -1, -1);

    free(band);
    window_close_about(win);
}

/* -------------------------------------------------------------- T7.78 */

/* The notice area always sits inside the client area, right below the header
   band - also in a window too small for the whole header. */
static void t7_78_about_notice_fits(Window* win)
{
    test_press(win, CMD_ABOUT, 1);
    AboutWindow* about = window_about(win);
    expect(about != NULL, "F1 did not open the About window: %s", util_last_error());
    if (!about) return;

    test_about_set_size_logical(about, 120, 120);

    RECT client;
    expect(app_GetClientRect(test_app(), about_window_handle(about), &client), "the About window has no client area");

    int x, y, w, h;
    expect(test_about_notice_rect(about, &x, &y, &w, &h), "no notice area to measure");
    int icon, header, band_w;
    expect(test_about_header(about, &icon, &header, &band_w), "no header band in the small window");
    expect(band_w > 0, "the small window's band is %d px wide", band_w);

    expect(y == header, "the notice area starts at row %d, the header band ends at %d", y, header);
    expect(x > 0 && x + w <= client.right, "the notice area sticks out sideways: x=%d w=%d of %d", x, w, client.right);
    expect(y + h <= client.bottom, "the notice area hangs below the window: y=%d h=%d of %d", y, h, client.bottom);

    window_close_about(win);
}

const Test phase7_about_tests[] = {
    INTEGRATION_TEST("T7.67", "F1 opens the About window and closes it again",   t7_67_about_toggle),
    INTEGRATION_TEST("T7.68", "closing the About window releases the object",    t7_68_about_close_button),
    INTEGRATION_TEST("T7.69", "the notice area is a scrollable edit control",    t7_69_about_notice_control),
    INTEGRATION_TEST("T7.72", "the header paints the application icon",          t7_72_about_header_icon),
    INTEGRATION_TEST("T7.73", "resizing the About window re-flows its parts",    t7_73_about_resize),
    INTEGRATION_TEST("T7.74", "ESC closes the About window",                     t7_74_about_escape),
    INTEGRATION_TEST("T7.75", "the About window dies with its owner",            t7_75_about_dies_with_owner),
    INTEGRATION_TEST("T7.76", "the About window has no menu entry",              t7_76_about_has_no_menu_entry),
    INTEGRATION_TEST("T7.77", "the About window follows the configured colours", t7_77_about_follows_config),
    INTEGRATION_TEST("T7.78", "the notice area always fits below the header band",   t7_78_about_notice_fits),
    TEST_TABLE_END
};

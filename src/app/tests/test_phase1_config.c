#include "../definc.h"
//

#include "test_phase1_config.h"
#include "test_core.h"
#include "fixtures.h"

#include <string.h>
#include <stdlib.h>

#include "../window.h"
#include "../render.h"
#include "../ui_bar.h"
#include "../config.h"
#include "../input.h"
#include "../util.h"

/* ---------------------------------------------------------------- helpers */

static void write_ini(const char* path, const char* text)
{
    if (!heap_write_file(path, text, strlen(text)))
        expect(false, "could not write the fixture %s (%s)", path, util_last_error());
}

/* Canonical text of a key, checked against the expected value. */
static void expect_value_text(const char* key, const char* want)
{
    Config* cfg = app_config(test_app());
    char* text = test_config_value_text(cfg, key);
    expect(text && strcmp(text, want) == 0, "%s reads back as '%s', expected '%s'",
           key, text ? text : "", want);
    free(text);
}

/* Is `cmd` bound to the key `vk` held with exactly the modifiers `mods`? */
static bool key_is_bound_to(Command cmd, int vk, int mods)
{
    Config* cfg = app_config(test_app());
    for (int i = 0; i < test_config_binding_count(cfg, cmd); ++i) {
        const Binding* b = test_config_binding(cfg, cmd, i);
        if (b && b->kind == TRIG_KEY && b->code == vk && b->mods == mods) return true;
    }
    return false;
}

/* Is `cmd` bound to the mouse gesture `gesture` in the area `area`? */
static bool gesture_is_bound_to(Command cmd, int gesture, int area)
{
    Config* cfg = app_config(test_app());
    for (int i = 0; i < test_config_binding_count(cfg, cmd); ++i) {
        const Binding* b = test_config_binding(cfg, cmd, i);
        if (b && b->kind == TRIG_MOUSE && b->code == gesture && b->area == area) return true;
    }
    return false;
}

/* --------------------------------------------------------------- T1.1 */

/* The defaults the specification promises. This table is the contract: the key
 * table in config.c has to match it, and every key config.c knows has to
 * appear here (the count check catches an undocumented key). */
/* "def" is the built-in default; "selftest" is what a self-test config holds
 * when the harness pins the key (empty when it does not). */
static const struct { const char* key; const char* def; } g_documented[] = {
    {"display-background",    "#000000"},
    {"bar-background",        "#333333"},
    {"text-color",            "#ffffff"},
    {"media-background-mode", "checkerboard"},
    {"media-background",      "display-background"},
    {"checker-tile",          "16"},
    {"image-gpu-rendering",     "none"},
    {"animation-gpu-rendering", "none"},
    {"video-gpu-rendering",     "d3d11"},

    {"window-width",          "800"},
    {"window-height",         "600"},
    {"bar-position",          "bottom"},
    {"bar-align",             "start"},
    {"bar-thickness",         "40"},
    {"bar-pad",               "8"},
    {"button-width",          "36"},
    {"button-height",         "24"},
    {"volume-slider-max-width", "150"},
    {"font-size",             "14"},
    {"ui-font-size",          "14"},
    {"font",                  "Consolas"},
    {"ui-font",               "Segoe UI"},

    {"text-selection-color",  "#6699cc"},
    {"text-line-highlight",   "#333333"},
    {"text-number-color",     "#c0c0c0"},
    {"text-number-background","#333333"},
    {"text-whitespace-color", "#ff8080"},
    {"text-caret-alpha",      "200"},
    {"text-caret-blink-ms",   "500"},
    {"text-caret-width",      "1"},
    {"text-tab-width",        "4"},
    {"text-number-pad",       "10"},
    {"text-whitespace-size",  "1"},

    {"control-bar-visibility","always"},
    {"fullscreen-bar-visibility","never"},
    {"time-label-mode",       "current"},
    {"default-zoom-image",     "auto-fit"},
    {"default-zoom-animation", "auto-fit"},
    {"default-zoom-video",     "fit"},
    {"zoom-step",             "0.1"},
    {"middle-zoom-step",      "0.004"},
    {"seek-step-seconds",     "10"},
    {"autoplay",              "true"},
    {"view-order-pattern",
        "*.bmp;*.jpg;*.jpeg;*.jpe;*.jif;*.jfif;*.jfi;"
        "*.png;*.apng;*.gif;*.svg;*.psd;*.psb;*.tga;*.ppm;*.pgm;"
        "*.ico;*.cur;*.ani;*.txt;*.md;"
        "*.mp4;*.mov;*.m4v;*.3gp;*.3g2;*.mkv;*.mk3d;*.webm;*.avi;*.flv;"
        "*.asf;*.wmv;*.mpg;*.mpeg;*.m2v;*.vob;*.ts;*.mts;*.m2ts;*.ogv;"
        "*.webp;*.pcx;*.pcc;*.dcx;*.tif;*.tiff;*.jbg;*.jbig;*.lerc1;*.lerc2;"
        "*.jp2;*.j2c;*.j2k;*.jpf;*.jpm;*.jpg2;*.jpc;*.jpx;*.jpt;"
        "*.jxl;*.ff;*.jxr;*.hdp;*.wdp;*.avif;*.avifs;*.wbmp;"
        "*.ras;*.sun;*.sunras;*.im1;*.im8;*.im24;*.im32;"
        "*.sgi;*.rgb;*.rgba;*.bw;*.int;*.inta;"
        "*.dds;*.pdn;"
        "*.3fr;*.ari;*.arw;*.bay;*.braw;*.crw;*.cr2;*.cr3;*.cap;*.data;*.dcs;*.dcr;"
        "*.dng;*.drf;*.eip;*.erf;*.fff;*.gpr;*.iiq;*.k25;*.kdc;*.mdc;*.mef;*.mos;"
        "*.mrw;*.nef;*.nrw;*.obm;*.orf;*.pef;*.ptx;*.pxn;*.r3d;*.raf;*.raw;*.rwl;"
        "*.rw2;*.rwz;*.sr2;*.srf;*.srw;*.x3f"},
    {"view-order-explorer",     "true"},
    {"view-order-fallback",     "modified-desc"},
    {"menu-items",            "play_pause?:{play?, pause?, seek_back, seek_forward, prev_frame, next_frame}, volume_mute?:{volume_mute, volume_up, volume_down}, prev, next, enter_fullscreen?, exit_fullscreen?, zoom_cycle:{zoom_cycle, zoom_in, zoom_out, -, zoom_auto, zoom_fit, zoom_fill, zoom_hundred}, 36.\"Pan\":{pan_left, pan_right, pan_up, pan_down}, layers?, -, show_in_explorer, open_externally, copy_filename, copy_reference, -, reload, rename, move_to_trash, -, settings, close"},
    {"split-layout",          "left-right"},
    {"split-separator",       "0.5"},
    {"split-separator-limit", "0.1"},
    {"split-separator-auto-limit", "0.2"},
    {"split-text-pattern",    "*.txt;*.md"},
    {"watch-changes",         "true"},
    {"remember-position",        "true"},
    {"window-title",             "basename"},
    {"remember-video-position",  "true"},
    {"remember-text-position",   "true"},
    {"remember-layer-visibility","true"},
    {"loading-overlay-ms",       "10"},
    {"window-x",              "-1"},
    {"window-y",              "-1"},
    {"window-maximized",      "false"},
    {"upscale-image",         "nearest"},
    {"downscale-image",       "linear"},
    {"upscale-animation",     "nearest"},
    {"downscale-animation",   "nearest"},
    {"upscale-video",         "nearest"},
    {"downscale-video",       "nearest"},
    {"video-decode-ahead",    "250"},
    {"video-hardware-decode", "auto"},
    {"loop-vieworder",        "true"},
    {"loop-videos",           "true"},
    {"loop-animations",       "true"},
    {"pan-beyond-edges",      "never"},
    {"pan-invert",            "false"},
    {"pan-navigate-touchscreen", "true"},
    {"pan-navigate-mouse",     "false"},
    {"pan-navigate-touchpad",  "true"},
    {"pan-coast-touchscreen",  "true"},
    {"pan-coast-mouse",        "true"},
    {"pan-coast-touchpad",     "true"},
    {"pan-navigate-speed-weight", "8"},
    {"pan-navigate-speed-window-ms", "500"},
    {"pan-coast-inertia-divisor", "1.5"},
    {"pan-coast-inertia-ms",    "16"},
    {"preload-prev-count",    "0"},
    {"preload-next-count",    "1"},
    {"preload-threads",       "2"},
    {"stream-animations",     "true"},
    {"shell-thumbnail-cache", "true"},
    {"loader-thread-worker-timeout-ms", "30000"},
    {"reopen-after-restart",  "true"},
    {"preserve-access-time",  "true"},
    {"touchpad-enabled",      "true"},
    {"touchpad-scale-x",      "1500"},
    {"touchpad-scale-y",      "1500"},

    {"bind-prev",             "mouse_back, left, media_prev, tap_on_display_left_quarter"},
    {"bind-next",             "mouse_forward, right, media_next, tap_on_display_right_quarter"},
    {"bind-play-pause",       "space, k, left_click_on_display, tap_on_display, media_play_pause"},
    {"bind-prev-frame",       "comma"},
    {"bind-next-frame",       "period"},
    {"bind-seek-back",        "j"},
    {"bind-seek-forward",     "l"},
    {"bind-fullscreen",       "f11, f, double_click_on_display, double_tap_on_display_center_half"},
    {"bind-exit-fullscreen",  "esc"},
    {"bind-zoom-cycle",       "o"},
    {"bind-zoom-in",          "plus"},
    {"bind-zoom-out",         "minus"},
    {"bind-pan-up",           "w"},
    {"bind-pan-left",         "a"},
    {"bind-pan-down",         "s"},
    {"bind-pan-right",        "d"},
    {"bind-auto-separator",   "double_click_on_split_divider, double_tap_on_split_divider"},
    {"bind-volume-up",        "volume_up"},
    {"bind-volume-down",      "volume_down"},
    {"bind-mute",             "m, volume_mute"},
    {"bind-rename",           "f2"},
    {"bind-explorer",         "u"},
    {"bind-copy-filename",    "ctrl+c"},
    {"bind-copy-reference",   "ctrl+shift+c"},
    {"bind-move-to-trash",    "delete"},
    {"bind-open-externally",  "e"},
    {"bind-reload",           "f5, ctrl+r"},
    {"bind-settings",         "ctrl+p"},
    {"bind-close-app",        "ctrl+w"},
    {"bind-rename-confirm",   "none"},
    {"bind-rename-cancel",    "none"},
    {"bind-settings-close",   "none"},
    {"bind-about",            "f1"},
    {"bind-open-menu",        "apps"},
    {"bind-reset-layers",     "none"},
    {"bind-close-layer-menu", "esc"},
};

static void t1_1_defaults(void)
{
    Config* cfg = app_config(test_app());
    test_config_reset(cfg);   /* undo the harness pins: this test checks the built-in defaults */

    int documented = (int)countof(g_documented);
    expect(test_config_key_count() == documented,
           "the config has %d keys but only %d are documented; every key must "
           "have a documented default", test_config_key_count(), documented);

    for (int i = 0; i < documented; ++i) {
        const char* key = g_documented[i].key;
        expect(test_config_key_exists(key), "documented key '%s' is missing", key);
        expect(strcmp(test_config_default_text(key), g_documented[i].def) == 0,
               "the default for '%s' is '%s', the specification says '%s'",
               key, test_config_default_text(key), g_documented[i].def);
        expect_value_text(key, g_documented[i].def);
    }

    /* Defaults must be self-consistent: the bar fits a padded row of buttons. */
    expect(cfg->bar_thickness >= cfg->button_h + 2 * cfg->bar_pad,
           "the default bar thickness (%d) does not fit button %d + 2 x pad %d",
           cfg->bar_thickness, cfg->button_h, cfg->bar_pad);

    /* Nothing was changed, so nothing needs writing. */
    expect(!test_config_dirty(cfg), "test_config_reset() left the config dirty");
    expect(!config_save(cfg), "config_save() wrote a file although nothing changed");
}

/* --------------------------------------------------------------- T1.2 */

static void t1_2_load_real_ini(Window* win)
{
    Config* cfg = window_config(win);
    test_config_here("t1-2.ini");

    const char* text =
        "# a real-world .ini: comments, blank lines, mixed case, spaces\n"
        "\n"
        "DISPLAY-BACKGROUND = FF0000     ; red, no leading '#'\n"
        "bar-background=#00ff00\n"
        "text-color=000000\n"
        "media-background-mode=Solid\n"
        "media-background=#123456\n"
        "checker-tile=32\n"
        "window-width=1024\n"
        "window-height=768\n"
        "bar-thickness=60\n"
        "image-gpu-rendering=none\n"
        "animation-gpu-rendering=none\n"
        "video-gpu-rendering=none\n"
        "font-size=24\n"
        "font=Courier New\n"
        "default-zoom-image=100\n"
        "default-zoom-animation=fill\n"
        "default-zoom-video=auto-fit\n"
        "zoom-step=0.25\n"
        "autoplay=false\n"
        "split-layout=top-bottom\n"
        "split-separator=0.25\n"
        "loop-videos=no\n"
        "upscale-image=linear\n"
        "bind-prev=home\n";

    write_ini(config_path(cfg), text);

    expect(config_load_file(cfg, config_path(cfg)), "config_load_file() failed: %s",
           util_last_error());
    expect(test_config_warning_count(cfg) == 0, "a valid .ini produced %d warnings",
           test_config_warning_count(cfg));

    expect(cfg->display_bg == color_bgr_of(0x00, 0x00, 0xFF),
           "display-background parsed as %02x%02x%02x",
           color_bgr_getr(cfg->display_bg), color_bgr_getg(cfg->display_bg),
           color_bgr_getb(cfg->display_bg));
    expect(cfg->bar_bg == color_bgr_of(0x00, 0xFF, 0x00),
           "bar-background parsed as %02x%02x%02x",
           color_bgr_getr(cfg->bar_bg), color_bgr_getg(cfg->bar_bg),
           color_bgr_getb(cfg->bar_bg));
    expect(cfg->media_bg_mode == MEDIA_BG_SOLID, "media-background-mode is %d, not solid",
           cfg->media_bg_mode);
    expect(cfg->media_bg == color_bgr_of(0x56, 0x34, 0x12),
           "media-background parsed as %02x%02x%02x",
           color_bgr_getr(cfg->media_bg), color_bgr_getg(cfg->media_bg),
           color_bgr_getb(cfg->media_bg));
    expect(cfg->checker_tile == 32, "checker-tile is %d", cfg->checker_tile);
    expect(cfg->logical_w == 1024 && cfg->logical_h == 768, "window size is %dx%d",
           cfg->logical_w, cfg->logical_h);
    expect(cfg->bar_thickness == 60, "bar-thickness is %d", cfg->bar_thickness);
    expect(cfg->font_size == 24, "font-size is %d", cfg->font_size);
    expect(cfg->font_name && strcmp(cfg->font_name, "Courier New") == 0,
           "font is '%s'", cfg->font_name ? cfg->font_name : "");
    expect(cfg->default_zoom_image == ZOOM_HUNDRED, "default-zoom-image is %d",
           (int)cfg->default_zoom_image);
    expect(cfg->default_zoom_animation == ZOOM_FILL, "default-zoom-animation is %d",
           (int)cfg->default_zoom_animation);
    expect(cfg->default_zoom_video == ZOOM_AUTO_FIT, "default-zoom-video is %d",
           (int)cfg->default_zoom_video);
    expect(cfg->zoom_step == 0.25, "zoom-step is %g", cfg->zoom_step);
    expect(!cfg->autoplay, "autoplay stayed on");
    expect(cfg->split_layout == SPLIT_TOP_BOTTOM, "split-layout is %d", cfg->split_layout);
    expect(cfg->split_separator == 0.25, "split-separator is %g", cfg->split_separator);
    expect(!cfg->loop_videos, "loop-videos stayed on");
    expect(cfg->upscale_image == SCALE_LINEAR, "upscale-image is %d", cfg->upscale_image);
    expect(key_is_bound_to(CMD_PREV, VK_HOME, 0), "bind-prev did not parse 'home'");
    expect(test_config_binding_count(cfg, CMD_PREV) == 1,
           "bind-prev=home produced %d triggers, expected 1",
           test_config_binding_count(cfg, CMD_PREV));

    /* A loaded file is not dirty: reloading it changes nothing. */
    expect(!test_config_dirty(cfg), "loading a file left the config dirty");

    /* The UI follows the loaded config on the next repaint. */
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    if (f) {
        expect_region_is(f, 0, 0, 0, 0, pixel_bgra_of(0x00, 0x00, 0xFF, 255),
                         "display background after loading an .ini");
        test_frame_free(f);
    }
}

/* --------------------------------------------------------------- T1.3 */

static void t1_3_garbage_values(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-3.ini");

    const char* text =
        "display-background=not a colour\n"
        "zoom-step=banana\n"
        "autoplay=maybe\n"
        "split-layout=diagonal\n"
        "bar-thickness=twelve\n"
        "bind-prev=qwerty\n"
        "checker-tile=\n"
        "this line is not a pair\n";

    write_ini(config_path(cfg), text);
    expect(config_load_file(cfg, config_path(cfg)), "the garbage file did not load");

    expect(test_config_warning_count(cfg) == 8, "8 bad lines produced %d warnings",
           test_config_warning_count(cfg));

    /* Every rejected value keeps the default. */
    expect(cfg->display_bg == color_bgr_of(0, 0, 0),
           "garbage changed display-background to %02x%02x%02x",
           color_bgr_getr(cfg->display_bg), color_bgr_getg(cfg->display_bg),
           color_bgr_getb(cfg->display_bg));
    expect(cfg->zoom_step == 0.1, "zoom-step became %g", cfg->zoom_step);
    expect(cfg->autoplay, "autoplay is off");
    expect(cfg->split_layout == SPLIT_LEFT_RIGHT, "split-layout became %d",
           cfg->split_layout);
    expect(cfg->bar_thickness == 40, "bar-thickness became %d", cfg->bar_thickness);
    expect(key_is_bound_to(CMD_PREV, VK_LEFT, 0), "the rejected bind-prev changed the default");
    expect(test_config_binding_count(cfg, CMD_PREV) == 4,
           "the rejected bind-prev left %d triggers, expected the 4 defaults",
           test_config_binding_count(cfg, CMD_PREV));
    expect(cfg->checker_tile == 16, "checker-tile became %d", cfg->checker_tile);

    expect(!test_config_dirty(cfg), "a file of rejected values marked the config dirty");

    /* Warnings are readable and identify the offending line. */
    int with_line = 0;
    for (int i = 0; i < test_config_warning_count(cfg); ++i)
        if (strstr(test_config_warning(cfg, i), "line ")) with_line++;
    expect(with_line == 8, "%d of 8 warnings name the offending line", with_line);
}

/* --------------------------------------------------------------- T1.4 */

static void t1_4_unknown_keys(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-4.ini");

    const char* text =
        "turbo-mode=on\n"
        "display-backgroundX=#ff0000\n"
        "display-background=#ffffff\n"
        "\n"
        "# a comment line\n"
        "; another comment\n";

    write_ini(config_path(cfg), text);
    expect(config_load_file(cfg, config_path(cfg)), "the file did not load");

    expect(test_config_warning_count(cfg) == 2, "two unknown keys produced %d warnings",
           test_config_warning_count(cfg));
    expect(strstr(test_config_warning(cfg, 0), "turbo-mode") != NULL,
           "the first warning does not mention turbo-mode: '%s'", test_config_warning(cfg, 0));
    expect(strstr(test_config_warning(cfg, 1), "display-backgroundX") != NULL,
           "the second warning does not mention display-backgroundX: '%s'",
           test_config_warning(cfg, 1));

    /* Comments and blank lines are not keys, so only the one real key applied. */
    expect(cfg->display_bg == color_bgr_of(0xFF, 0xFF, 0xFF), "the valid key was not applied");
    expect(cfg->bar_bg == color_bgr_of(0x33, 0x33, 0x33), "an unknown key changed bar-background");
    expect(!test_config_key_exists("display-backgroundX"),
           "'display-backgroundX' was accepted as a key");
}

/* --------------------------------------------------------------- T1.5 */

static void t1_5_dirty_only_writes(void)
{
    Config* cfg = app_config(test_app());
    test_config_reset(cfg);   /* the harness pins make the config dirty; this test needs a clean one */
    test_config_here("t1-5.ini");

    expect(!test_config_dirty(cfg), "a fresh config is dirty before anything changes");
    expect(!config_save(cfg), "config_save() wrote a file although nothing changed");

    test_config_set_int(cfg, "bar-thickness", 64);
    expect(test_config_dirty(cfg), "changing bar-thickness did not mark the config dirty");

    expect(config_save(cfg), "the first real change was not written");

    /* Saving again with no change in between writes nothing. */
    expect(!config_save(cfg), "a second save with no change wrote again");

    /* Setting a key to the value it already has is not a change. */
    test_config_set_int(cfg, "bar-thickness", 64);
    expect(!test_config_dirty(cfg), "setting a key to its current value marked it dirty");
    expect(!config_save(cfg), "a no-op change still wrote the file");

    test_config_set_int(cfg, "bar-thickness", 72);
    expect(config_save(cfg), "the second real change was not written");

    /* What landed on disk is exactly the canonical text. */
    size_t len = 0;
    char* on_disk = heap_read_file(config_path(cfg), &len);
    expect(on_disk != NULL, "could not read back %s", config_path(cfg));
    if (on_disk) {
        char* canonical = test_config_serialize(cfg);
        expect(len == strlen(canonical) && memcmp(on_disk, canonical, len) == 0,
               "the file on disk (%zu bytes) differs from the canonical text (%zu bytes)",
               len, strlen(canonical));
        free(canonical);
        free(on_disk);
    }
}

/* --------------------------------------------------------------- T1.6 */

static void t1_6_round_trip(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-6.ini");

    /* A config that exercises every value kind, including the alias. */
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x22, 0x21, 0x20));
    test_config_set_colour(cfg, "bar-background",     color_bgr_of(0x55, 0x44, 0x33));
    config_set(cfg, "media-background", "display-background");
    config_set(cfg, "media-background-mode", "solid");
    test_config_set_int(cfg, "checker-tile", 40);
    test_config_set_double(cfg, "split-separator", 0.125);
    test_config_set_double(cfg, "zoom-step", 0.05);
    config_set(cfg, "font", "Cascadia Mono");
    config_set(cfg, "ui-font", "Arial");
    config_set(cfg, "bind-pan-up", "w, up, mouse_forward_on_display");
    test_config_set_int(cfg, "preload-prev-count", 3);
    config_set(cfg, "view-order-pattern", "*.jpg;*.png;holiday*.txt");   /* ';' inside a value */
    test_config_set_int(cfg, "window-x", 25);
    test_config_set_int(cfg, "window-y", 30);

    char* canonical = test_config_serialize(cfg);
    size_t text_len = strlen(canonical);
    free(canonical);

    expect(config_save(cfg), "the changed config was not written");

    expect(config_load_file(cfg, config_path(cfg)), "the written file did not reload");

    size_t disk_len = 0;
    char* disk = heap_read_file(config_path(cfg), &disk_len);
    char* again = test_config_serialize(cfg);
    expect(disk != NULL && disk_len == text_len && memcmp(disk, again, disk_len) == 0,
           "re-serialising the loaded config produced different text");
    free(again);
    free(disk);

    /* Idempotent: re-saving a freshly loaded config writes nothing. */
    expect(!test_config_dirty(cfg), "loading a file left the config dirty");
    expect(!config_save(cfg), "re-saving an unchanged config wrote a second time");

    /* Spot-check that derived values survived too. */
    expect(cfg->media_bg == color_bgr_of(0x22, 0x21, 0x20),
           "the media-background alias did not survive the round trip");
    expect_value_text("media-background", "display-background");
    expect_value_text("view-order-pattern", "*.jpg;*.png;holiday*.txt");
    expect(cfg->font_name && strcmp(cfg->font_name, "Cascadia Mono") == 0,
           "the font name came back as '%s'", cfg->font_name ? cfg->font_name : "");
    expect(key_is_bound_to(CMD_PAN_UP, VK_UP, 0), "bind-pan-up's 'up' did not survive the round trip");
    expect(gesture_is_bound_to(CMD_PAN_UP, GEST_FORWARD_BUTTON, AREA_DISPLAY),
           "bind-pan-up's mouse trigger did not survive the round trip");
    expect(test_config_binding_count(cfg, CMD_PAN_UP) == 3,
           "bind-pan-up came back with %d triggers", test_config_binding_count(cfg, CMD_PAN_UP));
    expect(cfg->window_x == 25 && cfg->window_y == 30,
           "the window position came back as %d,%d",
           cfg->window_x, cfg->window_y);
}

/* --------------------------------------------------------------- T1.7 */

static void t1_7_clamps(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-7.ini");

    test_config_set_double(cfg, "split-separator", -3.0);
    expect(cfg->split_separator == 0.0,
           "split-separator -3 became %g, expected 0.0", cfg->split_separator);

    test_config_set_double(cfg, "split-separator", 1.7);
    expect(cfg->split_separator == 1.0,
           "split-separator 1.7 became %g, expected 1.0", cfg->split_separator);

    test_config_set_double(cfg, "zoom-step", 0.0);
    expect(cfg->zoom_step == 0.01, "zoom-step 0 became %g, expected 0.01",
           cfg->zoom_step);

    test_config_set_double(cfg, "zoom-step", -1.0);
    expect(cfg->zoom_step == 0.01, "zoom-step -1 became %g", cfg->zoom_step);

    test_config_set_double(cfg, "zoom-step", 99.0);
    expect(cfg->zoom_step == 10.0, "zoom-step 99 became %g, expected 10",
           cfg->zoom_step);

    test_config_set_int(cfg, "checker-tile", 0);
    expect(cfg->checker_tile == 1, "checker-tile 0 became %d", cfg->checker_tile);

    test_config_set_int(cfg, "bar-pad", -5);
    expect(cfg->bar_pad == 0, "bar-pad -5 became %d", cfg->bar_pad);

    expect(test_config_warning_count(cfg) == 7, "7 clamps produced %d warnings",
           test_config_warning_count(cfg));

    /* A band shorter than a padded row of buttons is kept as written. */
    test_config_set_int(cfg, "bar-thickness", 1);
    expect(cfg->bar_thickness == 1,
           "bar-thickness 1 became %d (button %d + 2 x pad %d)",
           cfg->bar_thickness, cfg->button_h, cfg->bar_pad);

    /* The clamped value is what gets written out. */
    expect_value_text("split-separator", "1");
}

/* --------------------------------------------------------------- T1.8 */

static void t1_8_colour_aliases(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-8.ini");

    /* By default the media background is an alias of the display background. */
    expect(cfg->media_bg_alias, "media-background is not an alias by default");
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x30, 0x20, 0x10));
    expect(cfg->media_bg == color_bgr_of(0x30, 0x20, 0x10),
           "the aliased media background did not follow the display background "
           "(it is %02x%02x%02x)",
           color_bgr_getr(cfg->media_bg), color_bgr_getg(cfg->media_bg),
           color_bgr_getb(cfg->media_bg));

    /* A literal colour breaks the alias. */
    test_config_set_colour(cfg, "media-background", color_bgr_of(0xCC, 0xBB, 0xAA));
    expect(!cfg->media_bg_alias, "a literal colour kept the alias");
    test_config_set_colour(cfg, "display-background", color_bgr_of(0x03, 0x02, 0x01));
    expect(cfg->media_bg == color_bgr_of(0xCC, 0xBB, 0xAA),
           "the media background no longer holds its literal colour");

    /* Re-naming the alias restores the tracking. */
    config_set(cfg, "media-background", "display-background");
    expect(cfg->media_bg == color_bgr_of(0x03, 0x02, 0x01),
           "re-aliasing did not copy the display colour");
    expect_value_text("media-background", "display-background");

    /* Malformed colours fall back to the previous value. */
    config_set(cfg, "media-background", "#12g456");
    expect(cfg->media_bg == color_bgr_of(0x03, 0x02, 0x01),
           "a malformed colour changed the media background");
    config_set(cfg, "bar-background", "12345");
    expect(cfg->bar_bg == color_bgr_of(0x33, 0x33, 0x33),
           "an out-of-range colour changed bar-background");
    expect(test_config_warning_count(cfg) == 2, "2 invalid colours produced %d warnings",
           test_config_warning_count(cfg));

    /* Three-digit shorthand expands (#f0f = #ff00ff) and serialises in full. */
    config_set(cfg, "text-color", "#f0f");
    expect(cfg->text_fg == color_bgr_of(0xFF, 0x00, 0xFF),
           "#f0f expanded to %02x%02x%02x",
           color_bgr_getr(cfg->text_fg), color_bgr_getg(cfg->text_fg),
           color_bgr_getb(cfg->text_fg));
    expect_value_text("text-color", "#ff00ff");
}

/* --------------------------------------------------------------- T1.9 */

static void t1_9_bindings_remap(Window* win)
{
    Config* cfg = window_config(win);
    test_config_here("t1-9.ini");

    int prev_before = test_input_command_exec_count(win, CMD_PREV);

    /* The documented default is a list: a key and a mouse gesture both run it. */
    expect(test_config_binding_count(cfg, CMD_PREV) == 4,
           "bind-prev carries %d triggers, expected 4", test_config_binding_count(cfg, CMD_PREV));
    test_ui_send_key(win, VK_LEFT);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 1,
           "the default left-arrow trigger did not run prev");

    /* Replacing the list drops the old triggers and installs the new ones. */
    expect(config_set(cfg, "bind-prev", "j, k"), "rebinding bind-prev was rejected");
    expect_value_text("bind-prev", "j, k");

    test_ui_send_key(win, VK_LEFT);
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 1,
           "left still triggered prev after the rebinding");

    test_ui_send_key(win, 'J');
    test_ui_send_key(win, 'K');
    expect(test_input_command_exec_count(win, CMD_PREV) == prev_before + 3,
           "the two new keys ran prev %d times, expected twice",
           test_input_command_exec_count(win, CMD_PREV) - (prev_before + 1));

    /* Other commands are untouched: the right arrow still runs next. */
    int next_before = test_input_command_exec_count(win, CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(win, CMD_NEXT) == next_before + 1,
           "remapping prev broke arrow-key dispatch for next");

    /* An unbound command runs nothing. */
    expect(config_set(cfg, "bind-prev", "none"), "unbinding bind-prev was rejected");
    int unbound_before = test_input_command_exec_count(win, CMD_PREV);
    test_ui_send_key(win, 'J');
    test_ui_send_key(win, VK_LEFT);
    expect(test_input_command_exec_count(win, CMD_PREV) == unbound_before,
           "an unbound key still ran prev (%d extra commands)",
           test_input_command_exec_count(win, CMD_PREV) - unbound_before);

    /* A nonsense trigger is refused; the list stays as it was. */
    expect(!config_set(cfg, "bind-prev", "j, qwertyuiop"), "an invalid trigger was accepted");
    expect(test_config_binding_count(cfg, CMD_PREV) == 0,
           "the rejected list left %d triggers on prev", test_config_binding_count(cfg, CMD_PREV));
    expect(test_config_warning_count(cfg) >= 1, "the invalid trigger produced no warning");

    /* Modifiers, mouse gestures and duplicates survive a write/read cycle. */
    config_set(cfg, "bind-prev", "left, shift+right, mouse_back_on_display, mouse_back_on_display");
    config_save(cfg);
    config_load_file(cfg, config_path(cfg));

    expect(test_config_binding_count(cfg, CMD_PREV) == 3,
           "the reloaded bind-prev carries %d triggers (duplicates are merged)",
           test_config_binding_count(cfg, CMD_PREV));
    expect(key_is_bound_to(CMD_PREV, VK_LEFT, 0), "the reloaded list lost 'left'");
    expect(key_is_bound_to(CMD_PREV, VK_RIGHT, KEY_MOD_SHIFT), "the reloaded list lost 'shift+right'");
    expect(gesture_is_bound_to(CMD_PREV, GEST_BACK_BUTTON, AREA_DISPLAY),
           "the reloaded list lost the mouse-back trigger");
    expect_value_text("bind-prev", "left, shift+right, mouse_back_on_display");

    /* A quarter or the middle half of the display is an area of its own, and its
     * suffix round-trips. */
    config_set(cfg, "bind-prev",
               "tap_on_display_left_quarter, tap_on_display_right_quarter, "
               "double_tap_on_display_center_half, tap");
    config_save(cfg);
    config_load_file(cfg, config_path(cfg));

    expect(test_config_binding_count(cfg, CMD_PREV) == 4,
           "the reloaded quarter list carries %d triggers",
           test_config_binding_count(cfg, CMD_PREV));
    expect(gesture_is_bound_to(CMD_PREV, GEST_TAP, AREA_DISPLAY_LEFT_QUARTER),
           "the reloaded list lost the left-quarter tap");
    expect(gesture_is_bound_to(CMD_PREV, GEST_TAP, AREA_DISPLAY_RIGHT_QUARTER),
           "the reloaded list lost the right-quarter tap");
    expect(gesture_is_bound_to(CMD_PREV, GEST_DOUBLE_TAP, AREA_DISPLAY_CENTER_HALF),
           "the reloaded list lost the center-half double tap");
    expect(gesture_is_bound_to(CMD_PREV, GEST_TAP, AREA_ANY),
           "the reloaded list lost the plain tap");
    expect_value_text("bind-prev",
                      "tap_on_display_left_quarter, tap_on_display_right_quarter, "
                      "double_tap_on_display_center_half, tap");

    /* The suffix belongs to a gesture, not to a bare name. */
    expect(!config_set(cfg, "bind-prev", "tap_left_quarter"),
           "a quarter suffix without a gesture was accepted");
    config_set(cfg, "bind-prev", "left");
}

/* --------------------------------------------------------------- T1.11 */

static void t1_11_invalid_input_changes_nothing(void)
{
    Config* cfg = app_config(test_app());
    test_config_reset(cfg);   /* the harness pins leave the config dirty; this test needs a clean one */
    test_config_here("t1-9.ini");

    char* before = test_config_serialize(cfg);

    expect(!test_config_set_int(cfg, "window-width", -100), "window-width -100 was accepted");
    expect(!test_config_set_int(cfg, "button-height", 0), "button-height 0 was accepted");
    expect(!test_config_set_int(cfg, "bar-thickness", -5), "bar-thickness -5 was accepted");
    expect(!test_config_set_int(cfg, "font-size", -3), "font-size -3 was accepted");
    expect(!config_set(cfg, "text-color", "12g456"),
           "the colour '12g456' was accepted");
    expect(!config_set(cfg, "display-background", "zzzzzz"),
           "an invalid colour string was accepted");
    expect(!config_set(cfg, "zoom-step", "1e999"), "zoom-step 1e999 was accepted");
    expect(!config_set(cfg, "autoplay", "truex"), "autoplay 'truex' was accepted");
    expect(!config_set(cfg, "split-layout", "sideways"), "split-layout 'sideways' accepted");
    expect(!config_set(cfg, NULL, "x"), "a NULL key was accepted");

    expect(cfg->logical_w == 800 && cfg->logical_h == 600,
           "the window size became %dx%d", cfg->logical_w, cfg->logical_h);
    expect(cfg->button_h == 24, "button-height became %d", cfg->button_h);
    expect(cfg->bar_thickness == 40, "bar-thickness became %d", cfg->bar_thickness);
    expect(cfg->text_fg == color_bgr_of(0xFF, 0xFF, 0xFF),
           "text colour became %02x%02x%02x",
           color_bgr_getr(cfg->text_fg), color_bgr_getg(cfg->text_fg),
           color_bgr_getb(cfg->text_fg));
    expect(cfg->zoom_step == 0.1, "zoom-step became %g", cfg->zoom_step);
    expect(cfg->autoplay, "autoplay is off");

    char* now = test_config_serialize(cfg);
    expect(strcmp(now, before) == 0, "invalid input changed the config");
    free(now);
    free(before);
    expect(!test_config_dirty(cfg), "invalid input marked the config dirty");
    expect(test_config_warning_count(cfg) == 10, "%d invalid inputs produced %d warnings",
           10, test_config_warning_count(cfg));
}

/* --------------------------------------------------------------- T1.14 */

static void t1_14_comments_and_bom(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-14.ini");

    const char* text =
        "\xEF\xBB\xBF"                                   /* UTF-8 BOM */
        "# window-x = 12 was commented out by hand\n"    /* '=' inside a comment*/
        "  ; checker-tile = 99, keep it off\n"
        "zoom-step = 0.2    ; inline comment\n"
        "view-order-pattern = *.bmp;*.png ; glued ';' is data, spaced ';' is a comment\n"
        "bar-background = #223344 # trailing hash\n"
        "font-size=22\n";

    write_ini(config_path(cfg), text);
    expect(config_load_file(cfg, config_path(cfg)), "the file did not load");
    expect(test_config_warning_count(cfg) == 0, "a clean file produced %d warnings",
           test_config_warning_count(cfg));

    expect(cfg->zoom_step == 0.2, "zoom-step is %g", cfg->zoom_step);
    expect(cfg->checker_tile == 16, "the commented-out key changed checker-tile to %d",
           cfg->checker_tile);
    expect(cfg->bar_bg == color_bgr_of(0x44, 0x33, 0x22),
           "bar-background parsed as %02x%02x%02x",
           color_bgr_getr(cfg->bar_bg), color_bgr_getg(cfg->bar_bg),
           color_bgr_getb(cfg->bar_bg));
    expect(cfg->font_size == 22, "font-size is %d", cfg->font_size);
    expect_value_text("view-order-pattern", "*.bmp;*.png");
    expect(!config_window_placement_known(cfg),
           "a comment mentioning window-x recorded a position");
}

/* --------------------------------------------------------------- T1.15 */

static void t1_15_values_that_do_not_fit(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-15.ini");

    /* A number outside the int range must be rejected, not silently wrapped. */
    expect(!test_config_set_int(cfg, "window-x", 9999999999LL),
           "window-x = 9999999999 was accepted");
    expect(cfg->window_x == -1, "window-x became %d after an overflow",
           cfg->window_x);
    expect(!test_config_set_int(cfg, "window-width", 2147483648LL),
           "window-width = 2147483648 was accepted");
    expect(cfg->logical_w == 800, "window-width became %d", cfg->logical_w);

    /* An empty string is not a font name. */
    expect(!config_set(cfg, "font", ""), "an empty font name was accepted");
    expect(cfg->font_name && strcmp(cfg->font_name, "Consolas") == 0,
           "the font became '%s'", cfg->font_name ? cfg->font_name : "");
    expect(!config_set(cfg, "ui-font", "   "), "a whitespace-only font name was accepted");

    /* The visibility enum is validated like every other enum. */
    expect(config_set(cfg, "control-bar-visibility", "always"),
           "control-bar-visibility=always was rejected");
    expect(cfg->bar_visibility == BAR_ALWAYS, "bar_visibility is %d",
           cfg->bar_visibility);
    expect(!config_set(cfg, "control-bar-visibility", "sometimes"),
           "an invalid visibility mode was accepted");
    expect(cfg->bar_visibility == BAR_ALWAYS,
           "the rejected visibility mode changed bar_visibility to %d",
           cfg->bar_visibility);

    /* The fullscreen rule is the same enum. */
    expect(config_set(cfg, "fullscreen-bar-visibility", "video+animation"),
           "fullscreen-bar-visibility=video+animation was rejected");
    expect(cfg->fullscreen_bar_visibility == BAR_VIDEO_ANIMATION,
           "fullscreen_bar_visibility is %d", (int)cfg->fullscreen_bar_visibility);
    expect(!config_set(cfg, "fullscreen-bar-visibility", "sometimes"),
           "an invalid fullscreen visibility mode was accepted");
    expect(cfg->fullscreen_bar_visibility == BAR_VIDEO_ANIMATION,
           "the rejected fullscreen mode changed fullscreen_bar_visibility to %d",
           (int)cfg->fullscreen_bar_visibility);

    /* The zoom enums take auto-fit; anything else is rejected. */
    expect(config_set(cfg, "default-zoom-video", "auto-fit"), "default-zoom-video=auto-fit was rejected");
    expect(cfg->default_zoom_video == ZOOM_AUTO_FIT, "default-zoom-video is %d",
           (int)cfg->default_zoom_video);
    expect(!config_set(cfg, "default-zoom-video", "autofit"), "an unknown zoom mode was accepted");
    expect(cfg->default_zoom_video == ZOOM_AUTO_FIT,
           "the rejected zoom mode changed default-zoom-video to %d",
           (int)cfg->default_zoom_video);

    expect(test_config_warning_count(cfg) == 7, "7 rejected values produced %d warnings",
           test_config_warning_count(cfg));
    expect(test_config_dirty(cfg), "the accepted change did not mark the config dirty");
}

/* --------------------------------------------------------------- T1.17 */

/* The config is shared: the UI thread writes it, loader threads read it. A
 * reader that briefly holds the lock can never see a half-applied change. */
static volatile LONG g_lock_reads      = 0;
static volatile LONG g_lock_inconsist = 0;

/* Helper threads get the config they must read as an argument: the test context
 * is per-thread, so a spawned thread cannot reach `test_app()`. */
typedef struct ConfigReader {
    Config* cfg;       /* [1..1] the config the thread locks */
    int     rounds;
} ConfigReader;

static DWORD WINAPI config_reader_thread(void* arg)
{
    ConfigReader* r = (ConfigReader*)arg;

    for (int i = 0; i < r->rounds; ++i) {
        Config* cfg = r->cfg;
        config_rlock(cfg);

        /* normalize() guarantees both; a torn read could break either. */
        if (cfg->media_bg_alias && cfg->media_bg != cfg->display_bg) ++g_lock_inconsist;

        /* Font names are heap strings that a setter frees and replaces, so a
         * locked read must always see one of the two names being written. */
        if (!cfg->font_name || (strcmp(cfg->font_name, "Consolas") != 0 &&
                              strcmp(cfg->font_name, "Segoe UI") != 0)) ++g_lock_inconsist;

        config_runlock(cfg);
        ++g_lock_reads;
    }
    return 0;
}

/* SRW locks are not re-entrant: a locked entry point uses the `*_locked`
 * helpers instead of acquiring the lock again. Shared mode still lets two
 * readers hold the lock at the same time. */
static volatile LONG g_shared_held = 0;

typedef struct SharedReader {
    Config*  cfg;      /* [1..1] the config both readers lock */
    HANDLE*  events;   /* [first_in, second_in] */
} SharedReader;

static DWORD WINAPI shared_reader_second(void* arg)
{
    const SharedReader* r = (const SharedReader*)arg;
    Config* cfg = r->cfg;

    if (WaitForSingleObject(r->events[0], 2000) != WAIT_OBJECT_0) return 1;

    config_rlock(cfg);
    InterlockedIncrement(&g_shared_held);
    gle_warnif(!SetEvent(r->events[1]));
    config_runlock(cfg);
    return 0;
}

static DWORD WINAPI shared_reader_first(void* arg)
{
    const SharedReader* r = (const SharedReader*)arg;
    Config* cfg = r->cfg;

    config_rlock(cfg);
    InterlockedIncrement(&g_shared_held);
    gle_warnif(!SetEvent(r->events[0]));

    /* Shared acquisition succeeds while this reader still holds the lock. */
    DWORD got = WaitForSingleObject(r->events[1], 2000);
    config_runlock(cfg);
    return got == WAIT_OBJECT_0 ? 0 : 1;
}

static void t1_17_lock_serializes_reads_and_writes(void)
{
    g_shared_held = 0; /* Reset for `--repeat` */
    Config* cfg = app_config(test_app());
    test_config_here("t1-17.ini");

    /* Two readers overlap: the second acquires the shared lock while the first
     * still holds it. A blocking acquisition would leave the second reader
     * stuck and the count at 1. */
    HANDLE events[2] = { CreateEvent(NULL, TRUE, FALSE, NULL),
                         CreateEvent(NULL, TRUE, FALSE, NULL) };
    SharedReader shared = { cfg, events };
    HANDLE a = CreateThread(NULL, 0, shared_reader_first, &shared, 0, NULL);
    HANDLE b = CreateThread(NULL, 0, shared_reader_second, &shared, 0, NULL);
    expect(a != NULL && b != NULL, "could not start the shared readers");

    DWORD wa = WaitForSingleObject(a, 2000);
    DWORD wb = WaitForSingleObject(b, 2000);
    gle_warnif(!CloseHandle(a));
    gle_warnif(!CloseHandle(b));
    gle_warnif(!CloseHandle(events[0]));
    gle_warnif(!CloseHandle(events[1]));
    expect(wa == WAIT_OBJECT_0 && wb == WAIT_OBJECT_0,
           "the overlapping readers did not finish");
    expect(g_shared_held == 2, "only %d readers got the shared lock",
           (int)g_shared_held);

    ConfigReader reader_args = { cfg, 3000 };
    HANDLE reader = CreateThread(NULL, 0, config_reader_thread, &reader_args, 0, NULL);
    char* why = win_error_text(GetLastError());
    expect(reader != NULL, "could not start the reader thread (error %s)", why);
    free(why);

    /* Opposite geometry values force normalize() to grow and shrink the bar;
     * the alias toggle makes the media colour follow the display colour. */
    for (int i = 0; i < 600; ++i) {
        test_config_set_int(cfg, "bar-pad", (i % 2) ? 40 : 1);
        test_config_set_int(cfg, "button-height", (i % 2) ? 2 : 60);
        if (i % 2) config_set(cfg, "media-background", "display-background");
        else       test_config_set_colour(cfg, "media-background", color_bgr_of(0x33, 0x22, 0x11));
        config_set(cfg, "font", (i % 2) ? "Consolas" : "Segoe UI");
    }

    DWORD waited = WaitForSingleObject(reader, 2000);
    gle_warnif(!CloseHandle(reader));
    char* why_wait = win_error_text(GetLastError());
    expect(waited == WAIT_OBJECT_0, "the reader thread did not finish (error %s)", why_wait);
    free(why_wait);

    expect(g_lock_reads > 0, "the reader thread read nothing");
    expect(g_lock_inconsist == 0, "%d of %d locked reads saw a half-applied config",
           g_lock_inconsist, g_lock_reads);

    /* The state left behind is the last write. bar-thickness is never written here,
     * so it keeps the value it started with. */
    expect(cfg->bar_pad == 40 && cfg->button_h == 2 &&
           cfg->bar_thickness == 40,
           "the final geometry is %d/%d/%d",
           cfg->bar_pad, cfg->button_h, cfg->bar_thickness);
}

/* --------------------------------------------------------------- T1.18 */

/* Derived rules run after the whole file is read, so they see the final value
 * of every key they depend on. */
static void t1_18_key_order_and_short_bar_thickness(void)
{
    Config* cfg = app_config(test_app());
    test_config_here("t1-18.ini");

    /* Geometry keys are read in the order they appear in the file. */
    write_ini(config_path(cfg),
             "bar-thickness=24\n"
             "bar-pad=0\n"
             "button-height=24\n");

    expect(config_load_file(cfg, config_path(cfg)), "the file did not load: %s",
           util_last_error());
    expect(test_config_warning_count(cfg) == 0, "a valid file produced %d warnings",
           test_config_warning_count(cfg));

    expect(cfg->bar_pad == 0, "bar-pad is %d", cfg->bar_pad);
    expect(cfg->button_h == 24, "button-height is %d", cfg->button_h);
    expect(cfg->bar_thickness == 24, "bar-thickness became %d", cfg->bar_thickness);

    /* Reordering the same three lines gives the same result. */
    write_ini(config_path(cfg),
             "button-height=24\n"
             "bar-thickness=24\n"
             "bar-pad=0\n");
    expect(config_load_file(cfg, config_path(cfg)), "the reordered file did not load");
    expect(cfg->bar_thickness == 24, "the reordered file gave a bar thickness of %d",
           cfg->bar_thickness);

    /* A band shorter than a padded row of buttons is kept as written. */
    write_ini(config_path(cfg),
             "bar-thickness=1\n"
             "button-height=20\n"
             "bar-pad=3\n");
    expect(config_load_file(cfg, config_path(cfg)), "the short-band file did not load");
    expect(cfg->bar_thickness == 1, "bar-thickness 1 became %d", cfg->bar_thickness);
}

/* --------------------------------------------------------------- T1.19 */

/* The default .ini is named after the exe, beside it: with a renamed exe the
 * file the app reads and writes changes name with it. */
static void t1_19_default_ini_is_named_after_the_exe(void)
{
    Config* cfg = app_config(test_app());
    test_config_set_path(cfg, NULL);                     /* back to the exe-derived default */
    const char* path = config_path(cfg);
    char* exe_name = heap_module_name();

    expect(path && path[0], "config_path() returned nothing with the default in place");
    expect(exe_name && exe_name[0], "heap_module_name() returned nothing");

    if (path && exe_name) {
        const char* dot = strrchr(exe_name, '.');
        char* want_name = heap_format("%.*s.ini",
                                      (int)(dot ? dot - exe_name : strlen(exe_name)), exe_name);
        expect(strcmp(path_basename(path), want_name) == 0,
               "the default .ini is named '%s', expected '%s'",
               path_basename(path), want_name);
        free(want_name);

        char* parent  = heap_parent_dir(path);
        char* exe_dir = heap_module_dir();
        expect(parent && exe_dir && strcmp(parent, exe_dir) == 0,
               "the default .ini '%s' is not next to the exe", path);
        free(parent);
        free(exe_dir);
    }

    /* An explicit path still wins over the default. */
    char* custom = test_private_path("t1-19.ini");
    test_config_set_path(cfg, custom);
    expect(strcmp(config_path(cfg), custom) == 0, "the explicit path was ignored");
    free(custom);

    /* ... and NULL restores the default again. */
    test_config_set_path(cfg, NULL);
    char* default_path = heap_module_sidecar("ini");
    expect(config_path(cfg) && default_path && strcmp(config_path(cfg), default_path) == 0,
           "the default was not restored");
    free(default_path);
    free(exe_name);
}

/* ------------------------------------------------------------ registration */
const Test phase1_tests[] = {
    UNIT_TEST("T1.1", "every key has the documented default", t1_1_defaults),
    INTEGRATION_TEST("T1.2", "a real .ini loads with typed values", t1_2_load_real_ini),
    UNIT_TEST("T1.3", "garbage values keep defaults and warn", t1_3_garbage_values),
    UNIT_TEST("T1.4", "unknown keys are ignored and warned about", t1_4_unknown_keys),
    UNIT_TEST("T1.5", "only a changed config is written", t1_5_dirty_only_writes),
    UNIT_TEST("T1.6", "write then reload gives the same config", t1_6_round_trip),
    UNIT_TEST("T1.7", "out-of-range values are clamped", t1_7_clamps),
    UNIT_TEST("T1.8", "the media-background colour alias", t1_8_colour_aliases),
    INTEGRATION_TEST("T1.9", "keyboard bindings come from the config", t1_9_bindings_remap),
    UNIT_TEST("T1.11", "invalid input changes nothing and warns", t1_11_invalid_input_changes_nothing),
    UNIT_TEST("T1.14", "BOM and comment lines are parsed", t1_14_comments_and_bom),
    UNIT_TEST("T1.15", "values that do not fit are rejected", t1_15_values_that_do_not_fit),
    UNIT_TEST("T1.17", "loader threads read the config through the lock", t1_17_lock_serializes_reads_and_writes),
    UNIT_TEST("T1.18", "keys apply in file order and a short bar height is kept", t1_18_key_order_and_short_bar_thickness),
    UNIT_TEST("T1.19", "the default .ini name follows the exe name", t1_19_default_ini_is_named_after_the_exe),
    TEST_TABLE_END,
};

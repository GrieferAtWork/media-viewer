#include "../definc.h"
//

#include "test_phase1.h"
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

/* Each test works on its own file; the core has already reset the config. */
static void start_config(const char* name)
{
    char* path = fixture_path(name);
    config_set_path(path);
    free(path);
}

/* Canonical text of a key, checked against the expected value. */
static void expect_value_text(const char* key, const char* want)
{
    char* text = test_config_value_text(key);
    expect(text && strcmp(text, want) == 0, "%s reads back as '%s', expected '%s'",
           key, text ? text : "", want);
    free(text);
}

/* Is `cmd` bound to the key `vk` held with exactly the modifiers `mods`? */
static bool key_is_bound_to(Command cmd, int vk, int mods)
{
    for (int i = 0; i < test_config_binding_count(cmd); ++i) {
        const Binding* b = test_config_binding(cmd, i);
        if (b && b->kind == TRIG_KEY && b->code == vk && b->mods == mods) return true;
    }
    return false;
}

/* Is `cmd` bound to the mouse gesture `gesture` in the area `area`? */
static bool gesture_is_bound_to(Command cmd, int gesture, int area)
{
    for (int i = 0; i < test_config_binding_count(cmd); ++i) {
        const Binding* b = test_config_binding(cmd, i);
        if (b && b->kind == TRIG_MOUSE && b->code == gesture && b->area == area) return true;
    }
    return false;
}

/* --------------------------------------------------------------- T1.1 */

/* The defaults the specification promises. This table is the contract: the key
   table in config.c has to match it, and every key config.c knows has to
   appear here (the count check catches an undocumented key). */
static const struct { const char* key; const char* def; } g_documented[] = {
    {"display-background",    "#000000"},
    {"bar-background",        "#333333"},
    {"text-color",            "#ffffff"},
    {"media-background-mode", "checkerboard"},
    {"media-background",      "display-background"},
    {"checker-tile",          "16"},

    {"window-width",          "800"},
    {"window-height",         "600"},
    {"bar-height",            "40"},
    {"bar-pad",               "8"},
    {"button-width",          "36"},
    {"button-height",         "24"},
    {"font-size",             "20"},
    {"ui-font-size",          "14"},
    {"font",                  "Consolas"},
    {"ui-font",               "Segoe UI"},

    {"fullscreen-hides-bar",  "true"},
    {"control-bar-visibility","video+animation"},
    {"default-zoom",          "auto-fit"},
    {"zoom-step",             "0.1"},
    {"autoplay",              "true"},
    {"view-order-pattern",    "*.bmp;*.jpg;*.jpeg;*.png;*.apng;*.gif;*.svg;*.psd;*.tga;*.ppm;*.pgm;*.ico;*.txt;*.md;*.mp4;*.mov;*.mkv;*.avi;*.flv"},
    {"split-layout",          "left-right"},
    {"split-separator",       "0.5"},
    {"split-text-pattern",    "*.txt;*.md"},
    {"watch-changes",         "true"},
    {"remember-position",     "true"},
    {"window-x",              "-1"},
    {"window-y",              "-1"},
    {"upscale-image",         "nearest"},
    {"downscale-image",       "linear"},
    {"upscale-animation",     "nearest"},
    {"downscale-animation",   "nearest"},
    {"upscale-video",         "nearest"},
    {"downscale-video",       "nearest"},
    {"loop-vieworder",        "true"},
    {"loop-videos",           "true"},
    {"loop-animations",       "true"},
    {"pan-beyond-edges",      "true"},
    {"preload-prev",          "false"},
    {"preload-next",          "true"},
    {"stream-animations",     "true"},
    {"loader-thread-worker-timeout-ms", "30000"},
    {"reopen-after-restart",  "true"},
    {"touchpad-enabled",      "true"},
    {"touchpad-scale-x",      "1500"},
    {"touchpad-scale-y",      "1500"},

    {"bind-prev",             "mouse_back, left, media_prev"},
    {"bind-next",             "mouse_forward, right, media_next"},
    {"bind-play-pause",       "space, left_click_on_media, media_play_pause"},
    {"bind-prev-frame",       "comma"},
    {"bind-next-frame",       "period"},
    {"bind-fullscreen",       "f11, f, double_click_on_media"},
    {"bind-exit-fullscreen",  "esc"},
    {"bind-zoom-cycle",       "o"},
    {"bind-zoom-in",          "plus"},
    {"bind-zoom-out",         "minus"},
    {"bind-pan-up",           "w"},
    {"bind-pan-left",         "a"},
    {"bind-pan-down",         "s"},
    {"bind-pan-right",        "d"},
    {"bind-volume-up",        "volume_up"},
    {"bind-volume-down",      "volume_down"},
    {"bind-mute",             "m, volume_mute"},
    {"bind-rename",           "f2"},
    {"bind-explorer",         "l"},
    {"bind-copy-filename",    "ctrl+c"},
    {"bind-open-externally",  "e"},
    {"bind-settings",         "ctrl+p"},
    {"bind-close-app",        "ctrl+w"},
    {"bind-rename-confirm",   "none"},
    {"bind-rename-cancel",    "none"},
    {"bind-settings-close",   "none"},
};

static void t1_1_defaults(void)
{
    config_reset();

    int documented = (int)(sizeof(g_documented) / sizeof(g_documented[0]));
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
    expect(config()->bar_height >= config()->button_h + 2 * config()->bar_pad,
           "the default bar height (%d) does not fit button %d + 2 x pad %d",
           config()->bar_height, config()->button_h, config()->bar_pad);

    /* Nothing was changed, so nothing needs writing. */
    expect(!test_config_dirty(), "config_reset() left the config dirty");
    expect(!config_save(), "config_save() wrote a file although nothing changed");
}

/* --------------------------------------------------------------- T1.2 */

static void t1_2_load_real_ini_body(Window* win)
{
    start_config("t1-2.ini");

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
        "bar-height=60\n"
        "font-size=24\n"
        "font=Courier New\n"
        "default-zoom=100\n"
        "zoom-step=0.25\n"
        "autoplay=false\n"
        "split-layout=top-bottom\n"
        "split-separator=0.25\n"
        "loop-videos=no\n"
        "upscale-image=linear\n"
        "bind-prev=home\n";

    write_ini(config_path(), text);

    expect(config_load_file(config_path()), "config_load_file() failed: %s",
           util_last_error());
    expect(test_config_warning_count() == 0, "a valid .ini produced %d warnings",
           test_config_warning_count());

    const Config* c = config();
    expect(c->display_bg[0] == 0xFF && c->display_bg[1] == 0x00 && c->display_bg[2] == 0x00,
           "display-background parsed as %02x%02x%02x",
           c->display_bg[0], c->display_bg[1], c->display_bg[2]);
    expect(c->bar_bg[0] == 0x00 && c->bar_bg[1] == 0xFF && c->bar_bg[2] == 0x00,
           "bar-background parsed as %02x%02x%02x",
           c->bar_bg[0], c->bar_bg[1], c->bar_bg[2]);
    expect(c->media_bg_mode == MEDIA_BG_SOLID, "media-background-mode is %d, not solid",
           c->media_bg_mode);
    expect(c->media_bg[0] == 0x12 && c->media_bg[1] == 0x34 && c->media_bg[2] == 0x56,
           "media-background parsed as %02x%02x%02x",
           c->media_bg[0], c->media_bg[1], c->media_bg[2]);
    expect(c->checker_tile == 32, "checker-tile is %d", c->checker_tile);
    expect(c->logical_w == 1024 && c->logical_h == 768, "window size is %dx%d",
           c->logical_w, c->logical_h);
    expect(c->bar_height == 60, "bar-height is %d", c->bar_height);
    expect(c->font_size == 24, "font-size is %d", c->font_size);
    expect(c->font_name && strcmp(c->font_name, "Courier New") == 0,
           "font is '%s'", c->font_name ? c->font_name : "");
    expect(c->default_zoom == ZOOM_HUNDRED, "default-zoom is %d", c->default_zoom);
    expect(c->zoom_step == 0.25, "zoom-step is %g", c->zoom_step);
    expect(!c->autoplay, "autoplay stayed on");
    expect(c->split_layout == SPLIT_TOP_BOTTOM, "split-layout is %d", c->split_layout);
    expect(c->split_separator == 0.25, "split-separator is %g", c->split_separator);
    expect(!c->loop_videos, "loop-videos stayed on");
    expect(c->upscale_image == SCALE_LINEAR, "upscale-image is %d", c->upscale_image);
    expect(key_is_bound_to(CMD_PREV, VK_HOME, 0), "bind-prev did not parse 'home'");
    expect(test_config_binding_count(CMD_PREV) == 1,
           "bind-prev=home produced %d triggers, expected 1",
           test_config_binding_count(CMD_PREV));

    /* A loaded file is not dirty: reloading it changes nothing. */
    expect(!test_config_dirty(), "loading a file left the config dirty");

    /* The UI follows the loaded config on the next repaint. */
    ui_invalidate(window_render(win));
    Frame* f = test_frame_capture(win, window_render(win));
    if (f) {
        expect_region_is(f, 0, 0, 0, 0, 0xFF, 0x00, 0x00, 255,
                         "display background after loading an .ini");
        test_frame_free(f);
    }
}

static void t1_2_load_real_ini(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t1_2_load_real_ini_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T1.3 */

static void t1_3_garbage_values(void)
{
    start_config("t1-3.ini");

    const char* text =
        "display-background=not a colour\n"
        "zoom-step=banana\n"
        "autoplay=maybe\n"
        "split-layout=diagonal\n"
        "bar-height=twelve\n"
        "bind-prev=qwerty\n"
        "checker-tile=\n"
        "this line is not a pair\n";

    write_ini(config_path(), text);
    expect(config_load_file(config_path()), "the garbage file did not load");

    expect(test_config_warning_count() == 8, "8 bad lines produced %d warnings",
           test_config_warning_count());

    /* Every rejected value keeps the default. */
    expect(config()->display_bg[0] == 0x00 && config()->display_bg[1] == 0x00 &&
           config()->display_bg[2] == 0x00,
           "garbage changed display-background to %02x%02x%02x",
           config()->display_bg[0], config()->display_bg[1], config()->display_bg[2]);
    expect(config()->zoom_step == 0.1, "zoom-step became %g", config()->zoom_step);
    expect(config()->autoplay, "autoplay is off");
    expect(config()->split_layout == SPLIT_LEFT_RIGHT, "split-layout became %d",
           config()->split_layout);
    expect(config()->bar_height == 40, "bar-height became %d", config()->bar_height);
    expect(key_is_bound_to(CMD_PREV, VK_LEFT, 0), "the rejected bind-prev changed the default");
    expect(test_config_binding_count(CMD_PREV) == 3,
           "the rejected bind-prev left %d triggers, expected the 3 defaults",
           test_config_binding_count(CMD_PREV));
    expect(config()->checker_tile == 16, "checker-tile became %d", config()->checker_tile);

    expect(!test_config_dirty(), "a file of rejected values marked the config dirty");

    /* Warnings are readable and identify the offending line. */
    int with_line = 0;
    for (int i = 0; i < test_config_warning_count(); ++i)
        if (strstr(test_config_warning(i), "line ")) with_line++;
    expect(with_line == 8, "%d of 8 warnings name the offending line", with_line);
}

/* --------------------------------------------------------------- T1.4 */

static void t1_4_unknown_keys(void)
{
    start_config("t1-4.ini");

    const char* text =
        "turbo-mode=on\n"
        "display-backgroundX=#ff0000\n"
        "display-background=#ffffff\n"
        "\n"
        "# a comment line\n"
        "; another comment\n";

    write_ini(config_path(), text);
    expect(config_load_file(config_path()), "the file did not load");

    expect(test_config_warning_count() == 2, "two unknown keys produced %d warnings",
           test_config_warning_count());
    expect(strstr(test_config_warning(0), "turbo-mode") != NULL,
           "the first warning does not mention turbo-mode: '%s'", test_config_warning(0));
    expect(strstr(test_config_warning(1), "display-backgroundX") != NULL,
           "the second warning does not mention display-backgroundX: '%s'",
           test_config_warning(1));

    /* Comments and blank lines are not keys, so only the one real key applied. */
    expect(config()->display_bg[0] == 0xFF && config()->display_bg[1] == 0xFF &&
           config()->display_bg[2] == 0xFF, "the valid key was not applied");
    expect(config()->bar_bg[0] == 0x33, "an unknown key changed bar-background");
    expect(!test_config_key_exists("display-backgroundX"),
           "'display-backgroundX' was accepted as a key");
}

/* --------------------------------------------------------------- T1.5 */

static void t1_5_dirty_only_writes(void)
{
    config_reset();
    start_config("t1-5.ini");

    expect(!test_config_dirty(), "a fresh config is dirty before anything changes");
    expect(!config_save(), "config_save() wrote a file although nothing changed");

    config_set_int("bar-height", 64);
    expect(test_config_dirty(), "changing bar-height did not mark the config dirty");

    expect(config_save(), "the first real change was not written");

    /* Saving again with no change in between writes nothing. */
    expect(!config_save(), "a second save with no change wrote again");

    /* Setting a key to the value it already has is not a change. */
    config_set_int("bar-height", 64);
    expect(!test_config_dirty(), "setting a key to its current value marked it dirty");
    expect(!config_save(), "a no-op change still wrote the file");

    config_set_int("bar-height", 72);
    expect(config_save(), "the second real change was not written");

    /* What landed on disk is exactly the canonical text. */
    size_t len = 0;
    char* on_disk = heap_read_file(config_path(), &len);
    expect(on_disk != NULL, "could not read back %s", config_path());
    if (on_disk) {
        char* canonical = config_serialize();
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
    start_config("t1-6.ini");

    /* A config that exercises every value kind, including the alias. */
    test_config_set_colour("display-background", 0x20, 0x21, 0x22);
    test_config_set_colour("bar-background",     0x33, 0x44, 0x55);
    config_set("media-background", "display-background");
    config_set("media-background-mode", "solid");
    config_set_int("checker-tile", 40);
    test_config_set_double("split-separator", 0.125);
    test_config_set_double("zoom-step", 0.05);
    config_set("font", "Cascadia Mono");
    config_set("ui-font", "Arial");
    config_set("bind-pan-up", "w, up, mouse_forward_on_media");
    test_config_set_bool("preload-prev", true);
    config_set("view-order-pattern", "*.jpg;*.png;holiday*.txt");   /* ';' inside a value */
    config_set_int("window-x", 25);
    config_set_int("window-y", 30);

    char* canonical = config_serialize();
    size_t text_len = strlen(canonical);
    free(canonical);

    expect(config_save(), "the changed config was not written");

    config_reset();
    expect(config_load_file(config_path()), "the written file did not reload");

    size_t disk_len = 0;
    char* disk = heap_read_file(config_path(), &disk_len);
    char* again = config_serialize();
    expect(disk != NULL && disk_len == text_len && memcmp(disk, again, disk_len) == 0,
           "re-serialising the loaded config produced different text");
    free(again);
    free(disk);

    /* Idempotent: re-saving a freshly loaded config writes nothing. */
    expect(!test_config_dirty(), "loading a file left the config dirty");
    expect(!config_save(), "re-saving an unchanged config wrote a second time");

    /* Spot-check that derived values survived too. */
    expect(config()->media_bg[0] == 0x20 && config()->media_bg[1] == 0x21 &&
           config()->media_bg[2] == 0x22,
           "the media-background alias did not survive the round trip");
    expect_value_text("media-background", "display-background");
    expect_value_text("view-order-pattern", "*.jpg;*.png;holiday*.txt");
    expect(config()->font_name && strcmp(config()->font_name, "Cascadia Mono") == 0,
           "the font name came back as '%s'", config()->font_name ? config()->font_name : "");
    expect(key_is_bound_to(CMD_PAN_UP, VK_UP, 0), "bind-pan-up's 'up' did not survive the round trip");
    expect(gesture_is_bound_to(CMD_PAN_UP, GEST_FORWARD_BUTTON, AREA_MEDIA),
           "bind-pan-up's mouse trigger did not survive the round trip");
    expect(test_config_binding_count(CMD_PAN_UP) == 3,
           "bind-pan-up came back with %d triggers", test_config_binding_count(CMD_PAN_UP));
    expect(config()->window_x == 25 && config()->window_y == 30,
           "the window position came back as %d,%d",
           config()->window_x, config()->window_y);
}

/* --------------------------------------------------------------- T1.7 */

static void t1_7_clamps(void)
{
    start_config("t1-7.ini");

    test_config_set_double("split-separator", -3.0);
    expect(config()->split_separator == 0.0,
           "split-separator -3 became %g, expected 0.0", config()->split_separator);

    test_config_set_double("split-separator", 1.7);
    expect(config()->split_separator == 1.0,
           "split-separator 1.7 became %g, expected 1.0", config()->split_separator);

    test_config_set_double("zoom-step", 0.0);
    expect(config()->zoom_step == 0.01, "zoom-step 0 became %g, expected 0.01",
           config()->zoom_step);

    test_config_set_double("zoom-step", -1.0);
    expect(config()->zoom_step == 0.01, "zoom-step -1 became %g", config()->zoom_step);

    test_config_set_double("zoom-step", 99.0);
    expect(config()->zoom_step == 10.0, "zoom-step 99 became %g, expected 10",
           config()->zoom_step);

    config_set_int("checker-tile", 0);
    expect(config()->checker_tile == 1, "checker-tile 0 became %d", config()->checker_tile);

    config_set_int("bar-pad", -5);
    expect(config()->bar_pad == 0, "bar-pad -5 became %d", config()->bar_pad);

    expect(test_config_warning_count() == 7, "7 clamps produced %d warnings",
           test_config_warning_count());

    /* A band too short for its own padding is grown, never rejected. */
    config_set_int("bar-height", 1);
    int min_bar = config()->button_h + 2 * config()->bar_pad;
    expect(config()->bar_height == min_bar,
           "bar-height 1 became %d, expected %d (button %d + 2 x pad %d)",
           config()->bar_height, min_bar, config()->button_h, config()->bar_pad);

    /* The clamped value is what gets written out. */
    expect_value_text("split-separator", "1");
}

/* --------------------------------------------------------------- T1.8 */

static void t1_8_colour_aliases(void)
{
    start_config("t1-8.ini");

    /* By default the media background is an alias of the display background. */
    expect(config()->media_bg_alias, "media-background is not an alias by default");
    test_config_set_colour("display-background", 0x10, 0x20, 0x30);
    expect(config()->media_bg[0] == 0x10 && config()->media_bg[1] == 0x20 &&
           config()->media_bg[2] == 0x30,
           "the aliased media background did not follow the display background "
           "(it is %02x%02x%02x)",
           config()->media_bg[0], config()->media_bg[1], config()->media_bg[2]);

    /* A literal colour breaks the alias. */
    test_config_set_colour("media-background", 0xAA, 0xBB, 0xCC);
    expect(!config()->media_bg_alias, "a literal colour kept the alias");
    test_config_set_colour("display-background", 0x01, 0x02, 0x03);
    expect(config()->media_bg[0] == 0xAA && config()->media_bg[1] == 0xBB &&
           config()->media_bg[2] == 0xCC,
           "the media background no longer holds its literal colour");

    /* Re-naming the alias restores the tracking. */
    config_set("media-background", "display-background");
    expect(config()->media_bg[0] == 0x01 && config()->media_bg[1] == 0x02 &&
           config()->media_bg[2] == 0x03, "re-aliasing did not copy the display colour");
    expect_value_text("media-background", "display-background");

    /* Malformed colours fall back to the previous value. */
    config_set("media-background", "#12g456");
    expect(config()->media_bg[0] == 0x01, "a malformed colour changed the media background");
    test_config_set_colour("bar-background", 300, -1, 0);
    expect(config()->bar_bg[0] == 0x33, "an out-of-range colour changed bar-background");
    expect(test_config_warning_count() == 2, "2 invalid colours produced %d warnings",
           test_config_warning_count());

    /* Three-digit shorthand expands (#f0f = #ff00ff) and serialises in full. */
    config_set("text-color", "#f0f");
    expect(config()->text_fg[0] == 0xFF && config()->text_fg[1] == 0x00 &&
           config()->text_fg[2] == 0xFF,
           "#f0f expanded to %02x%02x%02x",
           config()->text_fg[0], config()->text_fg[1], config()->text_fg[2]);
    expect_value_text("text-color", "#ff00ff");
}

/* --------------------------------------------------------------- T1.9 */

static void t1_9_bindings_remap_body(Window* win)
{
    start_config("t1-9.ini");

    int prev_before = test_input_command_exec_count(CMD_PREV);

    /* The documented default is a list: a key and a mouse gesture both run it. */
    expect(test_config_binding_count(CMD_PREV) == 3,
           "bind-prev carries %d triggers, expected 3", test_config_binding_count(CMD_PREV));
    test_ui_send_key(win, VK_LEFT);
    expect(test_input_command_exec_count(CMD_PREV) == prev_before + 1,
           "the default left-arrow trigger did not run prev");

    /* Replacing the list drops the old triggers and installs the new ones. */
    expect(config_set("bind-prev", "j, k"), "rebinding bind-prev was rejected");
    expect_value_text("bind-prev", "j, k");

    test_ui_send_key(win, VK_LEFT);
    expect(test_input_command_exec_count(CMD_PREV) == prev_before + 1,
           "left still triggered prev after the rebinding");

    test_ui_send_key(win, 'J');
    test_ui_send_key(win, 'K');
    expect(test_input_command_exec_count(CMD_PREV) == prev_before + 3,
           "the two new keys ran prev %d times, expected twice",
           test_input_command_exec_count(CMD_PREV) - (prev_before + 1));

    /* Other commands are untouched: the right arrow still runs next. */
    int next_before = test_input_command_exec_count(CMD_NEXT);
    test_ui_send_key(win, VK_RIGHT);
    expect(test_input_command_exec_count(CMD_NEXT) == next_before + 1,
           "remapping prev broke arrow-key dispatch for next");

    /* An unbound command runs nothing. */
    expect(config_set("bind-prev", "none"), "unbinding bind-prev was rejected");
    int unbound_before = test_input_command_exec_count(CMD_PREV);
    test_ui_send_key(win, 'J');
    test_ui_send_key(win, VK_LEFT);
    expect(test_input_command_exec_count(CMD_PREV) == unbound_before,
           "an unbound key still ran prev (%d extra commands)",
           test_input_command_exec_count(CMD_PREV) - unbound_before);

    /* A nonsense trigger is refused; the list stays as it was. */
    expect(!config_set("bind-prev", "j, qwertyuiop"), "an invalid trigger was accepted");
    expect(test_config_binding_count(CMD_PREV) == 0,
           "the rejected list left %d triggers on prev", test_config_binding_count(CMD_PREV));
    expect(test_config_warning_count() >= 1, "the invalid trigger produced no warning");

    /* Modifiers, mouse gestures and duplicates survive a write/read cycle. */
    config_set("bind-prev", "left, shift+right, mouse_back_on_media, mouse_back_on_media");
    config_save();
    config_reset();
    config_load_file(config_path());

    expect(test_config_binding_count(CMD_PREV) == 3,
           "the reloaded bind-prev carries %d triggers (duplicates are merged)",
           test_config_binding_count(CMD_PREV));
    expect(key_is_bound_to(CMD_PREV, VK_LEFT, 0), "the reloaded list lost 'left'");
    expect(key_is_bound_to(CMD_PREV, VK_RIGHT, KEY_MOD_SHIFT), "the reloaded list lost 'shift+right'");
    expect(gesture_is_bound_to(CMD_PREV, GEST_BACK_BUTTON, AREA_MEDIA),
           "the reloaded list lost the mouse-back trigger");
    expect_value_text("bind-prev", "left, shift+right, mouse_back_on_media");
}

static void t1_9_bindings_remap(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    t1_9_bindings_remap_body(win);
    window_destroy(win);
}

/* --------------------------------------------------------------- T1.11 */

static void t1_11_invalid_input_changes_nothing(void)
{
    config_reset();
    start_config("t1-9.ini");

    char* before = config_serialize();

    expect(!config_set_int("window-width", -100), "window-width -100 was accepted");
    expect(!config_set_int("button-height", 0), "button-height 0 was accepted");
    expect(!config_set_int("bar-height", -5), "bar-height -5 was accepted");
    expect(!config_set_int("font-size", -3), "font-size -3 was accepted");
    expect(!test_config_set_colour("text-color", 256, -1, 0),
           "the colour 256,-1,0 was accepted");
    expect(!config_set("display-background", "zzzzzz"),
           "an invalid colour string was accepted");
    expect(!config_set("zoom-step", "1e999"), "zoom-step 1e999 was accepted");
    expect(!config_set("autoplay", "truex"), "autoplay 'truex' was accepted");
    expect(!config_set("split-layout", "sideways"), "split-layout 'sideways' accepted");
    expect(!config_set(NULL, "x"), "a NULL key was accepted");

    expect(config()->logical_w == 800 && config()->logical_h == 600,
           "the window size became %dx%d", config()->logical_w, config()->logical_h);
    expect(config()->button_h == 24, "button-height became %d", config()->button_h);
    expect(config()->bar_height == 40, "bar-height became %d", config()->bar_height);
    expect(config()->text_fg[0] == 0xFF && config()->text_fg[1] == 0xFF &&
           config()->text_fg[2] == 0xFF,
           "text colour became %02x%02x%02x",
           config()->text_fg[0], config()->text_fg[1], config()->text_fg[2]);
    expect(config()->zoom_step == 0.1, "zoom-step became %g", config()->zoom_step);
    expect(config()->autoplay, "autoplay is off");

    char* now = config_serialize();
    expect(strcmp(now, before) == 0, "invalid input changed the config");
    free(now);
    free(before);
    expect(!test_config_dirty(), "invalid input marked the config dirty");
    expect(test_config_warning_count() == 10, "%d invalid inputs produced %d warnings",
           10, test_config_warning_count());
}

/* --------------------------------------------------------------- T1.10 */

static Window* t1_10_window_position_body(Window* win)
{
    /* A window writes the geometry it is built with, so the checks for a
       config with nothing remembered run before one exists. */
    window_destroy(win);
    start_config("t1-10.ini");
    config_reset();

    expect(!config_window_position_known(),
           "a fresh config claims a remembered position");
    char* ini = config_serialize();
    expect(strstr(ini, "window-x") == NULL,
           "the default file carries window-x/window-y although no position is known");
    free(ini);

    expect(win = window_create(NULL), "the window could not be created: %s",
           util_last_error());

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to move");
    if (!hwnd) return win;

    RECT outer;
    GetWindowRect(hwnd, &outer);
    int w = outer.right - outer.left;
    int h = outer.bottom - outer.top;

    const int nx = 137, ny = 211;
    SetWindowPos(hwnd, NULL, nx, ny, w, h, 0);
    test_input_pump(win);                        /* WM_MOVE is delivered, not waited on */

    expect(config()->remember_position, "remember-position is not true by default");
    expect(config_window_position_known(), "moving the window did not record a position");
    expect(config()->window_x == nx && config()->window_y == ny,
           "moving the window to %d,%d stored %d,%d",
           nx, ny, config()->window_x, config()->window_y);
    expect(test_config_dirty(), "a moved window did not mark the config dirty");
    expect(config_save(), "the remembered position was not written");

    /* Reload: the stored position is back. */
    config_reset();
    expect(config()->window_x == -1 && config()->window_y == -1,
           "config_reset() did not clear the remembered position");
    expect(config_load_file(config_path()), "the position file did not reload");
    expect(config()->window_x == nx && config()->window_y == ny,
           "the remembered position came back as %d,%d",
           config()->window_x, config()->window_y);

    /* A window created from that config opens where it was left. */
    window_destroy(win);
    expect(win = window_create(NULL), "the window could not be recreated: %s",
           util_last_error());
    GetWindowRect(window_handle(win), &outer);
    expect(outer.left == nx && outer.top == ny,
           "a recreated window opened at %d,%d instead of the remembered %d,%d",
           outer.left, outer.top, nx, ny);

    /* Turning remembering off drops the stored position at once. */
    test_config_set_bool("remember-position", false);
    expect(config()->window_x == -1 && config()->window_y == -1,
           "remember-position=false kept the position at %d,%d",
           config()->window_x, config()->window_y);
    expect(!config_window_position_known(),
           "remember-position=false still claims a remembered position");
    ini = config_serialize();
    expect(strstr(ini, "window-x") == NULL,
           "the serialised config still carries a position after forgetting it");
    free(ini);
    config_save();

    /* Moving the window now leaves the config untouched. */
    SetWindowPos(window_handle(win), NULL, 400, 400, w, h, 0);
    test_input_pump(win);
    expect(!test_config_dirty(), "moving the window changed the config while "
                                "remembering is off");
    expect(config()->window_x == -1 && config()->window_y == -1,
           "a moved window stored %d,%d while remembering is off",
           config()->window_x, config()->window_y);

    /* Leave the config at its defaults for the tests that follow. */
    config_reset();
    return win;
}

static void t1_10_window_position(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    window_destroy(t1_10_window_position_body(win));
}

/* --------------------------------------------------------------- T1.12 */

/* The window geometry - position and size - is part of the config. */
static Window* t1_12_window_size_body(Window* win)
{
    start_config("t1-12.ini");

    HWND hwnd = window_handle(win);
    expect(hwnd != NULL, "there is no window to resize");
    if (!hwnd) return win;

    UINT dpi = window_dpi(win);
    const int lw = 1024, lh = 720;

    window_set_size(win, dpi_scale(lw, dpi), dpi_scale(lh, dpi));
    test_input_pump(win);

    expect(config()->logical_w == lw && config()->logical_h == lh,
           "resizing the window to %dx%d logical recorded %dx%d",
           lw, lh, config()->logical_w, config()->logical_h);
    expect(test_config_dirty(), "resizing the window did not mark the config dirty");
    expect(config_save(), "the new window size was not written");

    /* Fullscreen is the monitor's geometry, not the window's: entering it must
       not overwrite the remembered size or position. */
    int saved_w = config()->logical_w, saved_h = config()->logical_h;
    int saved_x = config()->window_x, saved_y = config()->window_y;

    window_set_fullscreen(win, true);
    test_input_pump(win);
    expect(window_is_fullscreen(win), "the fullscreen test could not enter fullscreen");
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "fullscreen recorded the monitor size as %dx%d",
           config()->logical_w, config()->logical_h);
    expect(config()->window_x == saved_x && config()->window_y == saved_y,
           "fullscreen stored the window origin as %d,%d",
           config()->window_x, config()->window_y);

    window_set_fullscreen(win, false);
    test_input_pump(win);

    /* Reload and rebuild: the window opens at the remembered size. */
    config_reset();
    expect(config_load_file(config_path()), "the size file did not reload");
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "the remembered size came back as %dx%d",
           config()->logical_w, config()->logical_h);

    window_destroy(win);
    expect(win = window_create(NULL), "the window could not be recreated: %s",
           util_last_error());
    int cw, ch;
    window_get_client_size(win, &cw, &ch);
    expect(cw == dpi_scale(saved_w, window_dpi(win)) && ch == dpi_scale(saved_h, window_dpi(win)),
          "a recreated window has a %dx%d client area, expected %dx%d",
          cw, ch, dpi_scale(saved_w, window_dpi(win)), dpi_scale(saved_h, window_dpi(win)));

    /* Leaving remembering off stops recording, but keeps the last size. */
    test_config_set_bool("remember-position", false);
    config_save();                                  /* the switch itself is a change */
    window_set_size(win, dpi_scale(500, window_dpi(win)), dpi_scale(400, window_dpi(win)));
    test_input_pump(win);
    expect(config()->logical_w == saved_w && config()->logical_h == saved_h,
           "a resize was recorded while remember-position was off (%dx%d)",
           config()->logical_w, config()->logical_h);
    expect(!test_config_dirty(), "resizing while remembering is off marked the config dirty");

    config_reset();
    return win;
}

static void t1_12_window_size(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    window_destroy(t1_12_window_size_body(win));
}

/* --------------------------------------------------------------- T1.13 */

/* A remembered position may legitimately be negative: the placeholder default
   (-1) must not be confused with a real coordinate. */
static void t1_13_negative_position(void)
{
    start_config("t1-13.ini");

    expect(!config_window_position_known(), "a fresh config should not know a position");

    config_note_window_position(-300, -150);
    expect(config_window_position_known(), "note_window_position did not record the origin");
    expect(config()->window_x == -300 && config()->window_y == -150,
           "the origin was stored as %d,%d", config()->window_x, config()->window_y);
    expect(test_config_dirty(), "a new position did not mark the config dirty");

    char* text = config_serialize();
    expect(strstr(text, "window-x=-300") != NULL, "the position serialised as '%s'", text);
    free(text);

    config_save();
    config_reset();
    expect(config_load_file(config_path()), "the position file did not reload");
    expect(config_window_position_known(), "the reloaded position is not flagged as known");
    expect(config()->window_x == -300 && config()->window_y == -150,
           "the negative position came back as %d,%d",
           config()->window_x, config()->window_y);

    /* Re-noting the same origin is not a change. */
    config_note_window_position(-300, -150);
    expect(!test_config_dirty(), "re-noting the same position marked the config dirty");
}

/* --------------------------------------------------------------- T1.14 */

static void t1_14_comments_and_bom(void)
{
    start_config("t1-14.ini");

    const char* text =
        "\xEF\xBB\xBF"                                   /* UTF-8 BOM           */
        "# window-x = 12 was commented out by hand\n"    /* '=' inside a comment*/
        "  ; checker-tile = 99, keep it off\n"
        "zoom-step = 0.2    ; inline comment\n"
        "view-order-pattern = *.bmp;*.png ; glued ';' is data, spaced ';' is a comment\n"
        "bar-background = #223344 # trailing hash\n"
        "font-size=22\n";

    write_ini(config_path(), text);
    expect(config_load_file(config_path()), "the file did not load");
    expect(test_config_warning_count() == 0, "a clean file produced %d warnings",
           test_config_warning_count());

    expect(config()->zoom_step == 0.2, "zoom-step is %g", config()->zoom_step);
    expect(config()->checker_tile == 16, "the commented-out key changed checker-tile to %d",
           config()->checker_tile);
    expect(config()->bar_bg[0] == 0x22 && config()->bar_bg[1] == 0x33 &&
           config()->bar_bg[2] == 0x44,
           "bar-background parsed as %02x%02x%02x",
           config()->bar_bg[0], config()->bar_bg[1], config()->bar_bg[2]);
    expect(config()->font_size == 22, "font-size is %d", config()->font_size);
    expect_value_text("view-order-pattern", "*.bmp;*.png");
    expect(!config_window_position_known(),
           "a comment mentioning window-x recorded a position");
}

/* --------------------------------------------------------------- T1.15 */

static void t1_15_values_that_do_not_fit(void)
{
    start_config("t1-15.ini");

    /* A number outside the int range must be rejected, not silently wrapped. */
    expect(!config_set_int("window-x", 9999999999LL),
           "window-x = 9999999999 was accepted");
    expect(config()->window_x == -1, "window-x became %d after an overflow",
           config()->window_x);
    expect(!config_set_int("window-width", 2147483648LL),
           "window-width = 2147483648 was accepted");
    expect(config()->logical_w == 800, "window-width became %d", config()->logical_w);

    /* An empty string is not a font name. */
    expect(!config_set("font", ""), "an empty font name was accepted");
    expect(config()->font_name && strcmp(config()->font_name, "Consolas") == 0,
           "the font became '%s'", config()->font_name ? config()->font_name : "");
    expect(!config_set("ui-font", "   "), "a whitespace-only font name was accepted");

    /* The visibility enum is validated like every other enum. */
    expect(config_set("control-bar-visibility", "always"),
           "control-bar-visibility=always was rejected");
    expect(config()->bar_visibility == BAR_ALWAYS, "bar_visibility is %d",
           config()->bar_visibility);
    expect(!config_set("control-bar-visibility", "sometimes"),
           "an invalid visibility mode was accepted");
    expect(config()->bar_visibility == BAR_ALWAYS,
           "the rejected visibility mode changed bar_visibility to %d",
           config()->bar_visibility);

    /* The zoom enum takes auto-fit; anything else is rejected. */
    expect(config_set("default-zoom", "auto-fit"), "default-zoom=auto-fit was rejected");
    expect(config()->default_zoom == ZOOM_AUTO_FIT, "default-zoom is %d",
           (int)config()->default_zoom);
    expect(!config_set("default-zoom", "autofit"), "an unknown zoom mode was accepted");
    expect(config()->default_zoom == ZOOM_AUTO_FIT,
           "the rejected zoom mode changed default-zoom to %d",
           (int)config()->default_zoom);

    expect(test_config_warning_count() == 6, "6 rejected values produced %d warnings",
           test_config_warning_count());
    expect(test_config_dirty(), "the accepted change did not mark the config dirty");
}

/* --------------------------------------------------------------- T1.16 */

/* Recreating the window must not accumulate GDI objects. */
static Window* t1_16_window_recreation_leak_body(Window* win)
{
    size_t before = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);

    window_destroy(win);
    config_reset();
    win = window_create(NULL);
    window_destroy(win);
    config_reset();
    win = window_create(NULL);

    size_t after = GetGuiResources(GetCurrentProcess(), GR_GDIOBJECTS);
    expect(after <= before, "two window recreations leaked %zu GDI objects",
           after - before);

    /* The last creation is the window this test hands back. */
    expect(window_handle(win) != NULL, "the recreated window is not there");
    return win;
}

static void t1_16_window_recreation_leak(void)
{
    Window* win = window_create(NULL);
    if (!win) {
        expect(false, "the test window could not be created");
        return;
    }
    window_destroy(t1_16_window_recreation_leak_body(win));
}

/* --------------------------------------------------------------- T1.17 */

/* The config is shared: the UI thread writes it, loader threads read it. A
   reader that briefly holds the lock can never see a half-applied change. */
static volatile LONG g_lock_reads      = 0;
static volatile LONG g_lock_inconsist = 0;

static DWORD WINAPI config_reader_thread(void* arg)
{
    const int iterations = (int)(size_t)arg;

    for (int i = 0; i < iterations; ++i) {
        config_lock();
        const Config* c = config();

        /* normalize() guarantees both; a torn read could break either. */
        if (c->bar_height < c->button_h + 2 * c->bar_pad) ++g_lock_inconsist;
        if (c->media_bg_alias && memcmp(c->media_bg, c->display_bg, 3) != 0) ++g_lock_inconsist;

        /* Font names are heap strings that a setter frees and replaces, so a
           locked read must always see one of the two names being written. */
        if (!c->font_name || (strcmp(c->font_name, "Consolas") != 0 &&
                              strcmp(c->font_name, "Segoe UI") != 0)) ++g_lock_inconsist;

        config_unlock();
        ++g_lock_reads;
    }
    return 0;
}

static void t1_17_lock_serializes_reads_and_writes(void)
{
    start_config("t1-17.ini");

    /* Critical sections are re-entrant: a setter called while the lock is
       already held must work, not deadlock. */
    config_lock();
    bool nested_ok = config_set_int("checker-tile", 20);
    config_unlock();
    config_unlock();
    expect(nested_ok, "a setter inside a held lock was rejected");
    expect(config()->checker_tile == 20, "the nested setter left checker-tile at %d",
           config()->checker_tile);

    HANDLE reader = CreateThread(NULL, 0, config_reader_thread,
                                 (void*)(intptr_t)3000, 0, NULL);
    expect(reader != NULL, "could not start the reader thread (error %lu)",
           (unsigned long)GetLastError());

    /* Opposite geometry values force normalize() to grow and shrink the bar;
       the alias toggle makes the media colour follow the display colour. */
    for (int i = 0; i < 600; ++i) {
        config_set_int("bar-pad", (i % 2) ? 40 : 1);
        config_set_int("button-height", (i % 2) ? 2 : 60);
        if (i % 2) config_set("media-background", "display-background");
        else       test_config_set_colour("media-background", 0x11, 0x22, 0x33);
        config_set("font", (i % 2) ? "Consolas" : "Segoe UI");
    }

    DWORD waited = WaitForSingleObject(reader, 2000);
    CloseHandle(reader);
    expect(waited == WAIT_OBJECT_0, "the reader thread did not finish (error %lu)",
           (unsigned long)GetLastError());

    expect(g_lock_reads > 0, "the reader thread read nothing");
    expect(g_lock_inconsist == 0, "%d of %d locked reads saw a half-applied config",
           g_lock_inconsist, g_lock_reads);

    /* The state left behind is the last write. normalize() only ever grows
       bar-height, so the peak (60 + 2*40) survives. */
    expect(config()->bar_pad == 40 && config()->button_h == 2 &&
           config()->bar_height == 140,
           "the final geometry is %d/%d/%d",
           config()->bar_pad, config()->button_h, config()->bar_height);
}

/* --------------------------------------------------------------- T1.18 */

/* Derived rules run after the whole file is read, so a key is never clamped
   against a default that a later line of the same file overrides. */
static void t1_18_derived_rules_after_the_whole_file(void)
{
    start_config("t1-18.ini");

    /* bar-height is the first line: at that point bar-pad and button-height
       are still the defaults, and the band rule must not fire yet. */
    write_ini(config_path(),
             "bar-height=24\n"
             "bar-pad=0\n"
             "button-height=24\n");

    expect(config_load_file(config_path()), "the file did not load: %s",
           util_last_error());
    expect(test_config_warning_count() == 0, "a valid file produced %d warnings",
           test_config_warning_count());

    expect(config()->bar_pad == 0, "bar-pad is %d", config()->bar_pad);
    expect(config()->button_h == 24, "button-height is %d", config()->button_h);
    expect(config()->bar_height == 24,
           "bar-height became %d, expected the written 24 (button %d + 2 x pad %d)",
           config()->bar_height, config()->button_h, config()->bar_pad);

    /* Reordering the same three lines gives the same result. */
    write_ini(config_path(),
             "button-height=24\n"
             "bar-height=24\n"
             "bar-pad=0\n");
    expect(config_load_file(config_path()), "the reordered file did not load");
    expect(config()->bar_height == 24, "the reordered file gave a bar height of %d",
           config()->bar_height);

    /* The rule still grows a band that is genuinely too short. */
    write_ini(config_path(),
             "bar-height=1\n"
             "button-height=20\n"
             "bar-pad=3\n");
    expect(config_load_file(config_path()), "the short-band file did not load");
    expect(config()->bar_height == 26, "bar-height 1 grew to %d, expected 26",
           config()->bar_height);
}

/* ------------------------------------------------------------ registration */

const Test phase1_tests[] = {
    { "T1.1", "every key has the documented default", t1_1_defaults },
    { "T1.2", "a real .ini loads with typed values", t1_2_load_real_ini },
    { "T1.3", "garbage values keep defaults and warn", t1_3_garbage_values },
    { "T1.4", "unknown keys are ignored and warned about", t1_4_unknown_keys },
    { "T1.5", "only a changed config is written", t1_5_dirty_only_writes },
    { "T1.6", "write then reload gives the same config", t1_6_round_trip },
    { "T1.7", "out-of-range values are clamped", t1_7_clamps },
    { "T1.8", "the media-background colour alias", t1_8_colour_aliases },
    { "T1.9", "keyboard bindings come from the config", t1_9_bindings_remap },
    { "T1.10", "window position is remembered", t1_10_window_position },
    { "T1.11", "invalid input changes nothing and warns", t1_11_invalid_input_changes_nothing },
    { "T1.12", "window size is remembered", t1_12_window_size },
    { "T1.13", "a negative position round-trips", t1_13_negative_position },
    { "T1.14", "BOM and comment lines are parsed", t1_14_comments_and_bom },
    { "T1.15", "values that do not fit are rejected", t1_15_values_that_do_not_fit },
    { "T1.16", "recreating the window leaks no GDI objects", t1_16_window_recreation_leak },
    { "T1.17", "loader threads read the config through the lock", t1_17_lock_serializes_reads_and_writes },
    { "T1.18", "derived rules see the whole file, not just the lines read so far", t1_18_derived_rules_after_the_whole_file },
    { NULL, NULL, NULL },   /* end of table */
};

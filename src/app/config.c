#include "definc.h"

#include "config.h"
#include "config_bindings.h"
#include "menu_layout.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

/* --------------------------------------------------------------------------
   Every tunable in one key table: default, kind, storage in Config, valid range.
   Parsing, UI setters and serialisation share one validate-and-store path; invalid
   input keeps the previous value and records a warning. doc/config.md.
   -------------------------------------------------------------------------- */

typedef enum ValKind {
    K_BOOL, K_INT, K_FLOAT, K_COLOUR, K_ENUM, K_BINDING, K_STRING, K_LAYOUT
} ValKind;

typedef struct KeyDef {
    const char*  name;
    ValKind      kind;
    const char*  def;          /* documented default, in .ini syntax */
    size_t       offset;       /* address of the field inside Config */
    double       min, max;     /* valid range, when has_range is set */
    bool         has_range;
    bool         clamp;        /* out of range -> clamp; otherwise keep old */
    const char*  enums[8];     /* valid enum/key names, when applicable     */
    int          enum_count;
    int          slot;         /* the command a K_BINDING key belongs to    */
} KeyDef;

#define OFF(field) offsetof(Config, field)

/* The built-in right-click menu: see doc/config.md for the grammar. */
#define MENU_LAYOUT_DEFAULT \
    "play_pause?:{seek_back, seek_forward, prev_frame, next_frame}, " \
    "volume_mute?:{volume_up, volume_down}, " \
    "prev, next, enter_fullscreen?, exit_fullscreen?, " \
    "zoom_cycle:{zoom_in, zoom_out, -, zoom_auto, zoom_fit, zoom_fill, zoom_hundred}, " \
    "36.\"Pan\":{pan_left, pan_right, pan_up, pan_down}, " \
    "-, show_in_explorer, open_externally, copy_filename, copy_reference, " \
    "-, reload, rename, move_to_trash, " \
    "-, settings, close"

/* Order == the order the .ini is written in. Keys that depend on earlier
   keys (media-background following display-background) must come after them. */
static const KeyDef g_keys[] = {
    {"display-background",    K_COLOUR, "#000000", OFF(display_bg),      0,   0,     false, false, {NULL}, 0},
    {"bar-background",        K_COLOUR, "#333333", OFF(bar_bg),          0,   0,     false, false, {NULL}, 0},
    {"text-color",            K_COLOUR, "#ffffff", OFF(text_fg),         0,   0,     false, false, {NULL}, 0},
    {"media-background-mode", K_ENUM,   "checkerboard", OFF(media_bg_mode), 0, 1, true, false,
        {"checkerboard", "solid"}, 2},
    {"media-background",      K_COLOUR, "display-background", OFF(media_bg), 0, 0, false, false, {NULL}, 0},
    {"checker-tile",          K_INT,    "16",      OFF(checker_tile),     1,   10000,  true, true, {NULL}, 0},

    {"window-width",          K_INT,    "800",     OFF(logical_w),        1,   100000, true, false, {NULL}, 0},
    {"window-height",         K_INT,    "600",     OFF(logical_h),        1,   100000, true, false, {NULL}, 0},
    /* bar-height is accepted at 1; normalize() grows it to fit its padding. */
    {"bar-height",            K_INT,    "40",      OFF(bar_height),       1,   100000, true, false, {NULL}, 0},
    {"bar-pad",               K_INT,    "8",       OFF(bar_pad),          0,   10000,  true, true, {NULL}, 0},
    {"button-width",          K_INT,    "36",      OFF(button_w),         1,   100000, true, false, {NULL}, 0},
    {"button-height",         K_INT,    "24",      OFF(button_h),         1,   100000, true, false, {NULL}, 0},
    {"volume-slider-max-width", K_INT,  "150",    OFF(volume_slider_max_w), 1, 100000, true, false, {NULL}, 0},
    {"font-size",             K_INT,    "14",      OFF(font_size),        1,   10000,  true, false, {NULL}, 0},
    {"ui-font-size",          K_INT,    "14",      OFF(ui_font_size),     1,   10000,  true, false, {NULL}, 0},
    {"font",                  K_STRING, "Consolas", OFF(font_name),       0,   0,     false, false, {NULL}, 0},
    {"ui-font",               K_STRING, "Segoe UI", OFF(ui_font_name),    0,   0,     false, false, {NULL}, 0},

    /* Text pane (Scintilla): sizes are pane pixels, taken as given. */
    {"text-selection-color",  K_COLOUR, "#6699cc", OFF(text_selection),   0,   0,     false, false, {NULL}, 0},
    {"text-line-highlight",   K_COLOUR, "#333333", OFF(text_line_bg),     0,   0,     false, false, {NULL}, 0},
    {"text-number-color",     K_COLOUR, "#c0c0c0", OFF(text_number_fg),   0,   0,     false, false, {NULL}, 0},
    {"text-number-background",K_COLOUR, "#333333", OFF(text_number_bg),   0,   0,     false, false, {NULL}, 0},
    {"text-whitespace-color", K_COLOUR, "#ff8080", OFF(text_ws_fg),       0,   0,     false, false, {NULL}, 0},
    {"text-caret-alpha",      K_INT,    "200",     OFF(caret_alpha),      0,   255,   true, true,  {NULL}, 0},
    {"text-caret-blink-ms",   K_INT,    "500",     OFF(caret_blink_ms),   0,   10000, true, true,  {NULL}, 0},
    {"text-caret-width",      K_INT,    "1",       OFF(caret_width),      1,   10,    true, true,  {NULL}, 0},
    {"text-tab-width",        K_INT,    "4",       OFF(tab_width),        1,   1024,  true, true,  {NULL}, 0},
    {"text-number-pad",       K_INT,    "10",      OFF(number_pad),       0,   10000, true, true,  {NULL}, 0},
    {"text-whitespace-size",  K_INT,    "1",       OFF(whitespace_size),  0,   10,    true, true,  {NULL}, 0},

    {"fullscreen-hides-bar",  K_BOOL,   "true",    OFF(fullscreen_hides_bar), 0, 0, false, false, {NULL}, 0},
    {"control-bar-visibility",K_ENUM,   "video+animation", OFF(bar_visibility), 0, 2, true, false,
        {"never", "video+animation", "always"}, 3},
    {"time-label-mode",       K_ENUM,   "current", OFF(time_label_mode), 0, 1, true, false,
        {"current", "remaining"}, 2},
    {"default-zoom-image",     K_ENUM,   "auto-fit", OFF(default_zoom_image),    0, 3, true, false,
        {"fit", "fill", "100", "auto-fit"}, 4},
    {"default-zoom-animation", K_ENUM,   "auto-fit", OFF(default_zoom_animation),0, 3, true, false,
        {"fit", "fill", "100", "auto-fit"}, 4},
    {"default-zoom-video",     K_ENUM,   "fit",      OFF(default_zoom_video),    0, 3, true, false,
        {"fit", "fill", "100", "auto-fit"}, 4},
    {"zoom-step",             K_FLOAT,  "0.1",     OFF(zoom_step),        0.01, 10.0, true, true, {NULL}, 0},
    {"middle-zoom-step",      K_FLOAT,  "0.004",   OFF(middle_zoom_step), 0.0001, 10.0, true, true, {NULL}, 0},
    {"seek-step-seconds",     K_FLOAT,  "10",      OFF(seek_step_seconds), 0.0, 3600.0, true, true, {NULL}, 0},
    {"autoplay",              K_BOOL,   "true",    OFF(autoplay),         0, 0,     false, false, {NULL}, 0},
    {"view-order-pattern",    K_STRING, "*.bmp;*.jpg;*.jpeg;*.png;*.apng;*.gif;*.svg;*.psd;*.tga;*.ppm;*.pgm;*.ico;*.txt;*.md;*.mp4;*.mov;*.m4v;*.3gp;*.3g2;*.mkv;*.mk3d;*.webm;*.avi;*.flv;*.asf;*.wmv;*.mpg;*.mpeg;*.m2v;*.vob;*.ts;*.mts;*.m2ts;*.ogv;*.webp",
                                    OFF(view_order_pattern), 0, 0,     false, false, {NULL}, 0},
    {"menu-items",            K_LAYOUT, MENU_LAYOUT_DEFAULT,
                                    OFF(menu_items), 0, 0,     false, false, {NULL}, 0},
    {"split-layout",          K_ENUM,   "left-right", OFF(split_layout),  0, 4, true, false,
        {"left-right", "right-left", "top-bottom", "bottom-top", "none"}, 5},
    {"split-text-pattern",    K_STRING, "*.txt;*.md", OFF(split_text_pattern), 0, 0, false, false, {NULL}, 0},
    {"split-separator",       K_FLOAT,  "0.5",     OFF(split_separator),  0.0, 1.0, true, true, {NULL}, 0},
    {"split-separator-limit", K_FLOAT,  "0.1",     OFF(split_separator_limit), 0.0, 0.5, true, true, {NULL}, 0},
    {"split-separator-auto-limit", K_FLOAT, "0.2", OFF(split_separator_auto_limit), 0.0, 0.5, true, true, {NULL}, 0},
    {"watch-changes",         K_BOOL,   "true",    OFF(watch_changes),    0, 0,     false, false, {NULL}, 0},
    {"remember-position",     K_BOOL,   "true",    OFF(remember_position), 0, 0, false, false, {NULL}, 0},
    {"remember-video-position", K_BOOL, "true",    OFF(remember_video_position), 0, 0, false, false, {NULL}, 0},
    {"remember-text-position",  K_BOOL, "true",    OFF(remember_text_position),  0, 0, false, false, {NULL}, 0},
    {"window-x",              K_INT,    "-1",      OFF(window_x),         0, 0,     false, false, {NULL}, 0},
    {"window-y",              K_INT,    "-1",      OFF(window_y),         0, 0,     false, false, {NULL}, 0},
    {"window-maximized",      K_BOOL,   "false",   OFF(window_maximized), 0, 0,     false, false, {NULL}, 0},
    {"upscale-image",         K_ENUM,   "nearest", OFF(upscale_image),    0, 1, true, false, {"nearest", "linear"}, 2},
    {"downscale-image",       K_ENUM,   "linear",  OFF(downscale_image),  0, 1, true, false, {"nearest", "linear"}, 2},
    {"upscale-animation",     K_ENUM,   "nearest", OFF(upscale_animation),0, 1, true, false, {"nearest", "linear"}, 2},
    {"downscale-animation",   K_ENUM,   "nearest", OFF(downscale_animation),0, 1, true, false, {"nearest", "linear"}, 2},
    {"upscale-video",         K_ENUM,   "nearest", OFF(upscale_video),    0, 1, true, false, {"nearest", "linear"}, 2},
    {"downscale-video",       K_ENUM,   "nearest", OFF(downscale_video),  0, 1, true, false, {"nearest", "linear"}, 2},
    {"video-decode-ahead",    K_INT,    "250",     OFF(video_decode_ahead_ms), 10, 60000, true, true, {NULL}, 0},
    {"video-hardware-decode", K_ENUM,   "auto",    OFF(video_hw_decode),       0, 7, true, false,
                                          {"none", "auto", "cuvid", "qsv", "amf", "cuda", "d3d11va", "dxva2"}, 8},
    {"loop-vieworder",        K_BOOL,   "true",    OFF(loop_vieworder),   0, 0,     false, false, {NULL}, 0},
    {"loop-videos",           K_BOOL,   "true",    OFF(loop_videos),      0, 0,     false, false, {NULL}, 0},
    {"loop-animations",       K_BOOL,   "true",    OFF(loop_animations),  0, 0,     false, false, {NULL}, 0},
    {"pan-beyond-edges",      K_BOOL,   "true",    OFF(pan_beyond_edges), 0, 0,     false, false, {NULL}, 0},
    {"pan-invert",            K_BOOL,   "false",   OFF(pan_invert),       0, 0,     false, false, {NULL}, 0},
    {"preload-prev",          K_BOOL,   "false",   OFF(preload_prev),     0, 0,     false, false, {NULL}, 0},
    {"preload-next",          K_BOOL,   "true",    OFF(preload_next),     0, 0,     false, false, {NULL}, 0},
    {"stream-animations",     K_BOOL,   "true",    OFF(stream_animations),0, 0,     false, false, {NULL}, 0},
    {"shell-thumbnail-cache", K_BOOL,   "true",    OFF(shell_thumbnail_cache), 0, 0, false, false, {NULL}, 0},
    {"loader-thread-worker-timeout-ms", K_INT, "30000", OFF(loader_worker_timeout_ms), 1, 3600000, true, true, {NULL}, 0},
    {"reopen-after-restart",  K_BOOL,   "true",    OFF(reopen_after_restart), 0, 0, false, false, {NULL}, 0},
    {"touchpad-enabled",      K_BOOL,   "true",    OFF(touchpad_enabled),   0, 0,     false, false, {NULL}, 0},
    {"touchpad-scale-x",      K_FLOAT,  "1500",    OFF(touchpad_scale_x),  0.0, 100000.0, true, true, {NULL}, 0},
    {"touchpad-scale-y",      K_FLOAT,  "1500",    OFF(touchpad_scale_y),  0.0, 100000.0, true, true, {NULL}, 0},

    /* Bindings: one key per command, its value a comma-separated list of
       triggers (keys with modifiers, mouse gestures). See doc/config.md. */
    {"bind-prev",             K_BINDING, "mouse_back, left, media_prev",                OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PREV},
    {"bind-next",             K_BINDING, "mouse_forward, right, media_next",            OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_NEXT},
    {"bind-play-pause",       K_BINDING, "space, k, left_click_on_media, media_play_pause",OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PLAY_PAUSE},
    {"bind-prev-frame",       K_BINDING, "comma",                                       OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PREV_FRAME},
    {"bind-next-frame",       K_BINDING, "period",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_NEXT_FRAME},
    {"bind-seek-back",        K_BINDING, "j",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SEEK_BACK},
    {"bind-seek-forward",     K_BINDING, "l",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SEEK_FORWARD},
    {"bind-fullscreen",       K_BINDING, "f11, f, double_click_on_media",               OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_TOGGLE_FULLSCREEN},
    {"bind-exit-fullscreen",  K_BINDING, "esc",                                         OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_EXIT_FULLSCREEN},
    {"bind-zoom-cycle",       K_BINDING, "o",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ZOOM_CYCLE},
    {"bind-zoom-in",          K_BINDING, "plus",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ZOOM_IN},
    {"bind-zoom-out",         K_BINDING, "minus",                                       OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ZOOM_OUT},
    {"bind-pan-up",           K_BINDING, "w",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_UP},
    {"bind-pan-left",         K_BINDING, "a",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_LEFT},
    {"bind-pan-down",         K_BINDING, "s",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_DOWN},
    {"bind-pan-right",        K_BINDING, "d",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_PAN_RIGHT},
    {"bind-auto-separator",   K_BINDING, "double_click_on_split_divider",               OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_AUTO_SEPARATOR},
    {"bind-volume-up",        K_BINDING, "volume_up",                                   OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_VOLUME_UP},
    {"bind-volume-down",      K_BINDING, "volume_down",                                 OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_VOLUME_DOWN},
    {"bind-mute",             K_BINDING, "m, volume_mute",                              OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_VOLUME_MUTE},
    {"bind-rename",           K_BINDING, "f2",                                          OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RENAME},
    {"bind-explorer",         K_BINDING, "u",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SHOW_IN_EXPLORER},
    {"bind-copy-filename",    K_BINDING, "ctrl+c",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_COPY_FILENAME},
    {"bind-copy-reference",   K_BINDING, "ctrl+shift+c",                                OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_COPY_REFERENCE},
    {"bind-move-to-trash",    K_BINDING, "delete",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_MOVE_TO_TRASH},
    {"bind-open-externally",  K_BINDING, "e",                                           OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_OPEN_EXTERNALLY},
    {"bind-reload",           K_BINDING, "f5, ctrl+r",                                  OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RELOAD},
    {"bind-settings",         K_BINDING, "ctrl+p",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SETTINGS},
    {"bind-close-app",        K_BINDING, "ctrl+w",                                      OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_CLOSE_APP},
    {"bind-rename-confirm",   K_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RENAME_CONFIRM},
    {"bind-rename-cancel",    K_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_RENAME_CANCEL},
    {"bind-settings-close",   K_BINDING, "none",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_SETTINGS_CLOSE},
    {"bind-about",            K_BINDING, "f1",                                          OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_ABOUT},
    {"bind-open-menu",        K_BINDING, "apps",                                        OFF(bindings), 0, 0, false, false, {NULL}, 0, CMD_OPEN_MENU},
};

#define KEY_COUNT (int)countof(g_keys)

static Config   g_config;               /* the settings of this run           */
static char*    g_path        = NULL;   /* [0..1] [owned] the .ini read and written */
static bool     g_dirty       = false;  /* a value changed since that file was read */

static char**   g_warnings    = NULL;   /* [1..1] [owned] [0..g_warning_count] [owned]
                                        keys the .ini could not take          */
static int      g_warning_count = 0;
static int      g_warning_cap   = 0;

/* ------------------------------------------------------------ locking */

/* One lock guards the shared config: setters and readers both take it.
   Critical sections are re-entrant. */
static CRITICAL_SECTION g_config_lock;
static bool             g_config_lock_ready = false;

void config_lock(void)
{
    /* Created on first use. */
    if (!g_config_lock_ready) {
        InitializeCriticalSection(&g_config_lock);
        g_config_lock_ready = true;
    }
    EnterCriticalSection(&g_config_lock);
}

void config_unlock(void)
{
    if (g_config_lock_ready) LeaveCriticalSection(&g_config_lock);
}

/* ------------------------------------------------------------ key lookup */

static const KeyDef* find_key(const char* name)
{
    if (!name) return NULL;
    for (int i = 0; i < KEY_COUNT; ++i)
        if (_stricmp(g_keys[i].name, name) == 0) return &g_keys[i];
    return NULL;
}

/* window-x/window-y/window-maximized describe one remembered placement: they are
   written as a group and mean nothing without it. */
static bool is_placement_key(const KeyDef* k)
{
    return _stricmp(k->name, "window-x") == 0 ||
           _stricmp(k->name, "window-y") == 0 ||
           _stricmp(k->name, "window-maximized") == 0;
}

static void trim(char* s);   /* defined with the file parser */

/* Appends one warning. The caller holds the config lock. */
static void add_warning(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v_dbg(LEAK_DBG_HERE_ fmt, ap);
    va_end(ap);
    if (!msg) return;

    if (g_warning_count == g_warning_cap) {
        int cap = g_warning_cap ? g_warning_cap * 2 : 16;
        char** grown = (char**)realloc(g_warnings, (size_t)cap * sizeof(char*));
        if (!grown) { free(msg); return; }
        g_warnings = grown;
        g_warning_cap = cap;
    }
    g_warnings[g_warning_count++] = msg;
}

static void clear_warnings_locked(void)   /* caller holds the config lock */
{
    for (int i = 0; i < g_warning_count; ++i) free(g_warnings[i]);
    g_warning_count = 0;
}

void config_clear_warnings(void)   // [lock]
{
    config_lock();
    clear_warnings_locked();
    config_unlock();
}
/* Canonical .ini text of a key's current value. Heap allocated; the caller frees.
   The caller holds the config lock. */
static char* key_text(const KeyDef* k)
{
    const void* p = (const char*)&g_config + k->offset;

    switch (k->kind) {
        case K_BOOL:   return heap_format("%s", *(const bool*)p ? "true" : "false");
        case K_INT:    return heap_format("%d", *(const int*)p);
        case K_FLOAT:  return heap_format("%g", *(const double*)p);
        case K_ENUM:   return heap_format("%s", k->enums[*(const int*)p] ? k->enums[*(const int*)p] : "?");
        case K_STRING:
        case K_LAYOUT: return heap_format("%s", *(const char* const*)p ? *(const char* const*)p : "");
        case K_BINDING: {
            const Binding* row = g_config.bindings[k->slot];
            int n = g_config.binding_count[k->slot];
            return binding_list_text(row, n);
        }
        case K_COLOUR:
            if (k->offset == OFF(media_bg) && g_config.media_bg_alias)
                return heap_strdup("display-background");
            return heap_format("#%02x%02x%02x",
                               ((const unsigned char*)p)[0],
                               ((const unsigned char*)p)[1],
                               ((const unsigned char*)p)[2]);
    }
    return heap_strdup("");
}

/* "true"/"1"/"yes"/"on" and their opposites. */
static bool parse_bool(const char* s, bool* out)
{
    if (!_stricmp(s, "true") || !_stricmp(s, "1") || !_stricmp(s, "yes") || !_stricmp(s, "on")) { *out = true; return true; }
    if (!_stricmp(s, "false") || !_stricmp(s, "0") || !_stricmp(s, "no") || !_stricmp(s, "off")) { *out = false; return true; }
    return false;
}

static bool parse_int(const char* s, long long* out)
{
    char* end = NULL;
    long long v = strtoll(s, &end, 10);
    if (end == s) return false;
    while (end && *end == ' ') ++end;
    if (end && *end != '\0') return false;
    *out = v;
    return true;
}

static bool parse_float(const char* s, double* out)
{
    char* end = NULL;
    double v = strtod(s, &end);
    if (end == s) return false;
    while (end && *end == ' ') ++end;
    if (end && *end != '\0') return false;
    if (isnan(v) || isinf(v)) return false;
    *out = v;
    return true;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    return tolower(c) - 'a' + 10;
}

/* #rrggbb, rrggbb or the alias "display-background". */
static bool parse_colour(const char* s, unsigned char rgb[3])
{
    if (!_stricmp(s, "display-background")) {
        rgb[0] = g_config.display_bg[0];
        rgb[1] = g_config.display_bg[1];
        rgb[2] = g_config.display_bg[2];
        return true;
    }

    const char* h = (s[0] == '#') ? s + 1 : s;
    size_t n = strlen(h);
    if (n != 6 && n != 3) return false;

    int v[3] = { 0, 0, 0 };
    if (n == 6) {
        for (int i = 0; i < 3; ++i) {
            char a = h[i * 2], b = h[i * 2 + 1];
            if (!isxdigit((unsigned char)a) || !isxdigit((unsigned char)b)) return false;
            v[i] = hex_digit(a) * 16 + hex_digit(b);
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            char a = h[i];
            if (!isxdigit((unsigned char)a)) return false;
            v[i] = hex_digit(a) * 17;
        }
    }

    rgb[0] = (unsigned char)v[0];
    rgb[1] = (unsigned char)v[1];
    rgb[2] = (unsigned char)v[2];
    return true;
}

/* Derived rules: values that follow from other keys are recomputed here, once
   over the whole config - "bar-height >= button-height + 2 * bar-pad" cannot be
   judged while the file is still being read. The caller holds the config lock. */
static void normalize(void)
{
    if (g_config.media_bg_alias) {
        g_config.media_bg[0] = g_config.display_bg[0];
        g_config.media_bg[1] = g_config.display_bg[1];
        g_config.media_bg[2] = g_config.display_bg[2];
    }

    int need = g_config.button_h + 2 * g_config.bar_pad;
    if (g_config.bar_height < need) {
        g_config.bar_height = need;
        g_dirty = true;
    }

    /* Turning geometry-remembering off discards the stored placement at once.
       (window-width/window-height simply stop being recorded.) */
    if (!g_config.remember_position && g_config.window_placement_known) {
        g_config.window_placement_known = false;
        g_config.window_x = -1;
        g_config.window_y = -1;
        g_config.window_maximized = false;
        g_dirty = true;
    }
}

/* Records a warning about rejected text, naming the value that stays in effect.
   The caller holds the config lock. */
static void warn_keep(const KeyDef* k, int line, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);

    char* cur = key_text(k);
    add_warning("line %d: %s %s; keeping %s", line, k->name, msg ? msg : "",
                cur ? cur : k->def);
    free(msg);
    free(cur);
}

/* The index of `text` in the key's enum list. An enum that starts with "none"
   is a switch: false/0/no/off select "none", true/1/yes/on select "auto". */
static int enum_index(const KeyDef* k, const char* text)
{
    for (int i = 0; i < k->enum_count; ++i)
        if (_stricmp(k->enums[i], text) == 0) return i;

    bool on;
    if (k->enum_count > 1 && _stricmp(k->enums[0], "none") == 0 && parse_bool(text, &on)) {
        for (int i = 0; i < k->enum_count; ++i)
            if (_stricmp(k->enums[i], on ? "auto" : "none") == 0) return i;
    }
    return -1;
}

/* Validate and store one key. Returns false when the text is unusable (the
   old value is kept) after recording a warning. `derive` runs normalize()
   afterwards; the .ini parser defers it until the whole file has been read. The
   caller holds the config lock. */
static bool apply_value(const KeyDef* k, const char* text, int line, bool derive)
{
    const void* p = (char*)&g_config + k->offset;
    bool changed = false;

    switch (k->kind) {
        case K_BOOL: {
            bool v;
            if (!parse_bool(text, &v)) {
                warn_keep(k, line, "'%s' is not a boolean", text);
                return false;
            }
            changed = (*(bool*)p != v);
            *(bool*)p = v;
            break;
        }
        case K_INT: {
            long long v;
            if (!parse_int(text, &v)) {
                warn_keep(k, line, "'%s' is not an integer", text);
                return false;
            }
            /* Keys without a range (window-x/window-y) still have to fit in
               the int field; otherwise the value would silently wrap. */
            if (v < (long long)INT_MIN || v > (long long)INT_MAX) {
                warn_keep(k, line, "%lld does not fit in an integer", v);
                return false;
            }
            if (k->has_range && (v < k->min || v > k->max)) {
                if (!k->clamp) {
                    warn_keep(k, line, "%lld is outside [%g, %g]", v, k->min, k->max);
                    return false;
                }
                add_warning("line %d: %s %lld clamped to %d",
                            line, k->name, v,
                            (int)(v < k->min ? k->min : k->max));
                v = (v < k->min) ? (long long)k->min : (long long)k->max;
            }
            changed = (*(int*)p != (int)v);
            *(int*)p = (int)v;
            break;
        }
        case K_FLOAT: {
            double v;
            if (!parse_float(text, &v)) {
                warn_keep(k, line, "'%s' is not a number", text);
                return false;
            }
            if (k->has_range && (v < k->min || v > k->max)) {
                if (!k->clamp) {
                    warn_keep(k, line, "%g is outside [%g, %g]", v, k->min, k->max);
                    return false;
                }
                add_warning("line %d: %s %g clamped to %g",
                            line, k->name, v, v < k->min ? k->min : k->max);
                v = (v < k->min) ? k->min : k->max;
            }
            changed = (*(double*)p != v);
            *(double*)p = v;
            break;
        }
        case K_COLOUR: {
            unsigned char rgb[3];
            if (!parse_colour(text, rgb)) {
                warn_keep(k, line, "'%s' is not a colour (#rrggbb)", text);
                return false;
            }
            changed = memcmp(p, rgb, 3) != 0;
            memcpy((void*)p, rgb, 3);

            /* "display-background" is an alias, not a literal colour. Flipping
               the flag changes how the key is written even when the colour
               itself is unchanged, so it has to count as a change. */
            if (strcmp(k->name, "media-background") == 0) {
                bool alias = (_stricmp(text, "display-background") == 0);
                if (alias != g_config.media_bg_alias) {
                    g_config.media_bg_alias = alias;
                    changed = true;
                }
            }
            break;
        }
        case K_ENUM: {
            int idx = enum_index(k, text);
            if (idx < 0) {
                warn_keep(k, line, "'%s' is not one of the accepted values", text);
                return false;
            }
            changed = (*(int*)p != idx);
            *(int*)p = idx;
            break;
        }
        case K_BINDING: {
            Binding list[MAX_BINDINGS_PER_COMMAND];
            int count = 0;
            if (!binding_parse(text, list, &count)) {
                warn_keep(k, line, "'%s' is not a list of triggers", text);
                return false;
            }

            Binding* dst = g_config.bindings[k->slot];
            changed = g_config.binding_count[k->slot] != count ||
                      memcmp(dst, list, sizeof(Binding) * (size_t)count) != 0;
            memcpy(dst, list, sizeof(Binding) * (size_t)count);
            g_config.binding_count[k->slot] = count;
            break;
        }
        case K_STRING:
        case K_LAYOUT: {
            /* An empty name/face is not a value: it would reach CreateFontW
               as an empty string and silently fall back to some other font. */
            char* value = heap_strdup(text ? text : "");
            if (!value) return false;
            trim(value);
            if (value[0] == '\0') {
                warn_keep(k, line, "is empty");
                free(value);
                return false;
            }

            if (k->kind == K_LAYOUT) {
                int items = 0;
                char* why = NULL;
                MenuEntry* parsed = menu_layout_parse(value, &items, &why);
                if (!parsed) {
                    warn_keep(k, line, "%s", why ? why : "is not a menu layout");
                    free(why);
                    free(value);
                    return false;
                }
                menu_layout_free(parsed, items);
            }

            char* old = *(char**)p;
            if (old && strcmp(old, value) == 0) { free(value); break; }
            free(old);
            *(char**)p = value;
            changed = true;
            break;
        }
    }

    /* A placement key holding something other than its placeholder default is
       a real remembered placement. */
    if (changed && is_placement_key(k) && strcmp(text, k->def) != 0)
        g_config.window_placement_known = true;

    if (changed) g_dirty = true;
    if (derive) normalize();
    return true;
}

/* ----------------------------------------------------------- public setters */

/* The one text input path. The caller holds the config lock. */
static bool config_set_locked(const char* key, const char* value)
{
    const KeyDef* k = find_key(key);
    if (!k) { add_warning("unknown key '%s' (ignored)", key ? key : ""); return false; }
    return apply_value(k, value ? value : "", 0, true);
}

static bool set_int_locked(const char* key, long long v)   /* caller holds the config lock */
{
    char* text = heap_format("%lld", v);
    bool ok = config_set_locked(key, text);
    free(text);
    return ok;
}

bool config_set(const char* key, const char* value)   // [lock]
{
    config_lock();
    bool ok = config_set_locked(key, value);
    config_unlock();
    return ok;
}

/* Text is the only input path: a typed setter formats to canonical text and
   goes through the same validation as the .ini parser. */
static bool set_from_formatted(const char* key, char* text)
{
    bool ok = config_set(key, text);
    free(text);
    return ok;
}

bool config_set_int(const char* key, long long v)   // [lock]
{
    config_lock();
    bool ok = set_int_locked(key, v);
    config_unlock();
    return ok;
}

ZoomMode config_default_zoom(MediaKind kind, bool animated)   // [lock]
{
    config_lock();
    ZoomMode mode = (kind == KIND_VIDEO) ? g_config.default_zoom_video
                  : animated              ? g_config.default_zoom_animation
                                          : g_config.default_zoom_image;
    config_unlock();
    return mode;
}

/* ---------------------------------------------------------- defaults / file */

const Config* config(void) { return &g_config; }

static void reset_locked(void)   /* caller holds the config lock */
{
    clear_warnings_locked();
    g_config.window_placement_known = false;  /* defaults are placeholders, not a placement */
    for (int i = 0; i < KEY_COUNT; ++i)
        apply_value(&g_keys[i], g_keys[i].def, 0, false);

    normalize();
    g_dirty = false;
}

void config_reset(void)   // [lock]
{
    config_lock();
    reset_locked();
    config_unlock();
}

/* The .ini path is a plain global, not part of the config model: no lock.
   With no path set, the .ini is the one named after the exe, next to it. */
void config_set_path(const char* path)
{
    free(g_path);
    g_path = path ? heap_strdup(path) : NULL;
}

const char* config_path(void)
{
    if (!g_path) g_path = heap_module_sidecar("ini");
    return g_path;
}

static char* serialize_locked(void)   /* caller holds the config lock */
{
    Buf b;
    buf_init(&b);
    buf_append_str(&b, "# media-viewer configuration\n");

    for (int i = 0; i < KEY_COUNT; ++i) {
        /* A remembered placement is written as a group; with none, its keys are
           omitted. */
        if (is_placement_key(&g_keys[i]) && !g_config.window_placement_known) continue;

        char* text = key_text(&g_keys[i]);
        buf_append_str(&b, g_keys[i].name);
        buf_append_str(&b, "=");
        buf_append_str(&b, text ? text : g_keys[i].def);
        buf_append_str(&b, "\n");
        free(text);
    }

    return buf_take(&b);
}

bool config_save(void)   // [lock]
{
    config_lock();
    if (!g_dirty) { config_unlock(); return false; }

    char* text = serialize_locked();
    if (!text) { config_unlock(); return false; }

    if (!heap_write_file(config_path(), text, strlen(text))) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not write %s (error %s)", path_basename(config_path()), why);
        free(why);
        free(text);
        config_unlock();
        return false;
    }
    free(text);
    g_dirty = false;
    config_unlock();
    return true;
}

char* config_serialize(void)   // [lock]
{
    config_lock();
    char* out = serialize_locked();
    config_unlock();
    return out;
}

static void trim(char* s)
{
    size_t n = strlen(s);
    size_t i = 0;
    while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r')) ++i;

    size_t j = n;
    while (j > i && (s[j - 1] == ' ' || s[j - 1] == '\t' || s[j - 1] == '\r')) --j;

    size_t len = j - i;
    memmove(s, s + i, len);
    s[len] = '\0';
}

bool config_load_file(const char* path)   // [lock]
{
    config_lock();
    reset_locked();

    size_t len = 0;
    char* text = heap_read_file(path, &len);
    if (!text) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not read %s (error %s)", path_basename(path), why);
        free(why);
        config_unlock();
        return false;
    }

    int line = 0;
    char* p = text;

    /* A UTF-8 BOM is not part of the first key name. */
    if ((unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB &&
        (unsigned char)text[2] == 0xBF) p = text + 3;

    while (*p) {
        char* nl = strchr(p, '\n');
        size_t n = nl ? (size_t)(nl - p) : strlen(p);

        char* raw = heap_dup_n(p, n);
        if (raw) {
            ++line;
            trim(raw);                        /* also drops the trailing '\r' */

            /* A line that starts with ';' or '#' is a comment, even when it
               contains '='. */
            if (raw[0] == '\0' || raw[0] == '#' || raw[0] == ';') {
                /* nothing to do */
            } else {
                char* eq = strchr(raw, '=');
                if (eq) {
                    *eq = '\0';
                    char* key   = raw;
                    char* value = eq + 1;

                    trim(key);
                    trim(value);

                    /* A comment starts at ';' or '#' when whitespace precedes it.
                       A ';' glued to the value is data: it separates the items of
                       a list such as the view-order pattern. A '#' right after a
                       value is part of it too (a colour starts with '#'). */
                    for (char* c = value; *c; ++c) {
                        if ((*c == ';' || *c == '#') && c != value &&
                            (c[-1] == ' ' || c[-1] == '\t')) {
                            *c = '\0';
                            break;
                        }
                    }
                    trim(value);

                    const KeyDef* k = find_key(key);
                    if (!k) add_warning("line %d: unknown key '%s' (ignored)", line, key);
                    else {
                        bool ok = apply_value(k, value, line, false);

                        /* The writer only emits a placement key when a real
                           placement exists, so a readable one means a placement
                           was stored - even a legitimate origin of (-1,-1). */
                        if (ok && is_placement_key(k)) g_config.window_placement_known = true;
                    }
                } else {
                    add_warning("line %d: '%s' is not a key=value pair (ignored)", line, raw);
                }
            }
            free(raw);
        }

        p = nl ? nl + 1 : p + n;
    }

    free(text);
    /* Every key has been read, so the derived rules see the whole file: their
       result does not depend on the order of the lines. */
    normalize();
    g_dirty = false;
    config_unlock();
    return true;
}

bool config_load(void)   // [lock]
{
    return config_load_file(config_path());
}

void config_note_window_placement(int x, int y, bool maximized)   // [lock]
{
    config_lock();
    if (g_config.remember_position) {
        /* Set the flag before the values: a real placement may be exactly the
           placeholder coordinates (-1,-1), which apply_value() alone cannot tell
           apart from "no placement". */
        g_config.window_placement_known = true;
        set_int_locked("window-x", x);
        set_int_locked("window-y", y);
        config_set_locked("window-maximized", maximized ? "true" : "false");
    }
    config_unlock();
}

void config_note_window_size(int logical_w, int logical_h)   // [lock]
{
    config_lock();
    if (g_config.remember_position) {
        set_int_locked("window-width", logical_w);
        set_int_locked("window-height", logical_h);
    }
    config_unlock();
}

bool config_window_placement_known(void)   // [lock]
{
    config_lock();
    bool known = g_config.window_placement_known;
    config_unlock();
    return known;
}

/* Teardown: nothing uses the model afterwards, so no lock is taken. */
void config_shutdown(void)
{
    config_clear_warnings();
    free(g_warnings);
    g_warnings = NULL;
    g_warning_cap = 0;

    free(g_path);
    g_path = NULL;

    free(g_config.font_name);
    g_config.font_name = NULL;
    free(g_config.ui_font_name);
    g_config.ui_font_name = NULL;
    free(g_config.view_order_pattern);
    g_config.view_order_pattern = NULL;
    free(g_config.split_text_pattern);
    g_config.split_text_pattern = NULL;
    free(g_config.menu_items);
    g_config.menu_items = NULL;

    if (g_config_lock_ready) {
        DeleteCriticalSection(&g_config_lock);
        g_config_lock_ready = false;
    }
}

#ifndef WITHOUT_TESTS
int test_config_warning_count(void)   // [lock]
{
    config_lock();
    int n = g_warning_count;
    config_unlock();
    return n;
}

const char* test_config_warning(int i)   // [lock]
{
    config_lock();
    const char* msg = (i < 0 || i >= g_warning_count) ? "" : g_warnings[i];
    config_unlock();
    return msg;
}

bool test_config_set_bool(const char* key, bool v)         { return set_from_formatted(key, heap_format("%s", v ? "true" : "false")); }   // [lock]
bool test_config_set_double(const char* key, double v)     { return set_from_formatted(key, heap_format("%g", v)); }    // [lock]

bool test_config_set_colour(const char* key, int r, int g, int b)   // [lock]
{
    if (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) {
        config_lock();
        add_warning("%s (%d,%d,%d) is out of the 0-255 range (ignored)", key, r, g, b);
        config_unlock();
        return false;
    }
    return set_from_formatted(key, heap_format("#%02x%02x%02x", r, g, b));
}

/* Canonical .ini text of a key's current value. Caller frees. */
char* test_config_value_text(const char* key)   // [lock]
{
    config_lock();
    const KeyDef* k = find_key(key);
    char* text = k ? key_text(k) : NULL;
    config_unlock();
    return text;
}

/* The key table is static: no lock needed. */
const char* test_config_default_text(const char* key)
{
    const KeyDef* k = find_key(key);
    return k ? k->def : "";
}

int test_config_binding_count(Command cmd)   // [lock]
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return 0;
    config_lock();
    int n = g_config.binding_count[cmd];
    config_unlock();
    return n;
}

/* The index-th trigger of a command, or NULL when there is none. */
const Binding* test_config_binding(Command cmd, int index)   // [lock]
{
    if (cmd <= 0 || cmd >= CMD_COUNT || index < 0) return NULL;
    config_lock();
    const Binding* b = (index < g_config.binding_count[cmd])
                     ? &g_config.bindings[cmd][index] : NULL;
    config_unlock();
    return b;
}

int test_config_key_count(void) { return KEY_COUNT; }   /* static key table: no lock */

bool test_config_key_exists(const char* key) { return find_key(key) != NULL; }   /* static key table: no lock */

bool test_config_dirty(void)   // [lock]
{
    config_lock();
    bool dirty = g_dirty;
    config_unlock();
    return dirty;
}
#endif // !WITHOUT_TESTS

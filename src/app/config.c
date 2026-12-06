#include "definc.h"
//

#include "config.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

/* --------------------------------------------------------------------------
   config.c - every tunable the app has, in one table.

   The table is the single source of truth: it holds the documented default,
   the kind of the value, where the value lives in Config, and its valid
   range. Parsing an .ini, setting a value from the UI and serialising the
   file back out all go through the same validate-and-store path, so a value
   can never be valid in one place and invalid in another.

   Invalid input never corrupts state: the previous value is kept and a
   warning is recorded (surfaced by the settings dialog and the self-tests).
   -------------------------------------------------------------------------- */

typedef enum ValKind {
    K_BOOL, K_INT, K_FLOAT, K_COLOUR, K_ENUM, K_KEY, K_STRING
} ValKind;

typedef struct KeyDef {
    const char*  name;
    ValKind      kind;
    const char*  def;          /* documented default, in .ini syntax */
    size_t       offset;       /* address of the field inside Config */
    double       min, max;     /* valid range, when has_range is set */
    int          has_range;
    int          clamp;        /* out of range -> clamp; otherwise keep old */
    const char*  enums[8];     /* valid enum/key names, when applicable     */
    int          enum_count;
    char*        cache;        /* canonical text of the current value */
} KeyDef;

#define OFF(field) offsetof(Config, field)
#define BIND(cmd)  (offsetof(Config, bindings) + sizeof(int) * (size_t)(cmd))

/* Order == the order the .ini is written in. Keys that depend on earlier
   keys (media-background following display-background) must come after them. */
static KeyDef g_keys[] = {
    {"display-background",    K_COLOUR, "#000000", OFF(display_bg),      0,   0, 0, 0, {NULL}, 0, NULL},
    {"bar-background",        K_COLOUR, "#333333", OFF(bar_bg),          0,   0, 0, 0, {NULL}, 0, NULL},
    {"text-color",            K_COLOUR, "#ffffff", OFF(text_fg),         0,   0, 0, 0, {NULL}, 0, NULL},
    {"media-background-mode", K_ENUM,   "checkerboard", OFF(media_bg_mode), 0, 1, 1, 0,
        {"checkerboard", "solid"}, 2, NULL},
    {"media-background",      K_COLOUR, "display-background", OFF(media_bg), 0, 0, 0, 0, {NULL}, 0, NULL},
    {"checker-tile",          K_INT,    "16",      OFF(checker_tile),     1,   10000,  1, 1, {NULL}, 0, NULL},

    {"window-width",          K_INT,    "800",     OFF(logical_w),        1,   100000, 1, 0, {NULL}, 0, NULL},
    {"window-height",         K_INT,    "600",     OFF(logical_h),        1,   100000, 1, 0, {NULL}, 0, NULL},
    /* bar-height is accepted at 1; normalize() grows it to fit its padding. */
    {"bar-height",            K_INT,    "40",      OFF(bar_height),       1,   100000, 1, 0, {NULL}, 0, NULL},
    {"bar-pad",               K_INT,    "8",       OFF(bar_pad),          0,   10000,  1, 1, {NULL}, 0, NULL},
    {"button-width",          K_INT,    "90",      OFF(button_w),         1,   100000, 1, 0, {NULL}, 0, NULL},
    {"button-height",         K_INT,    "24",      OFF(button_h),         1,   100000, 1, 0, {NULL}, 0, NULL},
    {"font-size",             K_INT,    "20",      OFF(font_size),        1,   10000,  1, 0, {NULL}, 0, NULL},
    {"ui-font-size",          K_INT,    "14",      OFF(ui_font_size),     1,   10000,  1, 0, {NULL}, 0, NULL},
    {"font",                  K_STRING, "Consolas", OFF(font_name),       0,   0, 0, 0, {NULL}, 0, NULL},
    {"ui-font",               K_STRING, "Segoe UI", OFF(ui_font_name),    0,   0, 0, 0, {NULL}, 0, NULL},

    {"fullscreen-hides-bar",  K_BOOL,   "true",    OFF(fullscreen_hides_bar), 0, 0, 0, 0, {NULL}, 0, NULL},
    {"control-bar-visibility",K_ENUM,   "video+animation", OFF(bar_visibility), 0, 2, 1, 0,
        {"never", "video+animation", "always"}, 3, NULL},
    {"default-zoom",          K_ENUM,   "fit",     OFF(default_zoom),     0, 2, 1, 0,
        {"fit", "fill", "100"}, 3, NULL},
    {"zoom-step",             K_FLOAT,  "0.1",     OFF(zoom_step),        0.01, 10.0, 1, 1, {NULL}, 0, NULL},
    {"autoplay",              K_BOOL,   "true",    OFF(autoplay),         0, 0, 0, 0, {NULL}, 0, NULL},
    {"enable-images",         K_BOOL,   "true",    OFF(enable_images),    0, 0, 0, 0, {NULL}, 0, NULL},
    {"enable-videos",         K_BOOL,   "true",    OFF(enable_videos),    0, 0, 0, 0, {NULL}, 0, NULL},
    {"enable-text",           K_BOOL,   "true",    OFF(enable_text),      0, 0, 0, 0, {NULL}, 0, NULL},
    {"split-layout",          K_ENUM,   "left-right", OFF(split_layout),  0, 4, 1, 0,
        {"left-right", "right-left", "top-bottom", "bottom-top", "disabled"}, 5, NULL},
    {"split-separator",       K_FLOAT,  "0.5",     OFF(split_separator),  0.0, 1.0, 1, 1, {NULL}, 0, NULL},
    {"watch-changes",         K_BOOL,   "true",    OFF(watch_changes),    0, 0, 0, 0, {NULL}, 0, NULL},
    {"remember-position",     K_BOOL,   "true",    OFF(remember_position), 0, 0, 0, 0, {NULL}, 0, NULL},
    {"window-x",              K_INT,    "-1",      OFF(window_x),         0, 0, 0, 0, {NULL}, 0, NULL},
    {"window-y",              K_INT,    "-1",      OFF(window_y),         0, 0, 0, 0, {NULL}, 0, NULL},
    {"upscale-image",         K_ENUM,   "nearest", OFF(upscale_image),    0, 1, 1, 0, {"nearest", "linear"}, 2, NULL},
    {"downscale-image",       K_ENUM,   "linear",  OFF(downscale_image),  0, 1, 1, 0, {"nearest", "linear"}, 2, NULL},
    {"upscale-video",         K_ENUM,   "nearest", OFF(upscale_video),    0, 1, 1, 0, {"nearest", "linear"}, 2, NULL},
    {"downscale-video",       K_ENUM,   "linear",  OFF(downscale_video),  0, 1, 1, 0, {"nearest", "linear"}, 2, NULL},
    {"loop-vieworder",        K_BOOL,   "true",    OFF(loop_vieworder),   0, 0, 0, 0, {NULL}, 0, NULL},
    {"loop-videos",           K_BOOL,   "true",    OFF(loop_videos),      0, 0, 0, 0, {NULL}, 0, NULL},
    {"loop-animations",       K_BOOL,   "true",    OFF(loop_animations),  0, 0, 0, 0, {NULL}, 0, NULL},
    {"pan-beyond-edges",      K_BOOL,   "true",    OFF(pan_beyond_edges), 0, 0, 0, 0, {NULL}, 0, NULL},
    {"preload-prev",          K_BOOL,   "false",   OFF(preload_prev),     0, 0, 0, 0, {NULL}, 0, NULL},
    {"preload-next",          K_BOOL,   "true",    OFF(preload_next),     0, 0, 0, 0, {NULL}, 0, NULL},
    {"stream-animations",     K_BOOL,   "true",    OFF(stream_animations),0, 0, 0, 0, {NULL}, 0, NULL},

    {"key-prev",              K_KEY,    "left",    BIND(CMD_PREV),               0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-next",              K_KEY,    "right",   BIND(CMD_NEXT),               0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-fullscreen",        K_KEY,    "f11",     BIND(CMD_FULLSCREEN),         0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-exit-fullscreen",   K_KEY,    "esc",     BIND(CMD_EXIT_FULLSCREEN),    0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-rename",            K_KEY,    "f2",      BIND(CMD_RENAME),             0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-explorer",          K_KEY,    "l",       BIND(CMD_SHOW_IN_EXPLORER),   0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-zoom-cycle",        K_KEY,    "o",       BIND(CMD_ZOOM_CYCLE),         0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-zoom-in",           K_KEY,    "plus",    BIND(CMD_ZOOM_IN),            0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-zoom-out",          K_KEY,    "minus",   BIND(CMD_ZOOM_OUT),           0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-pan-up",            K_KEY,    "w",       BIND(CMD_PAN_UP),             0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-pan-left",          K_KEY,    "a",       BIND(CMD_PAN_LEFT),           0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-pan-down",          K_KEY,    "s",       BIND(CMD_PAN_DOWN),           0, 0, 0, 0, {NULL}, 0, NULL},
    {"key-pan-right",         K_KEY,    "d",       BIND(CMD_PAN_RIGHT),          0, 0, 0, 0, {NULL}, 0, NULL},
};

#define KEY_COUNT (int)(sizeof(g_keys) / sizeof(g_keys[0]))

static Config   g_config;
static char*    g_path        = NULL;
static int      g_dirty       = 0;
static int      g_write_count = 0;

static char**   g_warnings    = NULL;
static int      g_warning_count = 0;
static int      g_warning_cap   = 0;

static char*    g_serialized  = NULL;
static unsigned long g_checksum = 0;
static int      g_checksum_valid = 0;

/* ------------------------------------------------------------ locking */

/* One lock guards the shared config. Every setter takes it, so a loader
   thread that only reads config() has to hold it briefly itself (see the
   comment on config() in config.h). Critical sections are re-entrant, so a
   setter called from inside a held lock is fine. */
static CRITICAL_SECTION g_config_lock;
static int              g_config_lock_ready = 0;

void config_lock(void)
{
    /* Created on first use: config_reset() is the first config call in both
       the GUI and the self-test, and it always runs on the UI thread, i.e.
       before any loader thread exists. */
    if (!g_config_lock_ready) {
        InitializeCriticalSection(&g_config_lock);
        g_config_lock_ready = 1;
    }
    EnterCriticalSection(&g_config_lock);
}

void config_unlock(void)
{
    if (g_config_lock_ready) LeaveCriticalSection(&g_config_lock);
}

/* ------------------------------------------------------------ key lookup */

static KeyDef* find_key(const char* name)
{
    if (!name) return NULL;
    for (int i = 0; i < KEY_COUNT; ++i)
        if (_stricmp(g_keys[i].name, name) == 0) return &g_keys[i];
    return NULL;
}

/* window-x/window-y are only meaningful as a remembered window origin. */
static int is_position_key(const KeyDef* k)
{
    return _stricmp(k->name, "window-x") == 0 || _stricmp(k->name, "window-y") == 0;
}

static void trim(char* s);   /* defined with the file parser */

static void add_warning(const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v_dbg(LEAK_DBG_HERE_ fmt, ap);
    va_end(ap);
    if (!msg) return;

    if (g_warning_count == g_warning_cap) {
        int cap = g_warning_cap ? g_warning_cap * 2 : 16;
        char** grown = (char**)dbg_realloc(g_warnings,
                                          (size_t)cap * sizeof(char*),
                                          __FILE__, __LINE__);
        if (!grown) { free(msg); return; }
        g_warnings = grown;
        g_warning_cap = cap;
    }
    g_warnings[g_warning_count++] = msg;
}

int config_warning_count(void)
{
    config_lock();
    int n = g_warning_count;
    config_unlock();
    return n;
}

const char* config_warning(int i)
{
    config_lock();
    const char* msg = (i < 0 || i >= g_warning_count) ? "" : g_warnings[i];
    config_unlock();
    return msg;
}

void config_clear_warnings(void)
{
    config_lock();
    for (int i = 0; i < g_warning_count; ++i) free(g_warnings[i]);
    g_warning_count = 0;
    config_unlock();
}

/* ------------------------------------------------------------ name <-> VK */

static const struct { const char* name; int vk; } g_vk_names[] = {
    {"left", VK_LEFT},   {"right", VK_RIGHT}, {"up", VK_UP},      {"down", VK_DOWN},
    {"home", VK_HOME},   {"end", VK_END},     {"pageup", VK_PRIOR},{"pagedown", VK_NEXT},
    {"esc", VK_ESCAPE},  {"escape", VK_ESCAPE},{"space", VK_SPACE},{"enter", VK_RETURN},
    {"tab", VK_TAB},     {"backspace", VK_BACK},
    {"plus", VK_OEM_PLUS},{"minus", VK_OEM_MINUS},
    {"comma", VK_OEM_COMMA}, {"period", VK_OEM_PERIOD},
    {"f1", VK_F1},  {"f2", VK_F2},  {"f3", VK_F3},  {"f4", VK_F4},
    {"f5", VK_F5},  {"f6", VK_F6},  {"f7", VK_F7},  {"f8", VK_F8},
    {"f9", VK_F9},  {"f10", VK_F10}, {"f11", VK_F11}, {"f12", VK_F12},
    {"none", 0},
};

static int vk_from_name(const char* s, int* out)
{
    if (!s || !*s) return 0;

    for (size_t i = 0; i < sizeof(g_vk_names) / sizeof(g_vk_names[0]); ++i)
        if (_stricmp(g_vk_names[i].name, s) == 0) { *out = g_vk_names[i].vk; return 1; }

    if (strlen(s) == 1) {
        char c = s[0];
        if (c >= 'a' && c <= 'z') { *out = (int)(c - 'a') + 'A'; return 1; }
        if (c >= 'A' && c <= 'Z') { *out = (int)c; return 1; }
        if (c >= '0' && c <= '9') { *out = (int)c; return 1; }   /* VK codes for digits are ASCII */
    }
    return 0;
}

static char g_letter_buf[2];

static const char* vk_to_name(int vk)
{
    for (size_t i = 0; i < sizeof(g_vk_names) / sizeof(g_vk_names[0]); ++i)
        if (g_vk_names[i].vk == vk) return g_vk_names[i].name;

    if (vk >= 'A' && vk <= 'Z') {
        g_letter_buf[0] = (char)(vk - 'A' + 'a');
        g_letter_buf[1] = '\0';
        return g_letter_buf;
    }
    if (vk >= '0' && vk <= '9') {
        g_letter_buf[0] = (char)vk;
        g_letter_buf[1] = '\0';
        return g_letter_buf;
    }
    return "none";
}

/* ------------------------------------------------------------ parsing one value */

static void refresh_cache(KeyDef* k)
{
    char* text = NULL;
    const void* p = (const char*)&g_config + k->offset;

    switch (k->kind) {
        case K_BOOL:   text = heap_format("%s", *(const int*)p ? "true" : "false"); break;
        case K_INT:    text = heap_format("%d", *(const int*)p); break;
        case K_FLOAT:  text = heap_format("%g", *(const double*)p); break;
        case K_ENUM:   text = heap_format("%s", k->enums[*(const int*)p] ? k->enums[*(const int*)p] : "?"); break;
        case K_KEY:    text = heap_format("%s", vk_to_name(*(const int*)p)); break;
        case K_STRING: text = heap_format("%s", *(const char* const*)p ? *(const char* const*)p : ""); break;
        case K_COLOUR:
            if (k->name && strcmp(k->name, "media-background") == 0 && g_config.media_bg_alias)
                text = heap_strdup("display-background");
            else
                text = heap_format("#%02x%02x%02x",
                                   ((const unsigned char*)p)[0],
                                   ((const unsigned char*)p)[1],
                                   ((const unsigned char*)p)[2]);
            break;
    }

    free(k->cache);
    k->cache = text;
}

/* "true"/"1"/"yes"/"on" and their opposites. */
static int parse_bool(const char* s, int* out)
{
    if (!_stricmp(s, "true") || !_stricmp(s, "1") || !_stricmp(s, "yes") || !_stricmp(s, "on")) { *out = 1; return 1; }
    if (!_stricmp(s, "false") || !_stricmp(s, "0") || !_stricmp(s, "no") || !_stricmp(s, "off")) { *out = 0; return 1; }
    return 0;
}

static int parse_int(const char* s, long long* out)
{
    char* end = NULL;
    long long v = strtoll(s, &end, 10);
    if (end == s) return 0;
    while (end && *end == ' ') ++end;
    if (end && *end != '\0') return 0;
    *out = v;
    return 1;
}

static int parse_float(const char* s, double* out)
{
    char* end = NULL;
    double v = strtod(s, &end);
    if (end == s) return 0;
    while (end && *end == ' ') ++end;
    if (end && *end != '\0') return 0;
    if (isnan(v) || isinf(v)) return 0;
    *out = v;
    return 1;
}

static int hex_digit(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    return tolower(c) - 'a' + 10;
}

/* #rrggbb, rrggbb or the alias "display-background". */
static int parse_colour(const char* s, unsigned char rgb[3])
{
    if (!_stricmp(s, "display-background")) {
        rgb[0] = g_config.display_bg[0];
        rgb[1] = g_config.display_bg[1];
        rgb[2] = g_config.display_bg[2];
        return 1;
    }

    const char* h = (s[0] == '#') ? s + 1 : s;
    size_t n = strlen(h);
    if (n != 6 && n != 3) return 0;

    int v[3] = { 0, 0, 0 };
    if (n == 6) {
        for (int i = 0; i < 3; ++i) {
            char a = h[i * 2], b = h[i * 2 + 1];
            if (!isxdigit((unsigned char)a) || !isxdigit((unsigned char)b)) return 0;
            v[i] = hex_digit(a) * 16 + hex_digit(b);
        }
    } else {
        for (int i = 0; i < 3; ++i) {
            char a = h[i];
            if (!isxdigit((unsigned char)a)) return 0;
            v[i] = hex_digit(a) * 17;
        }
    }

    rgb[0] = (unsigned char)v[0];
    rgb[1] = (unsigned char)v[1];
    rgb[2] = (unsigned char)v[2];
    return 1;
}

/* Derived rules: a value that follows from other keys is recomputed here so
   every path (file load, UI setter) ends up in the same state. */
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
        g_dirty = 1;
    }

    /* Turning geometry-remembering off discards the stored position at once.
       (window-width/window-height simply stop being recorded.) */
    if (!g_config.remember_position && g_config.window_position_known) {
        g_config.window_position_known = 0;
        g_config.window_x = -1;
        g_config.window_y = -1;
        g_dirty = 1;
    }

    KeyDef* media = find_key("media-background");
    KeyDef* bar   = find_key("bar-height");
    KeyDef* wx    = find_key("window-x");
    KeyDef* wy    = find_key("window-y");
    if (media) refresh_cache(media);
    if (bar)   refresh_cache(bar);
    if (wx)    refresh_cache(wx);
    if (wy)    refresh_cache(wy);
}

/* Validate and store one key. Returns 0 when the text is unusable (the old
   value is kept) after recording a warning. */
static int apply_value(KeyDef* k, const char* text, int line)
{
    const void* p = (char*)&g_config + k->offset;
    int changed = 0;

    switch (k->kind) {
        case K_BOOL: {
            int v;
            if (!parse_bool(text, &v)) {
                add_warning("line %d: %s '%s' is not a boolean; keeping %s",
                            line, k->name, text, k->cache ? k->cache : k->def);
                return 0;
            }
            changed = (*(int*)p != v);
            *(int*)p = v;
            break;
        }
        case K_INT: {
            long long v;
            if (!parse_int(text, &v)) {
                add_warning("line %d: %s '%s' is not an integer; keeping %s",
                            line, k->name, text, k->cache ? k->cache : k->def);
                return 0;
            }
            /* Keys without a range (window-x/window-y) still have to fit in
               the int field; otherwise the value would silently wrap. */
            if (v < (long long)INT_MIN || v > (long long)INT_MAX) {
                add_warning("line %d: %s %lld does not fit in an integer; keeping %s",
                            line, k->name, v, k->cache ? k->cache : k->def);
                return 0;
            }
            if (k->has_range && (v < k->min || v > k->max)) {
                if (!k->clamp) {
                    add_warning("line %d: %s %lld is outside [%g, %g]; keeping %s",
                                line, k->name, v, k->min, k->max,
                                k->cache ? k->cache : k->def);
                    return 0;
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
                add_warning("line %d: %s '%s' is not a number; keeping %s",
                            line, k->name, text, k->cache ? k->cache : k->def);
                return 0;
            }
            if (k->has_range && (v < k->min || v > k->max)) {
                if (!k->clamp) {
                    add_warning("line %d: %s %g is outside [%g, %g]; keeping %s",
                                line, k->name, v, k->min, k->max,
                                k->cache ? k->cache : k->def);
                    return 0;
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
                add_warning("line %d: %s '%s' is not a colour (#rrggbb); keeping %s",
                            line, k->name, text, k->cache ? k->cache : k->def);
                return 0;
            }
            changed = memcmp(p, rgb, 3) != 0;
            memcpy((void*)p, rgb, 3);

            /* "display-background" is an alias, not a literal colour. Flipping
               the flag changes how the key is written even when the colour
               itself is unchanged, so it has to count as a change. */
            if (strcmp(k->name, "media-background") == 0) {
                int alias = (_stricmp(text, "display-background") == 0);
                if (alias != g_config.media_bg_alias) {
                    g_config.media_bg_alias = alias;
                    changed = 1;
                }
            }
            break;
        }
        case K_ENUM: {
            int idx = -1;
            for (int i = 0; i < k->enum_count; ++i)
                if (_stricmp(k->enums[i], text) == 0) { idx = i; break; }
            if (idx < 0) {
                add_warning("line %d: %s '%s' is not one of the accepted values; keeping %s",
                            line, k->name, text, k->cache ? k->cache : k->def);
                return 0;
            }
            changed = (*(int*)p != idx);
            *(int*)p = idx;
            break;
        }
        case K_KEY: {
            int vk = 0;
            if (!vk_from_name(text, &vk)) {
                add_warning("line %d: %s '%s' is not a known key name; keeping %s",
                            line, k->name, text, k->cache ? k->cache : k->def);
                return 0;
            }
            changed = (*(int*)p != vk);
            *(int*)p = vk;
            break;
        }
        case K_STRING: {
            /* An empty name/face is not a value: it would reach CreateFontW
               as an empty string and silently fall back to some other font. */
            char* value = heap_strdup(text ? text : "");
            if (!value) return 0;
            trim(value);
            if (value[0] == '\0') {
                add_warning("line %d: %s is empty; keeping %s",
                            line, k->name, k->cache ? k->cache : k->def);
                free(value);
                return 0;
            }

            char* old = *(char**)p;
            if (old && strcmp(old, value) == 0) { free(value); break; }
            free(old);
            *(char**)p = value;
            changed = 1;
            break;
        }
    }

    /* A position key holding something other than the placeholder default is
       a real remembered origin. */
    if (changed && is_position_key(k) && strcmp(text, k->def) != 0)
        g_config.window_position_known = 1;

    if (changed) g_dirty = 1;
    normalize();
    refresh_cache(k);
    g_checksum_valid = 0;
    return 1;
}

/* ----------------------------------------------------------- public setters */

int config_set(const char* key, const char* value)
{
    config_lock();
    KeyDef* k = find_key(key);
    if (!k) {
        add_warning("unknown key '%s' (ignored)", key ? key : "");
        config_unlock();
        return 0;
    }
    int ok = apply_value(k, value ? value : "", 0);
    config_unlock();
    return ok;
}

/* Text is the only input path: a typed setter formats to canonical text and
   goes through the same validation as the .ini parser. */
static int set_from_formatted(const char* key, char* text)
{
    int ok = config_set(key, text);
    free(text);
    return ok;
}

int config_set_int(const char* key, long long v)     { return set_from_formatted(key, heap_format("%lld", v)); }
int config_set_bool(const char* key, int v)          { return set_from_formatted(key, heap_format("%s", v ? "true" : "false")); }
int config_set_double(const char* key, double v)     { return set_from_formatted(key, heap_format("%g", v)); }

int config_set_colour(const char* key, int r, int g, int b)
{
    if (r < 0 || r > 255 || g < 0 || g > 255 || b < 0 || b > 255) {
        config_lock();
        add_warning("%s (%d,%d,%d) is out of the 0-255 range (ignored)", key, r, g, b);
        config_unlock();
        return 0;
    }
    return set_from_formatted(key, heap_format("#%02x%02x%02x", r, g, b));
}

const char* config_value_text(const char* key)
{
    config_lock();
    KeyDef* k = find_key(key);
    if (k && !k->cache) refresh_cache(k);
    const char* text = k ? k->cache : "";
    config_unlock();
    return text;
}

const char* config_default_text(const char* key)
{
    KeyDef* k = find_key(key);
    return k ? k->def : "";
}

int config_key_count(void) { return KEY_COUNT; }

const char* config_key_name(int i)
{
    if (i < 0 || i >= KEY_COUNT) return "";
    return g_keys[i].name;
}

int config_key_exists(const char* key) { return find_key(key) ? 1 : 0; }

/* ---------------------------------------------------------- defaults / file */

const Config* config(void) { return &g_config; }

void config_reset(void)
{
    config_lock();
    config_clear_warnings();
    for (int i = 0; i < KEY_COUNT; ++i) {
        free(g_keys[i].cache);
        g_keys[i].cache = NULL;
    }
    g_config.window_position_known = 0;   /* defaults are placeholders, not a position */
    g_write_count = 0;                    /* a reset starts the write tally from zero */
    for (int i = 0; i < KEY_COUNT; ++i)
        apply_value(&g_keys[i], g_keys[i].def, 0);

    g_dirty = 0;
    g_checksum_valid = 0;
    config_unlock();
}

void config_set_path(const char* path)
{
    if (!path) return;
    free(g_path);
    g_path = heap_strdup(path);
}

const char* config_path(void)
{
    if (!g_path) {
        char* dir = heap_module_dir();
        g_path = heap_join_path(dir ? dir : ".", "image-viewer.ini");
        free(dir);
    }
    return g_path;
}

int config_save(void)
{
    config_lock();
    if (!g_dirty) { config_unlock(); return 0; }

    const char* text = config_serialize();
    if (!text) { config_unlock(); return 0; }

    if (!heap_write_file(config_path(), text, strlen(text))) {
        util_set_error("could not write %s (error %lu)", config_path(), (unsigned long)GetLastError());
        config_unlock();
        return 0;
    }
    g_write_count++;
    g_dirty = 0;
    config_unlock();
    return 1;
}

int config_dirty(void)
{
    config_lock();
    int dirty = g_dirty;
    config_unlock();
    return dirty;
}

int config_write_count(void)
{
    config_lock();
    int n = g_write_count;
    config_unlock();
    return n;
}

const char* config_serialize(void)
{
    config_lock();
    Buf b;
    buf_init(&b);
    buf_append_str(&b, "# image-viewer configuration\n");

    for (int i = 0; i < KEY_COUNT; ++i) {
        /* A remembered position is written as a pair; when there is none, the
           keys are left out so a real -1 coordinate is never mistaken for
           "unset". */
        if (is_position_key(&g_keys[i]) && !g_config.window_position_known) continue;

        if (!g_keys[i].cache) refresh_cache(&g_keys[i]);
        buf_append_str(&b, g_keys[i].name);
        buf_append_str(&b, "=");
        buf_append_str(&b, g_keys[i].cache ? g_keys[i].cache : g_keys[i].def);
        buf_append_str(&b, "\n");
    }

    free(g_serialized);
    g_serialized = buf_take(&b);
    g_checksum_valid = 0;
    const char* text = g_serialized;
    config_unlock();
    return text;
}

unsigned long config_checksum(void)
{
    config_lock();
    if (g_checksum_valid) {
        unsigned long cached = g_checksum;
        config_unlock();
        return cached;
    }

    const char* s = config_serialize();
    unsigned long h = 2166136261UL;
    if (s) {
        for (const char* p = s; *p; ++p) {
            h ^= (unsigned long)(unsigned char)*p;
            h *= 16777619UL;
        }
    }
    g_checksum = h;
    g_checksum_valid = 1;
    config_unlock();
    return h;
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

int config_load_file(const char* path)
{
    config_lock();
    config_reset();

    size_t len = 0;
    char* text = heap_read_file(path, &len);
    if (!text) {
        util_set_error("could not read %s (error %lu)", path, (unsigned long)GetLastError());
        config_unlock();
        return 0;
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

                    /* A comment starts at ';' anywhere in the value, or at a '#'
                       that follows whitespace - a colour value starts with '#'.
                       The value is trimmed first so a leading space does not
                       make a colour's own '#' look like a comment. */
                    for (char* c = value; *c; ++c) {
                        if (*c == ';') { *c = '\0'; break; }
                        if (*c == '#' && c != value && (c[-1] == ' ' || c[-1] == '\t')) {
                            *c = '\0';
                            break;
                        }
                    }
                    trim(value);

                    KeyDef* k = find_key(key);
                    if (!k) add_warning("line %d: unknown key '%s' (ignored)", line, key);
                    else {
                        int ok = apply_value(k, value, line);

                        /* The writer only emits window-x/window-y when a real
                           position exists, so a readable pair means one was
                           stored - even a legitimate origin of (-1,-1). */
                        if (ok && is_position_key(k)) g_config.window_position_known = 1;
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
    g_dirty = 0;
    g_checksum_valid = 0;
    config_unlock();
    return 1;
}

int config_load(void)
{
    return config_load_file(config_path());
}

void config_note_window_position(int x, int y)
{
    config_lock();
    if (!g_config.remember_position) { config_unlock(); return; }
    if (g_config.window_position_known &&
        g_config.window_x == x && g_config.window_y == y) { config_unlock(); return; }

    /* Set the flag before the values: a real position may be exactly the
       placeholder coordinates (-1,-1), which apply_value() alone cannot tell
       apart from "no position". */
    g_config.window_position_known = 1;
    config_set_int("window-x", x);
    config_set_int("window-y", y);
    g_dirty = 1;
    config_unlock();
}

void config_note_window_size(int logical_w, int logical_h)
{
    config_lock();
    if (!g_config.remember_position || logical_w <= 0 || logical_h <= 0 ||
        (g_config.logical_w == logical_w && g_config.logical_h == logical_h)) {
        config_unlock();
        return;
    }

    config_set_int("window-width", logical_w);
    config_set_int("window-height", logical_h);
    config_unlock();
}

int config_window_position_known(void)
{
    config_lock();
    int known = g_config.window_position_known;
    config_unlock();
    return known;
}

void config_shutdown(void)
{
    config_clear_warnings();
    free(g_warnings);
    g_warnings = NULL;
    g_warning_cap = 0;

    free(g_path);
    g_path = NULL;
    free(g_serialized);
    g_serialized = NULL;

    free(g_config.font_name);
    g_config.font_name = NULL;
    free(g_config.ui_font_name);
    g_config.ui_font_name = NULL;

    for (int i = 0; i < KEY_COUNT; ++i) {
        free(g_keys[i].cache);
        g_keys[i].cache = NULL;
    }

    if (g_config_lock_ready) {
        DeleteCriticalSection(&g_config_lock);
        g_config_lock_ready = 0;
    }
}

#include "definc.h"

#include "config.h"
#include "config_bindings.h"
#include "mediatype.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* --------------------------------------------------------------------------
   config.c - the one model every tunable lives in. The key table is in
   config_keys.c; the per-key parse, validate and store is in config_values.c.
   Reading the .ini, writing it back, recording the window geometry and staging
   a copy for the settings dialog are here. doc/config.md.
   -------------------------------------------------------------------------- */

static Config          g_config;               /* the settings of this run    */
static char*           g_path        = NULL;   /* [0..1] [owned] the .ini read and written */
static bool            g_dirty       = false;  /* a value changed since that file was read */
static ConfigWarnings  g_warnings;             /* keys the .ini could not take */

/* Critical sections are re-entrant. */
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

const Config* config(void) { return &g_config; }

static void config_reset_locked(void);   /* caller holds the config lock */

/* The config's own warnings, one string per rejected value. */
static void add_warning(const char* key, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v_dbg(LEAK_DBG_HERE_ fmt, ap);
    va_end(ap);
    if (!msg) return;

    char* tagged = key ? heap_strdup(key) : NULL;

    if (g_warnings.count == g_warnings.cap) {
        int cap = g_warnings.cap ? g_warnings.cap * 2 : 16;
        char** items = (char**)realloc(g_warnings.items, (size_t)cap * sizeof(char*));
        if (!items) { free(msg); free(tagged); return; }
        g_warnings.items = items;
        char** keys = (char**)realloc(g_warnings.keys, (size_t)cap * sizeof(char*));
        if (!keys) { free(msg); free(tagged); return; }
        g_warnings.keys = keys;
        g_warnings.cap = cap;
    }
    g_warnings.items[g_warnings.count] = msg;
    g_warnings.keys[g_warnings.count++] = tagged;
}

static void clear_warnings_locked(void)   /* caller holds the config lock */
{
    config_warnings_clear(&g_warnings);
}

void config_clear_warnings(void)   // [lock]
{
    config_lock();
    clear_warnings_locked();
    config_unlock();
}

/* ------------------------------------------------------------ file i/o */

/* The .ini path is a plain global, not part of the config model: no lock. With
   no path set, the .ini is the one named after the exe, next to it. */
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

    int count = config_key_count();
    for (int i = 0; i < count; ++i) {
        const ConfigKey* key = config_key_table(NULL) + i;

        /* A remembered placement is written as a group; with none, its keys are
           omitted. */
        if (config_is_placement_key(key) && !g_config.window_placement_known) continue;

        char* text = config_value_text(&g_config, key);
        buf_append_str(&b, key->name);
        buf_append_str(&b, "=");
        buf_append_str(&b, text ? text : key->def);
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
    config_reset_locked();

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
            if (raw[0] != '\0' && raw[0] != '#' && raw[0] != ';') {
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

                    const ConfigKey* k = config_find_key(key);
                    if (!k) {
                        add_warning(key, "line %d: unknown key '%s' (ignored)", line, key);
                    } else {
                        ConfigWarnings scratch;
                        scratch.items = NULL; scratch.keys = NULL; scratch.count = 0; scratch.cap = 0;
                        config_value_set(&g_config, k, value, &scratch, NULL, false);
                        for (int w = 0; w < scratch.count; ++w)
                            add_warning(scratch.keys[w], "line %d: %s", line, config_warnings_at(&scratch, w));
                        config_warnings_free(&scratch);

                        /* The writer only emits a placement key when a real
                           placement exists, so a readable one means a placement
                           was stored - even a legitimate origin of (-1,-1). */
                        if (config_is_placement_key(k)) g_config.window_placement_known = true;
                    }
                } else {
                    add_warning(NULL, "line %d: '%s' is not a key=value pair (ignored)", line, raw);
                }
            }
            free(raw);
        }

        p = nl ? nl + 1 : p + n;
    }

    free(text);
    /* Every key has been read, so the derived rules see the whole file: their
       result does not depend on the order of the lines. */
    config_normalize(&g_config);
    g_dirty = false;
    config_unlock();
    return true;
}

bool config_load(void)   // [lock]
{
    return config_load_file(config_path());
}

/* ------------------------------------------------------------ defaults */

static void config_reset_locked(void)   /* caller holds the config lock */
{
    clear_warnings_locked();
    /* Every key is written below, so the model needs no zeroing; the string
       fields must keep their current pointers so the setters release them. */
    g_config.window_placement_known = false;  /* defaults are placeholders, not a placement */

    int count = config_key_count();
    for (int i = 0; i < count; ++i) {
        const ConfigKey* key = config_key_table(NULL) + i;
        config_value_set(&g_config, key, key->def, NULL, NULL, false);
    }
    config_normalize(&g_config);
    g_dirty = false;
}

void config_reset(void)   // [lock]
{
    config_lock();
    config_reset_locked();
    config_unlock();
}

/* ------------------------------------------------------------ setters */

/* The caller holds the config lock. */
static bool config_set_locked(const char* key_name, const char* value)
{
    const ConfigKey* k = config_find_key(key_name);
    if (!k) {
        add_warning(key_name, "unknown key '%s' (ignored)", key_name ? key_name : "");
        return false;
    }
    bool moved = false;
    if (!config_value_set(&g_config, k, value ? value : "", &g_warnings, &moved, true))
        return false;
    if (moved) g_dirty = true;
    return true;
}

static bool set_int_locked(const char* key_name, long long v)   /* caller holds the config lock */
{
    char* text = heap_format("%lld", v);
    bool ok = config_set_locked(key_name, text);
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

bool config_set_int(const char* key, long long value)   // [lock]
{
    config_lock();
    bool ok = set_int_locked(key, value);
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

bool test_config_set_bool(const char* key, bool v)    // [lock]
    { return set_from_formatted(key, heap_format("%s", v ? "true" : "false")); }
bool test_config_set_int(const char* key, int v)      // [lock]
    { return set_from_formatted(key, heap_format("%d", v)); }
bool test_config_set_double(const char* key, double v) // [lock]
    { return set_from_formatted(key, heap_format("%g", v)); }
bool test_config_set_colour(const char* key, int r, int g, int b) // [lock]
    { return set_from_formatted(key, heap_format("#%02x%02x%02x", r, g, b)); }

/* The zoom rule a media item's view starts with. */
ZoomMode config_default_zoom(MediaKind kind, bool animated)   // [lock]
{
    config_lock();
    ZoomMode mode = (kind == KIND_VIDEO) ? g_config.default_zoom_video
                  : animated              ? g_config.default_zoom_animation
                                          : g_config.default_zoom_image;
    config_unlock();
    return mode;
}

/* ------------------------------------------------------------ geometry */

void config_note_window_placement(int x, int y, bool maximized)   // [lock]
{
    config_lock();
    if (g_config.remember_position) {
        /* Set the flag before the values: a real placement may be exactly the
           placeholder coordinates (-1,-1), which a plain value comparison cannot
           tell apart from "no placement". */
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

/* ------------------------------------------------------------ staging */

bool config_snapshot(Config* out)   // [lock]
{
    app_assert(out != NULL);

    config_lock();
    memcpy(out, &g_config, sizeof(Config));   /* the binding arrays are fixed size */
    out->font_name          = heap_strdup(out->font_name);
    out->ui_font_name       = heap_strdup(out->ui_font_name);
    out->view_order_pattern = heap_strdup(out->view_order_pattern);
    out->split_text_pattern = heap_strdup(out->split_text_pattern);
    out->menu_items         = heap_strdup(out->menu_items);
    config_unlock();

    if (!out->font_name || !out->ui_font_name || !out->view_order_pattern ||
        !out->split_text_pattern || !out->menu_items) {
        config_snapshot_free(out);
        util_set_error("out of memory for the settings staging copy");
        return false;
    }
    return true;
}

void config_snapshot_free(Config* stage)
{
    if (!stage) return;
    free(stage->font_name);          stage->font_name          = NULL;
    free(stage->ui_font_name);       stage->ui_font_name       = NULL;
    free(stage->view_order_pattern); stage->view_order_pattern = NULL;
    free(stage->split_text_pattern); stage->split_text_pattern = NULL;
    free(stage->menu_items);         stage->menu_items         = NULL;
}

bool config_apply(const Config* stage)   // [lock]
{
    app_assert(stage != NULL);

    config_lock();

    /* Window geometry is whatever the staged copy carries: the settings dialog
      writes the keys the main window records back before committing. */
    const Config* work = stage;
    int changed_keys = 0;
    int count = config_key_count();
    for (int i = 0; i < count; ++i) {
        const ConfigKey* key = config_key_table(NULL) + i;
        char* text = config_value_text(work, key);
        if (text) {
            bool moved = false;
            if (config_value_set(&g_config, key, text, &g_warnings, &moved, false) && moved)
                ++changed_keys;
            free(text);
        }
    }
    /* A value the stage brought in is a change, whatever the derived rules do. */
    bool derived = config_normalize(&g_config);
    if (changed_keys > 0 || derived) g_dirty = true;

    config_unlock();
    return changed_keys > 0;
}

/* ------------------------------------------------------------ teardown */

/* Teardown: nothing uses the model afterwards, so no lock is taken. */
void config_shutdown(void)
{
    config_warnings_free(&g_warnings);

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
    int n = config_warnings_count(&g_warnings);
    config_unlock();
    return n;
}

const char* test_config_warning(int i)   // [lock]
{
    config_lock();
    const char* s = config_warnings_at(&g_warnings, i);
    config_unlock();
    return s;
}

char* test_config_value_text(const char* key)   // [lock]
{
    const ConfigKey* k = config_find_key(key);
    if (!k) return NULL;
    config_lock();
    char* text = config_value_text(&g_config, k);
    config_unlock();
    return text;
}

const char* test_config_default_text(const char* key)
{
    const ConfigKey* k = config_find_key(key);
    return k ? k->def : NULL;
}

int test_config_key_count(void) { return config_key_count(); }   /* static key table: no lock */

bool test_config_key_exists(const char* key) { return config_find_key(key) != NULL; }   /* static key table: no lock */

int test_config_binding_count(Command cmd)   // [lock]
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return 0;
    config_lock();
    int n = g_config.binding_count[cmd];
    config_unlock();
    return n;
}

const Binding* test_config_binding(Command cmd, int index)   // [lock]
{
    if (cmd <= 0 || cmd >= CMD_COUNT || index < 0) return NULL;
    config_lock();
    const Binding* b = (index < g_config.binding_count[cmd])
                     ? &g_config.bindings[cmd][index] : NULL;
    config_unlock();
    return b;
}

bool test_config_dirty(void)   // [lock]
{
    config_lock();
    bool dirty = g_dirty;
    config_unlock();
    return dirty;
}
#endif // !WITHOUT_TESTS

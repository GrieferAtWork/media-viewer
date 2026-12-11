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

/* The model's state (the .ini path, the dirty flag, the warnings and the lock)
   lives in Config itself. */

void config_lock(Config* cfg)
{
    app_assert(cfg != NULL);
    EnterCriticalSection(&cfg->_lock);
}

void config_unlock(Config* cfg)
{
    app_assert(cfg != NULL);
    LeaveCriticalSection(&cfg->_lock);
}

/* The config's own warnings, one string per rejected value. */
static void add_warning(Config* cfg, const char* key, const char* fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v_dbg(LEAK_DBG_HERE_ fmt, ap);
    va_end(ap);
    if (!msg) return;

    char* tagged = key ? heap_strdup(key) : NULL;

    if (cfg->_warnings.count == cfg->_warnings.cap) {
        int cap = cfg->_warnings.cap ? cfg->_warnings.cap * 2 : 16;
        char** items = (char**)realloc(cfg->_warnings.items, (size_t)cap * sizeof(char*));
        if (!items) { free(msg); free(tagged); return; }
        cfg->_warnings.items = items;
        char** keys = (char**)realloc(cfg->_warnings.keys, (size_t)cap * sizeof(char*));
        if (!keys) { free(msg); free(tagged); return; }
        cfg->_warnings.keys = keys;
        cfg->_warnings.cap = cap;
    }
    cfg->_warnings.items[cfg->_warnings.count] = msg;
    cfg->_warnings.keys[cfg->_warnings.count++] = tagged;
}

static void clear_warnings_locked(Config* cfg)   /* caller holds the config lock */
{
    config_warnings_clear(&cfg->_warnings);
}

void config_clear_warnings(Config* cfg)   // [lock]
{
    config_lock(cfg);
    clear_warnings_locked(cfg);
    config_unlock(cfg);
}

/* ------------------------------------------------------------ file i/o */

/* The .ini path is part of the model, not a separate global: no lock. With no
   path set, the .ini is the one named after the exe, next to it. */
void config_set_path(Config* cfg, const char* path)
{
    free(cfg->_path);
    cfg->_path = path ? heap_strdup(path) : NULL;
}

const char* config_path(Config* cfg)
{
    if (!cfg->_path) cfg->_path = heap_module_sidecar("ini");
    return cfg->_path;
}

static char* serialize_locked(Config* cfg)   /* caller holds the config lock */
{
    Buf b;
    buf_init(&b);
    buf_append_str(&b, "# media-viewer configuration\n");

    int count = config_key_count();
    for (int i = 0; i < count; ++i) {
        const ConfigKey* key = config_key_table(NULL) + i;

        /* A remembered placement is written as a group; with none, its keys are
           omitted. */
        if (config_is_placement_key(key) && !cfg->window_placement_known) continue;

        char* text = config_value_text(cfg, key);
        buf_append_str(&b, key->name);
        buf_append_str(&b, "=");
        buf_append_str(&b, text ? text : key->def);
        buf_append_str(&b, "\n");
        free(text);
    }

    return buf_take(&b);
}

bool config_save(Config* cfg)   // [lock]
{
    config_lock(cfg);
    if (!cfg->_dirty) { config_unlock(cfg); return false; }

    char* text = serialize_locked(cfg);
    if (!text) { config_unlock(cfg); return false; }

    if (!heap_write_file(config_path(cfg), text, strlen(text))) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not write %s (error %s)", path_basename(config_path(cfg)), why);
        free(why);
        free(text);
        config_unlock(cfg);
        return false;
    }
    free(text);
    cfg->_dirty = false;
    config_unlock(cfg);
    return true;
}

char* config_serialize(Config* cfg)   // [lock]
{
    config_lock(cfg);
    char* out = serialize_locked(cfg);
    config_unlock(cfg);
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

static void config_reset_locked(Config* cfg);

bool config_load_file(Config* cfg, const char* path)   // [lock]
{
    config_lock(cfg);
    config_reset_locked(cfg);

    size_t len = 0;
    char* text = heap_read_file(path, &len);
    if (!text) {
        char* why = win_error_text(GetLastError());
        util_set_error("could not read %s (error %s)", path_basename(path), why);
        free(why);
        config_unlock(cfg);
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
                        add_warning(cfg, key, "line %d: unknown key '%s' (ignored)", line, key);
                    } else {
                        ConfigWarnings scratch;
                        scratch.items = NULL; scratch.keys = NULL; scratch.count = 0; scratch.cap = 0;
                        config_value_set(cfg, k, value, &scratch, NULL, false);
                        for (int w = 0; w < scratch.count; ++w)
                            add_warning(cfg, scratch.keys[w], "line %d: %s", line, config_warnings_at(&scratch, w));
                        config_warnings_free(&scratch);

                        /* The writer only emits a placement key when a real
                           placement exists, so a readable one means a placement
                           was stored - even a legitimate origin of (-1,-1). */
                        if (config_is_placement_key(k)) cfg->window_placement_known = true;
                    }
                } else {
                    add_warning(cfg, NULL, "line %d: '%s' is not a key=value pair (ignored)", line, raw);
                }
            }
            free(raw);
        }

        p = nl ? nl + 1 : p + n;
    }

    free(text);
    /* Every key has been read, so the derived rules see the whole file: their
       result does not depend on the order of the lines. */
    config_normalize(cfg);
    cfg->_dirty = false;
    config_unlock(cfg);
    return true;
}

bool config_load(Config* cfg)   // [lock]
{
    return config_load_file(cfg, config_path(cfg));
}

/* ------------------------------------------------------------ defaults */

static void config_reset_locked(Config* cfg)   /* caller holds the config lock */
{
    clear_warnings_locked(cfg);
    /* Every key is written below, so the model needs no zeroing; the string
       fields must keep their current pointers so the setters release them. */
    cfg->window_placement_known = false;  /* defaults are placeholders, not a placement */

    int count = config_key_count();
    for (int i = 0; i < count; ++i) {
        const ConfigKey* key = config_key_table(NULL) + i;
        config_value_set(cfg, key, key->def, NULL, NULL, false);
    }
    config_normalize(cfg);
    cfg->_dirty = false;
}

void config_reset(Config* cfg)   // [lock]
{
    config_lock(cfg);
    config_reset_locked(cfg);
    config_unlock(cfg);
}

void config_init(Config* cfg)
{
    app_assert(cfg != NULL);

    memset(cfg, 0, sizeof(Config));
    InitializeCriticalSection(&cfg->_lock);
    config_reset_locked(cfg);
}

/* ------------------------------------------------------------ setters */

/* The caller holds the config lock. */
static bool config_set_locked(Config* cfg, const char* key_name, const char* value)
{
    const ConfigKey* k = config_find_key(key_name);
    if (!k) {
        add_warning(cfg, key_name, "unknown key '%s' (ignored)", key_name ? key_name : "");
        return false;
    }
    bool moved = false;
    if (!config_value_set(cfg, k, value ? value : "", &cfg->_warnings, &moved, true))
        return false;
    if (moved) cfg->_dirty = true;
    return true;
}

static bool set_int_locked(Config* cfg, const char* key_name, long long v)   /* caller holds the config lock */
{
    char* text = heap_format("%lld", v);
    bool ok = config_set_locked(cfg, key_name, text);
    free(text);
    return ok;
}

bool config_set(Config* cfg, const char* key, const char* value)   // [lock]
{
    config_lock(cfg);
    bool ok = config_set_locked(cfg, key, value);
    config_unlock(cfg);
    return ok;
}

bool config_set_int(Config* cfg, const char* key, long long value)   // [lock]
{
    config_lock(cfg);
    bool ok = set_int_locked(cfg, key, value);
    config_unlock(cfg);
    return ok;
}

/* Text is the only input path: a typed setter formats to canonical text and
   goes through the same validation as the .ini parser. */
static bool set_from_formatted(Config* cfg, const char* key, char* text)
{
    bool ok = config_set(cfg, key, text);
    free(text);
    return ok;
}

bool test_config_set_bool(Config* cfg, const char* key, bool v)    // [lock]
    { return set_from_formatted(cfg, key, heap_format("%s", v ? "true" : "false")); }
bool test_config_set_int(Config* cfg, const char* key, int v)      // [lock]
    { return set_from_formatted(cfg, key, heap_format("%d", v)); }
bool test_config_set_double(Config* cfg, const char* key, double v) // [lock]
    { return set_from_formatted(cfg, key, heap_format("%g", v)); }
bool test_config_set_colour(Config* cfg, const char* key, int r, int g, int b) // [lock]
    { return set_from_formatted(cfg, key, heap_format("#%02x%02x%02x", r, g, b)); }

/* The zoom rule a media item's view starts with. */
ZoomMode config_default_zoom(Config* cfg, MediaKind kind, bool animated)   // [lock]
{
    config_lock(cfg);
    ZoomMode mode = (kind == KIND_VIDEO) ? cfg->default_zoom_video
                  : animated              ? cfg->default_zoom_animation
                                          : cfg->default_zoom_image;
    config_unlock(cfg);
    return mode;
}

/* ------------------------------------------------------------ geometry */

void config_note_window_placement(Config* cfg, int x, int y, bool maximized)   // [lock]
{
    config_lock(cfg);
    if (cfg->remember_position) {
        /* Set the flag before the values: a real placement may be exactly the
           placeholder coordinates (-1,-1), which a plain value comparison cannot
           tell apart from "no placement". */
        cfg->window_placement_known = true;
        set_int_locked(cfg, "window-x", x);
        set_int_locked(cfg, "window-y", y);
        config_set_locked(cfg, "window-maximized", maximized ? "true" : "false");
    }
    config_unlock(cfg);
}

void config_note_window_size(Config* cfg, int logical_w, int logical_h)   // [lock]
{
    config_lock(cfg);
    if (cfg->remember_position) {
        set_int_locked(cfg, "window-width", logical_w);
        set_int_locked(cfg, "window-height", logical_h);
    }
    config_unlock(cfg);
}

bool config_window_placement_known(Config* cfg)   // [lock]
{
    config_lock(cfg);
    bool known = cfg->window_placement_known;
    config_unlock(cfg);
    return known;
}

/* ------------------------------------------------------------ staging */

bool config_snapshot(Config* cfg, Config* out)   // [lock]
{
    app_assert(out != NULL);

    config_lock(cfg);
    memcpy(out, cfg, sizeof(Config));   /* the binding arrays are fixed size */

    /* The staged copy is a value model of its own: its own lock, no file,
       nothing dirty, no warnings. */
    InitializeCriticalSection(&out->_lock);
    out->_path           = NULL;
    out->_dirty          = false;
    out->_warnings.items = NULL;
    out->_warnings.keys  = NULL;
    out->_warnings.count = 0;
    out->_warnings.cap   = 0;

    out->font_name          = heap_strdup(out->font_name);
    out->ui_font_name       = heap_strdup(out->ui_font_name);
    out->view_order_pattern = heap_strdup(out->view_order_pattern);
    out->split_text_pattern = heap_strdup(out->split_text_pattern);
    out->menu_items         = heap_strdup(out->menu_items);
    config_unlock(cfg);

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
    DeleteCriticalSection(&stage->_lock);
}

bool config_apply(Config* cfg, const Config* stage)   // [lock]
{
    app_assert(stage != NULL);

    config_lock(cfg);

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
            if (config_value_set(cfg, key, text, &cfg->_warnings, &moved, false) && moved)
                ++changed_keys;
            free(text);
        }
    }
    /* A value the stage brought in is a change, whatever the derived rules do. */
    bool derived = config_normalize(cfg);
    if (changed_keys > 0 || derived) cfg->_dirty = true;

    config_unlock(cfg);
    return changed_keys > 0;
}

/* ------------------------------------------------------------ teardown */

/* Teardown: nothing uses the model afterwards, so no lock is taken. */
void config_fini(Config* cfg)
{
    app_assert(cfg != NULL);

    config_warnings_free(&cfg->_warnings);

    free(cfg->_path);
    cfg->_path = NULL;

    free(cfg->font_name);
    cfg->font_name = NULL;
    free(cfg->ui_font_name);
    cfg->ui_font_name = NULL;
    free(cfg->view_order_pattern);
    cfg->view_order_pattern = NULL;
    free(cfg->split_text_pattern);
    cfg->split_text_pattern = NULL;
    free(cfg->menu_items);
    cfg->menu_items = NULL;

    DeleteCriticalSection(&cfg->_lock);
}

#ifndef WITHOUT_TESTS
int test_config_warning_count(Config* cfg)   // [lock]
{
    config_lock(cfg);
    int n = config_warnings_count(&cfg->_warnings);
    config_unlock(cfg);
    return n;
}

const char* test_config_warning(Config* cfg, int i)   // [lock]
{
    config_lock(cfg);
    const char* s = config_warnings_at(&cfg->_warnings, i);
    config_unlock(cfg);
    return s;
}

char* test_config_value_text(Config* cfg, const char* key)   // [lock]
{
    const ConfigKey* k = config_find_key(key);
    if (!k) return NULL;
    config_lock(cfg);
    char* text = config_value_text(cfg, k);
    config_unlock(cfg);
    return text;
}

const char* test_config_default_text(const char* key)
{
    const ConfigKey* k = config_find_key(key);
    return k ? k->def : NULL;
}

int test_config_key_count(void) { return config_key_count(); }   /* static key table: no lock */

bool test_config_key_exists(const char* key) { return config_find_key(key) != NULL; }   /* static key table: no lock */

int test_config_binding_count(Config* cfg, Command cmd)   // [lock]
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return 0;
    config_lock(cfg);
    int n = cfg->binding_count[cmd];
    config_unlock(cfg);
    return n;
}

const Binding* test_config_binding(Config* cfg, Command cmd, int index)   // [lock]
{
    if (cmd <= 0 || cmd >= CMD_COUNT || index < 0) return NULL;
    config_lock(cfg);
    const Binding* b = (index < cfg->binding_count[cmd])
                     ? &cfg->bindings[cmd][index] : NULL;
    config_unlock(cfg);
    return b;
}

bool test_config_dirty(Config* cfg)   // [lock]
{
    config_lock(cfg);
    bool dirty = cfg->_dirty;
    config_unlock(cfg);
    return dirty;
}
#endif // !WITHOUT_TESTS

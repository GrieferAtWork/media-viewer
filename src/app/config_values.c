#include "definc.h"

#include "config.h"
#include "config_bindings.h"
#include "menu_layout.h"
#include "render.h"    /* NO_MEDIA_MESSAGE: the title text with no item on screen */
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <math.h>

/* --------------------------------------------------------------------------
   config_values.c - reading and writing one key of a Config model: the same
   validate-and-store path the .ini parser, the setters and the settings dialog
   use. A rejected value keeps the previous one and records a warning.
   doc/config.md.
   -------------------------------------------------------------------------- */

#define OFF(field) offsetof(Config, field)

/* ------------------------------------------------------------ warnings */

static void warnings_append(ConfigWarnings* w, const char* key, const char* fmt, ...)
{
    if (!w) return;

    va_list ap;
    va_start(ap, fmt);
    char* msg = heap_format_v(fmt, ap);
    va_end(ap);
    if (!msg) return;

    char* tagged = key ? heap_strdup(key) : NULL;

    if (w->count == w->cap) {
        int cap = w->cap ? w->cap * 2 : 16;
        char** items = (char**)realloc(w->items, (size_t)cap * sizeof(char*));
        if (!items) { free(msg); free(tagged); return; }
        w->items = items;
        char** keys = (char**)realloc(w->keys, (size_t)cap * sizeof(char*));
        if (!keys) { free(msg); free(tagged); return; }   /* items keeps the old size, cap is not raised */
        w->keys = keys;
        w->cap = cap;
    }
    w->items[w->count] = msg;
    w->keys[w->count++] = tagged;
}

void config_warnings_clear(ConfigWarnings* w)
{
    if (!w) return;
    for (int i = 0; i < w->count; ++i) {
        free(w->items[i]);
        free(w->keys[i]);
    }
    w->count = 0;
}

/* The warnings about `key` go: a new attempt at a value replaces its complaints. */
void config_warnings_drop(ConfigWarnings* w, const char* key)
{
    if (!w || !key) return;

    int out = 0;
    for (int i = 0; i < w->count; ++i) {
        if (w->keys[i] && _stricmp(w->keys[i], key) == 0) {
            free(w->items[i]);
            free(w->keys[i]);
            continue;
        }
        w->items[out] = w->items[i];
        w->keys[out]  = w->keys[i];
        ++out;
    }
    w->count = out;
}

int config_warnings_count(const ConfigWarnings* w)
{
    return w ? w->count : 0;
}

void config_warnings_free(ConfigWarnings* w)
{
    if (!w) return;
    config_warnings_clear(w);
    free(w->items);
    free(w->keys);
    w->items = NULL;
    w->keys  = NULL;
    w->cap = 0;
}

const char* config_warnings_at(const ConfigWarnings* w, int index)
{
    if (!w || index < 0 || index >= w->count) return "";
    return w->items[index];
}

/* ------------------------------------------------------------ reading */

/* Canonical .ini text of `key`'s value in `cfg`. Heap string; caller frees. */
char* config_value_text(const Config* cfg, const ConfigKey* key)
{
    app_assert(cfg != NULL);
    app_assert(key != NULL);

    const void* p = (const char*)cfg + key->offset;

    switch (key->kind) {
        case CFG_BOOL:   return heap_format("%s", *(const bool*)p ? "true" : "false");
        case CFG_INT:    return heap_format("%d", *(const int*)p);
        case CFG_FLOAT:  return heap_format("%g", *(const double*)p);
        case CFG_ENUM:   return heap_format("%s", key->enums[*(const int*)p] ? key->enums[*(const int*)p] : "?");
        case CFG_STRING:
        case CFG_FONT:
        case CFG_LONG_STRING: return heap_format("%s", *(const char* const*)p ? *(const char* const*)p : "");
        case CFG_BINDING: {
            const Binding* row = cfg->bindings[key->slot];
            int n = cfg->binding_count[key->slot];
            return binding_list_text(row, n);
        }
        case CFG_COLOUR:
            if (key->offset == OFF(media_bg) && cfg->media_bg_alias)
                return heap_strdup("display-background");
            return heap_format("#%02x%02x%02x",
                               ((const unsigned char*)p)[0],
                               ((const unsigned char*)p)[1],
                               ((const unsigned char*)p)[2]);
    }
    return heap_strdup("");
}

/* ------------------------------------------------------------ parsing */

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

/* #rrggbb, rrggbb or the alias "display-background", resolved against `cfg`. */
static bool parse_colour(const Config* cfg, const char* s, unsigned char rgb[3])
{
    if (!_stricmp(s, "display-background")) {
        rgb[0] = cfg->display_bg[0];
        rgb[1] = cfg->display_bg[1];
        rgb[2] = cfg->display_bg[2];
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

/* The index of `text` in the key's enum list. An enum that starts with "none"
   is a switch: false/0/no/off select "none", true/1/yes/on select "auto". */
static int enum_index(const ConfigKey* key, const char* text)
{
    for (int i = 0; i < key->enum_count; ++i)
        if (_stricmp(key->enums[i], text) == 0) return i;

    bool on;
    if (key->enum_count > 1 && _stricmp(key->enums[0], "none") == 0 && parse_bool(text, &on)) {
        for (int i = 0; i < key->enum_count; ++i)
            if (_stricmp(key->enums[i], on ? "auto" : "none") == 0) return i;
    }
    return -1;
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

/* window-x/window-y/window-maximized describe one remembered placement: they
   are written as a group and mean nothing without it. */
bool config_is_placement_key(const ConfigKey* key)
{
    return _stricmp(key->name, "window-x") == 0 ||
           _stricmp(key->name, "window-y") == 0 ||
           _stricmp(key->name, "window-maximized") == 0;
}

/* Derived rules: values that follow from other keys, recomputed over the whole
   model. Returns true when one of them moved a value. */
bool config_normalize(Config* cfg)
{
    app_assert(cfg != NULL);

    bool changed = false;

    if (cfg->media_bg_alias) {
        if (cfg->media_bg[0] != cfg->display_bg[0] ||
            cfg->media_bg[1] != cfg->display_bg[1] ||
            cfg->media_bg[2] != cfg->display_bg[2]) {
            cfg->media_bg[0] = cfg->display_bg[0];
            cfg->media_bg[1] = cfg->display_bg[1];
            cfg->media_bg[2] = cfg->display_bg[2];
            changed = true;
        }
    }

    int need = cfg->button_h + 2 * cfg->bar_pad;
    if (cfg->bar_height < need) {
        cfg->bar_height = need;
        changed = true;
    }

    /* Turning geometry-remembering off discards the stored placement at once.
       (window-width/window-height simply stop being recorded.) */
    if (!cfg->remember_position && cfg->window_placement_known) {
        cfg->window_placement_known = false;
        cfg->window_x = -1;
        cfg->window_y = -1;
        cfg->window_maximized = false;
        changed = true;
    }

    return changed;
}

/* ------------------------------------------------------------ storing */

/* Validate `text` for `key` and store it in `cfg`. false when the text is
   unusable: the old value stays and the reason lands in `warnings`. */
bool config_value_set(Config* cfg, const ConfigKey* key, const char* text,
                      ConfigWarnings* warnings, bool* changed, bool derive)
{
    app_assert(cfg != NULL);
    app_assert(key != NULL);

    void* p = (char*)cfg + key->offset;
    bool moved = false;

    switch (key->kind) {
        case CFG_BOOL: {
            bool v;
            if (!parse_bool(text, &v)) {
                warnings_append(warnings, key->name, "%s '%s' is not a boolean", key->name, text);
                return false;
            }
            moved = (*(bool*)p != v);
            *(bool*)p = v;
            break;
        }
        case CFG_INT: {
            long long v;
            if (!parse_int(text, &v)) {
                warnings_append(warnings, key->name, "%s '%s' is not an integer", key->name, text);
                return false;
            }
            /* Keys without a range (window-x/window-y) still have to fit in
               the int field; otherwise the value would silently wrap. */
            if (v < (long long)INT_MIN || v > (long long)INT_MAX) {
                warnings_append(warnings, key->name, "%s %lld does not fit in an integer", key->name, v);
                return false;
            }
            if (key->has_range && (v < key->min || v > key->max)) {
                if (!key->clamp) {
                    warnings_append(warnings, key->name, "%s %lld is outside [%g, %g]",
                                    key->name, v, key->min, key->max);
                    return false;
                }
                long long clamped = (v < key->min) ? (long long)key->min : (long long)key->max;
                warnings_append(warnings, key->name, "%s %lld clamped to %lld", key->name, v, clamped);
                v = clamped;
            }
            moved = (*(int*)p != (int)v);
            *(int*)p = (int)v;
            break;
        }
        case CFG_FLOAT: {
            double v;
            if (!parse_float(text, &v)) {
                warnings_append(warnings, key->name, "%s '%s' is not a number", key->name, text);
                return false;
            }
            if (key->has_range && (v < key->min || v > key->max)) {
                if (!key->clamp) {
                    warnings_append(warnings, key->name, "%s %g is outside [%g, %g]",
                                    key->name, v, key->min, key->max);
                    return false;
                }
                double clamped = (v < key->min) ? key->min : key->max;
                warnings_append(warnings, key->name, "%s %g clamped to %g", key->name, v, clamped);
                v = clamped;
            }
            moved = (*(double*)p != v);
            *(double*)p = v;
            break;
        }
        case CFG_COLOUR: {
            unsigned char rgb[3];
            if (!parse_colour(cfg, text, rgb)) {
                warnings_append(warnings, key->name, "%s '%s' is not a colour (#rrggbb)", key->name, text);
                return false;
            }
            moved = memcmp(p, rgb, 3) != 0;
            memcpy(p, rgb, 3);

            /* "display-background" is an alias, not a literal colour. Flipping
               the flag changes how the key is written even when the colour
               itself is unchanged, so it has to count as a change. */
            if (_stricmp(key->name, "media-background") == 0) {
                bool alias = (_stricmp(text, "display-background") == 0);
                if (alias != cfg->media_bg_alias) {
                    cfg->media_bg_alias = alias;
                    moved = true;
                }
            }
            break;
        }
        case CFG_ENUM: {
            int idx = enum_index(key, text);
            if (idx < 0) {
                warnings_append(warnings, key->name, "%s '%s' is not one of the accepted values",
                                key->name, text);
                return false;
            }
            moved = (*(int*)p != idx);
            *(int*)p = idx;
            break;
        }
        case CFG_BINDING: {
            Binding list[MAX_BINDINGS_PER_COMMAND];
            int count = 0;
            if (!binding_parse(text, list, &count)) {
                warnings_append(warnings, key->name, "%s '%s' is not a list of triggers",
                                key->name, text);
                return false;
            }

            Binding* dst = cfg->bindings[key->slot];
            moved = cfg->binding_count[key->slot] != count ||
                   memcmp(dst, list, sizeof(Binding) * (size_t)count) != 0;
            memcpy(dst, list, sizeof(Binding) * (size_t)count);
            cfg->binding_count[key->slot] = count;
            break;
        }
        case CFG_STRING:
        case CFG_FONT:
        case CFG_LONG_STRING: {
            /* An empty name/face is not a value: it would reach CreateFontW
               as an empty string and silently fall back to some other font. */
            char* value = heap_strdup(text ? text : "");
            if (!value) return false;
            trim(value);
            if (value[0] == '\0') {
                warnings_append(warnings, key->name, "%s is empty", key->name);
                free(value);
                return false;
            }

            /* A layout value is a menu layout only for the menu key; the other
               multiline keys hold plain text. */
            if (key->offset == OFF(menu_items)) {
                int items = 0;
                char* why = NULL;
                MenuEntry* parsed = menu_layout_parse(value, &items, &why);
                if (!parsed) {
                    warnings_append(warnings, key->name, "%s %s", key->name,
                                    why ? why : "is not a menu layout");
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
            moved = true;
            break;
        }
    }

    /* A placement key holding something other than its placeholder default is
       a real remembered placement. */
    if (moved && config_is_placement_key(key) && strcmp(text, key->def) != 0)
        cfg->window_placement_known = true;

    if (derive && config_normalize(cfg)) moved = true;

    if (changed) *changed = moved;
    return true;
}

/* The title-bar text `window-title` produces for `path`. */
char* config_window_title(const Config* cfg, const char* path)
{
    app_assert(cfg != NULL);

    if (cfg->title_mode == TITLE_FIXED) return heap_strdup(APP_TITLE_TEXT);
    if (!path || !path[0])             return heap_strdup(NO_MEDIA_MESSAGE);
    return heap_strdup(cfg->title_mode == TITLE_FULL_PATH ? path : path_basename(path));
}

/* A staged copy is written exactly like the live one; the live config's own
   bookkeeping (dirty flag) is config.c's business. */
bool config_stage_set(Config* stage, const char* key_name, const char* text,
                      ConfigWarnings* warnings)
{
    const ConfigKey* key = config_find_key(key_name);
    if (!key) {
        warnings_append(warnings, key_name ? key_name : "",
                        "unknown key '%s' (ignored)", key_name ? key_name : "");
        return false;
    }
    return config_value_set(stage, key, text ? text : "", warnings, NULL, true);
}

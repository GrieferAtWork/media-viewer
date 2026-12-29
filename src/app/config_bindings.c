#include "definc.h"

#include "config_bindings.h"
#include "config.h"
#include "util.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

/* --------------------------------------------------------------------------
 * Trigger names. A binding is a key ("ctrl+w", "media_next") or a mouse
 * gesture ("mouse_back", "double_click_on_display"); these tables map the .ini
 * spelling to the codes input.c matches against, and back to canonical text.
 * -------------------------------------------------------------------------- */

static const struct { const char* name; int vk; } g_vk_names[] = {
    {"left", VK_LEFT},   {"right", VK_RIGHT}, {"up", VK_UP},      {"down", VK_DOWN},
    {"home", VK_HOME},   {"end", VK_END},     {"pageup", VK_PRIOR},{"pagedown", VK_NEXT},
    {"esc", VK_ESCAPE},  {"escape", VK_ESCAPE},{"space", VK_SPACE},{"enter", VK_RETURN},
    {"tab", VK_TAB},     {"backspace", VK_BACK},
    {"insert", VK_INSERT},{"delete", VK_DELETE},{"printscreen", VK_SNAPSHOT},
    {"numlock", VK_NUMLOCK}, {"scrolllock", VK_SCROLL}, {"capslock", VK_CAPITAL},
    {"plus", VK_OEM_PLUS},{"minus", VK_OEM_MINUS},
    {"comma", VK_OEM_COMMA}, {"period", VK_OEM_PERIOD},
    {"semicolon", VK_OEM_1}, {"slash", VK_OEM_2}, {"grave", VK_OEM_3},
    {"backslash", VK_OEM_5}, {"quote", VK_OEM_7}, {"oem8", VK_OEM_8},
    {"f1", VK_F1},  {"f2", VK_F2},  {"f3", VK_F3},  {"f4", VK_F4},
    {"f5", VK_F5},  {"f6", VK_F6},  {"f7", VK_F7},  {"f8", VK_F8},
    {"f9", VK_F9},  {"f10", VK_F10}, {"f11", VK_F11}, {"f12", VK_F12},
    {"f13", VK_F13}, {"f14", VK_F14}, {"f15", VK_F15}, {"f16", VK_F16},
    {"f17", VK_F17}, {"f18", VK_F18}, {"f19", VK_F19}, {"f20", VK_F20},
    {"f21", VK_F21}, {"f22", VK_F22}, {"f23", VK_F23}, {"f24", VK_F24},
    {"numpad0", VK_NUMPAD0}, {"numpad1", VK_NUMPAD1}, {"numpad2", VK_NUMPAD2},
    {"numpad3", VK_NUMPAD3}, {"numpad4", VK_NUMPAD4}, {"numpad5", VK_NUMPAD5},
    {"numpad6", VK_NUMPAD6}, {"numpad7", VK_NUMPAD7}, {"numpad8", VK_NUMPAD8},
    {"numpad9", VK_NUMPAD9},
    {"numpadmultiply", VK_MULTIPLY}, {"numpadadd", VK_ADD},
    {"numpadseparator", VK_SEPARATOR}, {"numpadsubtract", VK_SUBTRACT},
    {"numpaddecimal", VK_DECIMAL}, {"numpaddivide", VK_DIVIDE},
    /* Multimedia keys, as the system reports them. */
    {"media_play_pause", VK_MEDIA_PLAY_PAUSE},
    {"media_next", VK_MEDIA_NEXT_TRACK},   {"media_prev", VK_MEDIA_PREV_TRACK},
    {"media_stop", VK_MEDIA_STOP},
    {"volume_mute", VK_VOLUME_MUTE}, {"volume_down", VK_VOLUME_DOWN},
    {"volume_up", VK_VOLUME_UP},
    {"browser_back", VK_BROWSER_BACK}, {"browser_forward", VK_BROWSER_FORWARD},
    {"browser_refresh", VK_BROWSER_REFRESH}, {"browser_stop", VK_BROWSER_STOP},
    {"browser_search", VK_BROWSER_SEARCH}, {"browser_favorites", VK_BROWSER_FAVORITES},
    {"browser_home", VK_BROWSER_HOME}, {"apps", VK_APPS},
    /* Aliases for the same keys. */
    {"play_pause", VK_MEDIA_PLAY_PAUSE}, {"media_previous", VK_MEDIA_PREV_TRACK},
    {"mute", VK_VOLUME_MUTE},
    {"none", 0},
};

/* Keys typed as the character they carry. */
static const struct { char ch; int vk; } g_char_keys[] = {
    {'.', VK_OEM_PERIOD}, {',', VK_OEM_COMMA}, {'+', VK_OEM_PLUS}, {'-', VK_OEM_MINUS},
    {'=', VK_OEM_PLUS},   {';', VK_OEM_1},     {'/', VK_OEM_2},   {'\\', VK_OEM_5},
    {'\'', VK_OEM_7},     {'`', VK_OEM_3},     {' ', VK_SPACE},
};

static bool vk_from_name(const char* s, int* out)
{
    if (!s || !*s) return false;

    for (size_t i = 0; i != countof(g_vk_names); ++i)
        if (_stricmp(g_vk_names[i].name, s) == 0) { *out = g_vk_names[i].vk; return true; }

    if (strlen(s) == 1) {
        char c = s[0];
        if (c >= 'a' && c <= 'z') { *out = (int)(c - 'a') + 'A'; return true; }
        if (c >= 'A' && c <= 'Z') { *out = (int)c; return true; }
        if (c >= '0' && c <= '9') { *out = (int)c; return true; }   /* VK codes for digits are ASCII */
        for (size_t i = 0; i != countof(g_char_keys); ++i)
            if (g_char_keys[i].ch == c) { *out = g_char_keys[i].vk; return true; }
    }
    return false;
}

/* A letter or digit key has no table entry: its name is built in `letter`, a
 * buffer the caller owns. */
static const char* vk_to_name(int vk, char* letter)
{
    app_assert(letter != NULL);

    for (size_t i = 0; i != countof(g_vk_names); ++i)
        if (g_vk_names[i].vk == vk) return g_vk_names[i].name;

    if (vk >= 'A' && vk <= 'Z') {
        letter[0] = (char)(vk - 'A' + 'a');
        letter[1] = '\0';
        return letter;
    }
    if (vk >= '0' && vk <= '9') {
        letter[0] = (char)vk;
        letter[1] = '\0';
        return letter;
    }
    return "none";
}

/* Pointer gestures a binding can name. The area suffix is separate: "_anywhere"
 * (the default), "_on_display", "_on_split_divider", a quarter of the display, or
 * the middle half of it. */
static const struct { const char* name; int gesture; } g_gesture_names[] = {
    {"left_click",    GEST_LEFT_CLICK},
    {"right_click",   GEST_RIGHT_CLICK},
    {"middle_click",  GEST_MIDDLE_CLICK},
    {"double_click",  GEST_DOUBLE_CLICK},
    {"mouse_back",    GEST_BACK_BUTTON},
    {"mouse_forward", GEST_FORWARD_BUTTON},
    {"tap",           GEST_TAP},
    {"double_tap",    GEST_DOUBLE_TAP},
};

/* Longest suffix first: the tail of the trigger decides the area. */
static const struct { const char* suffix; int area; } g_area_suffixes[] = {
    {"_on_display_right_quarter", AREA_DISPLAY_RIGHT_QUARTER},
    {"_on_display_left_quarter",  AREA_DISPLAY_LEFT_QUARTER},
    {"_on_display_center_half",   AREA_DISPLAY_CENTER_HALF},
    {"_on_split_divider",         AREA_SEPARATOR},
    {"_on_display",               AREA_DISPLAY},
    {"_anywhere",                 AREA_ANY},
};

static const char* area_suffix(int area)
{
    switch (area) {
        case AREA_DISPLAY_LEFT_QUARTER:   return "_on_display_left_quarter";
        case AREA_DISPLAY_RIGHT_QUARTER:  return "_on_display_right_quarter";
        case AREA_DISPLAY_CENTER_HALF:    return "_on_display_center_half";
        case AREA_SEPARATOR:              return "_on_split_divider";
        case AREA_DISPLAY:                return "_on_display";
        default:                         return "";   /* AREA_ANY: no suffix */
    }
}

static const char* gesture_name(int gesture)
{
    for (size_t i = 0; i != countof(g_gesture_names); ++i)
        if (g_gesture_names[i].gesture == gesture) return g_gesture_names[i].name;
    return "none";
}

static void trim_token(char* s)
{
    size_t i = 0;
    while (s[i] == ' ' || s[i] == '\t') ++i;
    if (i) memmove(s, s + i, strlen(s + i) + 1);

    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == ' ' || s[n - 1] == '\t')) s[--n] = '\0';
}

static bool parse_gesture(const char* text, Binding* out)
{
    size_t n = strlen(text);
    int area = AREA_ANY;

    /* "mouse_back" and "mouse_back_anywhere" are the same trigger; a suffix limits
     * the gesture to the display area, one of its quarters, or the split separator. */
    for (size_t i = 0; i != countof(g_area_suffixes); ++i) {
        size_t len = strlen(g_area_suffixes[i].suffix);
        if (n > len && _stricmp(text + n - len, g_area_suffixes[i].suffix) == 0) {
            area = g_area_suffixes[i].area;
            n -= len;
            break;
        }
    }

    char base[32];
    if (n == 0 || n >= sizeof(base)) return false;
    memcpy(base, text, n);
    base[n] = '\0';

    for (size_t i = 0; i != countof(g_gesture_names); ++i) {
        if (_stricmp(g_gesture_names[i].name, base) == 0) {
            out->kind  = TRIG_MOUSE;
            out->code  = g_gesture_names[i].gesture;
            out->mods  = 0;
            out->area  = area;
            return true;
        }
    }
    return false;
}

/* A key trigger: modifiers separated by '+', exactly one key among them. */
static bool parse_key_trigger(const char* text, Binding* out)
{
    int mods = 0, vk = 0;
    const char* p = text;

    while (p) {
        const char* plus = strchr(p, '+');
        size_t n = plus ? (size_t)(plus - p) : strlen(p);

        char tok[32];
        if (n == 0 || n >= sizeof(tok)) return false;
        memcpy(tok, p, n);
        tok[n] = '\0';
        trim_token(tok);
        if (tok[0] == '\0') return false;

        if (!_stricmp(tok, "ctrl") || !_stricmp(tok, "control"))   mods |= KEY_MOD_CTRL;
        else if (!_stricmp(tok, "shift"))                          mods |= KEY_MOD_SHIFT;
        else if (!_stricmp(tok, "alt") || !_stricmp(tok, "menu"))  mods |= KEY_MOD_ALT;
        else {
            if (vk) return false;                 /* two keys in one trigger */
            if (!vk_from_name(tok, &vk)) return false;
        }

        p = plus ? plus + 1 : NULL;
    }

    if (!vk) return false;
    out->kind = TRIG_KEY;
    out->code = vk;
    out->mods = mods;
    out->area = AREA_ANY;
    return true;
}

/* "space, left_click_on_display, ctrl+w". "none" (or an empty value) is no
 * binding at all; a trigger repeated in the list is counted once. */
bool binding_parse(const char* text, Binding* out, int* out_count)
{
    int n = 0;
    const char* p = text ? text : "";

    while (*p) {
        const char* comma = strchr(p, ',');
        size_t len = comma ? (size_t)(comma - p) : strlen(p);

        char tok[64];
        if (len >= sizeof(tok)) return false;
        memcpy(tok, p, len);
        tok[len] = '\0';
        trim_token(tok);

        if (tok[0] != '\0' && _stricmp(tok, "none") != 0) {
            Binding b;
            if (!parse_gesture(tok, &b) && !parse_key_trigger(tok, &b)) return false;

            bool duplicate = false;
            for (int i = 0; i < n; ++i)
                if (out[i].kind == b.kind && out[i].code == b.code &&
                    out[i].mods == b.mods && out[i].area == b.area) {
                    duplicate = true;
                    break;
                }

            if (!duplicate) {
                if (n >= MAX_BINDINGS_PER_COMMAND) return false;
                out[n++] = b;
            }
        }

        p = comma ? comma + 1 : p + len;   /* the terminator ends the walk */
    }

    *out_count = n;
    return true;
}

/* Canonical .ini text of one trigger. Heap allocated; the caller frees. */
char* binding_trigger_text(const Binding* b)
{
    if (b->kind == TRIG_MOUSE) {
        const char* suffix = area_suffix(b->area);
        if (!suffix[0]) return heap_strdup(gesture_name(b->code));
        return heap_format("%s%s", gesture_name(b->code), suffix);
    }

    Buf mods;
    buf_init(&mods);
    if (b->mods & KEY_MOD_CTRL)  buf_append_str(&mods, "ctrl+");
    if (b->mods & KEY_MOD_SHIFT) buf_append_str(&mods, "shift+");
    if (b->mods & KEY_MOD_ALT)   buf_append_str(&mods, "alt+");
    char letter[2];
    buf_append_str(&mods, vk_to_name(b->code, letter));
    return buf_take(&mods);
}

char* binding_list_text(const Binding* row, int count)
{
    if (count <= 0) return heap_strdup("none");

    Buf s;
    buf_init(&s);
    for (int i = 0; i < count; ++i) {
        if (i) buf_append_str(&s, ", ");
        char* one = binding_trigger_text(&row[i]);
        if (one) buf_append_str(&s, one);
        free(one);
    }
    return buf_take(&s);
}

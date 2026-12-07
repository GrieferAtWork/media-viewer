#include "definc.h"

#include "menu_layout.h"

#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#include "icon_ids.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The grammar of `menu-items`: items separated by `,`, each one
     -                 a separator line
     <name>            a command, by its menu name
     <id>."text"       a label-only entry carrying glyph `id`
     "text"            a label-only entry with no glyph
   Each may end with `?` (hidden when it would be greyed) and with
   `:{ <items> }` (a sub-menu, nested as deep as written). A command carrying a
   sub-menu is a header: it repeats itself as the first entry of that sub-menu,
   the only one a click can run. doc/config.md.
   -------------------------------------------------------------------------- */

/* The name every command carries in the layout: the enum identifier without
   its CMD_ prefix. An enum has no gaps, so the table is indexed by Command. */
static const char* g_cmd_names[CMD_COUNT] = {
    NULL,                  /* CMD_NONE            */
    "prev",                /* CMD_PREV            */
    "next",                /* CMD_NEXT            */
    "toggle_fullscreen",   /* CMD_TOGGLE_FULLSCREEN */
    "enter_fullscreen",    /* CMD_ENTER_FULLSCREEN  */
    "exit_fullscreen",     /* CMD_EXIT_FULLSCREEN   */
    "rename",              /* CMD_RENAME            */
    "show_in_explorer",    /* CMD_SHOW_IN_EXPLORER  */
    "zoom_cycle",          /* CMD_ZOOM_CYCLE        */
    "zoom_auto",           /* CMD_ZOOM_AUTO         */
    "zoom_fit",            /* CMD_ZOOM_FIT          */
    "zoom_fill",           /* CMD_ZOOM_FILL         */
    "zoom_hundred",        /* CMD_ZOOM_HUNDRED      */
    "zoom_in",             /* CMD_ZOOM_IN           */
    "zoom_out",            /* CMD_ZOOM_OUT          */
    "pan_left",            /* CMD_PAN_LEFT          */
    "pan_right",           /* CMD_PAN_RIGHT         */
    "pan_up",              /* CMD_PAN_UP            */
    "pan_down",            /* CMD_PAN_DOWN          */
    "auto_separator",      /* CMD_AUTO_SEPARATOR    */
    "play_pause",          /* CMD_PLAY_PAUSE        */
    "prev_frame",          /* CMD_PREV_FRAME        */
    "next_frame",          /* CMD_NEXT_FRAME        */
    "seek_back",           /* CMD_SEEK_BACK         */
    "seek_forward",        /* CMD_SEEK_FORWARD      */
    "time_label_mode",     /* CMD_TIME_LABEL_MODE   */
    "volume_up",           /* CMD_VOLUME_UP         */
    "volume_down",         /* CMD_VOLUME_DOWN       */
    "volume_mute",         /* CMD_VOLUME_MUTE       */
    "rename_confirm",      /* CMD_RENAME_CONFIRM    */
    "rename_cancel",       /* CMD_RENAME_CANCEL     */
    "settings",            /* CMD_SETTINGS          */
    "settings_close",      /* CMD_SETTINGS_CLOSE    */
    "open_externally",     /* CMD_OPEN_EXTERNALLY   */
    "reload",              /* CMD_RELOAD            */
    "copy_filename",       /* CMD_COPY_FILENAME     */
    "copy_reference",      /* CMD_COPY_REFERENCE    */
    "move_to_trash",       /* CMD_MOVE_TO_TRASH     */
    "close",               /* CMD_CLOSE_APP         */
    "about",               /* CMD_ABOUT             */
    "open_menu",           /* CMD_OPEN_MENU         */
};

/* Spellings that differ from the enum identifier. */
static const struct { const char* name; Command cmd; } g_cmd_aliases[] = {
    {"close_app",           CMD_CLOSE_APP},
};

const char* menu_command_name(Command cmd)
{
    if (cmd <= 0 || cmd >= CMD_COUNT) return NULL;
    return g_cmd_names[cmd];
}

Command menu_command_from_name(const char* name)
{
    if (!name || !*name) return CMD_NONE;

    /* Both spellings work: the bare name and the enum identifier. */
    const char* base = name;
    if (base[0] == 'c' || base[0] == 'C')
        if (_stricmp(base, "cmd_") == 0) base += 4;   /* "CMD_play_pause" */

    for (Command cmd = 1; cmd < CMD_COUNT; ++cmd)
        if (g_cmd_names[cmd] && _stricmp(g_cmd_names[cmd], base) == 0) return cmd;

    for (size_t i = 0; i != countof(g_cmd_aliases); ++i)
        if (_stricmp(g_cmd_aliases[i].name, base) == 0) return g_cmd_aliases[i].cmd;

    return CMD_NONE;
}

/* --------------------------------------------------------------- the parser */

typedef struct Ctx {
    const char* s;
    size_t      pos;
    size_t      len;
    char*       error;      /* [0..1] [owned] the first problem found */
} Ctx;

static void ctx_fail(Ctx* c, const char* fmt, ...)
{
    if (c->error) return;
    va_list ap;
    va_start(ap, fmt);
    c->error = heap_format_v(fmt, ap);
    va_end(ap);
}

static void skip_ws(Ctx* c)
{
    while (c->pos < c->len && isspace((unsigned char)c->s[c->pos])) ++c->pos;
}

/* The quoted label starting at the cursor. Fails on an unterminated quote. */
static bool read_label(Ctx* c, char** out)
{
    if (c->pos >= c->len || c->s[c->pos] != '"') {
        ctx_fail(c, "a label must be written in double quotes");
        return false;
    }
    size_t start = ++c->pos;
    while (c->pos < c->len && c->s[c->pos] != '"') ++c->pos;
    if (c->pos >= c->len) {
        ctx_fail(c, "the label starting at position %zu is not closed", start - 1);
        return false;
    }
    *out = heap_dup_n(c->s + start, c->pos - start);
    ++c->pos;                                   /* the closing quote */
    if (!*out || !**out) {
        free(*out);
        *out = NULL;
        ctx_fail(c, "the label at position %zu is empty", start - 1);
        return false;
    }
    return true;
}

static bool parse_items(Ctx* c, bool nested, MenuEntry** out, int* out_count);

static bool parse_item(Ctx* c, MenuEntry* out)
{
    memset(out, 0, sizeof(*out));

    char ch = c->s[c->pos];

    if (ch == '-') {
        out->spacer = true;
        ++c->pos;
    } else if (ch == '"') {
        if (!read_label(c, (char**)&out->label)) return false;
    } else {
        size_t start = c->pos;
        while (c->pos < c->len &&
               (isalnum((unsigned char)c->s[c->pos]) || c->s[c->pos] == '_'))
            ++c->pos;

        if (start == c->pos) {
            ctx_fail(c, "unexpected character '%c' at position %zu", ch, start);
            return false;
        }

        char* token = heap_dup_n(c->s + start, c->pos - start);
        if (!token) return false;

        bool digits = true;
        for (size_t i = 0; i < strlen(token); ++i)
            if (!isdigit((unsigned char)token[i])) { digits = false; break; }

        if (digits && c->pos < c->len && c->s[c->pos] == '.') {
            /* "<icon-id>."<label>" - a label-only entry with a glyph. */
            ++c->pos;
            int id = atoi(token);
            if (id <= 0 || id > ICON_ID_MAX) {
                ctx_fail(c, "icon id %d is not a glyph in icon_ids.h (1..%d)",
                         id, ICON_ID_MAX);
                free(token);
                return false;
            }
            out->icon_id = id;
            if (!read_label(c, (char**)&out->label)) { free(token); return false; }
        } else {
            Command cmd = menu_command_from_name(token);
            if (!cmd) {
                ctx_fail(c, "\"%s\" is not a command", token);
                free(token);
                return false;
            }
            out->cmd = cmd;
        }
        free(token);
    }

    skip_ws(c);
    if (c->pos < c->len && c->s[c->pos] == '?') {
        out->optional = true;
        ++c->pos;
        skip_ws(c);
    }

    if (c->pos < c->len && c->s[c->pos] == ':') {
        if (out->spacer) {
            ctx_fail(c, "a separator has no sub-menu");
            return false;
        }
        ++c->pos;
        skip_ws(c);
        if (c->pos >= c->len || c->s[c->pos] != '{') {
            ctx_fail(c, "':' must be followed by '{'");
            return false;
        }
        ++c->pos;

        MenuEntry* kids = NULL;
        int kn = 0;
        if (!parse_items(c, true, &kids, &kn)) return false;   /* error recorded */

        /* A command with a sub-menu becomes a header: the system gives a
           MF_POPUP item the sub-menu handle as its id, so the item itself runs
           nothing. The command is put first in its own sub-menu, where it is
           clickable. */
        if (out->cmd != CMD_NONE && kn > 0) {
            MenuEntry* wider = (MenuEntry*)realloc(kids, (size_t)(kn + 1) * sizeof(MenuEntry));
            if (!wider) {
                ctx_fail(c, "out of memory while nesting the sub-menu");
                menu_layout_free(kids, kn);
                return false;
            }
            memmove(wider + 1, wider, (size_t)kn * sizeof(MenuEntry));
            memset(&wider[0], 0, sizeof(MenuEntry));
            wider[0].cmd = out->cmd;
            kids = wider;
            ++kn;
        }

        out->children = kids;
        out->child_count = kn;
    }

    return true;
}

static bool parse_items(Ctx* c, bool nested, MenuEntry** out, int* out_count)
{
    MenuEntry* items = NULL;
    int count = 0, cap = 0;

    for (;;) {
        skip_ws(c);
        if (c->pos >= c->len) {
            if (nested) ctx_fail(c, "a sub-menu is missing its '}'");
            break;
        }
        if (c->s[c->pos] == '}') {
            if (!nested) { ctx_fail(c, "'}' outside a sub-menu"); break; }
            ++c->pos;
            break;
        }

        MenuEntry entry;
        if (!parse_item(c, &entry)) break;

        if (count == cap) {
            int ncap = cap ? cap * 2 : 16;
            MenuEntry* grown = (MenuEntry*)realloc(items, (size_t)ncap * sizeof(MenuEntry));
            if (!grown) { ctx_fail(c, "out of memory while reading the menu layout");
                          free(items); return false; }
            items = grown;
            cap = ncap;
        }
        items[count++] = entry;

        skip_ws(c);
        if (c->pos >= c->len) {
            if (nested) ctx_fail(c, "a sub-menu is missing its '}'");
            break;
        }
        if (c->s[c->pos] == ',') { ++c->pos; continue; }
        if (c->s[c->pos] == '}') continue;
        ctx_fail(c, "expected ',' or '}' after a menu item (position %zu, got '%c')",
                 c->pos, c->pos < c->len ? c->s[c->pos] : '?');
        break;
    }

    if (c->error) {
        menu_layout_free(items, count);
        *out = NULL;
        *out_count = 0;
        return false;
    }

    *out = items;
    *out_count = count;
    return true;
}

void menu_layout_free(MenuEntry* entries, int count)
{
    for (int i = 0; i < count; ++i) {
        free((void*)entries[i].label);
        if (entries[i].children) menu_layout_free(entries[i].children, entries[i].child_count);
    }
    free(entries);
}

MenuEntry* menu_layout_parse(const char* text, int* out_count, char** out_error)
{
    app_assert(out_count != NULL);

    if (out_error) *out_error = NULL;

    Ctx c;
    c.s   = text ? text : "";
    c.pos = 0;
    c.len = strlen(c.s);
    c.error = NULL;

    skip_ws(&c);
    if (c.pos >= c.len) {
        if (out_error) *out_error = heap_strdup("the layout has no items");
        return NULL;
    }

    MenuEntry* items = NULL;
    int count = 0;
    if (!parse_items(&c, false, &items, &count)) {
        if (out_error) *out_error = c.error;
        else           free(c.error);
        return NULL;
    }

    *out_count = count;
    if (c.error) free(c.error);    /* unreachable: parse_items sets it only on failure */
    return items;
}

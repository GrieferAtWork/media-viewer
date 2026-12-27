#ifndef APP_MENU_LAYOUT_H
#define APP_MENU_LAYOUT_H

#include "definc.h"
#include "windows.h"
#include "input.h"     /* Command */

/* --------------------------------------------------------------------------
 * menu_layout.c - the text of the `menu-items` config key turned into a tree.
 * Items are `,`-separated; an item is a command name, a quoted label, or an
 * icon id followed by a quoted label. A trailing `?` hides the item when it
 * would be greyed, `-` is a separator line, and `:{...}` attaches a sub-menu.
 * doc/config.md.
 * -------------------------------------------------------------------------- */

typedef struct MenuEntry {
    Command      cmd;         /* CMD_NONE for a separator or a label-only entry */
    char*        label;       /* [0..1] [owned] custom label; NULL uses the command's own */
    int          icon_id;     /* glyph id from icon_ids.h; 0 = none; ICON_ID_MAX = max */
    bool         mark;        /* the glyph carries the top-right mark: the layer
                               * selection this entry stands for differs from the
                               * visibility the file itself gives */
    bool         optional;    /* hidden when the entry would be greyed */
    bool         spacer;      /* a separator line */
    int          layer_index; /* -1: an ordinary entry; >= 0: a layer of the media,
                               * the entry that toggles its visibility */
    struct MenuEntry* children; /* [0..child_count] [owned] the sub-menu */
    int          child_count; /* count in children */

    /* Written by ui_menu.c while the popup is built. */
    UINT_PTR     item_id;     /* [valid_if(item_id != 0)] the id this entry carries */
    HMENU        submenu;     /* [0..1] the popup this entry opens, NULL if none */
    HMENU        parent;      /* [1..1] the menu this entry was appended to */
    int          position;    /* the entry's index inside `parent` */
} MenuEntry;

/* Parse a layout. Returns an array of `*out_count` entries, or NULL when the
 * text is malformed - in that case everything is freed and, when `out_error`
 * is given, it receives a heap message naming the problem. NULL text or an
 * empty one yields count 0. */
MenuEntry* menu_layout_parse(const char* text, int* out_count, char** out_error);

void menu_layout_free(MenuEntry* entries, int count);

/* The name a command carries in `menu-items` ("play_pause"), NULL for an
 * unknown command. */
const char* menu_command_name(Command cmd);
Command     menu_command_from_name(const char* name);

#endif

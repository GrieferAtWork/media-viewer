#ifndef APP_CONFIG_BINDINGS_H
#define APP_CONFIG_BINDINGS_H

#include "input.h"

/* A binding value is a comma-separated list of triggers: keys ("ctrl+w",
 * "media_next") and mouse gestures ("mouse_back", "double_click_on_display"). */

/* Parse one binding value into `out` (at most MAX_BINDINGS_PER_COMMAND
 * entries) and report how many it holds. "none" or an empty value gives 0.
 * Returns false when a trigger cannot be parsed or the list is too long. */
bool binding_parse(const char* text, Binding* out, int* out_count);

/* Canonical .ini text of a command's trigger list. Heap allocated. */
char* binding_list_text(const Binding* row, int count);

/* Canonical .ini text of one trigger ("ctrl+w", "left_click_on_display").
 * Heap allocated; the caller frees it. */
char* binding_trigger_text(const Binding* b);

#endif

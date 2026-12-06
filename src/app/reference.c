#include "definc.h"
//

#include "reference.h"

#include <stdio.h>
#include <stdlib.h>

#include "anim.h"
#include "mediatype.h"
#include "split.h"
#include "textview.h"
#include "util.h"

/* --------------------------------------------------------------------------
   The path is quoted, so the clipboard text stays one unambiguous token; the
   position follows after a colon.
   -------------------------------------------------------------------------- */

static char* quoted_path(Media* item)
{
    const char* path = item ? media_current_path(item) : NULL;
    if (!path || !path[0]) return NULL;

    char* abs = heap_absolute_path(path);
    if (!abs) return NULL;

    char* quoted = heap_format("\"%s\"", abs);
    free(abs);
    return quoted;
}

/* The offset of the frame the animation is showing from the first frame of the
   pass, in ms. */
static char* with_frame_time(char* base, Anim* anim)
{
    if (!anim) return base;

    int sec = anim_frame_offset_ms(anim) / 1000;

    char* out = sec < 60 ? heap_format("%s:%ds", base, sec)
                         : heap_format("%s:%dm%ds", base, sec / 60, sec % 60);
    free(base);
    return out;
}

static char* with_text_position(char* base, TextView* pane)
{
    int l1, c1, l2, c2;
    if (textview_selection_range(pane, &l1, &c1, &l2, &c2)) {
        char* out = heap_format("%s:%d:%d-%d:%d", base, l1, c1, l2, c2);
        free(base);
        return out;
    }

    int line = textview_caret_line(pane);
    if (line > 0) {
        char* out = heap_format("%s:%d", base, line);
        free(base);
        return out;
    }

    return base;
}

char* item_reference(Media* item)
{
    char* base = quoted_path(item);
    if (!base) return NULL;

    if (media_kind(item) == KIND_TEXT) return with_text_position(base, media_textview(item));
    return with_frame_time(base, media_anim(item));
}

char* screen_reference(Render* render)
{
    app_assert(render != NULL);
    MediaSplit* unit = render_split(render);

    if (!split_active(unit)) return item_reference(split_shown_a(unit));

    char* media = item_reference(split_shown_a(unit));
    char* text  = item_reference(split_shown_b(unit));

    if (!media) { free(text); return NULL; }
    if (!text)  return media;

    char* both = heap_format("%s, %s", media, text);
    free(media);
    free(text);
    return both;
}

#ifndef APP_MEDIA_H
#define APP_MEDIA_H

#include "definc.h"
//

#include <windows.h>
#include "image.h"
#include "mediatype.h"

/* --------------------------------------------------------------------------
   media.c - the media item currently on screen.

   media_load() runs the decode path end to end: probe the file, take the
   handler the registry routes it to, open it (header only), let it load, take
   its first frame and close it. Any failure - unreadable file, unknown format,
   a handler without a decoder - leaves the library's own technical description
   in the error text, which the composite draws in place of the media together
   with an "Open Externally" button.

   The composite draws into render.c's stage buffer and reports where the image
   landed, so pixel assertions and later zoom/pan phases use the same geometry.
   -------------------------------------------------------------------------- */

/* Decode `path`. Returns 1 when pixels are available, 0 when the item carries
   an error instead. The previous item is replaced. */
int media_load(const char* path);

/* Drop the current item (pixels, error text, button visibility). */
void media_clear(void);

const char*   media_current_path(void);
const Image*  media_image(void);
int           media_has_pixels(void);
const char*   media_error_text(void);
MediaFormat   media_format(void);
MediaKind     media_kind(void);

/* What the handler reported about the file: whether it can produce successive
   frames, how many frames it has (1 for a still, 0 when the count is unknown),
   and how many times the sequence plays (0 = forever). */
int           media_is_animated(void);
int           media_frame_count(void);
int           media_loops(void);

/* Size of the decoded image, 0/0 when there is none. */
void media_image_size(int* w, int* h);

/* Rectangle of the image inside the client area, clipped to the media area. */
void media_display_rect(int* x0, int* y0, int* x1, int* y1);

/* Compose the current item into `stage` (client_w wide, media area 0..media_bottom,
   BGRA). Returns 1 when the item painted something - pixels or the error view -
   and 0 when the render fallback (the status text) should be used. */
int media_composite(HDC dc, unsigned char* stage, int client_w, int media_bottom);

/* The "Open Externally" control: a real GDI button, shown only when the
   current item failed to decode. */
HWND media_open_button(void);

void media_shutdown(void);

#endif

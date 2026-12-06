#ifndef APP_MEDIA_H
#define APP_MEDIA_H

#include "definc.h"
//

#include <windows.h>
#include "image.h"
#include "mediatype.h"
#include "loaderthread.h"

/* --------------------------------------------------------------------------
   media.c - the media item currently on screen.

   Decoding happens on the loader thread (loaderthread.c). The UI thread asks
   for a file with media_load_request, keeps painting the item it already has,
   and applies a stage with media_poll on its next composite pass. A stage is an
   embedded preview, the finished media, or the reason the decode failed.

   media_load() decodes on the calling thread through the same path - probe the
   file, take the handler the registry routes it to, open it (header only), let
   it load, take its first frame and close it. Any failure - unreadable file,
   unknown format, a handler without a decoder - leaves the library's own
   technical description in the error text, which the composite draws in place of
   the media together with an "Open Externally" button.

   The composite draws into render.c's stage buffer and reports where the image
   landed, so pixel assertions and later zoom/pan phases use the same geometry.
   -------------------------------------------------------------------------- */

/* Queue a decode on the loader thread and return its request handle, or NULL for
   an empty path. This module holds the handle's reference and releases it when
   a newer request is posted or the media item is shut down. Returns immediately:
   the UI thread never waits here. */
Request* media_load_request(const char* path);

/* Apply a stage the loader thread published. Returns 1 when one was waiting.
   Called from the UI thread's composite pass. */
int media_poll(void);

/* Wait for the newest request this module queued to reach a final state. The
   wait blocks on the loader's state event; timeout_ms is a safety net. */
int media_wait_loaded(int timeout_ms);

/* 1 while a decode of a queued request is pending or in flight. */
int media_loading(void);

/* 1 when the pixels on screen came from an embedded preview rather than the
   media file itself. */
int media_displayed_is_preview(void);

/* The request this module last queued, or NULL. Not owned by the caller: take a
   reference with loader_request_retain before keeping the handle. */
Request* media_current_request(void);

/* Queue a decode for one file, and step along the view-order. Navigation
   supersedes a decode in flight; the item on screen stays until the new one
   is ready. Returns the request handle, or NULL when there is nothing to show. */
Request* media_show(const char* path);
Request* media_go_prev(void);
Request* media_go_next(void);

/* Decode `path` on the calling thread. Returns 1 when pixels are available, 0
   when the item carries an error instead. The previous item is replaced. */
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

/* The exact linear downsample that the composite deliberately left undone.
   media_refine_range() reports the visible rect still outstanding (1 when there
   is any); media_refine_row() computes one of its rows into `bits` and returns
   how many cells it sampled. The cells of the visible rect are cached, so a pan
   only samples the cells that were off-screen. */
int  media_refine_range(int* x0, int* y0, int* x1, int* y1);
int  media_refine_row(int y, unsigned char* bits, int bits_w);
int  media_cell_cache_cells(void);   /* cells the refinement cache holds       */

/* The "Open Externally" control: a real GDI button, shown only when the
   current item failed to decode. */
HWND media_open_button(void);

void media_shutdown(void);

#endif

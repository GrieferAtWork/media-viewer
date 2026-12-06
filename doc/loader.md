# Loader registry (`src/app/loader.c`)

One struct per handler. Routing, capabilities and "which formats exist at all"
all come from the table; no dispatch code is scattered through the app. There is
one handler per library entry point, so a capability never has to be shared by
formats that do not actually have it (stb is split per decoder).

## Handlers

| Handler | Kind | Formats | animation | thumbnail | rasterize at zoom | keep full res | preloadable |
|---|---|---|---|---|---|---|---|
| `stb bmp` | image | bmp | no | no | no | yes | yes |
| `stb jpg` | image | jpg/jpeg | no | yes (EXIF) | no | yes | yes |
| `stb tga` | image | tga | no | no | no | yes | yes |
| `stb psd` | image | psd | no | yes (embedded) | no | yes | yes |
| `stb ppm` | image | ppm | no | no | no | yes | yes |
| `stb pgm` | image | pgm | no | no | no | yes | yes |
| `libpng` | image | png (incl. apng) | yes | no | no | yes | yes |
| `stb gif` | image | gif | yes | no | no | yes | yes |
| `nanosvg` | image | svg | no | no | **yes** | **no** | no |
| `ffmpeg` | video | mp4/mov, mkv, avi, flv | yes | yes (poster) | no | no | no |
| `gdi textbox` | text | txt | no | no | no | no | no |

Capability meanings (the flags the UI reads later):

- `supports_animation` — the control bar shows play/pause/seek.
- `supports_thumbnail` — an embedded preview can be shown while loading.
- `rasterize_at_zoom` — SVG: re-render the vector at the requested zoom instead
  of caching a bitmap.
- `keep_full_resolution` — original pixels stay in memory for fast pan/zoom.
- `preloadable` — prev/next preloading is allowed (images only).

There is no `seekable` flag, because there is nothing to flag: every animation
and every video is streamable. FFmpeg seeks in all video formats, and an
animation can always be re-parsed from the start of the file. What "streaming"
means for an animation is the **Stream animations** config option: when it is
off, all frames are kept in memory; when it is on, only `first`+`current`+`next`
are kept and looping re-parses frames from the file. Seeking uses that same
cache when it is there, and re-computes when it is not.

The six stb handlers and `libpng` are wired (`dec_stb_*`, `dec_png_*` - see
`doc/decoders.md`). `gif`, `nanosvg`, `ffmpeg` and the text handler still have
`NULL` entry points; `loader_decoder_ready()` reports whether a handler is wired,
and the media engine turns a missing decoder into an error message instead of
pixels. `load_frame` takes no frame index - addressing frames is an animation
decision, and no animation API is defined before Phase 8. Until then a handler
produces exactly one frame.

## API

```c
int          loader_count(void);
const Loader* loader_at(i);              /* index into the table */
const Loader* loader_find_format(fmt);   /* NULL for FMT_UNKNOWN */
const Loader* loader_find_kind(kind);    /* first handler of that kind */
const Loader* loader_for_probe(&probe);  /* routes a MediaProbe */
int          loader_decoder_ready(l);
int          loader_formats_covered(void);   /* formats claimed by a handler */
int          loader_registry_consistent(void);
```

`loader_registry_consistent()` is the guard against table mistakes: every
supported format is claimed by exactly one handler, every handler's kind matches
the formats it claims, no handler claims a format the detector cannot produce,
and no handler is empty. It returns 0 on a gap or a double claim.

Adding a format = one row in the extension table (`mediatype.c`) plus one entry
in a handler's `formats[]` (or a new handler struct).

## Tests

T3.6 registry routing (every format maps to exactly one handler, none for
unknown; handlers are split per decoder) · T3.7 capabilities match the UI rules ·
T4.14 the handlers whose formats decode are exactly the wired ones. The "all 14
supported formats are claimed" count is not asserted separately - it is printed in
T3.6's failure message when `loader_registry_consistent()` reports a gap or a
double claim.

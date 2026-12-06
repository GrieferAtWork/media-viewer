# Loader registry (`src/app/loader.c`)

One struct per handler. Routing, capabilities and "which formats exist at all"
all come from the table; no dispatch code is scattered through the app.

## Handlers

| Handler | Kind | Formats | animated | thumbnail | seekable | rasterize at zoom | keep full res | preloadable |
|---|---|---|---|---|---|---|---|---|
| `stb` | image | bmp, jpg, tga, psd, ppm, pgm | no | yes | no | no | yes | yes |
| `libpng` | image | png (incl. apng) | yes | no | yes | no | yes | yes |
| `stb gif` | image | gif | yes | no | yes | no | yes | yes |
| `nanosvg` | image | svg | no | no | no | **yes** | **no** | no |
| `ffmpeg` | video | mp4/mov, mkv, avi, flv | yes | yes | yes | no | no | no |
| `gdi textbox` | text | txt | no | no | yes | no | no | no |

Capability meanings (the flags the UI reads later):

- `supports_animation` — the control bar shows play/pause/seek.
- `supports_thumbnail` — an embedded preview can be shown while loading.
- `seekable` — streaming is possible (required for streamed animations and
  video); otherwise streaming is disabled for that file.
- `rasterize_at_zoom` — SVG: re-render the vector at the requested zoom instead
  of caching a bitmap.
- `keep_full_resolution` — original pixels stay in memory for fast pan/zoom.
- `preloadable` — prev/next preloading is allowed (images only).

`open` / `load_frame` / `close` are `NULL` for every handler: the registry
exists, the decoders come in later phases. `loader_decoder_ready()` reports
whether a handler is wired up.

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

T3.7 registry routing (every format maps to exactly one handler, none for
unknown) · T3.8 capabilities match the UI rules · `loader_formats_covered() ==
FMT_COUNT - 1` is asserted there too.

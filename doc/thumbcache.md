# Shell thumbnail cache (`src/app/thumbcache.c`, `src/app/thumbcache.h`)

`IThumbnailCache` on `CLSID_LocalThumbnailCache`: the picture the shell already
stored for a file. The cache is only consulted — `WTS_INCACHEONLY`, no snap and
no scale flag — so nothing is extracted and nothing is written to it. The
requested size is 1024, the largest `GetThumbnail` accepts; with no snap flag
the bitmap handed back is the cached entry at its own size, which is the biggest
one the cache holds for that file.

| entry point | what it does |
|---|---|
| `thumbcache_lookup(app, path, &sta, &image)` | true when `image` holds pixels. `shell-thumbnail-cache` off, self-test mode, or any failing COM call: false and `image` stays empty |
| `thumbcache_thread_release(&sta)` | `CoUninitialize()` when this thread created a COM context |

## COM context

The cache is COM. A loader worker calls `CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)`
the first time it looks a file up and records the context in its own `_sta`
flag (`LoaderWorker`, `doc/loaderthread.md`). `worker_loop` ends it before the
thread exits — both when a parked worker retires itself and when the pool owner
joins it.

## Pixels

`ISharedBitmap::GetSharedBitmap` yields an `HBITMAP` that may live in shared
memory: it is copied into a heap BGRA buffer with `GetDIBits` and never deleted.
`ISharedBitmap::GetFormat` decides the alpha — a bitmap that is not `WTSAT_ARGB`
gets alpha 255 on every pixel. A bitmap smaller than 4x4 is not used.

## Tracing

Under `--perf-log` every `GetThumbnail` call is traced with its HRESULT.

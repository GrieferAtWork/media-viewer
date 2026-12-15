# Leak detection (debug builds)

`build.bat` (no flags) -> `out\media-viewer-d.exe`: every CRT allocation is tracked and
the ones still live at the end of the self-test are dumped to stderr. Each block
names the **file and line of the call site that asked for the memory**. Release builds
track nothing (the helpers expand to no-op macros).

## Plain `malloc` needs no macro

`_CRTDBG_MAP_ALLOC` is defined in `definc.h` before it includes `<crtdbg.h>`, and every
`src/app` file includes `definc.h` first (headers do it, so `#include "foo.h"` is
enough). In a debug build that makes `malloc`, `calloc`, `realloc` and `free` in *any*
translation unit resolve to `_malloc_dbg` / `_calloc_dbg` / `_realloc_dbg` / `_free_dbg`
with `__FILE__` and `__LINE__` of the call site.

So a module that allocates for itself writes plain `malloc`/`calloc`/`realloc` — see
`anim.c`, `mediatype.c`, `cli.c`, the fixtures — and the dump already blames the right
line. The `LEAK_DBG_*` macros are **not** needed for those; they are only for helpers
that allocate on behalf of the caller.

Scope: `src/app` only. `src/external` (libpng, libwebp, libraw, libjxl, stb, nanosvg, ...) is
compiled without this mapping. `_aligned_malloc` and friends are not mapped.

## Machinery

| File | Role |
|---|---|
| `src/app/definc.h` | CRT debug config + `LEAK_DBG_*` / `dbg_*` macros; must be the first include in every source file |
| `src/app/util.h` | `*_dbg` heap helpers taking an explicit `file`/`line` |
| `src/app/util.c` | `test_debug_runtime_setup()`, `test_debug_heap_check()`, `test_debug_dump_leaks()` |
| `src/app/main.c` | calls the heap check + leak dump at the end of `run_selftest()` |

## Attribution for shared helpers

A helper in `util.c` that allocates for its caller is blamed on `util.c` by the mapping
above. Every such allocator in `util.h` therefore has a `_dbg` form plus a macro that
passes the caller's origin:

```c
char* heap_strdup_dbg(const char* s LEAK_DBG__PARAMS);
#define heap_strdup(s) heap_strdup_dbg(s LEAK_DBG__HERE)   /* -> __FILE__, __LINE__ */
```

Inside the implementation the forwarded values reach
`dbg_malloc(..., LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE())`. `__FILE__`/`__LINE__` expand
where the macro is written (`build.bat` passes absolute source paths). `free()` needs no
attribution.

Variadic helpers (`heap_format`, `heap_format_v`, `error_set`) take the origin
first: `va_start` anchors on the parameter immediately before `...`.

## Macros (`definc.h`)

Comma placement differs, hence three shapes each:

| Macro | Debug expansion | Release | Use |
|---|---|---|---|
| `LEAK_DBG_PARAMS` | `const char* leak_file, int leak_line` | `void` | sole params |
| `LEAK_DBG__PARAMS` | `, const char* leak_file, int leak_line` | nothing | origin after real params |
| `LEAK_DBG_PARAMS_` | `const char* leak_file, int leak_line,` | nothing | origin before real params |
| `LEAK_DBG_ARGS` / `LEAK_DBG__ARGS` / `LEAK_DBG_ARGS_` | `leak_file, leak_line` (+ leading/trailing comma) | nothing | pass the values |
| `LEAK_DBG_HERE` / `LEAK_DBG__HERE` / `LEAK_DBG_HERE_` | `__FILE__, __LINE__` (+ comma) | nothing | at a call site |
| `LEAK_DBG_GETFILE()` / `LEAK_DBG_GETLINE()` | forwarded params | `__FILE__` / `__LINE__` | inside an implementation |
| `dbg_malloc` / `dbg_calloc` / `dbg_realloc` | `_malloc_dbg` / `_calloc_dbg` / `_realloc_dbg` | plain CRT calls | allocation with explicit origin |

## Attributed helpers

`Buf`: `buf_reserve`, `buf_append`, `buf_append_str`, `buf_take` (`buf_init`/`buf_free` allocate nothing).
Strings: `heap_strdup`, `heap_dup_n`, `heap_dup_w`, `wide_from_utf8`, `heap_format`, `heap_format_v`.
Paths: `heap_join_path`, `heap_parent_dir`, `heap_module_dir`, `heap_module_name`,
`heap_module_sidecar`. `path_basename`
allocates nothing - it returns a pointer into the string it was handed.
File I/O: `heap_read_file`, `heap_read_file_head` (`heap_write_file` allocates a temporary wide path via `wide_from_utf8`).
Errors: `error_set`, `win_error_text`.

Everything else (`media.c`, `input.c`, `render.c`, `scale.c`, the test
files, ...) allocates with `heap_alloc` / `heap_alloc_zero`, which injects the
caller's origin; plain `malloc`/`calloc`/`realloc` there is attributed to that file by
the mapping. Both are tracked — the helper is the shorter way to get the origin when the
allocation is forwarded to the caller.

## CRT setup

`test_debug_runtime_setup()` runs before any test: `_set_error_mode(_OUT_TO_STDERR)` plus
report mode/file for `_CRT_WARN`/`_CRT_ERROR`/`_CRT_ASSERT`, so diagnostics go to
stderr instead of a modal dialog (which would hang the headless harness). Debug builds
also set `_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF)`: tracking
requires the first flag; the second validates the heap on every allocation/free.

At the end of `run_selftest()`, inside the master `__try`, `test_debug_heap_check()`
(`_CrtCheckMemory()`) and `test_debug_dump_leaks()` are called; whichever reports a
problem sets the run's code (see `doc/exit-codes.md`). Both return `1` when clean.
`_CrtDumpMemoryLeaks()` is called explicitly (not via the at-exit flag) so its result
is reportable. It
reports every block still allocated, hence the `*_shutdown()` functions and the
`shutdown_all()` call before the dump.

## Reading the output

```
Detected memory leaks!
Dumping objects ->
E:\...\src\app\tests\test_phase0.c(640) : {1703} normal block at 0x000001994AE61CE0, 42 bytes long.
```

- path/line = allocation call site.
- `{1703}` = allocation ordinal; `_CrtSetBreakAlloc(1703)` in the debug build stops
  at that allocation.
- "normal block" = `malloc`; zeroed blocks read as `00 00 ...`.

The dump shows where a block was allocated, not where it should have been freed. To
isolate one, run tests individually (`test.bat --only T0.3`, `--phase N`):
only the leaking test fails the leak check; blocks present in every run come from shared
setup (settings, fixtures).

## Adding a heap helper

Only a helper that allocates *for its caller* needs the origin parameters; a function
that allocates and frees inside its own module uses plain `malloc`/`calloc`/`realloc`.

```c
char* heap_thing_dbg(const char* in LEAK_DBG__PARAMS);
#define heap_thing(in) heap_thing_dbg(in LEAK_DBG__HERE)

/* variadic: origin first */
void thing_set_dbg(LEAK_DBG_PARAMS_ char** slot, const char* fmt, ...);
#define thing_set(slot, ...) thing_set_dbg(LEAK_DBG_HERE_ slot, __VA_ARGS__)
```

Allocate with `dbg_malloc`/`dbg_calloc`/`dbg_realloc` and
`LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE()`. In release the extra parameters vanish.

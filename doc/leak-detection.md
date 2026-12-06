# Leak detection (debug builds)

`build.bat` (no flags) -> `out\media-viewer-d.exe`: every CRT allocation is tracked and
the ones still live at the end of the self-test are dumped to stderr. Each block
names the **file and line of the call site that asked for the memory**, not the
`util.c` helper that did the `malloc`. Release builds track nothing (the helpers
expand to no-op macros).

Exit codes: `4` heap corruption, `5` leaks; see `doc/harness.md` for the rest.

## Machinery

| File | Role |
|---|---|
| `src/app/definc.h` | CRT debug config + `LEAK_DBG_*` / `dbg_*` macros; must be the first include in every source file |
| `src/app/util.h` | `*_dbg` heap helpers taking an explicit `file`/`line` |
| `src/app/util.c` | `test_debug_runtime_setup()`, `test_debug_heap_check()`, `test_debug_dump_leaks()` |
| `src/app/main.c` | calls the heap check + leak dump at the end of `run_selftest()` |

## Attribution

1. `_CRTDBG_MAP_ALLOC` (defined in `definc.h` before `<crtdbg.h>`) turns plain
   `malloc`/`calloc`/`realloc` in a translation unit into `_malloc_dbg(n, _NORMAL_BLOCK, __FILE__, __LINE__)`.
   That blames the file containing the call — so anything allocated inside `util.c`
   would always read as `util.c`.
2. Every allocator in `util.h` has a `_dbg` form plus a macro that injects the origin:

   ```c
   char* heap_strdup_dbg(const char* s LEAK_DBG__PARAMS);
   #define heap_strdup(s) heap_strdup_dbg(s LEAK_DBG__HERE)   /* -> __FILE__, __LINE__ */
   ```

   Inside `util.c` the forwarded values reach `dbg_malloc(..., LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE())`,
   so the dump points at the caller. `__FILE__`/`__LINE__` expand where the macro is
   written (`build.bat` passes absolute source paths). `free()` needs no attribution.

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
Paths: `heap_join_path`, `heap_parent_dir`, `heap_module_dir`. `path_basename`
allocates nothing - it returns a pointer into the string it was handed.
File I/O: `heap_read_file`, `heap_read_file_head` (`heap_write_file` allocates a temporary wide path via `wide_from_utf8`).
Errors: `error_set`.

Everything else (`media.c`, `clock.c`, `input.c`, `render.c`, `scale.c`, the test
files, ...) allocates with `heap_alloc` / `heap_alloc_zero`, which injects the
caller's origin the same way; plain `malloc`/`calloc` in a module would also be
attributed to that file by mechanism 1.

## CRT setup

`test_debug_runtime_setup()` runs before any test: `_set_error_mode(_OUT_TO_STDERR)` plus
report mode/file for `_CRT_WARN`/`_CRT_ERROR`/`_CRT_ASSERT`, so diagnostics go to
stderr instead of a modal dialog (which would hang the headless harness). Debug builds
also set `_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF)`: tracking
requires the first flag; the second validates the heap on every allocation/free.

At the end of `run_selftest()`, inside the master `__try`:

```c
if (!test_debug_heap_check()) rc = 4;   /* _CrtCheckMemory() failed */
if (!test_debug_dump_leaks()) rc = 5;   /* live blocks remain */
```

`test_debug_dump_leaks()` returns `1` when clean. `_CrtDumpMemoryLeaks()` is called
explicitly (not via the at-exit flag) so the result is reportable as an exit code. It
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
only the leaking test exits with `5`; blocks present in every run come from shared
setup (settings, fixtures).

## Adding a heap helper

```c
char* heap_thing_dbg(const char* in LEAK_DBG__PARAMS);
#define heap_thing(in) heap_thing_dbg(in LEAK_DBG__HERE)

/* variadic: origin first */
void thing_set_dbg(LEAK_DBG_PARAMS_ char** slot, const char* fmt, ...);
#define thing_set(slot, ...) thing_set_dbg(LEAK_DBG_HERE_ slot, __VA_ARGS__)
```

Allocate with `dbg_malloc`/`dbg_calloc`/`dbg_realloc` and
`LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE()`. In release the extra parameters vanish.

# Leak detection (debug builds)

The debug binary (`build.bat --debug` -> `out\image-viewer-d.exe`) records every
CRT allocation and reports the ones that are still live when the self-test ends.
Each reported block names the **file and line of the call site that asked for
the memory**, not the `util.c` helper that performed the `malloc`.

Release builds track nothing: the same call sites compile to plain
`malloc`/`calloc`/`realloc`, and the leak helpers expand to no-op macros, so the
suite is byte-for-byte identical behaviour-wise and costs nothing extra.

---

## Where the machinery lives

| File | Role |
|---|---|
| `src/app/definc.h` | CRT debug configuration + the `LEAK_DBG_*` and `dbg_*` macros. Must be the **first** include in every source file. |
| `src/app/util.h` | `*_dbg` heap helpers that take an explicit `file`/`line`, plus the plain-named macros that supply it. |
| `src/app/util.c` | `debug_runtime_setup()`, `debug_heap_check()`, `debug_dump_leaks()`. |
| `src/app/main.c` | Calls the heap check and the leak dump at the end of `run_selftest()`. |

---

## The attribution mechanism

### 1. `_CRTDBG_MAP_ALLOC` (automatic, whole file)

`definc.h` defines `_CRTDBG_MAP_ALLOC` **before** including `<crtdbg.h>`, which
turns every plain `malloc`/`calloc`/`realloc` in that translation unit into
`_malloc_dbg(n, _NORMAL_BLOCK, __FILE__, __LINE__)`. This is why every source
file starts with `#include "definc.h"`: without it the mapping is not in effect.

That alone gives a location, but it is the location of the *allocation call* -
so a buffer allocated inside `util.c` would always be blamed on `util.c`.

### 2. Explicit forwarding through `util.h` (the call site)

Every allocator in `util.h` exists in a `_dbg` form that takes the origin
explicitly, and a macro that injects it:

```c
char* heap_strdup_dbg(const char* s LEAK_DBG__PARAMS);
#define heap_strdup(s) heap_strdup_dbg(s LEAK_DBG__HERE)   /* -> __FILE__, __LINE__ */
```

Inside `util.c` the forwarded values go to `dbg_malloc(..., LEAK_DBG_GETFILE(),
LEAK_DBG_GETLINE())`, so the dump blames the caller:

```c
char* p = heap_strdup(name);   /* reported as <caller file>(<caller line>) */
```

`__FILE__`/`__LINE__` are expanded at the point where the macro is written, so
the recorded line is the caller's line. (`build.bat` passes absolute source
paths, so `__FILE__` is an absolute path.) For a call that spans several lines
the reported line is the one the macro appears on.

`free()` needs no attribution: the origin was recorded when the block was
allocated.

---

## The macros (`definc.h`)

Comma placement matters, so there are three shapes of each:

| Macro | Debug expansion | Release expansion | Use |
|---|---|---|---|
| `LEAK_DBG_PARAMS` | `const char* leak_file, int leak_line` | `void` | Only params of the function |
| `LEAK_DBG__PARAMS` | `, const char* leak_file, int leak_line` | nothing | Extra params **after** the real ones |
| `LEAK_DBG_PARAMS_` | `const char* leak_file, int leak_line,` | nothing | Origin params **before** the real ones |
| `LEAK_DBG_ARGS` | `leak_file, leak_line` | nothing | Passing the values on |
| `LEAK_DBG__ARGS` | `, leak_file, leak_line` | nothing | Same, trailing |
| `LEAK_DBG_ARGS_` | `leak_file, leak_line,` | nothing | Same, leading |
| `LEAK_DBG_HERE` | `__FILE__, __LINE__` | nothing | At a call site |
| `LEAK_DBG__HERE` | `, __FILE__, __LINE__` | nothing | Same, trailing |
| `LEAK_DBG_HERE_` | `__FILE__, __LINE__,` | nothing | Same, leading |
| `LEAK_DBG_GETFILE()` / `LEAK_DBG_GETLINE()` | the forwarded params | `__FILE__` / `__LINE__` | Inside an implementation |
| `dbg_malloc(n,f,l)` | `_malloc_dbg(n, _NORMAL_BLOCK, f, l)` | `malloc(n)` | Allocation with explicit file/line values for leaks (usually `LEAK_DBG_GETFILE()` / `LEAK_DBG_GETLINE()`) |
| `dbg_calloc(n,s,f,l)` | `_calloc_dbg(...)` | `calloc(n,s)` | ditto |
| `dbg_realloc(p,s,f,l)` | `_realloc_dbg(...)` | `realloc(p,s)` | ditto |

Origin-first (`LEAK_DBG_PARAMS_`) is required for the variadic helpers
(`heap_format`, `heap_format_v`, `error_set`): `va_start` must anchor on the
parameter immediately before the `...`, so the file/line pair has to come first.

---

## Heap helpers that carry attribution

| Group | Functions |
|---|---|
| `Buf` | `buf_reserve`, `buf_append`, `buf_append_str`, `buf_take` (`buf_init`/`buf_free` allocate nothing) |
| Strings | `heap_strdup`, `heap_dup_n`, `heap_dup_w`, `wide_from_utf8`, `heap_format`, `heap_format_v` |
| Paths | `heap_join_path`, `heap_parent_dir`, `heap_module_dir` |
| File I/O | `heap_read_file`, `heap_read_file_head` (`heap_write_file` allocates a temporary wide path through `wide_from_utf8`, which is attributed) |
| Errors | `error_set` (`error_clear`/`error_get` free/read only) |

Everything else in the project (`clock.c`, `input.c`, `render.c`,
`tests/test_core.c`, ...) allocates directly and relies on mechanism 1.

---

## CRT setup

`debug_runtime_setup()` runs before any test:

- `_set_error_mode(_OUT_TO_STDERR)` plus
  `_CrtSetReportMode`/`_CrtSetReportFile` for `_CRT_WARN`, `_CRT_ERROR`,
  `_CRT_ASSERT` -> a CRT diagnostic prints to **stderr** instead of raising a
  modal dialog, which would hang the headless harness. The leak dump itself
  also arrives on stderr.
- In a debug build: `_CrtSetDbgFlag(_CRTDBG_ALLOC_MEM_DF | _CRTDBG_CHECK_ALWAYS_DF)`.
  `_CRTDBG_ALLOC_MEM_DF` is what makes allocation tracking (and therefore leak
  reporting) possible at all; `_CRTDBG_CHECK_ALWAYS_DF` validates the heap on
  every allocation/free so corruption is caught the next time a heap function
  is used.

At the end of `run_selftest()`, still inside the master `__try`:

```c
if (!debug_heap_check())    rc = 4;   /* _CrtCheckMemory() failed   */
if (!debug_dump_leaks())    rc = 5;   /* _CrtDumpMemoryLeaks() found live blocks */
```

`debug_dump_leaks()` returns `1` when clean and `0` when there are leaks.
`_CrtDumpMemoryLeaks()` is called explicitly rather than relying on the
at-exit `_CRTDBG_LEAK_CHECK_DF` flag, so the result is reportable as an exit
code instead of appearing only after `main()` has returned.

`_CrtDumpMemoryLeaks()` reports **every block still allocated at that moment**,
which is why each module that owns memory for the lifetime of the process has a
`*_shutdown()` and `shutdown_all()` is called before the dump.

---

## Reading the output

```
Detected memory leaks!
Dumping objects ->
E:\...\src\app\tests\test_phase0.c(640) : {1703} normal block at 0x000001994AE61CE0, 42 bytes long.
 Data: <                > CD CD CD CD CD CD CD CD CD CD CD CD CD CD CD CD
Object dump complete.
[heap] memory leaks detected at the end of the self-test
```

- The path/line is the allocation call site (see the attribution section).
- `{1703}` is the allocation ordinal. Passing it to `_CrtSetBreakAlloc(1703)`
  (in the debug build, before the run) stops at the moment that block is
  allocated.
- "normal block" is a `malloc` block; a `calloc`-style zeroed block shows the
  data as `00 00 ...`.

Wiring check: leak any allocation deliberately and the dump names the file and
line of the call site that leaked it, and the suite exits with `5`.

---

## Narrowing down an unclear leak

The dump says where a leaked block was *allocated*, which is not always where it
should have been freed. When the cause is hard to pin down - or when the dump is
long because many blocks are leaking - run the tests one at a time. Every run
does its own leak dump at the end, so only the test that actually leaks exits
with `5`:

```
out\image-viewer-d.exe -selftest --list        /* the registered test ids */
out\image-viewer-d.exe -selftest --only T0.3   /* one test                */
out\image-viewer-d.exe -selftest --phase 1     /* one phase's tests       */
```

or through the harness: `test.bat --debug --only T0.3`.

Blocks that disappear once the other tests are excluded are the ones that test
owns. Anything that shows up in *every* run comes from the shared setup (window,
settings, fixtures) rather than from the test being filtered.

---

## Adding a new heap helper

1. Declare the `_dbg` form and the convenience macro:

   ```c
   char* heap_thing_dbg(const char* in LEAK_DBG__PARAMS);
   #define heap_thing(in) heap_thing_dbg(in LEAK_DBG__HERE)
   ```

2. For variadic helpers put the origin first:

   ```c
   void thing_set_dbg(LEAK_DBG_PARAMS_ char** slot, const char* fmt, ...);
   #define thing_set(slot, ...) thing_set_dbg(LEAK_DBG_HERE_ slot, __VA_ARGS__)
   ```

3. Allocate with `dbg_malloc`/`dbg_calloc`/`dbg_realloc` and
   `LEAK_DBG_GETFILE(), LEAK_DBG_GETLINE()`.

In a release build the extra parameters vanish, so the plain names keep working
with no cost.

---

## Running it

```
build.bat --debug          build the debug-CRT binary
test.bat --debug           build + run the suite with leak checking
out\image-viewer-d.exe -selftest
```

Exit codes for the suite: `0` pass, `1` assertion failure, `2` bad usage/no
matching test, `3` unhandled exception, `4` heap corruption, `5` memory leaks
(debug builds only - `debug_dump_leaks()` is a macro that returns `1` in
release).

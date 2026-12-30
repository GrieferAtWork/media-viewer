# Media-viewer for Windows

A general-purpose image/video/text viewer application for Windows.

## Application Features

- Able to view/play any type of media: image, text, video
	- Automatic detection of format from extension and/or file headers
	- If file loading fails, a technical description of the error is shown in place of the media (includes error message from media loading library, where available)
	- Show those thumbnails while the full media file is loading
		- While a new media is loading (and there is no thumbnail), keep showing the previous media
		- If loading is taking a while, shows a "Loading..." overlay
		- Pan/zoom also works in thumbnails, and relative position/zoom is retained once full media has loaded
	- Media loading is asynchronously; navigation cancels and the next media is shown instead
- Show accompanying description (aka. "split-screen mode"):
	- Show media + description in split-screen mode (e.g.: left=media, right=text)
	- Example: `holiday.jpg` + `holiday.txt`. If adjacent in explorer, shown side-by-side by Media-viewer
- Current file can be monitored for changes and reloaded
- Controls
	- Keyboard
		- Left/Right arrows = Prev/Next
		- F11=Toggle fullscreen
		- F2=Open Rename dialog popup (edit: filename + Confirm/Cancel buttons)
		- ESC=Exit fullscreen
		- U=Show in Explorer (Bring-to-front / Re-open originating explorer view)
		- O=Cycle Zoom=Fit/Fill/100%
		- +=Zoom in
		- -=Zoom out
		- WASD=Pan
		- ...
	- Mouse
		- Wheel=zoom (zoom in/out of where mouse cursor points to)
		- Drag=pan
		- Double-click=Toggle fullscreen
		- Single-click=Play/Pause animation (no-op for still images)
		- Right-click menu with more actions
- Can follow file order from Windows Explorer by capturing "sibling" files during startup (aka. "Media view-order")
	- Loaded asynchronously + populated lazily while initial media item is already shown
	- Once loaded, never changes until app restart
	- Other mechanisms to populate order from directory of initial file
	- Originating folder identifier is saved for "Show in Explorer"
	- Files filtered by extension; initial file is included+displayed
	- Deleted files are skipped when encountered during preload/navigation
- Fast media-pan+zoom by keeping current image/frame loaded in original resolution (exception: vector graphics)
- Native Windows (GDI-based) UI -- minimal overhead; no dependencies
	- DPI Aware (no blurry pixels on high-DPI displays)
	- Responsive + resizable
	- Flicker-free
- Control bar:
	- Prev/Next: navigate "Media view-order" (disabled until "Media view-order" has loaded neighbor)
	- Fullscreen toggle
	- Play/Pause/Seek-bar (only shown for animation/video)
	- Zoom=Fit/Fill/100% (not shown for pure txt)
		- Also: Zoom +/- buttons matching keyboard +/-
	- Volume (only shown for videos with audio)
	- ...
- Configurable via `.ini` file
	- Stored alongside exe
	- Only written on exit if changed since read
	- Configs:
		- Colors / layout / background(-modes) / Fonts / Sizes
		- Keyboard bindings
		- Default Zoom / Autoplay
		- Control bar visibility
		- Feature toggles
		- Effect strengths (zoom factors)
		- Zoom level for +/-: float (default=0.1; iow: 10%)
		- Remember window position: bool (default=true)
		- Upscaling/Down-sampling methods
		- Panning behavior
		- Animation streaming
		- Remember windows position
		- ...
- Settings dialog
	- UI Settings for everything from `.ini`
	- Changes here apply immediately, without app reload

## Implementation Features/Details

- CLI-based self-test suite (i.e.: buttons are designed to be clickable programmatically)
	- No user interaction necessary; program controls itself
	- Executed by running `/test.bat`
	- No long-running tests or artificial sleep-delays
		- No test takes longer than 1s on decent hardware
		- No flaky tests: async operations are always waited for directly (with a timeout), but no sleep-based polls/delays
		- Timings never matter: nothing async is assumed to have happened because time has passed, no matter how fast it should be. Async operations finishing must always be proven.
	- Some types of failures (heap corruption/leaks) are only detectable in debug builds
- Build by running `build.bat` (only modified source files are re-built)
- Extensible media loader (adding support for more formats is easy)
- Separation between frontend (UI) and backend (asynchronous media/order processing, settings, etc.)
- Thumbnails shown before loading finishes
- Dependent `.dll`s are loaded lazily (via `LoadLibrary`) the first time they are needed
- No hard-coded limits in the app for runtime parameters that can grow (no `MAX_PATH`, no `MAX_IMAGE_WIDTH`, etc.). Parameters with a fixed limit **are** hard-coded though (`const char* action_names[ACTION_COUNT];`, intentionally length-limited queues, things dependent on known build properties, etc.). Everything else uses dynamic heap-allocation with self-resizing buffers. (String-retrieving OS functions are wrapped with functions that return heap-allocated strings)
- Video files are streamed (i.e.: not fully pre-loaded into memory). Must (in theory) work for 10h-long video files. (Same for animations when "Animation streaming" is enabled)
- UI Components (other than the non-text media display itself) are standard/supplementary GDI components as much as possible (Buttons, Scrollbars, Checkboxes, Text-areas, etc.) for the sake of accessibility.
- Threading:
	- UI/Main Thread (never blocks)
	- Image loader thread(s)
	- "Media view-order" loader thread
		- Exits once order is fully loaded
	- Misc. helper threads
- 0% CPU usage while idle (static image or paused animation/video)
	- Rendering is event-driven
	- Frame advance driven by the UI thread

## Project Structure

- `/out`: `media-viewer-X.exe` binary goes here
- `/build/app*/...`: Object files for app
- `/build/tools/<name>/...`: Object files for tools
- `/build/temp`: Temporary scripts, logs, etc.
- `/doc`: Implementation documentation
- `/doc/index.md`: Overview of documentation
- `/doc/tasks/...`: Implementation plans and tasks (by implementer, for implementer)
- `/src/app`: Source code for "media-viewer"
- `/src/external`: External dependencies
- `/src/tools/<name>`: Source code for auxiliary tools / POCs
	- 1 sub-directory per tool
	- New tools added as needed
	- Do NOT come with tests
- `/src/tools/<name>/build.bat`: Build tool `<name>`
- `/tools/<name>/<name>.exe`: Binaries for tools
- `/tools/<name>/...`: Input/output data for tools
- `/build.bat`: Build `/out/media-viewer-d.exe` (`--release` for `media-viewer-r.exe`)
- `/test.bat`: Run the entire "self-test suite" on `/out/media-viewer-d.exe` (`--release` for `media-viewer-r.exe`)

All files are formatted UTF-8/no-BOM/LF (auto-fixed by a pre-commit hook).

## Agent Directives

- You are an expert at writing native Windows C applications, but you always validate your knowledge against MSDN before applying it.
- Keep source files below ~1000 lines each. If a source file grows larger than this, split it.
- Once a task has been implemented and the self-test suite passes, commit changes to git.
- Always generate `.pdb` files.
- Files in `/doc` mirror what code is doing and are there as a reference. If the code behaves differently, docs must be adjusted. Before working on a system, read its docs.
- Don't use memories for project-specific knowledge; instead: document. Don't use them as a log of things you did either; that's already done by git.
- Rules that apply to documentation and comments alike:
	- Must reflect the **is**-state.
	- Must be compact, concise and easy/quick to digest/read.
	- Must not explain *why* something is/was done; only the **what** and **how**; but **not** the *because* when that would already be obvious from context, or is historic in reason.
	- Never mention changes or past behavior in documentation or source code.
- Run tests with `test.bat` first, `test.bat --release` second.
- Don't directly run `media-viewer-X.exe -selftest` from the CLI. It is a `/SUBSYSTEM:WINDOWS` program, so powershell/cmd will not wait for it to exit before returning control. Instead, use `test.bat` or run it as `start /wait ...`. In pwsh, use `Start-Process ... -Wait`.
	- NEVER filter output. Unless you pass `--verbose`, `--phase` or `--only`, only message from failing tests are included, alongside a summary. If you need to filter, ALWAYS output to a file so non-reproducible errors can be reviewed.
	- ONLY run tests (`--only TA.B,TX.Y`) / phases (`--phase N,M`) you're actually interested in. The entire test-suite should only be run during verification before commit.
- If something doesn't work, add debug logs (remove once no longer needed), check which API(s) return errors, read their documentation, and go from there.
	- Always translate `GetLastError()` with `win_error_text()`
	- `perf_trace()`, `perf_span()`, ...: use to narrow down performance problems.
	- `DBG_HERE()`: prints a debug message `DBG_HERE:<file>:<line>:<func>` to narrow down crashes. (or just use regular `printf()`)
- Don't write probe programs or analyze hex data. Read documentation. If incomplete or missing, request what you need.
- Do not over-engineer, but don't omit features either:
	- Things that don't need to be dynamic/extensible should NOT be. (e.g.: no resizable heap buffers that use enums/IDs with a fixed maximum)
	- Unless you're already doing a rewrite, if a one-liner achieves the same goal as a redesign, pick the one-liner.
	- If you come across code you know could be rewritten to reduce complexity, do so.
	- No time-of-check-to-time-of-use bugs (don't `if (exists(file)) open(file)`; just `open(file)` and handle an error)
	- Use OS APIs whenever possible. Only write your own functions as a last resort, or when doing so is objectively the best option.
	- Do not increase complexity for the sake of tests; include functionality **iff** the app needs (or will need) it. (Only exception: a feature is required for tests not being flaky).
	- Do not add complexity to work around bugs when the issue is the original design. If redesigning could maintain or even lower complexity, then do so.
- If you encounter a flaky test, document in `/doc/selftest.md` and move on
- Above ALL ELSE: source code and underlying data design MUST be readable, maintainable, and easy to understand.
- Describe components as objects. Only use globals for things that are singletons if the app opened 2 windows instead of 1.
- Do NOT access private members (those starting with `_`) of components other than your own. (Only exception: tests may do so)
- Use data-design comments in object-style structs (annotations are invariant and must hold for the entirety of the object's lifetime: violations before/during init, or during/after fini do NOT count):
	- `// [0..1]`: Resource may be invalid (for (function-)pointers: *nullable*, for `int fd`: maybe `-1`, for `HANDLE`, `HWND`, ...: maybe `NULL`, ...)
		- Not allowed on something that isn't a resource(-handle) (`float`, `bool`, `int` (usually), etc.).
		- Not allowed on resources that have no *invalid*-value (e.g.: inlined sub-objects: `SubObject field; // no [0..1] allowed here`)
	- `// [1..1]`: Resource's type has *invalid*-value, but resource held by field is always valid (for (function-)pointers: never `NULL`, ...)
	- `// [0..LENGTH_EXPR]`: Pointer-field is an array whose length is decided by `LENGTH_EXPR`
		- If array *elements* are resources, annotate them first: `char** strings; // [1..1] [owned] [0..count] [owned]` means array elements are non-NULL and owned, and array itself is also owned.
		- Integer limits are not annotated; if useful to know, mention is prose.
	- `// [valid_if(EXPR)]`: Field is only valid if `EXPR` holds.
		- Whenever `EXPR` becomes false: `DBG_memset(&field, sizeof(field))`. Do not write `= 0`, `= NULL` or `memset` instead: `DBG_memset` is special.
		- Allowed on any kind of field, including non-resource fields.
	- `// [const]`: Field is set by constructor, but never changed afterwards
	- `// [owned]`: Resource described by field (if valid) is owned by object and released during fini
	- `// [lock(LOCK_OBJECT)]`: Field can only be accessed while `LOCK_OBJECT` is held
	- `// [lock(PRIVATE("THREAD_NAME"))]`: Field can only be accessed by `THREAD_NAME`
	- `// [lock]`: for functions (rather than fields): means that all locking is done internally, and is thus safe to call from any thread, at any time. Never applies to init/fini, when there is no lock, or when not thread-safe for some other reason.
- Don't use `app_assert(A && B)`. Use `app_assert(A); app_assert(B);` on separate lines so failures show which sub-expression actually failed.
- Invariants assumed by a function must be `app_assert()`ed first
- OS functions that can fail, but whose return value is ignored, must be wrapped with `gle_warnif` (e.g. `gle_warnif(!InvalidateRect(...))`)
- Do not use `static g_foo`-style globals (they are not thread-safe). Always use stack-, caller-buffers, or object fields. If truly necessary/appropriate (e.g.: lazily loaded dynlib), make sure that globals are guarded by locks.
- When having a reference-like resource field that is `[owned] [lock(...)]`, that lock must be held until the object is no longer being worked with, or it can be guarantied that the resource won't be destroyed (e.g.: via an incref).
	- Doing something like this: `T *_field; // [0..1] [owned] [lock(_lock)]`, and then having a getter `get_field() { ACQUIRE(_lock); T *result = _field; RELEASE(_lock); return result; }` is WRONG! If `_field` is exchanged, `get_field()` would return a dangling pointer
	- Fix would be to either:
		- remove the lock if the function is only ever called in a context where writes can't happen (e.g.: writes can only happen by calling thread)
		- incref the returned resource
		- copy the returned resource
		- do the necessary work without releasing the lock
- Don't write unnecessarily bloated code: keep in mind how the final assembly will look like. Imagine someone disassembling the exe and judging your work based on what they find. If that person responds by shaking their head, going *What is all of this? Why did they do it like that? Why this redundant check? Why use strings when IDs would also work? Why didn't they just...? ...*, you've done something wrong.
- Don't use PowerShell to edit files. It breaks encodings and turns UTF-8 into mojibake (see `/doc/tools.md`)

### Error fixing hints

- `C4091: "'typedef ': ignored on left of: ...`: `typedef struct` needs the name twice (same for `enum` and `union`)

## Important Paths

- Windows headers are found in `D:\Windows Kits\10\Include\10.0.22621.0`
- CYGWIN is installed at `D:\cyg\root` and its `/bin` is part of `%PATH%`
- Win32 MSDN SDK docs can be grepped with `sdk-egrep [FLAGS] PATTERN`
	- Do NOT rely on memory regarding windows APIs. ALWAYS re-read their documentation before using them, or verifying their use.
- Python is installed at `D:\Python39\python.exe`

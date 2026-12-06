# Media-viewer for Windows

This is a general-purpose image/video view application for windows

## Application Features

- Able to view/play any type of media:
	- image: `bmp`, `jpg`/`jepg`, `png` (animations supported), `gif` (animations supported), `svg` (special case: rasterized on-the-fly to support arbitrary zoom levels, but not cached to keep memory use O(1)), `psd`, `tga`, `ppm`/`pgm`
		- Using different libraries (though mostly `stb`)
	- text: `txt`
		- Monospace
		- Supports: LF/CR/CRLF, utf-8/ANSI(CP1252)/utf-{16|32}-{le|be}
		- Word-wrap (+ scrollbar if text is longer than available vertical space)
		- Read-only, but have cursor and be keyboard-navigable/selectable (using GDI TextBox)
		- Line-numbers
		- Highlight current line
	- video: `mp4`/`mov`, `mkv`, `avi`, `flv`
		- Using FFmpeg
		- Also supports Audio
	- Automatic detection of format from extension and/or file headers
	- If file loading fails, a technical description of the error is shown in place of the media (includes error message from media loading library, where available)
		- Also offers clickable option to "Open Externally" (open using default program)
	- If possibly, media formats/files with embedded thumbnails show those thumbnails while the full media file is loading
		- While a new media is loading (and there is no thumbnail), keep showing the previous media
		- If loading is taking longer than 10ms, shows a "Loading..." overlay
		- Pan/zoom also works in thumbnails, and relative position/zoom is retained once full media has loaded
	- Media is loaded asynchronously: if the user navigates prev/next media before loading has finished, loading is aborted and the next media is shown instead
		- Animated media files (apng/gif) start playing as frames are loaded (no need to wait for all frames to load before animation starts)
			- "Stream animations" config option controls how animations are loaded:
				- false: all frames are loaded into memory
				- true: animation is streamed (only the `first`+`current`+`next` frame are loaded into memory. Looping copies `first` into `current`, then re-parses frames from file). If file does not support seeking, disable streaming for that file.
- Show accompanying description (aka. "split-screen mode"):
	- If current file isn't already `.txt`, but there is a `.txt` with the same filename, show media + description in split-screen mode (e.g.: left=media, right=text)
	- Only used when `.txt` and other media are adjacent in media view-order, in which case they are treated as a unit
	- Example: `holiday.jpg` + `holiday.txt`. If adjacent in explorer, shown side-by-side by Media-viewer
	- Split-screen separator can be moved by mouse (defaults to centered)
- Automatically monitors currently opened file (and only it) for changes (using "Directory Change Notifications")
	- If change is detected, automatically reloads to show
- Controls
	- Keyboard
		- Left/Right arrows = Prev/Next
		- F11=Toggle fullscreen
		- F2=Open Rename dialog popup (edit: filename + Confirm/Cancel buttons)
		- ESC=Exit fullscreen
		- L=Show in Explorer (Bring-to-front / Re-open originating explorer view)
		- O=Cycle Zoom=Fit/Fill/100%
		- +=Zoom in
		- -=Zoom out
		- WASD=Pan
	- Mouse
		- Wheel=zoom (zoom in/out of where mouse cursor points to)
		- Drag=pan
		- Double-click=Toggle fullscreen
		- Single-click=Play/Pause animation (no-op for still images)
		- Right-click menu with same options as Keyboard. Extra options for:
			- Open in default program
- Follows file order from Windows Explorer by capturing "sibling" files during startup (aka. "Media view-order")
	- see `src/tools/explorer-items` for POC (re-implemented by application)
	- Media view-order is loaded asynchronously while initial media item is already shown
		- "Media view-order" is populated lazily until entire explorer folder has loaded
		- Once fully loaded, never changes until program is restarted / second instance is launched
	- Originating folder identifier is saved for "Show in Explorer"
	- Filters files by extension (as per config), except for initial file, which is always included+displayed, regardless of config
	- If initial file is part of a media/txt split-screen unit, split-screen is enabled once async loading of Media view-order has confirmed them being neighbors
	- Since-deleted files are skipped when encountered by preloading/navigation
- Fast media-pan+zoom by keeping current image/frame loaded in original resolution (exception: `svg`)
- Native Windows (GDI-based) UI -- minimal overhead; no dependencies
	- DPI Aware (no blurry pixels on high-DPI displays)
	- Responsive
		- Reacts to window size changing
		- Zoom=Fit/Fill
			- Zoom is changed to maintain Fit/Fill
		- Zoom=Custom/100%
			- Keep old/new relative on-screen image center identical
			- Zoom stays unchanged
	- No flicker (use off-screen buffer when redrawing background before copying result to screen)
- Control bar:
	- Hidden while in full-screen mode
	- Prev/Next: navigate "Media view-order". Disabled/no-op until "Media view-order" has loaded current file and respective neighbor
		- If looping of first/last item of "Media view-order" is disabled, buttons are disabled if no prev/next neighbor in order
	- Fullscreen button (like F11)
	- Play/Pause/Seek-bar (only shown for animation/video)
	- Zoom=Fit/Fill/100% (not shown for pure txt)
		- Also: Zoom +/- buttons matching keyboard +/-
	- Volume (only shown for videos with audio)
- Configurable via `.ini` file
	- Stored alongside exe
	- Only written on exit if changes detected (window moved/resized (and option for that exists)), or settings changed in UI
	- Remembers windows position
	- Configs:
		- Colors
			- Display background
				- Everything that is not part of the media/UI
			- Control bar
			- ...
			- (defaults to "Dark theme: black display background, white/light-gray text"; all colors are configurable, though)
		- For media w/ alpha: "Media background"
			- checkerboard (default)
				- Checkerboard tiles stay the same size, even if image is zoomed (meaning: checkerboard is not baked into images on load)
				- Only shown where image lives; beyond edges of image, "Display background" is used
			- solid color (=configurable, default to alias "Display background")
		- Keyboard bindings (see above)
		- Default Zoom: Auto-fit(default)/Fit/Fill/100%
		- Font(+size) for text/split-screen
		- Autoplay animation/video: bool (default=true)
		- Split-screen layout
			- Left/Right (default)
			- Right/Left
			- Top/Bottom
			- Bottom/Top
			- Disabled (split-screen function is fully disabled)
		- Control bar visibility: never/video+animation (default)/always
		- Relative (0.0: left, 1.0: right) position of split-screen separator: float (default=0.5)
		- Changed file monitoring: bool (default=true)
		- Zoom level for +/-: float (default=0.1; iow: 10%)
		- Remember window position: bool (default=true)
		- Upscaling/Down-sampling method for images/animation/video
			- Upscaling: Neareast (default), Linear
			- Downsampling: Neareast (default), Linear (aka: area average, default for images)
			- 4 configs total (2 each for images/video)
		- looping of first/last item of "Media view-order": bool (default=true)
		- Loop videos: bool (default=true), Loop animations: bool (default=true)
			- "false" here means pause once the last frame has rendered, but user can still press "play" to start over again
		- Allow pan beyond edges of image: bool (default=true)
			- Everything beyond edges of image shows as "Display background"
			- Even when false, "Display background" is still show as bars under Zoom=Fit
		- Media preloading
			- Preload prev: bool (default=false)
			- Preload next: bool (default=true)
			- When enabled, the prev/next media in "Media view-order" is pre-loaded into memory
			- Only done for images (not video/txt)
			- Errors during preloading are only displayed if user navigates to item
		- Stream animations: bool (default=true)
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
	- Some types of failures (heap corruption/leaks) are only detectable in debug builds
- Build by running `build.bat` (only modified source files are re-built)
- Media loader is extensible (adding support for more formats is easy)
- Separation between frontend (UI) and backend (asynchronous media/order processing, settings, etc.)
- Image formats/files with embedded thumbnails show those thumbnails first before the full image starts loading
- Dependent `.dll`s are loaded lazily (via `LoadLibrary`) the first time they are needed
- No hard-coded limits in the app for runtime parameters that can grow (no `MAX_PATH`, no `MAX_IMAGE_WIDTH`, etc.). Parameters with a fixed limit **are** hard-coded though (`const char* action_names[ACTION_COUNT];`, intentionally length-limited queues, things dependent on known build properties, etc.). Everything else uses dynamic heap-allocation with self-resizing buffers. (String-retrieving OS functions are wrapped with functions that return heap-allocated strings)
- Video files are streamed (i.e.: not fully pre-loaded into memory). Must (in theory) work for 10h-long video files. (Same for animations when "Stream animations" is enabled)
- All UI Components (other than the non-text media display itself) use standard GDI components as much as possible (Buttons, Scrollbars, Checkboxes, Text-areas, etc.) for the sake of accessibility.
- Threading:
	- UI/Main Thread (never blocks)
	- Image loader thread
	- "Media view-order" loader thread (STA thread: `CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)`)
		- Exits once order is fully loaded
- 0% CPU usage while idle (static image or paused animation/video)
	- Rendering is event-driven
	- Animation/video uses (manually controllable for tests) clock that is deleted if paused or current media is image/text

## Project Structure

- `/out`: `media-viewer-X.exe` binary goes here
- `/build/app*/...`: Object files for app
- `/build/tools/<name>/...`: Object files for tools
- `/doc`: Implementation documentation
- `/doc/index.md`: Overview of documentation
- `/media`: Doc media files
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
- `/PLAN.md`: Detailed, step-by-step plan (by implementer, for implementer)
	- Tests listed here are a lower bound; implementation may have more tests
	- Approved by customer; do not edit

## Agent Directives

- You are an expert at writing native Windows C applications.
- Keep source files below ~1000 lines each. If a source file grows larger than this, split it.
- Once a task has been implemented and the self-test suite passes, commit changes to git.
- Always generate `.pdb` files.
- Files in `/doc` mirror what code is doing and are there as a reference. If the code behaves differently, docs must be adjusted.
- Rules that apply to documentation and comments alike:
	- Must reflect the **is**-state.
	- Must be compact, concise and easy/quick to digest/read.
	- Must not explain *why* something is/was done; only the **what** and **how**; but **not** the *because* when that would already be obvious from context, or is historic in reason.
	- Never mention changes or past behavior in documentation or source code.
- Don't write probe programs or analyze hex data. Read documentation. If incomplete or missing, request what you need.
- To narrow down crashes, use `DBG_HERE();` which is always pre-defined and will print a debug message `DBG_HERE:<file>:<line>:<func>`. Once the crash has been fixed, remove these calls again.
- Run tests with `test.bat` first, `test.bat --release` second.
- Don't directly run `media-viewer-X.exe -selftest` from the CLI. It is a `/SUBSYSTEM:WINDOWS` program, so powershell/cmd will not wait for it to exit before returning control. Instead, use `test.bat` or run it as `start /wait ...`. In pwsh, use `Start-Process ... -Wait`.
	- Do NOT filter output. Unless you pass `--verbose`, only message from failing tests are included, alongside a summary.
- Performance tracers (`perf_trace()`, `perf_span()`, ...) are temporary (the API itself is permanent). Their only purpose is to narrow down performance problems, making them temporary debug aids. They are NOT a permanent part of the code.
- If something doesn't work as it should, it's ALWAYS a programming error. Check which API(s) return errors, read their documentation, and go from there. It is NEVER a problem with tooling, compiler, or system libraries.
- Do not over-engineer:
	- Things that don't need to be dynamic/extensible should NOT be. (e.g.: no resizable heap buffers that use enums/IDs with a fixed maximum)
	- If a one-liner achieves the same goal as a redesign, pick the one-liner.
	- No time-of-check-to-time-of-use bugs (don't `if (exists(file)) open(file)`. just `open(file)` and handle an error)
	- Use OS APIs whenever possible. Only write your own functions as a last resort, or when doing so is objectively the best option.
	- Do not increase complexity for the sake of tests; only (and always) include functionality the app needs (or will need). (Only exception: a feature is required for tests not being flaky).
- If you encounter a flaky test, document in `/doc/selftest.md` and move on
- Above ALL ELSE: source code and underlying data design MUST be readable, maintainable, and easy to understand.
- Describe components as objects. Only use globals for things that are singletons if the app opened 2 windows instead of 1.
- Do NOT access private members (those starting with `_`) of components other than your own. (Only exception: tests may do so)
- Use data-design comments in object-style structs (annotations are invariant and must hold for the entirety of the object's lifetime: violations before/during init, or during/after fini do NOT count):
	- `// [0..1]`: Resource is may be `NULL` (same as `[valid_if(<FIELD> != NULL)]`)
	- `// [1..1]`: Resource is is always valid
	- `// [0..LENGTH_EXPR]`: Pointer-field is an array whose length is decided by `LENGTH_EXPR`
	- `// [valid_if(EXPR)]`: Field is only initialized if `EXPR` holds
	- `// [const]`: Field is set by constructor, but never changed afterwards
	- `// [owned]`: Resource described by field (if valid) is owned by object and released during fini
	- `// [lock(LOCK_OBJECT)]`: Field can only be accessed while `LOCK_OBJECT` is held
	- `// [lock(PRIVATE("THREAD_NAME"))]`: Field can only be accessed by `THREAD_NAME`
- Don't use `app_assert(A && B)`. Use `app_assert(A); app_assert(B);` on separate lines so failures show which sub-expression actually failed.
- Invariants assumed by a function should be `app_assert()`ed first

### Error fixing hints

- `C4091: "'typedef ': ignored on left of: ...`: `typedef struct` needs the name twice (same for `enum` and `union`)

## External libraries

External code is located in `/src/external`

- `nanosvg`: For parsing/rendering SVG files
- `libpng`: for png/apng Version `libpng-1.6.59` that has already been pre-patched with APNG (animated PNG) support
- `stb`: For all image formats not covered above. (Also includes `stb_image_write.h`; useful for creating image files for screenshots and the "self-test suite")
- `FFmpeg`: For video playback (everything not covered above). Comes in a pre-build form (see `4.2.1` in `/src/external/FFmpeg/doc/platform.html` for integration notes)

## Important Paths

- Windows headers are found in `D:\Windows Kits\10\Include\10.0.22621.0`
- CYGWIN is installed at `D:\cyg\root` and its `/bin` is part of `%PATH%`
- Win32 MSDN SDK docs can be searched with `"E:\c\_vibe\sdk-docs\search.cmd" SYMBOL_NAME`
- Python is installed at `D:\Python39\python.exe`

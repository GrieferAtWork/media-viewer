# Repository tooling

## Text-file conventions

Every `.c`, `.h` and `.md` file: UTF-8 without a BOM, LF line endings, exactly
one trailing newline, and every `/* ... */` comment with its `*` characters
lined up. `.gitattributes` stores every blob with LF. Vendored sources under
`src/external` keep their upstream formatting: the hook below skips them.

## `.git/hooks/pre-commit` — normalization

Runs `D:/Python39/python.exe tools/git-normalize/git-normalize.py`, which walks
`git diff --cached --name-only` and, for every staged `.c`, `.h`, `.md` or
`.bat` outside `src/external`:

- strips a leading BOM;
- converts CRLF and lone CR to LF;
- collapses trailing blank lines into exactly one newline;
- aligns block comments (see below);
- writes the file back and `git add`s it, so the commit holds the fixed form.

### Block-comment alignment

The `*` of the opening `/*` fixes the column; every following `*` of that
                         * comment sits in it. The opening line is never moved, and comments are aligned
                         * against their own opening only, never against one another.

                         * - A line whose `*` is already there is shifted to the column; the text after
                         * it is left as written.
                         * - A line without one gets a `*` and is written as `* <text>`, or
                         * `* <indentation><text>` when the text was indented by more than 3 spaces
                         * past the mandatory one. Blank lines inside a comment are left alone.
                         * - Extra spaces before a closing `*/` collapse to one.
- A `*/` alone on its line closes the comment on the last line carrying text
  instead, so that line ends with ` */`.

Comment markers inside string and character literals and inside `//` comments
are untouched.

The same pass can be run over files or directories directly, which is how the
existing tree was fixed:

```
python tools/git-normalize/git-normalize.py doc src/app src/tools
```

Deleted paths are skipped, other extensions are left alone, and the hook prints
one line per rewritten file. If `tools/git-normalize/git-normalize.py` is
missing the hook prints a message and exits 0.

## `tools/git-normalize/repair-encoding.py` — double-encoded text

Reading a UTF-8 file as CP1252 and writing it back as UTF-8 turns `…` into `â€¦`,
`·` into `Â·`, etc. This script reverses it: each character is mapped back to the
CP1252 byte it came from (code points undefined in CP1252 take their Latin-1 value),
the bytes are re-decoded as UTF-8, and the pass repeats until the text stops
changing.

```
python tools/git-normalize/repair-encoding.py                 # every tracked .c/.h/.md outside src/external
python tools/git-normalize/repair-encoding.py doc/scale.md    # specific files
```

Files are rewritten only when the text changes, and normalized (no BOM, LF, one
trailing newline) as written. A pass applies only when the whole file maps back to
valid UTF-8, so genuine `—`/`→`/`…` text stops it immediately.

## `tools/nasm` — NASM assembler

`tools/nasm/nasm.zip` holds `nasm.exe`; the exe is not checked in.
`tools/nasm/setup.bat` unpacks the zip into the same directory and exits 0
without touching anything when `nasm.exe` already exists.
`src/external/libjpeg-turbo/build.bat` calls it when the exe is missing.

```
tools\nasm\setup.bat
```

## `src/tools/include-relativizer` — self-contained vendored headers

Built by `src/tools/include-relativizer/build.bat` into
`tools/include-relativizer/include-relativizer.exe`; the binary is rebuilt only
when the source is newer than it. Portable C only (`stdio`, `stdlib`, `string`,
`ctype`).

```
include-relativizer.exe [-I<include-dir>]... [-f<file>]... [--dry-run] [--verbose]
```

For every `#include <...>` / `#include "..."` in the given files, each `-I`
directory is tried as `<dir>/<token>`. The first existing match is rewritten to a
path relative to the file containing the directive: `#include "rel/path.h"`. An
angle-bracket directive whose target sits in the same directory as the file that
contains it becomes `"token"`; system headers, which match no `-I` directory, are
left alone. Paths are compared as text — separators unified to `/`, `.` and `..`
resolved, no filesystem canonicalization. `src\external\libjxl\build.bat` and
`src\external\libjxr\build.bat` run it over their copied public headers so those
headers can be included without putting the include root on the compiler's search
path.

## `src/tools/shader-embed` — HLSL to a C header

Built by `src/tools/shader-embed/build.bat` into
`tools/shader-embed/shader-embed.exe` (links `d3dcompiler.lib`).

```
shader-embed.exe <source.hlsl> <output.h>
```

Compiles the `VS` entry point as `vs_5_0` and the `PS` entry point as `ps_5_0` with
`D3DCOMPILE_OPTIMIZATION_LEVEL3` and writes the two DXBC blobs into the output header
as `g_shader_vs` and `g_shader_ps`, so the
app never loads `d3dcompiler.dll` at runtime. Regenerating
`src/app/gpu_shader_code.h` from `src/app/gpu_shader.hlsl` is the only use:

```
cmd /c "tools\shader-embed\shader-embed.exe src\app\gpu_shader.hlsl src\app\gpu_shader_code.h"
```

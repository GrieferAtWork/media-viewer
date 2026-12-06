# Repository tooling

## Text-file conventions

Every `.c`, `.h` and `.md` file: UTF-8 without a BOM, LF line endings, exactly
one trailing newline. `.gitattributes` stores every blob with LF. Vendored
sources under `src/external` keep their upstream endings until they are touched;
staging one runs the hook below over it.

## `.git/hooks/pre-commit` — normalization

Runs `D:/Python39/python.exe tools/git-normalize/git-normalize.py`, which walks
`git diff --cached --name-only` and, for every staged `.c`, `.h` or `.md`:

- strips a leading BOM;
- converts CRLF and lone CR to LF;
- collapses trailing blank lines into exactly one newline;
- writes the file back and `git add`s it, so the commit holds the fixed form.

Deleted paths are skipped, other extensions are left alone, and the hook prints
one line per rewritten file. If `tools/git-normalize/git-normalize.py` is
missing the hook prints a message and exits 0.

## `tools/git-normalize/repair-encoding.py` — double-encoded text

A tool that reads a UTF-8 file as CP1252 and writes it back as UTF-8 leaves
`…` as `â€¦`, `·` as `Â·` and so on. This script reverses it: every character is
mapped back to the CP1252 byte it came from (code points undefined in CP1252
take their Latin-1 value), the resulting bytes are re-decoded as UTF-8, and the
pass repeats until the text stops changing.

```
python tools/git-normalize/repair-encoding.py                 # every tracked .c/.h/.md outside src/external
python tools/git-normalize/repair-encoding.py doc/scale.md    # specific files
```

Files are rewritten only when the text actually changes, and are normalized
(no BOM, LF, one trailing newline) as they are written. A pass applies only when
the whole file maps back to valid UTF-8, so genuine `—`/`→`/`…` text stops it
immediately.

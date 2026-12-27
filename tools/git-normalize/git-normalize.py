#!/usr/bin/env python3
"""Normalize every staged C/H/Markdown file before it is committed:
no UTF-8 BOM, LF line endings, exactly one trailing newline, and block
comments aligned so every continuation line's `*` sits under the `*` of
the `/*` that opened it.

Run by .git/hooks/pre-commit:
    D:/Python39/python.exe tools/git-normalize/git-normalize.py

For a one-off pass over files instead of the staged ones:
    D:/Python39/python.exe tools/git-normalize/git-normalize.py doc src/app
"""
import bisect
import os
import subprocess
import sys

EXTS = (".c", ".h", ".md", ".bat")
BOM = b"\xef\xbb\xbf"
WHITESPACE = " \t"
EXTRA_INDENT_TOLERANCE = 3  # extra spaces before a comment body that are kept


def roots():
    """Directories that staged paths are relative to: the working directory,
    and the tree top (a Cygwin git reports it as /cygdrive/<drive>/<path>)."""
    out = [os.getcwd()]
    top = subprocess.run(["git", "rev-parse", "--show-toplevel"],
                         capture_output=True, text=True).stdout.strip()
    if top[:10] == "/cygdrive/":
        top = top[10] + ":" + top[11:]
    if top and top not in out:
        out.append(top)
    return out


def locate(name):
    for root in roots():
        path = os.path.join(root, name)
        if os.path.isfile(path):
            return path
    return None


def is_external(path):
    """Vendored sources keep their upstream formatting."""
    norm = path.replace("\\", "/")
    return "/src/external/" in norm or norm.startswith("src/external/")


def targets_from_args(argv):
    """Every matching file under the given files/directories."""
    out = []
    for arg in argv:
        if os.path.isdir(arg):
            for dirpath, _dirnames, filenames in os.walk(arg):
                for name in sorted(filenames):
                    if name.lower().endswith(EXTS):
                        out.append(os.path.join(dirpath, name))
        elif os.path.isfile(arg):
            out.append(arg)
    return out


def comment_spans(text):
    """(start, end) character offsets of every /* ... */ block, ignoring
    occurrences inside string/character literals and // line comments."""
    spans = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch in "\"'":
            i += 1
            while i < n and text[i] != ch:
                if text[i] == "\n":
                    break
                if text[i] == "\\":
                    i += 1
                i += 1
            i += 1
        elif ch == "/" and i + 1 < n and text[i + 1] == "*":
            end = text.find("*/", i + 2)
            if end < 0:
                break
            spans.append((i, end + 2))
            i = end + 2
        elif ch == "/" and i + 1 < n and text[i + 1] == "/":
            nl = text.find("\n", i)
            i = n if nl < 0 else nl
        else:
            i += 1
    return spans


def leading(text):
    """The run of leading spaces/tabs of a line."""
    stripped = text.lstrip(WHITESPACE)
    return text[:len(text) - len(stripped)]


def align_block(lines, starts, start, end):
    """Align the /* ... */ block spanning offsets start..end in lines. The `*`
    of the opening /* fixes the column every following `*` is aligned to; it
    is never moved."""
    first_line = bisect.bisect_right(starts, start) - 1
    last_line = bisect.bisect_right(starts, end - 2) - 1
    if first_line == last_line:
        return

    column = start - starts[first_line] + 1  # column of the * of /*
    first_indent = leading(lines[first_line])
    if column > len(first_indent):
        prefix = first_indent + " " * (column - len(first_indent))
    else:
        prefix = " " * column

    for idx in range(first_line + 1, last_line + 1):
        line = lines[idx]

        if idx == last_line:
            close = line.index("*/")
            if not line[:close].strip():
                # A lone */ on its own line: close the comment on the
                # previous line instead.
                lines[idx - 1] = lines[idx - 1].rstrip() + " " + line[close:]
                del lines[idx]
                continue

        indent = leading(line)
        rest = line[len(indent):]
        if not rest:
            continue

        if rest[0] == "*":
            lines[idx] = prefix + rest
        else:
            pad = len(indent) - column - 1  # spaces between * and the text
            if pad <= EXTRA_INDENT_TOLERANCE + 1:
                pad = 1  # deeper indentation than that is kept
            lines[idx] = prefix + "*" + " " * pad + rest


def align_comments(text):
    """Rewrite every block comment so its `*` characters line up."""
    spans = comment_spans(text)
    if not spans:
        return text

    lines = text.split("\n")
    starts = [0]
    for i, ch in enumerate(text):
        if ch == "\n":
            starts.append(i + 1)

    for start, end in reversed(spans):
        align_block(lines, starts, start, end)

    return "\n".join(lines)


def normalize(path):
    """Rewrite path; return True when it changed."""
    with open(path, "rb") as f:
        data = f.read()

    body = data[3:] if data.startswith(BOM) else data
    body = body.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
    body = body.rstrip(b"\n") + b"\n" if body else b""

    text = body.decode("utf-8")
    text = align_comments(text)

    while True:
        new_text = text.replace("  */", " */")
        if text == new_text:
            break
        text = new_text

    body = text.encode("utf-8")

    if body == data:
        return False

    with open(path, "wb") as f:
        f.write(body)
    return True


def main():
    if len(sys.argv) > 1:
        for path in targets_from_args(sys.argv[1:]):
            if is_external(path):
                continue
            if normalize(path):
                print("normalized " + path)
        return 0

    staged = subprocess.run(["git", "diff", "--cached", "--name-only"],
                            capture_output=True, text=True).stdout.splitlines()

    fixed = []
    for name in staged:
        if not name.lower().endswith(EXTS) or is_external(name):
            continue
        path = locate(name)
        if path is None:
            continue  # deleted by this commit
        if normalize(path):
            subprocess.run(["git", "add", "--", name])
            fixed.append(name)

    if fixed:
        print("pre-commit: normalized " + ", ".join(fixed))

    return 0


if __name__ == "__main__":
    sys.exit(main())

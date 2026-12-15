#!/usr/bin/env python3
"""Normalize every staged C/H/Markdown file before it is committed:
no UTF-8 BOM, LF line endings, exactly one trailing newline.

Run by .git/hooks/pre-commit:
    D:/Python39/python.exe tools/git-normalize/git-normalize.py
"""
import os
import subprocess
import sys

EXTS = (".c", ".h", ".md", ".bat")
BOM = b"\xef\xbb\xbf"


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


def normalize(path):
    """Rewrite path; return True when it changed."""
    with open(path, "rb") as f:
        data = f.read()

    body = data[3:] if data.startswith(BOM) else data
    body = body.replace(b"\r\n", b"\n").replace(b"\r", b"\n")
    body = body.rstrip(b"\n") + b"\n" if body else b""
    while True:
        new_body = body.replace(b"  */", b" */")
        if body == new_body:
            break
        body = new_body

    if body == data:
        return False

    with open(path, "wb") as f:
        f.write(body)
    return True


def main():
    staged = subprocess.run(["git", "diff", "--cached", "--name-only"],
                            capture_output=True, text=True).stdout.splitlines()

    fixed = []
    for name in staged:
        if not name.lower().endswith(EXTS):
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

"""Repair text files whose UTF-8 bytes were decoded as CP1252 and re-encoded as
UTF-8, which turns "…" into "â€¦" and similar. The inverse is applied repeatedly
until the result no longer decodes as a double encoding.

Run:  python tools/git-normalize/repair-encoding.py [file ...]
Without arguments it walks every tracked .c/.h/.md file outside src/external.
"""
import subprocess
import sys

INV = {}
for b in range(256):
    try:
        c = bytes([b]).decode("cp1252")
    except UnicodeDecodeError:
        c = chr(b)  # code points undefined in CP1252 keep their Latin-1 value
    if c in INV:
        raise SystemExit("CP1252 inverse is not injective at 0x%02x" % b)
    INV[c] = b


def one_round(text):
    """Turn every character back into the byte it came from; None if the text
    is not the product of that transformation."""
    out = bytearray()
    for ch in text:
        b = INV.get(ch)
        if b is None:
            return None
        out.append(b)
    try:
        return out.decode("utf-8")
    except UnicodeDecodeError:
        return None


def repair(text):
    rounds = 0
    while rounds < 4:
        nxt = one_round(text)
        if nxt is None or nxt == text:
            break
        text = nxt
        rounds += 1
    return text, rounds


def normalize(text):
    return text.encode("utf-8").rstrip(b"\n") + b"\n"


def main():
    if len(sys.argv) > 1:
        files = sys.argv[1:]
    else:
        files = [f for f in subprocess.run(["git", "ls-tree", "-r", "--name-only", "HEAD"],
                                           capture_output=True, text=True).stdout.splitlines()
                 if f.lower().endswith((".c", ".h", ".md")) and not f.startswith("src/external")]

    fixed = 0
    for f in files:
        with open(f, "rb") as fh:
            data = fh.read()
        if data.startswith(b"\xef\xbb\xbf"):
            data = data[3:]
        text = data.decode("utf-8").replace("\r\n", "\n").replace("\r", "\n")
        repaired, rounds = repair(text)
        if repaired != text:
            with open(f, "wb") as fh:
                fh.write(normalize(repaired))
            fixed += 1
            print("repaired (%d round(s)) %s" % (rounds, f))
    print("files repaired:", fixed)


if __name__ == "__main__":
    main()

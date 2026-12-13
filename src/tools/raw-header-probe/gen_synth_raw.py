"""
gen_synth_raw.py - header fixtures for raw-header-probe.

Run:  D:\\Python39\\python.exe src\\tools\\raw-header-probe\\gen_synth_raw.py
Writes: build\\temp\\synth.{dng,nef,tif,raf}, build\\temp\\{random,zeros}.bin,
        and each of those truncated to 64/128/256/512/1024/2048 bytes.

The files are minimal, hand-packed headers - not real camera output - built so
that a known magic is present and the metadata tables parse far enough for
LibRaw's identify() to pick a decoder:

  synth.dng  TIFF/II + IFD at 8: 0x0100/0x0101 sizes, 0x0106 = 32803,
             0x0145 raw image data, 0xc612 DNGVersion written inline as "1000"
  synth.nef  TIFF/II + 0x0103 compression 32767 (Nikon's NEF marker)
  synth.raf  "FUJIFILM" magic, RAF directory offset at byte 84
  synth.tif  plain TIFF, no raw tag: identify() still takes it through the
             SMaL/Ultra-Pocket branch once the head is padded to 2048 bytes

LibRaw reads the IFD entry count with get2() and each entry as
tag=get2(), type=get2(), count=get4(); writing a 4-byte count misaligns the
walk and identify() falls through to the SMaL/Ultra-Pocket guess.
"""

import os
import random
import struct

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
OUT = os.path.join(ROOT, "build", "temp")
os.makedirs(OUT, exist_ok=True)


def ifd(entries):
    out = struct.pack("<H", len(entries))
    for tag, typ, count, value in entries:
        out += struct.pack("<HHII", tag, typ, count, value)
    return out


def tiff(width, height, bps, compress, samples, data_off, data_bytes,
         extra=(), make="NIKON", model="D800"):
    str_off = 256
    entries = [
        (0x0100, 4, 1, width),
        (0x0101, 4, 1, height),
        (0x0102, 3, 1, bps),
        (0x0103, 3, 1, compress),
        (0x0106, 4, 1, 32803),
        (0x0115, 3, 1, samples),
        (0x0116, 4, 1, height),
        (0x0111, 4, 1, data_off),
        (0x0112, 4, 1, data_bytes),
    ] + list(extra)
    if make:
        entries.append((0x010F, 2, len(make) + 1, str_off))
    if model:
        entries.append((0x0110, 2, len(model) + 1, str_off + len(make) + 1))
    entries.sort(key=lambda e: e[0])

    body = b"II" + struct.pack("<HI", 42, 8) + ifd(entries)
    body += b"\x00" * (str_off - len(body))
    body += make.encode() + b"\x00" + model.encode() + b"\x00"
    body += b"\x00" * (data_off - len(body))
    body += b"\x11" * data_bytes
    return body


def raf():
    head = b"FUJIFILM" + b"\x00" * 8 + b"SERIAL1234" + b"\x00" * 4
    head += b"FinePix X100" + b"\x00" * 18
    head += b"RAF "
    head += b"\x00" * (84 - len(head))
    head += struct.pack("<II", 120, 100)
    head += struct.pack("<I", 0)
    head += b"\x00" * 1000
    return head


files = {
    "synth.dng": tiff(64, 64, 16, 0, 1, 512, 8192,
                      extra=[(0x0145, 4, 1, 0), (0xc612, 1, 4, 0x30303031)]),
    "synth.nef": tiff(64, 64, 16, 32767, 1, 512, 2048),
    "synth.tif": tiff(64, 64, 8, 1, 3, 512, 64 * 64 * 3, make="", model=""),
    "synth.raf": raf(),
    "random.bin": bytes(random.randrange(256) for _ in range(2048)),
    "zeros.bin": b"\x00" * 2048,
}

for name, data in files.items():
    with open(os.path.join(OUT, name), "wb") as f:
        f.write(data)
    for n in (64, 128, 256, 512, 1024, 2048):
        with open(os.path.join(OUT, "%s.%d" % (name, n)), "wb") as f:
            f.write(data[:n])

print("wrote %d fixtures to %s" % (len(files) * 7, OUT))

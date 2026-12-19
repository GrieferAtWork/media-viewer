# `dec_txt.c` — text

`src/app/decoder/dec_txt.c`, `src/app/decoder/dec_txt.h`

The text handler has no context: its entry point is `text`, not
`open`/`first`/`close`. `dec_txt_read(src, out, cancel, cookie)` reads the stream in
4096-byte chunks (cancel checked after each) and produces a `TextDoc`: UTF-8 bytes
and their count. NUL bytes are part of the text, so the count bounds it.

| step | what happens |
|---|---|
| encoding | a BOM decides: `00 00 FE FF` UTF-32 BE, `FF FE 00 00` UTF-32 LE, `EF BB BF` UTF-8, `FF FE` UTF-16 LE, `FE FF` UTF-16 BE |
| no BOM | all bytes of a phase being zero means UTF-32 (three of four) or UTF-16 (every second); otherwise the file is UTF-8 if every sequence decodes as UTF-8, else CP1252 |
| conversion | code points decoded and re-encoded by hand: UTF-16 pairs surrogates, UTF-32 rejects values above `0x10FFFF` and lone surrogates, CP1252 maps `0x80-0x9F` through a table (`0xA0-0xFF` are Latin-1, the five undefined entries keep their own value). An unrepresentable sequence becomes U+FFFD |
| line endings | CR and CRLF become LF; a leading U+FEFF is dropped |

`test_textview_text(tv)` reads the pane's document back as a `TextDoc`
(`doc/textview.md`).

## Fixtures

| name | shape | writer | used by |
|---|---|---|---|
| `text_lf.txt`, `text_crlf.txt`, `text_cr.txt`, `text_utf8bom.txt`, `text_utf16le.txt`, `text_utf16be.txt`, `text_utf32le.txt`, `text_utf32be.txt`, `text_cp1252.txt`, `empty_text.txt` | `one\ntwo\nthree\n` in each encoding the pane reads; the CP1252 one carries é, curly quotes, the euro sign and a right single quote; the last is 0 bytes | `fixture_write_txt`, `fixture_write_txt_utf16`, `fixture_write_txt_utf32`, `fixture_write_txt_cp1252`, raw bytes | T11.3, T11.4, T11.7, T11.9 |
| `text_utf8_nul.txt`, `text_utf16le_nul.txt` | `a` NUL `b` LF — the same document in UTF-8 and in BOM-less UTF-16 LE | raw bytes, `fixture_write_txt_utf16` | T11.10 |
| `mixed_utf8.txt` | `caf` + `C3 A9` + space + `E9 FF` + LF: valid UTF-8 for "é" followed by two bytes that are not | raw bytes | T11.23 |
| `mdpair.md` | a 15-byte `# heading\nbody\n` beside `mdpair.png` | `fixture_write_txt` | T11.29, T11.30 |
| `notes.txt` | mixed line endings | text | T3.x |
| `pcx_as_txt.txt`, `tiff_as_txt.txt`, `jbg_as_txt.txt`, `lerc_as_txt.txt`, `jp2_as_txt.txt`, `jxl_as_txt.txt`, `ff_as_txt.txt`, `jxr_as_txt.txt`, `avif_as_txt.txt`, `rast_as_txt.txt`, `sgi_as_txt.txt`, `wbmp_as_txt.txt` | another format's bytes under a `.txt` name | raw copy | T21.15, T22.16, T23.10, T24.13, T25.11, T26.10, T27.11, T28.11, T29.14, T31.2, T32.2, T30.12 |

## Tests

T11.3, T11.4, T11.7, T11.9–T11.10, T11.23 (encodings, NUL bytes, mixed UTF-8, line
endings), T3.x (the text sniff, binary heads behind a text name). Full catalogue:
`doc/selftest.md`.

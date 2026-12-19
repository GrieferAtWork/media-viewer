# `dec_ani.c` — animated cursors

`src/app/decoder/dec_ani.c`, `src/app/decoder/dec_ani.h`

An `.ani` is a RIFF container: `RIFF`, size, `ACON`, then fourcc+size chunks.
`open` walks the chunks and keeps only what playback needs. Each frame is a complete
cursor directory, parsed by the icon helpers (`doc/decoders/ico.md`).

- `anih` must be 36 bytes (`the animation header is %lld bytes; it is 36`) with
  `cbSizeof == 36`, `cFrames` and `cSteps` in 1..65536, and the flags bit
  `AF_ICON` set (`the animation header does not mark its frames as icons`).
  `jifRate` gives every step the same delay.
- The frames live in a top-level `LIST` chunk whose type is `fram`; each
  sub-chunk is `icon` and holds one complete cursor directory
  (`the frame chunk is '%c%c%c%c'; every frame is an icon`). Optional `rate` and
  `seq ` tables override the delay and the frame order; unknown chunks are
  skipped. `frames` = steps, `loops` = 0, `can_seek` = the handle's,
  `width`/`height` = the largest directory entry across all frames. A frame list
  whose count does not match the header is an error at open
  (`the frame list holds %d frames; the header declares %d`).
- Step `i` shows frame `seq[i]` when a table exists, else `i`; its delay is
  `rate[i]` when present, else `jifRate`. Jiffies become milliseconds through
  `(jiffies * 1000 + 30) / 60`. A `seq` entry naming a frame the file does not
  have, or a `rate` table shorter than the step count, fails at open.
- Decoded frames are kept in a heap array of `cFrames` images, so a step that
  revisits a frame does not re-read it. Each frame is delivered at the size of
  its own largest directory entry. `seek` past the last step is `LOAD_ERROR`
  (`step %d is out of range: the animation has %d steps`); `next` past it is
  `LOAD_END`. Cancellation is checked before each 4096-byte read.

The loader's frames are the steps: `Anim._frame_count` is `cSteps`, and the pump
indexes steps, mapping each to a directory frame through the sequence table
(`doc/anim.md`).

## Fixtures (`src/app/tests/fixtures_ani.c`)

`fixture_write_ani(name, const AniSpec* spec)` builds a RIFF/`ACON` container: an
`anih` chunk of the given head size, optional `rate` and `seq ` tables, then a
`LIST`/`fram` chunk of `icon` sub-chunks. Each frame is a complete cursor written
by `fixture_cur_blob`; `cut` truncates a frame's bytes and `type` sets its
directory type.

| name | shape | used by |
|---|---|---|
| `ani_spin.ani` | 3 frames, 3 steps, jifRate 6 (100 ms), 24x24 | T17.2, T17.8, T17.9, T17.13, T17.14, T17.21, T17.22 |
| `ani_seq.ani` | 2 frames, 4 steps (`0,1,1,0`), jifRate 30 | T17.10 |
| `ani_rate.ani` | 4 steps, rates 6/12/6/18 jiffies | T17.11 |
| `ani_sizes.ani` | frames 16x16 and 40x40 | T17.8 |
| `ani_big.ani` | 1 frame, 65536 steps, seq and rate tables of 65536 | T17.23 |
| `ani_bad_head.ani` | `anih` declared 40 bytes | T17.16 |
| `ani_no_frames.ani` | no frame list | T17.17 |
| `ani_no_icon.ani` | a frame chunk fourcc'd `fram` instead of `icon` | T17.17 |
| `ani_bad_cur.ani` | a frame whose cursor header type is 5 | T17.19 |
| `ani_bad_seq.ani` | 3 steps naming frame 2 of a 2-frame file | T17.18 |
| `ani_bad_rate.ani` | 3 steps, a 2-entry rate table | T17.18 |
| `ani_zero_frames.ani` | `cFrames` 0 | T17.16 |
| `ani_zero_steps.ani` | `cSteps` 0 | T17.16 |
| `ani_no_flag.ani` | `AF_ICON` clear | T17.16 |
| `ani_cut_frame.ani` | a frame whose bytes are cut to 60 | T17.19 |
| `ani_cut_head.ani` | `RIFF` + size only, no `ACON` | T17.23 |

## Tests

T17.2, T17.8–T17.14, T17.16–T17.19, T17.21–T17.23 (geometry, step/sequence mapping,
per-step delays, refused headers, frame size per step, playback and wrapping). Full
catalogue: `doc/selftest.md`.

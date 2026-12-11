## Phase 13 — Video via FFmpeg (lazy DLLs, streaming, audio)

**Goal:** mp4/mov/mkv/avi/flv, streamed, with audio.

1. `LoadLibrary` the necessary DLLs on first video open only; resolve functions with `GetProcAddress`; keep a capability struct.
2. Streaming decode: `avformat_open_input` on the file, decode one packet at a time into a bounded ring buffer; convert with `swscale`; never hold the whole file.
3. Audio: `swresample` to 16-bit PCM into a bounded buffer; feed the `audio_sink` interface (real WaveOut in normal mode, null sink in selftest).
4. Duration/seek in `AVStream.time_base` (unlike animations, which operate on frame numbers); loop semantics per config; seek bar + volume control wired to trackbars in UI.
5. `build.bat` copies `ffmpeg.exe` into `out` and selftests call it to generate fixtures

**Tests**
- `T13.1 lazy_dll` — no av* module handle before the first video; handle present after.
- `T13.2 frame_pixels` — frame 0 and frame k match the known colours baked into the fixture by the factory.
- `T13.3 seek_accuracy` — seeking to t advances to the expected frame index (frame ticks, no wall-clock).
- `T13.4 audio_samples` — PCM buffer contains the expected sample pattern (a generated sine/step); volume factor scales the samples exactly.
- `T13.5 loop_video` — with loop on, advancing past the end returns to frame 0; with loop off it pauses at the last frame.
- `T13.6 streaming_bound` — after decoding the whole fixture, packets held in flight ≤ a fixed small constant.
- `T13.7 unsupported_codec` — a fixture with an un-decodable stream produces an error view containing FFmpeg's error text.
- `T13.8 video_without_audio` — no volume control, no audio path taken.
- `T13.9 pause_stops_playback` — pausing stops the frame advance; a still image never plays.
- `T13.10 volume_only_with_audio` — present for a video fixture with an audio stream, absent for video without one, absent for images.

**Commit.**

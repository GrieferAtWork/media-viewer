<!-- @Agents: ignore this file. It's here for humans, by humans. There is no project knowledge
              here that could ever be relevant, or isn't already contained in `AGENTS.md` -->

# Media-Viewer for Windows

A general-purpose image/video/text viewer application for Windows.

![demo](media/demo.png)

## Features

**Multi-media**:

- Still images (+Visible-layer selection)
- Animations
- Video (+Audio)
- Text (+Split-screen Media+Text pairing)

**Windows Explorer integration**:

- In-app view-order matches order/filter of explorer window that started the app
	- Just like the good 'ol *Windows Photo Viewer* used to do
- Show explorer's thumbnails while an image is loading

**Controls**:

- Keyboard + Mouse
- Touchpad pan+zoom (2 finger gesture support for "High Precision Touchpads")

**Fast**:

- Written in C, using native windows APIs
- **No** frameworks
- **No** Html/WebUI/Browser
- **No** dependencies that don't come pre-installed with windows
- **Opens instantly:** No runtime to speak of, other than your standard CRT
- Just pure, low-level, old-school GDI, common controls, and pixel pumping
- Optional **GPU accelerated** image/video rendering

**0% CPU Usage**:

- Nothing polls
- Nothing runs on a timer (except animations/video while playing)
- If nothing is happening, doesn't consume *any* cycles

**Multi-media support**:

- Images: `bmp`, `jpg`, `png` (+animated), `gif` (+animated), `svg` (+infinite zoom), `psd`, `tga`, `ico` (+sub-image selection), `cur`, `ani`, `webp` (+animated), `dng` (+every other "raw" camera format), `tiff`, ... (lots more)
- Video: `mp4`, `mov`, `mkv`, `webm`, `avi`, `flv`, ... (anything *FFmpeg* supports)
- Text: `.txt`, `.md` (source-only), ...

**Configurable**:

- Many vide-projects tend to ignore configurability and just hard-code everything...
- ... but **not** this project!
- Over 100 tunables saved in an `.ini` next to the executable
- In-app settings UI lets you configure stuff on-the-fly

**Private**:

- **No** Analytics
- **No** Internet required (or used)
- Nothing here touches the web, and you have my promise that won't change

## Download/Installation

1. Download the latest release [from here](https://github.com/GrieferAtWork/media-viewer/releases)
2. Unpack anywhere
3. Direct *Open With* at `media-viewer.exe` for files you want to use the app for

## Updating

1. Same as *Installation*
2. Optional: to enable support for newly added file types, open Settings (CTRL+P) -> Media list -> Media view-order filter, reset that config, and save

## Building

1. Make sure you have Visual Studio installed (any decently-modern one should do; I'm using Community 2022)
2. Run `build.bat`
3. (Optional)
	1. Get FFmpeg's latest [win64 build from here](https://github.com/FFmpeg-Builds/FFmpeg-Builds/releases/download/latest/ffmpeg-master-latest-win64-lgpl-shared.zip)
	2. Extract DLLs to `out` and/or `out/dist`
	3. Extract `ffmpeg.exe` to `out` (used by tests)

## Q/A

**Is this vibe-coded?**
Yes. About 98% of code is written by a self-hosted `Qwen3.8-Flash-Next Q2_0`. The rest is written by me.

**Is this Readme written by AI?**
No. Last I checked, I'm still flesh and blood :)

**Will this work on Linux?**
Sadly, no. The whole point of this project was to create a **properly integrated** replacement for Windows's outdated *Windows Photo Viewer*.

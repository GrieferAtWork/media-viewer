# Release-note format

One release note per version, written in Markdown for the release page.

## Skeleton

```markdown
## Media-viewer v<version> — what's new since v<previous>

### <area>
- <change>
- **Breaking:** <change> — <what existing setups must do>

### Smaller changes
- <change>
```

## Rules

- **Heading.** `## Media-viewer v<version> — what's new since v<previous>` (`—`,
  not `-`). Previous version = the last released one; a first release omits the
  clause.
- **Sections.** One `###` section per user-facing area, ordered by how much the
  user notices it. Section names are the app's own vocabulary (`New formats`,
  `Control bar`, `Performance`, `Smaller changes`), never module names. A release
  with nothing user-visible gets one line saying so.
- **Bullets.** One bullet per change, plain `- `. Name the thing the user sees in
  **bold** (`**JPEG XL**`, `**bar-position**`). Formats list their extensions in
  backticks after the name. Config keys, file names and switches go in backticks.
- **Breaking changes.** Marked inline with `**Breaking:**` inside the section they
  belong to, and written as the replacement plus what a user has to do
  (`the `bar-height` key is replaced by `bar-thickness` — existing `.ini` files
  that set `bar-height` need updating`).
- **Coverage.** Merge commits that add one feature into a single bullet. Drop
  anything with no user-visible effect: internal refactors, test-harness work,
  build-script plumbing, dependency bumps that change nothing observable.
  Build changes count only when the user can feel the result (`Performance`
  covers "the release binary decodes through optimized code", not "the build
  script passes `/O2`").
- **Release builds only.** Leave out anything a shipped binary cannot offer: switches,
  keys and behaviour behind `#ifndef WITHOUT_TESTS` or `_DEBUG` are test-harness tools.
- **Fixes.** Only bugs a released build had. One introduced and fixed inside the same
  release window — a format, feature or code path added since the previous release —
  gets no line.
- **Voice.** Present tense, second person implied, addressed to someone using the
  app. No commit hashes, no source paths, no function names, no history. One line
  where one line is enough: the note is scanned, not read.

## Worked example (v1.2.0)

```markdown
## Media-viewer v1.2.0 — what's new since v1.1.0

### New formats
- **JPEG XL** (`.jxl`)
- **JPEG XR** (`.jxr`, `.hdp`, `.wdp`)

All of these are also picked up by the default view-order filter.

### Control bar
- The bar can now sit on any client edge (`bar-position`: top/left/right/bottom)
  and its controls can fill from either end (`bar-align`).
- **Breaking:** the `bar-height` config key is replaced by `bar-thickness` —
  existing `.ini` files that set `bar-height` need updating.

### Performance
- Every bundled media library is built as a separate optimized release variant,
  so release builds decode through fully optimized code.

### Smaller changes
- Failure messages for media that can't be decoded report the real cause instead
  of a generic "out of memory".
```

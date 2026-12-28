## Phase 43 — Touchscreen pan and zoom

**Goal:** On a touchscreen the view is moved and scaled directly by the fingers: one finger
drags it, two fingers drag and pinch it, continuously and without steps.

**Extra requirements**

- 1-finger motion = pan.
- 2-finger motion = pan + zoom (similar to the touchpad gesture, but here both fingers act as
  pixel anchors: the finger positions are already screen pixels, so there is no equivalent of
  `touchpad-scale-x` / `touchpad-scale-y`).

**Tests**

- `T43.1 <name>` — <observable assertion>. <!-- TODO: Implementer must fill; don't fill when writing tasks -->
- ...

**Commit.**

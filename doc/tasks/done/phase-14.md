## Phase 14 — Rename dialog (F2) and Show-in-Explorer (U)

1. GDI dialog: filename text field + Confirm/Cancel; write back to disk; update view-order entry and watch target.
2. `U` re-opens/brings-to-front the originating Explorer view (stubbed in selftest).
3. In split-view, rename renames both files (keeping their original extensions). The UI shows the filename of the A-file, and the OK button remains grayed out if the user tries to change the extension (extension can be changed for an unpaired media file though)

**Tests**
- `T14.1 dialog_prefills` — field contains the current name.
- `T14.2 confirm_renames` — file on disk renamed; view-order index updated; watch re-armed to the new name.
- `T14.3 cancel_no_effect` — file unchanged.
- `T14.4 collision` — renaming to an existing name reports an error and leaves the file alone.
- `T14.5 extension_change` — renaming a file that is actually text from `.png`→`.txt` re-detects the kind (now text) and renders text.
- `T14.6 show_in_explorer_stub` — records the origin folder; safe when no origin exists.

**Commit.**

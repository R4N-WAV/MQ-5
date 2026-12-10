# R4N MQ-5 v0.1.1 — engineering test build (not owner-approved)

Fix release for v0.1.0, which loaded in FL Studio but showed only FL's wrapper bar: no controls at all.

## What was wrong
1. **No editor.** The controller's `createView` returned `nullptr`. v0.1.0 assumed the host would show a generic
   parameter panel; FL Studio does not do that for VST3 plug-ins, so the plug-in window was empty and the effect
   (neutral by default, by design) could not be operated.
2. **Installer kept the old plug-in inside the VST3 folder.** On upgrade, v0.1.0's installer renamed an existing
   install to `VST3\MQ-5.vst3.previous`. FL Studio scans the VST3 folder recursively and can load the binary inside
   that folder as a duplicate MQ-5 with the same class ID.

## What changed
- **Built-in editor (Windows):** native Win32 window, GDI-drawn, no new dependencies (`src/vst3/mq5_editor_win.cpp`).
  Global strip (Input, Output, Auto Gain, Bypass) and five band columns: mode (EQ / PUMP / COMP / CLIP), per-band
  bypass, channel, B1/B5 shape and slope, Frequency, Q, and the active mode's controls (EQ gain; PUMP depth, attack,
  release, offset, rate, timing; COMP/EXPAND amount and makeup; CLIP/DECLIP amount, softness, containment).
  All 93 parameters are reachable. Drag = adjust, Shift = fine, mouse wheel, double-click or Ctrl-click = default.
  Edits go through beginEdit/performEdit/endEdit (host automation, undo, project state); host automation is
  reflected in the editor. Content scaling (`IPlugViewContentScaleSupport`) for 125/150/200 % displays.
  The palette/material design (Q2) is still open; this editor is functional, not the final look.
- **Installer:** rollback copy now kept in `C:\Program Files\R4N\MQ-5\rollback`, outside any scanned folder; a stale
  `MQ-5.vst3.previous` left by v0.1.0 is removed from the VST3 folder.
- Version 0.1.1 in the factory, version resource, moduleinfo and installer.

## Evidence (this commit)
| Check | Result |
|---|---|
| Windows DLL in a test host (`lab/tools/win_editor_test.cpp`, Wine 9.0 under Xvfb) | 23/23: load, factory, instantiate, audio pass-through (neutral −15.05 dB in = out), +12 dB EQ at 1 kHz → +12.00 dB, editor opens, renders, mode click / knob drag / bypass reach the controller and host as single gestures, 1.5× scaling resizes and hit-tests correctly, close/reopen ×2 |
| Installer (silent, under Wine) | installs to `Common Files\VST3\MQ-5.vst3`, removes stale `.previous`, keeps rollback outside VST3 folder; installed DLL passes the host test |
| Linux unit/fixture suite | CTest 16/16 |
| Linux VST3 validator / host test | see `lab/results/` |

## Still not tested
Real Windows and FL Studio (Wine is not Windows; FL's own wrapper was not run). Not code-signed. CPU at 176.4/192 kHz
with five CLIP bands (Q1), listening (T16), palette (Q2) remain open as in v0.1.0.

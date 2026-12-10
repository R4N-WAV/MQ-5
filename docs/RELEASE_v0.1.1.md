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
- **Editor (Windows): the rendered "midnight" hardware panel** (palette chosen by R4N, Q2). The Blender scene
  `ui/blender/mq5_scene.py` is exported by `ui/blender/export_assets.py` as layers: static background, dial filmstrips
  (181 frames over 270°, rendered over a shadow catcher with the scene's lights), mode selector (4 frames) and shape
  lever (2 frames). They are embedded in the DLL and composited with GDI+ (`src/vst3/mq5_editor_win.cpp`); readouts,
  lamps, the EQ display and the settings overlay are drawn live.
  - Per band: AMOUNT (follows the mode: EQ gain / PUMP depth / COMP–EXPAND / CLIP–DECLIP), FREQUENCY, Q, mode selector
    (click a label or the selector), B1/B5 shape lever, SETTINGS overlay (channel, band bypass, slope, PUMP rate/timing/
    attack/release/offset, COMP makeup, CLIP softness/containment).
  - Global strip: INPUT, OUTPUT, AUTO GAIN, BYPASS, A/B with COPY, factory preset browser (‹ ›), SCALE (80/100/120/140 %),
    SPECTRUM (shows/hides the display section).
  - Display: live EQ response from the actual coefficients (L/R traces when routing differs), creative-band markers,
    click "±6 dB" to change the range. The audio spectrum is not drawn yet (needs the processor→editor analyzer link).
  - Drag = adjust, Shift = fine, mouse wheel, double-click or Ctrl-click = default. Edits go through
    beginEdit/performEdit/endEdit (automation, undo, project state); host automation moves the dials.
    Host content scaling supported. A/B, range, scale and display visibility are saved with the project.
  - FAV and the level meters of the studies are left out (no backing feature yet).
- **Installer:** rollback copy now kept in `C:\Program Files\R4N\MQ-5\rollback`, outside any scanned folder; a stale
  `MQ-5.vst3.previous` left by v0.1.0 is removed from the VST3 folder.
- Version 0.1.1 in the factory, version resource, moduleinfo and installer.

## Evidence (this commit)
| Check | Result |
|---|---|
| Windows DLL in a test host (`lab/tools/win_editor_test.cpp`, Wine 9.0 under Xvfb) | all checks pass: load, factory, instantiate, audio pass-through (neutral −15.05 dB in = out), +12 dB EQ at 1 kHz → +12.00 dB, editor opens at 900×698 and renders, mode selector / dial drags / lever / BYPASS reach controller and host as single gestures, AMOUNT follows the mode, overlay slider and segments, Esc closes overlay, A/B round trip, preset browser, SPECTRUM resize to 900×420 and back, 1.5× host scaling, close/reopen ×2 |
| Installer (silent, under Wine) | installs to `Common Files\VST3\MQ-5.vst3`, removes stale `.previous`, keeps rollback outside VST3 folder; installed DLL passes the host test |
| Linux unit/fixture suite | CTest 16/16 |
| Linux VST3 validator / host test | see `lab/results/` |

## Still not tested
Real Windows and FL Studio (Wine is not Windows; FL's own wrapper was not run). Not code-signed. CPU at 176.4/192 kHz
with five CLIP bands (Q1) and listening (T16) remain open as in v0.1.0. Palette (Q2) is resolved: midnight.

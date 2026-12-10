# MQ-5 palette studies (Phase 6, D14.3) — owner choice requested (Q2)

Rendered with Blender 5.3.1 (build 6dba84d904e6) from `ui/blender/mq5_scene.py`. Command:
`ui/blender/render_all.sh <python-with-bpy> <render-dir> docs/ui_proposals 40`.
All four use the same camera, geometry, lights and exposure; only materials differ. The analyzer, numeric
readouts and settings overlay are UI mock-ups drawn over the renders (the plug-in UI draws them live).

| File | Contents |
|---|---|
| `MQ-5_palette_comparison.jpg` | the four directions side by side (moving state) |
| `MQ-5_palette_<name>.jpg` | expanded neutral (new instance, ±6 dB), expanded moving, settings overlay, compact, 2× knob |

Known defects in these studies (to fix in the chosen direction, not blocking the choice):
- **champagne:** dark print is hard to read on the brushed metal near the knobs, and the key light leaves a bright streak
  across the centre. That direction needs darker anodised print zones or a different light angle.
- Labels and markings are Blender's built-in font; production typography is not chosen yet.
- These are Blender renders, not host screenshots. Actual FL Studio screenshots at 100/125/150/200 % come after the choice (Windows).

**Decision (R4N, 2026-12-10): midnight.** Production layers are exported with
`ui/blender/export_assets.py <out-dir> --samples 48 --frames 181` (Blender 5.3.1 bpy) into `resource/ui/` and embedded
in the Windows plug-in. FAV and the level meters are omitted from the production background.

# Dependencies

| Dependency | Version / revision | License | Purpose | Status |
|---|---|---|---|---|
| C++ standard library (libstdc++) | GCC 13.3.0 | GPL-3.0 with runtime exception | Engine, tests | in use (Linux dev builds) |
| CMake / Ninja | 3.28.3 / system | BSD-3 / Apache-2.0 | Build | in use |
| Python, NumPy, SciPy | 3.x, NumPy 2.5.3, SciPy 1.18.1 | PSF / BSD-3 | D17 probe reproduction only (`lab/reference`), not shipped | in use (lab) |
| Steinberg VST3 SDK | v3.8.1_build_84 `3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96`; base `fcf9da0b`, pluginterfaces `4f547e8e`, public.sdk `586dc5e6`, cmake `054c9143` (external checkout, not vendored) | GPLv3 or Steinberg proprietary agreement (dual) | VST3 wrapper, validator, hosting test classes | in use for builds; **license route must be confirmed by R4N before distribution (Q3)** |
| MSVC x64, Windows SDK | to be pinned on the build machine | Microsoft | Release binary | **pending** (not available in this Linux container) |
| Blender | to be pinned | GPL (tool only, outputs unencumbered) | Knob renders (Phase 6) | **pending** (not installed here) |
| FFT for display | none yet; in-house lab FFT is test-only | — | Analyzer (Phase 6) | to be selected with license record |

No third-party EQ, compressor, clipper, restoration engine or effects chain is used.
All defining DSP is original C++ in `src/`.

# Dependencies

| Dependency | Version / revision | License | Purpose | Status |
|---|---|---|---|---|
| C++ standard library (libstdc++) | GCC 13.3.0 | GPL-3.0 with runtime exception | Engine, tests | in use (Linux dev builds) |
| CMake / Ninja | 3.28.3 / system | BSD-3 / Apache-2.0 | Build | in use |
| Python, NumPy, SciPy | 3.x, NumPy 2.5.3, SciPy 1.18.1 | PSF / BSD-3 | D17 probe reproduction only (`lab/reference`), not shipped | in use (lab) |
| Steinberg VST3 SDK | v3.8.1_build_84 `3cdf9ca5d1f5b1b21e0a86832aa4abe55607bd96`; base `fcf9da0b`, pluginterfaces `4f547e8e`, public.sdk `586dc5e6`, cmake `054c9143` (external checkout, not vendored) | MIT (SDK `LICENSE.txt`) | VST3 wrapper, validator, hosting test classes | in use; notice shipped in release archives |
| MSVC x64, Windows SDK | to be pinned on the build machine | Microsoft | Release binary (D12) | **pending** (not available in this Linux container) |
| MinGW-w64 (GCC 13-posix, mingw-w64 11.0.1, Ubuntu packages) | `g++-mingw-w64` 13.2.0-6ubuntu1+26.1 | GPLv3+ with GCC Runtime Library Exception; mingw-w64 runtime permissive (notices shipped) | Windows x64 **test** cross-build (static runtime) | in use for v0.1.0 test build |
| Blender (bpy wheel) | 5.3.1, build 6dba84d904e6 | GPL (tool only; renders unencumbered) | Palette studies (Phase 6) | in use (lab venv, not shipped) |
| FFT for display | none yet; in-house lab FFT is test-only | — | Analyzer (Phase 6) | to be selected with license record |

No third-party EQ, compressor, clipper, restoration engine or effects chain is used.
All defining DSP is original C++ in `src/`.

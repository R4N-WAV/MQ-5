# Phase 0 inventory (2026-12-10)

## Repository
Empty at start (branch `claude/exciting-fermi-pe46e9`, no commits). No existing layout to preserve.

## Environment used for Phases 0–3 (this session)
- Linux x86_64 cloud container, 4 vCPU, 15 GiB RAM. **Not the owner's target CPU** — all timings are provisional.
- GCC 13.3.0, Clang 18.1.3, CMake 3.28.3, Ninja. `lld-link` present; no MSVC, no Windows SDK.
- Python 3 with NumPy 2.5.3, SciPy 1.18.1 (SciPy installed this session for D17 reproduction).
- Network: GitHub reachable (VST3 SDK tags visible). Blender: not installed. FL Studio / Windows host: not available.

## Reference images (D14)
| Ref | Copy in repo | Dimensions | SHA-256 | Matches D14? |
|---|---|---|---|---|
| R1 | `docs/reference_images/R1_image.png` | 1200×800 | `3ff53654…6bc7` | **Dimensions match; hash differs** from D14 (`38c12897…bd2be1`). Likely re-encoded on upload. Original requested before reference sign-off. |
| R2 | `docs/reference_images/R2_image(1).png` | 818×365 | `64b2578a…5725` | **Exact match** |

## Missing resources (recorded, not asserted)
- Owner's Windows/FL Studio 25 machine (i5-11600K, SSL 2 MKII) — required for T12 final, T13, T16.
- MSVC toolchain and pinned Windows SDK — required for Phase 5 binary.
- Blender — required for Phase 6 renders.
- VST3 SDK license decision (GPLv3 vs Steinberg agreement) — owner decision.
- Original R1 file.

## Permanent identifiers (committed once, never change)
- Processor class ID: `C81D6B2B-3580-4301-B1F2-15EBB9BF5C93`
- Controller class ID: `0FA5229E-E14E-4434-B825-0139C8FE90F3`
- ParamIDs: per D10 (globals 1–5; band base 1000+100i plus offsets). See `src/engine/params.h`.

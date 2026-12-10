# Phase log

Status values: pending, verified, failed, blocked. Only verified entries are complete.

## Phase 0 · Prepare — verified (engine scope) / blocked (Windows, Blender, FL)
- Commit: see git history (first commit on `claude/exciting-fermi-pe46e9`).
- Environment: Linux container, GCC 13.3.0 `-O2/-O3 Release`, `-ffp-contract=off -fno-fast-math`, C++20.
- Commands: `cmake --preset linux-release && cmake --build build/linux-release && ctest --preset linux-release`.
- Output: build presets (Linux release/debug/ASan, Windows MSVC placeholder), target layout per D11, dependency-free test runner keyed by T-ID, class IDs, inventory (`docs/INVENTORY.md`), dependencies (`docs/DEPENDENCIES.md`).
- Limitations: no MSVC/Windows SDK, Blender or FL Studio in this environment. R1 hash differs from D14.

## Phase 1 · Reference math — verified
- D17 script run verbatim (`lab/reference/d17_probe.py`, NumPy 2.5.3, SciPy 1.18.1). Output: `lab/results/d17_reproduction.txt`. **Every number quoted in the D17 table reproduces** to the printed digits.
- Independent oracles: analytic bilinear responses (`src/math/transfer.h`), dimensional MNA magnetic solve in long double (`lab/oracle/circuit.h`), 2D dimensional triode solve, dense banded curvature solve, 64× clip oracle, mixed-radix FFT.
- Hand verification of closed forms: D=353 @48k / 362 @44.1k; T′(0)=1; bipolar inverse; shelf midpoint |H|=A; PUMP 25 ms / 0.562341 / 400 ms; binomial 2517/65536.
- Discrepancy report: see `docs/DISCREPANCIES.md`.

## Phase 2 · Primitives — verified for T01, T03, T05 (envelope), T06 (primitive), T08 (primitive + stage), T09 (detector + bridge)
Measured (test run 2026-12-10, `mq5_unit`, 28 cases, 148 checks, 0 failures):

| Test | Result |
|---|---|
| T01 bell/shelf vs analytic, 3 rates × 4 fc × 3 q × 4 gains | worst 3.4e-11 dB, 2.6e-10° |
| T01 pass cascade vs analytic, all slopes, q .2/.7/5 | 2.2e-10 dB, 2.4e-9° ; −3.0103 dB at fc; 6.01/12.04/18.06/24.08 dB/oct (HP) |
| T01 bell centre over 375 combos | 2.84e-11 dB; reciprocal pair residual 1.1e-15 |
| T03 magnetic vs MNA (incl. Rs/L scaling ×0.01, ×37) | 9.8e-15 |
| T03 valve vs dimensional triode | 4.5e-13; T′(0)=1.00000000005 |
| T03 D17 line probe in C++ | 50 Hz −.00585 dB, H2 −56.62, H3 −75.20; 1 kHz −.00135, −56.61, −85.64 (exact match) |
| T03 normal level (−18 dBFS RMS) fundamental change, mix .04 | 50 Hz −.00063 dB, 1 kHz −.00006 dB (<.1 dB gate) |
| T03 silence | exact 0 out; burst recovery to 6.8e-45 after 4 s |
| T08 halfband grid | stop ≤ −102.81 dB, ripple ≤ 9.8e-5 dB |
| T08 nested CLIP linearized latency | exactly 30 R samples, symmetric to 1.4e-17 |
| T08 hard case 9973 Hz ×2.3 @48k, production FIRs | **−103.65 dBc** in-band non-fundamental (gate −85); fundamental bias +0.0173 dB vs 64× oracle |
| T09 cubic vs curvature minimizer | 1.1e-10 relative |
| T09 blind detector, D17 reproduction | 100/400/2000/0 accepted; 24.253/27.054/25.971/0 dB; 0 on clean controls |
| T09 negative suite | silence, DC, square, quantized sine, long hold: 0 accepted |
| T06 exposure memory (6 dB initial) | t90 0.185 / 0.208 / 0.312 s for 20 ms / 200 ms / 4 s exposure |

Bug found and fixed in Phase 2: `Knee::residual` sign (caught by J-integral fixture, retained).

## Phase 3 · Engine — verified (functional), CPU not yet acceptable (Phase 4)
- Files: `src/engine/{params,engine,engine_line,state}.{h,cpp}`, `lab/harness/harness.h`, `lab/tools/{render,bench}.cpp`.
- Logical source-time pipeline exactly as D02: raw ring → DECLIP evidence → restored input → Input → 2× → magnetic → pass → static EQ → common analysis bus → PUMP/COMP/EXPAND (band order) → CLIP parallel corrections (one 30 R alignment) → valve → decimation → Auto Gain → Output → bypass/audition.
- Controls: ring of complete parameter frames at source time; consumers read at C0 (t−H), C1 (t−H−(L0−1)/4), output (t−D). VST3 queue semantics (ramp from offset −1 / previous point, last-wins duplicates, zero-sample flush). CLIP weights/containment delayed 30 R with the tap.
- Discrete changes: two config slots per band, 10 ms raised-cosine complementary crossfade, newest pending coalesced; fresh lanes cold-start at the DC steady state of their input.
- Commands: `./build/linux-release/mq5_unit` (43 cases, 2528 checks, 0 failures); ASan+UBSan (GCC) 43/43 clean.

| Test | Engine-level result |
|---|---|
| T02 latency | linearized impulse peaks exactly at D: 362 @44.1k, 353 @48k, 609 @96k |
| T02 bypass | settled bypass == raw delayed D bit-for-bit, float, in-place, irregular partitions |
| T02 centre | PUMP/COMP/CLIP(B1,B4) at 0 with latent makeup/softness/EQ: **bit-identical** to neutral. COMP −60% then centre: module exact 0 immediately (linearized); full line residue is line memory, exactly 0 by 2.3 s |
| T02 pass | B1 24 dB/oct HP retained in COMP at zero and with dormant +12 dB EQ: identical; 40 Hz −38.2 dB |
| T04 | orthogonal input leak 0 for Mid/Side/Left/Right; dual-mono Mid vs Stereo 2.2e-15 (EQ), 1.1e-15 (COMP); two coincident full CLIP bands == one copy (2.8e-18 rms) |
| T05 | control trough at source sample 1200 exactly (−5.0000 dB); unity at 400 ms; stopped transport → 0 dB |
| T06 | −60 dBFS 400 Hz below knee: bit-identical (no dip); reduction 1.09 / 4.00 / 15.31 dB at 20/40/80% |
| T07 | silence exact; steady tone 0.0000 dB; detail lift 0.66/1.33/2.65 dB at 25/50/100% (≤6.01) |
| T09 | engine DECLIP (B1 22 kHz low tap) 28.88 dB @200 Hz, 25.19 dB @1 kHz; clean input bit-identical |
| T10 | 1/7/31/64/257/513/irregular(0,1,7,…) vs 4096: ≤1.5e-14 double; float 0 |
| T11 | 0 allocations in 400 process() calls (all modes, events, transitions, auditions); NaN/Inf/1e30/subnormal finite, contained (100 nonfinite counted), 6 s silence → ≤1e-6; state fuzz: 0/2000 bit flips and 0 truncations accepted, transactional |
| T13 (own state) | normalized round trip ≤1e-12 all 93 parameters |

Fixture defect found and fixed: T10 originally used lone continuous points (partition-dependent by VST3 design); now uses point pairs.
Defect found and fixed: COMP thickness DC-blocker tail now cleared at exact idle (D07.2).

**Provisional benchmark (Xeon 2.1 GHz container, contaminated by a concurrent build; not owner CPU):** neutral 345 µs mean / 512 block; case C (5 CLIP bands) p99 12.9 ms > 10.67 ms deadline. **Engine gate 3.1 not met — Phase 4 optimization required.**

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

## Phase 4 · Validate and optimize — verified (numerics, equivalence); CPU partially open
Environment: same Linux container (Intel Xeon @2.1 GHz VM, 4 vCPU, shared). **Provisional — not the owner's i5-11600K.**

### Optimizations (each against an oracle; engine renders compared with the pre-optimization build 111216d)
| Change | Exactness evidence |
|---|---|
| Folded halfband (even phase = scaled delay; m/2 symmetric pairs) per D15 | vs direct-form oracle ≤6.1e-15 relative (T12); linearized latency/symmetry unchanged |
| CLIP divided-difference reuse when T/knee unchanged | bit-identical (T12) |
| CLIP quiescent skip + 64-sample replay on resume | bit-identical over 400k ticks incl. automation, softness 0/.5/1, 43% skipped (T12) |
| 2-lane CLIP stage (stereo lanes vectorized, per-lane order unchanged) | bit-identical to two scalar stages (T12) |
| Linked-stereo detector computed once | engine renders identical at 1e-16 level |
| Settled-smoother flags; frame version counters; overlap weights only on geometry change; cached clip threshold; compile-time 33-tap kernels | engine renders vs 111216d: max |diff| ≤ 1.5e-14 on neutral 48k/44.1k, all 7 presets, DECLIP, five CLIP bands, M/S CLIP, coincident CLIP |
| x86-64-v3 (AVX2) build experiment | bit-identical output; ~12–16 % faster mean on case C (not adopted: deployment decision) |

### Converter / CLIP accuracy (T08 sweep, 48 kHz, hard knee, production isolated tap)
f ∈ {997, 3001, 5003, 9973, 15013} Hz × drive {1.2, 2.3, 4.0}: worst in-band non-harmonic alias **−97.3 dBc**; worst in-band harmonic magnitude error vs 128× ideal **0.0825 dB** (15 kHz, ×4, the ADAA residual's HF shaping); 64× vs 128× oracle agree to 7.6e-13.

### CPU (mq5_bench, 48 kHz unless stated; µs per callback)
| Case | block 512 mean / p99 | block 64 mean / p99 |
|---|---|---|
| K control (fixed arithmetic, no engine) | — | 140 / 203–215, worst 1.36–1.56 ms, overruns 1–2 |
| N silent | 274 / 563 | 35 / 76–82 |
| N noise | 427 / 750 | 47–54 / 81–107 |
| T mixed (B1 +1, B2 PUMP −5, B3 COMP −40 %, B4 EXPAND 25 %, B5 +1) | 1126 / 1712 | 98–100 / 160–163 |
| C five CLIP 80 % | 2244 / 3634 (was 5705 / 12890) | 262–274 / 347–486 |
| R five DECLIP 100 % | 751 / 1514 | 84–86 / 145–151 |
| X toggles every 20 ms | 1574 / 2780 | 111–112 / 271–275 |

Rate sweep, block 512, case C p99/deadline: 44.1k 0.35, 88.2k 0.65, 96k 0.50, **192k 1.07–1.44 (deadline failures on this VM)**. 10 serial instances of T at 48k/512: p99/deadline 1.24 (overruns).

Interpretation:
- Sporadic worst-case spikes (1–3 ms) appear equally in the control workload → environmental (VM scheduling), not engine-attributable.
- **Confirmed on this machine:** maximum CLIP load at 176.4/192 kHz and 10 serial mixed instances exceed the deadline. Provisional D15 shares (40/320 µs ordinary, 133/1067 µs heavy) are exceeded by ~1.5–3×. The target CPU is estimated ~2–2.5× faster single-thread; final judgement requires the owner machine (T12 on target).
- Remaining options need R4N decisions (see `docs/OWNER_QUESTIONS.md`).

## Phase 5 · VST3 — verified on Linux (same wrapper code); Windows/FL **blocked** here
Engine gate (§3.1) assessment before starting: T01–T11 pass standalone; T12 standalone measured (provisional VM);
all seven functions (EQ, HP/LP, PUMP, COMP, EXPAND, CLIP, DECLIP) work through the harness; no confirmed numerical,
RT-safety or crash defects. Open gap requiring target host/R4N: CPU at 176.4/192 kHz max CLIP (Q1) — gate kept open for T12.

- SDK: Steinberg VST3 SDK v3.8.1_build_84 (`3cdf9ca`), base `fcf9da0`, pluginterfaces `4f547e8`, public.sdk `586dc5e`, cmake `054c914`; external checkout, not vendored.
- Wrapper: `src/vst3/` native AudioEffect + EditController, `kDistributable`, permanent class IDs, vendor R4N, MQ-5, 0.1.0, Fx|EQ,
  mono→mono and stereo→stereo only, kSample32/kSample64, zero-sample flush, null buses, in-place buffers, sample-accurate
  IParamValueQueue points passed straight to the engine, process-context requirements (tempo, project music time, transport),
  latency D, tail D+5F, state via wait-free triple buffer, kIsBypass on ParamID 4, display strings/typed entry from `param_text`.
  View state and A/B snapshots live in controller (project-only) state.
- Build: `cmake -S . -B build/vst3 -G Ninja -DCMAKE_BUILD_TYPE=Release -DMQ5_BUILD_VST3=ON -DMQ5_VST3_SDK_DIR=<sdk>` → `build/vst3/VST3/Release/MQ-5.vst3` (Linux x86_64 bundle).
- **SDK validator (extensive, `-e`): 537 passed, 0 failed** — `lab/results/vst3_validator_linux.txt`.
- **Host boundary test** (`mq5_vst3_host_test`, SDK hosting classes): latency 353 after setup; plug-in output bit-identical to the headless
  engine with sample-accurate automation (float32, 256-sample blocks); state round trip; kIsBypass settled output == raw delayed D (0 diff);
  display strings; 93 parameters — `lab/results/vst3_host_test_linux.txt`.
- Defects found and fixed: (1) `setParamImmediate` before first `prepare()` wrote out of bounds (validator segfault) — engine now allocates
  targets in its constructor; regression fixture added. (2) Global/band bypass and audition used exponential fades that only became exact
  after ~104 ms — replaced by finite 5 ms raised-cosine ramps (exact after 240 samples at 48 kHz); fixture added.
- **Not done here (blocked: no Windows toolchain/host in this container):** MSVC x64 build, Windows bundle
  `MQ-5.vst3/Contents/x86_64-win/MQ-5.vst3`, version resource check, FL Studio 25 scan/automation/PDC/render/reopen (T13 host portion).
  `resource/mq5.rc` and the `win-msvc-x64` preset are prepared but untested.

## Phase 6 · Interface — partial (core verified; palette decision requested; Windows shell blocked)
- **Engine analyzer tap** (D13): wait-free SPSC ring written only while the analyzer is visible; captures normal output before audition.
  T14 engine portion: output bit-identical with tap on/off; hidden view → 0 analyzer writes; stalled consumer → gap flag, audio unchanged.
- **mq5_view core** (`src/view`, toolkit-independent): radix-2 FFT, Hann windows 8192/2048/1024 @48k scaled by F/48000
  (44.1k: 8192/2048/1024; 96k: 16384/4096/2048; 192k: 32768/8192/4096), stereo powers averaged (anti-phase does not cancel),
  coherent-tone calibration 2|X|/Σw (bin-centred 0.5 → 0.499999999), peak-preserving log pixel bins, resolution crossfades
  180–360 Hz and 2–4 kHz, 18 ms rise / 220 ms decay by elapsed time. EQ display mapping per D13.1.
- **Passive EQ curves** from actual coefficients, routed bands composed as 2×2 matrices; L/R and M/S traces with crossfeed flag.
  T15 objective: display trace vs measured linearized engine response (incl. converters) worst **0.0001 dB** to 20 kHz.
- **Blender** 5.3.1 (bpy wheel, build 6dba84d904e6) in an isolated venv. `ui/blender/mq5_scene.py` builds the D14.2 layout in
  logical-px units with the D14.3 knob (11 non-uniform facets, cap .88 D, inset index .035 D from r .10–.43 D), orthographic camera on the
  panel normal, broad upper-left key + narrow rim cards, AgX display transform applied once. `render_all.sh` renders four palettes ×
  {expanded neutral, expanded moving, compact, 2× knob}; `compose_proposals.py` adds UI mock-ups (analyzer, readouts, overlay).
  Layout fixes made from the first renders: brand mark moved to the global strip; edge-band shape toggle separated from the mode labels;
  numeric readouts moved into the tick-free bottom sector (≥ 8 px clearance to the next control on every row).
- **Owner decision requested (Q2):** choose one of four material directions — `docs/ui_proposals/`.
- **Blocked here:** Win32 child view + Direct2D/DirectWrite/WIC shell, knob atlas (181 frames over 270°) export, real FL Studio
  screenshots at 100/125/150/200 % scaling, frame-pacing measurements at 60–165 Hz (T15 visual portion, T14 host portion).

## Phase 8 · Delivery — v0.1.0 **test build** at owner request (Phase 7 not complete)
Owner instruction 2026-12-10: "release v0.1.0". Per §3 phase 8 the build is labelled a test build because the
Phase 7 gates (FL Studio, target CPU, listening, palette) are open. Clean rebuild and full verification before tagging:
CTest 16/16; unit 55 cases / 2573 checks 0 failures; ASan+UBSan 0 failures; Linux VST3 validator 537/537; host test 8/8.
Windows x64 bundle cross-built with MinGW-w64 (static runtime; PE32+, system imports only, VST3 exports present, version resource 0.1.0) —
**never executed** here. SDK licence found to be MIT (Q3 resolved). Release notes: `docs/RELEASE_v0.1.0.md`; packaging: `tools/package_release.sh`.
The SDK's default Steinberg folder icon is replaced by an R4N icon (`resource/mq5.ico`).
Published by R4N on 2026-12-10 13:22 UTC as a full public release: https://github.com/R4N-WAV/MQ-5/releases/tag/v0.1.0
(tag v0.1.0 → 4983048, not pre-release, latest). Both uploaded archives re-downloaded and verified byte-identical by SHA-256:
win-x64 56ce1044…38a2, linux-x86_64 7ff61e87…71c9.

### v0.1.0 Windows installer (2026-12-10)
`installer/mq5_installer.nsi` + `tools/build_installer.sh` (NSIS 3.09 on Linux). Output `MQ-5-0.1.0-win-x64-setup.exe`,
SHA-256 `33a03522c761bbec84aeb81aa12b4b8983302422b7c967bf0bd36cdcfb32fdef`. Installs to
`C:\Program Files\Common Files\VST3\MQ-5.vst3` (existing copy kept as `MQ-5.vst3.previous`, restorable at uninstall);
notices/uninstaller in `C:\Program Files\R4N\MQ-5`; Apps & Features entry "R4N MQ-5" 0.1.0, publisher R4N; requires admin; 64-bit Windows only.
Verified statically (7-Zip listing): payload plug-in byte-identical to the released binary (353003c1…dba1).
**Not executed:** Wine aborts at startup in this container, and no Windows machine is available. Not code-signed (SmartScreen will warn).

## v0.1.1 · Fix: plug-in showed no controls in FL Studio (2026-12-10)
Owner report: in FL Studio MQ-5 loaded on the master insert but showed only FL's wrapper bar.
- **Root cause 1 (plug-in):** `Controller::createView` returned `nullptr`. FL Studio shows no generic parameter panel for
  VST3 plug-ins, so the window was empty; the default state is neutral by design, so nothing was audible either.
  Fix: editor `src/vst3/mq5_editor_win.cpp` built on the Phase 6 hardware scene, palette **midnight** (R4N decision,
  Q2 resolved). `ui/blender/export_assets.py` (Blender 5.3.1 bpy) exports the production layers into `resource/ui/`:
  background without moving parts (R = 1.25 px/unit; FAV and meters omitted), dial filmstrips 181 frames over 270°
  (master D = 100 at 2×, Lanczos-downsampled per dial size, shadow catcher, feathered cells), mode selector ×4,
  shape lever ×2. Embedded as RCDATA, decoded and rescaled with GDI+; readouts, lamps, live EQ display (view::eqResponse),
  settings overlay, A/B/COPY, preset browser, SCALE and SPECTRUM drawn/handled live. All 93 parameters reachable.
  Screenshots: `docs/screenshots/editor_v0.1.1*.png` (Wine). Audio spectrum not drawn yet (analyzer link to the editor).
- **Root cause 2 (installer):** upgrades renamed the old install to `VST3\MQ-5.vst3.previous`, inside the recursively
  scanned VST3 folder (duplicate class ID). Fix: rollback copy in `Program Files\R4N\MQ-5\rollback`; stale `.previous` removed.
- **Evidence:** `lab/tools/win_editor_test.cpp` (target `mq5_win_editor_test`, MinGW) loads the Windows DLL like a host.
  Wine 9.0 (wine64 + wine32, Xvfb, clean environment `env -i`; the earlier "Wine aborts" was caused by the inherited
  environment): 23/23 checks incl. audio (neutral in = out, +12 dB EQ → +12.00 dB), editor render, click/drag/toggle
  gestures, 1.5× scale, reopen; with the rendered panel 39/39 (adds selector, AMOUNT-follows-mode, lever, overlay
  slider/segments/Esc, A/B round trip, presets, SPECTRUM resize). Installer: v0.1.0 installed twice (reproduces
  `.previous`), v0.1.1 upgrade removes it and keeps v0.1.0 (353003c1…) in rollback, installed DLL passes 39/39,
  silent uninstall clean.
  Linux: CTest 16/16, validator 537/537, host test pass.
- Installer `release/v0.1.1/MQ-5-0.1.1-win-x64-setup.exe`, SHA-256 `919869d5583c413afafa50e9a4029f9a0ab86101ee3d54ee64a82b581074a754`.
- **Not done:** real Windows / FL Studio run (Wine is not Windows). Not code-signed.

### v0.1.1 interface refinements (R4N feedback, 2026-12-10)
- Panel brightness: midnight base raised from linear (0.016, 0.020, 0.032) to (0.040, 0.052, 0.085) ("Lighter 1" of the
  study `docs/ui_proposals/MQ-5_panel_brightness_study.png`, chosen by R4N). Background re-rendered (48 samples); dial,
  selector and lever sprites unchanged (shadow-catcher layers are independent of the panel colour).
- Settings overlay redesigned as a floating panel anchored above the band's SETTINGS button with a pointer: vertical
  gradient body, fine light top edge, dark outer edge, layered soft shadow, mode-coloured sheen, focus scrim; header with
  mode lamp, band and mode name, band power (on/bypass) and close buttons; discrete settings as inset pill selectors with a
  glowing selection; continuous settings as small rotary knobs with mode-coloured value rings; hover highlights; 150 ms
  fade-and-rise on open; larger overlay type. Windows host test updated (overlay knob, pills, power, Esc, close): all pass,
  also on the installed copy.

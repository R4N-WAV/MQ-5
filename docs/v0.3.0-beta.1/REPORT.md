# MQ-5 0.3.0-beta.1 · Delivery report

Engineering beta for R4N's evaluation. **Not published**: the release request file was removed, so pushes only
build and test, and publishing waits for R4N. Everything below was measured in this repository (Linux container,
4 vCPU Xeon VM) or by the CI Windows job (GitHub `windows-2022`, real Windows, 1024×768 desktop). **None of it ran
inside FL Studio or on R4N's i5-11600K.** This session could not reach R4N's computer, so the FL scan, FL
renders, Pro-Q comparisons beyond the three supplied files, and the owner listening are pending and labelled as such.

* EQ details: [`EQ_MILESTONE.md`](EQ_MILESTONE.md) and [`eq_owner_case_200Hz.png`](eq_owner_case_200Hz.png)
* Candidate render of R4N's case: `release/v0.3.0-beta.1/listening/piano_-18dB_200hz_0.7q_MQ-5_0.3.0-beta.1.wav`
  (sha256 8d9c237d…, same length and alignment as `piano_dry.wav`, latency-compensated, float32)
* Reproduce: `cmake --preset linux-release && cmake --build build/linux-release && ctest --preset linux-release`
  (72 cases, 2659 checks, 0 failures); VST3 validator 537/537; Windows editor/host test in CI.

## 1 · R4N's 16 observations

| # | Observation | What changed (and what was preserved) | Evidence | Status |
|---:|---|---|---|---|
| 01 | Spectrum stutters while knobs move | FFT moved off the UI thread to a worker. Hardware drawn in cached layers, so a drag redraws only the touched band. Repaints paced by a vsync frame clock and painted at the tick, so a flood of mouse messages cannot delay them. Audio and parameter timing untouched. | CI real Windows, 1 kHz synthetic mouse drag during live audio: see §3 | measured in CI, owner trace in FL pending |
| 02 | Default tiny; old maximum right; want corner resize | Fresh instances ask for **1260 px** wide (beta.2's Scale 1.4 width), landscape 1260×770. Corner grip and host edges with fixed aspect, 1000–2520 px. Size saved per instance; a beta.2 project migrates its Scale once. Scale removed. First launch fits the monitor work area. | CI: request 1260×770; 1024×728 runner fits to 1000×611; grip +40 px; content scale 1.5 | pass (CI) |
| 03 | Text nearly unreadable | Values 20 px bold, labels 14.5 px, axes 13.5 px at 1260 wide. At the 1000-px minimum, values are about 16 px. Every value has a reserved readout beside its own dial, and none is ellipsized. | screenshots | owner check pending |
| 04 | Three vertical knobs waste height; want staggered trio + raised white square key | Equal 80-unit dials, Amount upper-left / Frequency middle-right / Q lower-left (S5 pivots). An unlettered white square key in each band's header lane. No printed band numbers. | screenshots; 15 dials hit-tested by the CI test | pass (CI) |
| 05 | Spectrum surround dominates | No bezel: a dark plane with one 1-px low-contrast hairline. | screenshots | pass |
| 06 | Viewer square; want wide passive display | Full-width plot, about 3.4:1. No hit targets on the plot. Range and Spectrum are buttons in the top strip. | screenshots | pass |
| 07 | Colour is a second blocky line | **One** response path, stroked with a horizontal gradient brush. The colour at each x comes from the creative bands' actual selector power \|C(f)\|² (shelf: one-pole power), with engagement S(\|amount\|/10 %), blended in linear light. No second curve, no segment colours. | `editor_live.png`, `editor_modes.png` (CI) | pass (CI), owner check pending |
| 08 | Accents only on the graph | Mode accent on the lever detent, the selected mode name, the Amount label and arc, and the panel heading. Plain EQ stays neutral; mode is also given by text and lever angle. | screenshots | pass |
| 09 | Colour detaches at high Q | Fixed by construction: colour is material on the single geometry (#07), and the geometry is the exact coefficient response. | CI high-Q case (`editor_modes`) | pass (CI) |
| 10 | Mode chooser cycles on click | Drawn four-detent indexed lever. Drag 18 px per detent with 2.5 px hysteresis, clamped (no wrap). Clicking a labelled stop selects it; a plain click on the body does nothing. Wheel and arrow/Home/End keys. Same stepped host parameter. | CI: label click, plain click, +2 detents, no wrap, clamp at EQ, one gesture | pass (CI) |
| 11 | Globals belong at the top | Top strip: MQ-5, Input/Output with readouts, Auto Gain, Bypass, A/B, Copy, preset browser, I/O meters, range, Spectrum. Present in both views. | screenshots | pass |
| 12 | Presets lack navigation and Init | Anchored browser: Factory / User / Favorites, **Init first**, keyboard (↑↓ Enter Esc, ←→/Tab groups), Save As (Documents\R4N\MQ-5\Presets), favourites (☆). Loaded and focused are marked separately; edited marker `*`. Click outside closes without loading. Init loads through the same path into the active bank only. | CI: Init, ↓+Enter, Esc, ‹ › | pass (CI); user-folder writes untested in CI |
| 13 | Separate A and B | One toggle showing the active bank. Departing sound (and its sound revision) snapshotted, destination recalled. Copy is explicit and copies into the other bank. | CI: A→B→A, Copy then toggle | pass (CI) |
| 14 | Overall visibility poor | #02–#08 together. Focus rings for keyboard use. | screenshots | owner check pending |
| 15 | −18 dB/200 Hz/Q .7 nasal, phasey, dull vs Pro-Q 4 | Measured cause: bandwidth (MQ-5 Qe .90 vs reference ≈ .49), not phase or PDC. New bell law Qe = q/√2 (sign-symmetric), slope-matched top octave, warm slope switching. Old sessions keep beta.2's law (bit-identical render). | `EQ_MILESTONE.md` | objective pass; **owner listening pending** |
| 16 | PUMP/CLIP seem level-triggered | PUMP free-runs on the tempo clock when stopped or without a transport. Control identical for silence, quiet, loud, noise and out-of-band material. CLIP (new sounds) is level-relative: relative correction flat over −72…−6 dBFS. | `mq5_unit --filter S2` | objective pass; owner check pending |

## 2 · Engine changes in detail

### EQ (S1, D3) — see `EQ_MILESTONE.md`
New bell bandwidth law, slope-matched minimum-phase bells and shelves at the existing 2× clock, state-increment
section, warm pass-slope bank, per-bank sound revision. Latency unchanged (353 @ 48 kHz).

### PUMP (S2.1)
The tempo lane follows the host position while it plays, or while an offline render advances the position without
a playing flag. Otherwise it free-runs on the sample clock from the last phase at the last valid tempo (startup
fallback 120 BPM). Jumps re-anchor through the existing 3 ms two-envelope crossfade (largest control step across a
stop→play re-anchor: .0078 dB per sample). The control has no audio-level term. Silence stays exactly zero.

| Fixture (`S2P`) | Result |
|---|---|
| Control trace: silence vs −60 dBFS sine, −6 dBFS sine, noise, 5 kHz out-of-band | identical (difference 0) |
| Stopped transport (frozen position), no transport at all | a full −5 dB trough in 4/4 quarters each |
| 120 BPM ¼, −5 dB trough at 25 ms (existing T05) | source sample 1200 at 48 kHz, −5.0000 dB |

### CLIP (S2.2; new sounds only)
T = √(2e)·10^(−18a/20), with e the smoothed power of the selected tap (τ = clamp(.75/f, .5 ms, 12 ms); linked
stereo uses max(L², R²)), into the existing centred antiderivative stage at 16F. Old sessions keep the absolute
ceiling (rev 0).

| Fixture (`S2C`), 200 Hz, softness .5, containment 0 | Result |
|---|---|
| Relative correction at 25 / 50 / 80 %, −72…−6 dBFS | −21.90 / −10.85 / −4.27 dBr, spread < .01 dB (pack's isolated scalar table: −21.90 / −10.85 / −4.28) |
| Progression 5→100 % at −30 dBFS | −44.6, −36.0, −21.9, −10.9, −4.3, −1.5 dBr (monotone, no dead zone) |
| rev 0 at 100 % on a −60 dBFS band | untouched (beta.2 behaviour) |
| Silence, centre | exact zero |
| Level step −48 → −6 dBFS | at most .8 dB more shaping, settled in 7.6 ms (no onset crush) |
| Level step −6 → −48 dBFS | lighter shaping for **42.6 ms** (more than S2.2's 5τ = 18.8 ms investigation threshold). The error is toward a cleaner quiet tail, not toward artifacts. Kept as the calibrated seed; a τ/2 release is the candidate if R4N hears it. |
| 5 kHz sine through a 200 Hz band at 50 % (containment 50 %) | −41.8 dBr correction (legacy ceiling: none at this level). Reported, not hidden. |

### Not started in this beta (D4–D8 candidates)
Following the brief's EQ-first priority, these were left at beta.2 behaviour, with no regression (rev 0 bit-identical,
all prior fixtures pass): D4 line solver/residual candidate, D5 COMP delayed-power λ blend, D6 EXPAND second floor,
D7 split-polynomial kernel (beta.2's kernel already passes its accuracy fixtures), D8 tonal DECLIP competitor, and the
Appendix A component program. Each needs its comparison fixture before any change.

## 3 · Editor measurements (CI, real Windows)
Window 1000×611 (the CI desktop is 1024×768, so first launch was fitted to it), 48 kHz/512 audio thread, live spectrum on:

| Phase | Frame interval p50 / p95 / p99 / max | Paint p50 / p95 / max |
|---|---|---|
| 83546dd (15 ms timer) idle | 16.0 / 32.0 / 46.9 / 46.9 ms | 4.3 / 5.4 / 5.7 ms |
| 83546dd 1 kHz drag | 15.7 / 31.3 / 31.5 / 31.8 ms | 7.5 / 9.4 / 10.6 ms |
| 2787b78 (vsync frame clock) idle | 27.8 / 31.9 / 43.5 / 44.6 ms (clock ticks: 22.6 / 31.6 / 40.9 / 44.6) | 2.6 / 3.3 / 3.7 ms |
| 2787b78 1 kHz drag | 21.2 / 31.8 / 42.1 / 44.9 ms (clock ticks: 19.3 / 31.6 / 42.1 / 44.8) | 4.4 / 6.2 / 7.2 ms |

Paint stays below 7.2 ms even during the 1 kHz drag, and paint intervals follow the frame clock's ticks. On this GPU-less CI VM the compositor itself (DwmFlush) ticks irregularly (p50 about 20 ms), so the VM's display, not the editor, sets the measured rate. The S4 target is unverified until it is measured on real hardware. With the plain Windows timer the interval quantises to 15.6 ms
ticks, which is why the frame clock was added. Target (S4) for 60 Hz: p95 ≤ 20.8 ms, p99 ≤ 25 ms. R4N's own trace
in FL at native size is still required (S4).

## 4 · Scorecards

### EQ1–EQ5 (D3.8)
| Gate | Status | Evidence |
|---|---|---|
| EQ1 static shape | **pass** on the 2× grid at 44.1/48/96 kHz (bells ≤ .069 dB, shelves ≤ .041 dB; ≥ 96 % reduction of worst error). Pass filters unchanged and validated against their own digital target (T01). | `mq5_unit --filter EQ1` |
| EQ2 precision/integrity | **pass**: section vs own law 4.5e-7 dB/6e-6°, reciprocity 8.6e-15, centre 5.5e-12 dB, display = engine (.05 dB with converters) | EQ2, T15 |
| EQ3 motion/pass edges | **pass**: partition-identical automation, 35 Hz slope switch −147 dBFS extra error | EQ3 |
| EQ4 phase/latency/CPU | partial: PDC unchanged, minimum phase, CPU unchanged within VM noise (§5). FL parallel sums and the i5 pending. | |
| EQ5 listening/compatibility | compatibility **pass** (rev 0 bit-identical to beta.2 on the piano render); **listening pending** | ST6 |

### G01–G12 (D12)
| ID | Status | Notes |
|---|---|---|
| G01 identity/compat | pass (engine/host) | IDs, FUIDs, 93 parameters unchanged; real beta.2 state and preset load with legacy laws; optional records skipped by older readers; malformed state rejected transactionally (T11) |
| G02 neutral/pass/routing | pass (unchanged fixtures T02/T04) | |
| G03 EQ/analog | pass for EQ (EQ1–EQ3); line unchanged (T03) | |
| G04 PUMP/COMP | PUMP pass (S2P/T05); COMP λ candidate not started | |
| G05 EXPAND | unchanged (T07); candidate not started | |
| G06 CLIP | S2.2 pass on its fixtures; kernel/alias fixtures T08 unchanged and passing | |
| G07 DECLIP | unchanged (T09), candidate not started | |
| G08 scheduling/PDC/safety | pass: T10/T11/EQ3 partition identity, no RT allocation (T11), latency unchanged; sanitizer run in §6 | |
| G09 FL performance | **pending (no FL access)**; provisional VM benchmark §5 | |
| G10 UI | pass in CI for the listed interactions and screenshots; owner review pending | |
| G11 material/naming | D11 proposals carried as proposals; the working build keeps beta.2's black edition finish (owner-selected) on the new geometry | |
| G12 listening | **pending R4N** | |

## 5 · CPU (provisional, VM, 48 kHz / 512, µs per callback, ABBA, 20 s per case)
| Case | beta.2 p50 (runs 1/2) | 0.3.0 p50 (runs 1/2) | worst p99/deadline |
|---|---|---|---|
| neutral, noise | 412 / 303 | 330 / 666 | .08 |
| mixed modes (T) | 665 / 659 | 615 / 613 | .10 |
| five CLIP bands (C) | 1484 / 1422 | 1457 / 1471 | .38 |
| DECLIP (R) | 301 / 313 | 304 / 301 | .07 |
No overruns. Differences are within this shared VM's run-to-run noise.

## 6 · Owner first session (S7)
1. Load `piano_dry.wav`, insert MQ-5 0.3.0-beta.1 (check *About*/version string and the binary SHA-256 from
   `SHA256SUMS.txt`), set band 2 to −18 dB / 200 Hz / Q 0.7, and compare against Pro-Q 4 Warm/Zero Latency at matched
   level. Or listen directly to the supplied candidate render against your Pro-Q render.
2. Loop a quiet 200 Hz note, turn PUMP and CLIP, lower the source by 36 dB, stop FL's transport, then restore.
3. At the new default size, drag each trio control while watching the spectrum and coloured response. Sweep high Q,
   change modes with the lever.
4. Drag the corner, use a square settings key, browse Factory → Init, edit A, toggle B, Copy, reopen the project.
5. Open an old beta.2 project: it should sound exactly as before (EQ and CLIP laws are kept per bank).

## 7 · Questions for R4N
1. **Publish?** Should 0.3.0-beta.1 be published to the R4N Launcher? Recreating `.github/r4n/release.json` with
   `{"version": "0.3.0-beta.1"}` makes CI publish it.
2. **Bandwidth convention.** Two more Pro-Q 4 renders of `piano_dry.wav` would confirm the new bell law beyond this
   one setting: +6 dB @ 2 kHz Q 2.0, and −6 dB @ 400 Hz Q 1.4, both Warm/Zero Latency, gain-Q interaction off.

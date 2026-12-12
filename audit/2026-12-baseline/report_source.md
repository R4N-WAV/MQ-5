---
title: MQ-5 — Baseline engineering brief
subtitle: R4N · analog-style five-band EQ with per-band PUMP / COMP / CLIP modules · audited commit fa737a0 (claude/elegant-pasteur-t7uffl) · source version 0.3.0-beta.2 · PDF r1 · 2026-12-11
status: PARTIAL — editor is Windows-only (project captures used); no FL Studio run; no listening verdict
footer: MQ-5_Baseline_0.3.0-beta.2_fa737a0 · R4N plugin baseline audit
---

## Producer summary (one page)

**What it is.** MQ-5 is a Windows x64 VST3 five-band EQ for FL Studio. Each band has a mode:
- **EQ**: bell; shelf or pass on B1/B5.
- **PUMP**: tempo-synced gain movement.
- **COMP/EXPAND**: band dynamics.
- **CLIP/DECLIP**: band saturation, or restoration of clipped peaks.

An always-on "line" adds analog colour: a magnetic transformer branch at the input and a loaded output valve. The DSP was written to a formal specification (`docs/spec/…Engineering_and_DSP_Data_Pack.md`, requirement R02: *"always-on, input-sensitive, restrained analog character"*).

**Where the sound comes from.** Everything is project code with no third-party DSP:
- Transformer: reduced magnetizing-branch model solved in closed form.
- Valve: 3/2-power law solved per sample.
- EQ: trapezoidal SVF filters plus matched bells and shelves (sound revision 1).
- Dynamics: detectors on a common analysis bus.
- CLIP: 16× oversampling with parallel corrections.

It uses the Steinberg VST3 SDK 3.8.1 directly (no JUCE) with a hand-written Win32 editor.

**Verified on this build (Linux, same source).**
- Unit suite: 72 cases / 2659 checks, 0 failed.
- Sine tests: all groups rendered.
- VST3 host test: 93 parameters, passed.
- Steinberg validator: 47/47.
- **Neutral (default / Init):** gain exactly 0.00 dB. There is a **residual 0.5-sample delay** after latency compensation (−3.75° at 1 kHz, so the null is only −23.7 dB), and H2 sits at −66 dB from the always-on line, as specified.
- **Preset recall:** factory preset *Init* renders identically to the default state. *Air Lift* differs as expected.
- Latency: 353 samples at 48 kHz.

**Main findings.**

| Area | Finding | Severity | Recommendation |
|---|---|---|---|
| Engine | Spec-driven, very heavily tested, traceable (TRACEABILITY.md, PHASE_LOG.md). | – | **Keep.** |
| Engine | Neutral is not a sample-exact pass: a 0.5-sample latency remainder plus intentional H2/H3 colour. Parallel use with a dry copy will comb slightly at high frequencies. | Low | Report the fractional latency correctly or align it to an integer. Keep the colour (by spec). |
| Engine | The project's own CPU question (OWNER_QUESTIONS Q1): five CLIP bands at 176.4/192 kHz miss the deadline on the test VM. | Medium | Owner decision, Q1. |
| Presets | All 8 factory presets are labelled "listening candidate, **not approved**". | Info | Approve or replace them before 1.0. |
| UI | Photoreal Win32 editor. Not capturable on Linux; the project's real-Windows captures are used here. The capture appears cropped at the right edge. | Info | Capture in FL at 100 % and 150 %. |

<div class="pagebreak"></div>

## 1. Identity and version ledger

| Item | Value | Source |
|---|---|---|
| Public name / descriptor | MQ-5 — five-band EQ, vendor R4N | `README.md`, moduleinfo |
| Internal names | CMake project `MQ5`; libs `mq5_math`, `mq5_dsp`, `mq5_engine`; launcher ID `r4n.mq5` | `CMakeLists.txt` |
| Repo / branch / commit | R4N-WAV/MQ-5 · `claude/elegant-pasteur-t7uffl` · **fa737a0** (2026-12-11). Branch contains all other branches. | git |
| Dirty | Clean | – |
| Source-declared version | `VERSION` = **0.3.0-beta.2** (CMake takes 0.3.0) | `VERSION`, `CMakeLists.txt:1-6` |
| Built here | 0.3.0 (VST3, Linux) | build |
| Published | v0.3.0-beta.2 **pre-release** from fa737a0. moduleinfo 0.3.0 / class version 0.3.0-beta.2. Manifest channel *beta*, buildId `r4n.mq5@0.3.0-beta.2+fa737a0c163f…`. Earlier: v0.1.0 (stable, with a Linux test zip), v0.2.0-beta.1/2, v0.3.0-beta.1. | GitHub releases; manifest |
| Installed / FL version | **Unknown** | – |
| Engine revision | "Sound revision" `kSoundRevCurrent = 1` (0.3.0 EQ/CLIP laws). Revision 0 = legacy beta.2 laws, kept for old sessions. | `src/engine/state.h:19-20` |
| UI design number | Palette "midnight" (OWNER_QUESTIONS Q2, resolved 2026-12-10); "re-lit photoreal" editor (8021a42). No numeric design ID: **untracked**. | docs, git |
| Screenshot | Project-supplied real-Windows captures at 8021a42. The editor code is identical at fa737a0 (only VERSION/docs/release notes differ). | `git diff --stat 8021a42 fa737a0` |
| PDF revision | r1 | – |

## 2. What the musician does

**Example.**
1. Insert MQ-5 on a bus.
2. B2 (200 Hz) EQ −3 dB.
3. B3 (400 Hz) in COMP at −25 % so the low-mids tighten only when loud.
4. B5 shelf +1.5 dB at 12 kHz.
5. B1 in PUMP at −5 dB per quarter note for sidechain-style movement synced to the FL tempo.
6. Auto Gain on to judge at equal loudness.
7. Save. A/B banks and the view are stored in the project.

**Global parameters (IDs).** Input (1), Output (2), Auto Gain (3), Bypass (4).

**Per band (ID = 1000 + 100·band + offset).**

| Offset | Parameter | Range / map | Default |
|---|---|---|---|
| 0 | Mode | EQ / PUMP / COMP / CLIP | EQ |
| 1 | Shape (B1, B5 only) | Pass / Shelf | Pass |
| 2 | Frequency | 10 Hz–24 kHz, expo | 70 / 200 / 400 / 3500 / 12000 Hz |
| 3 | Q | 0.2–5 | 0.70 |
| 4 | Slope (B1, B5) | 4 steps, dB/oct | index 1 |
| 5 | Channel | Stereo / L / R / M / S | Stereo |
| 6 | Band bypass | bool | off |
| 10 | EQ Gain | ±18 dB | 0 |
| 11 | Pump Depth | ±18 dB | 0 |
| 12 | Comp/Expand | ±100 % | 0 |
| 13 | Clip/Declip | ±100 % | 0 |
| 20–24 | Pump Rate, Timing, Attack, Release, Offset | 7 rates; 3 timings; % | 2, 0, 5, 75, 0 |
| 30 | Comp Makeup | −12…+18 dB | 0 |
| 40–41 | Clip Softness, Containment | 0–100 % | 50 / 50 |

That is 4 globals + 89 band parameters = **93** (confirmed by the host test).

**Presets.** 8 factory "listening candidates" (Init, Air Lift, Low-Mid Optical, Bass Clip, Detail, Quarter Pump, Repair 3k, Bus), stored as tagged binary records with a sound-revision tag. There are A/B banks. No MIDI.

## 3. What it was built on

| Layer | What | Evidence |
|---|---|---|
| Language | C++20 (CMake ≥ 3.25) | `CMakeLists.txt` |
| SDK | Steinberg **VST3 SDK v3.8.1_build_84** (MIT). No JUCE. | `build.yml:20`, `docs/DEPENDENCIES.md` |
| Editor | Hand-written **Win32** editor (`mq5_editor_win.cpp`) with photoreal bitmaps and a spectrum analyser (`src/view`) | code |
| Engine | `src/math`, `src/dsp`, `src/engine`; independent lab oracles in `lab/oracle` | README layout table |
| Spec | Master Prompt + Engineering & DSP Data Pack (`docs/spec/`) | – |
| Installer | NSIS (manifest family `nsis`, uninstall key "R4N MQ-5") | manifest |

```
cmake -S src/MQ-5 -B build/MQ-5 -G Ninja -DCMAKE_BUILD_TYPE=Release -DMQ5_BUILD_VST3=ON -DMQ5_VST3_SDK_DIR=deps/vst3sdk   # ok
mq5_unit                       # 72 cases, 2659 checks, 0 failed
mq5_sine_tests out/            # all groups rendered (06 global strip: Input +6 → +6.0 dB, Output −6 → −6.0 dB, Auto Gain holds)
mq5_vst3_host_test MQ-5.vst3   # controller exposes 93 parameters; PASSED (0 failures)
validator MQ-5.vst3            # 47 tests passed, 0 failed
mq5_render --gen sine:1000:0.5:3 … [--preset 0|1] --compensate   # neutral and preset checks
```

## 4. Signal path and actual module ordering

```dot
digraph G { rankdir=TB; nodesep=0.3; ranksep=0.26; node [shape=box, style="rounded,filled", fillcolor="#e9edf2", fontname="DejaVu Sans", fontsize=11]; edge [fontname="DejaVu Sans", fontsize=9];
in [label="Host input (stereo / mono) at F", fillcolor="#e8e8e8"];
sch [label="Per-sample scheduler: parameter events linked without allocation; frames at source time", fillcolor="#f6efe2"];
c0 [label="C0: raw history, bypass FIFO, DECLIP evidence → restored input (only if any band DECLIP > 0)"];
up [label="Line at R = 2F (halfband)"];
mag [label="Magnetic line input (always on): reduced reversible magnetizing branch, ω = 2π·35 Hz"];
g1 [label="Group 1: pass filters B1 HP / B5 LP (warm-started banks)"];
g2 [label="Group 2: static EQ — bells B2–B4, shelves B1/B5 (matched laws, sound rev 1)"];
bus [label="Common post-static analysis bus"];
g3 [label="Group 3: PUMP (tempo-synced) and COMP/EXPAND, in band order; COMP thickness = local valve correction"];
g4 [label="Group 4: CLIP — parallel band corrections at 16F from the post-dynamics bus; fixed PDC"];
g5 [label="Group 5: line output valve (always on): 3/2-power law, correction DC-blocked at 4 Hz"];
c3 [label="C3 output stage: Auto Gain (K-weighted, linked) · Output · audition fades · global bypass (5 ms)"];
out [label="Host output (latency 353 @ 48 kHz)", fillcolor="#e8e8e8"];
in -> sch -> c0 -> up -> mag -> g1 -> g2 -> bus -> g3 -> g4 -> g5 -> c3 -> out;
}
```
<p class="foot">Figure 1 — Actual order traced from <code>src/engine/engine_line.cpp</code>: scheduler L18-90, C0 L95-180, line L292-698 (magnetic L355-358, Groups 1–5 L394, L461, L479, L582, L695), C3 L218-290. The order is fixed; band modes select which group a band takes part in.</p>

| Stage | Role | File / symbol | Implementation | Provenance | Confidence |
|---|---|---|---|---|---|
| VST3 wrapper | params, state, bus | `src/vst3/mq5_processor.cpp`, `mq5_controller.cpp` | SDK classes | Framework primitive | High |
| Scheduler | sample-accurate automation | `engine_line.cpp:18-90` | per-sample event linking | Project-specific | High |
| DECLIP | restores clipped peaks | `src/dsp/declip.h` | evidence detection + reconstruction | Project-specific | Medium |
| Magnetic line | low-end "iron" colour | `src/dsp/magnetic.h` (D03.2) | closed-form root of (1+h)u + hβu³ = c; Newton oracle in the lab | Project-specific algorithm (spec-derived) | High |
| Filters / EQ | 5 bands | `src/dsp/svf.h`, `eq.h` | trapezoidal SVF (prewarped), matched bell/shelf (rev 1) | Custom composition (published methods) | High |
| PUMP | tempo gain modulation | `src/dsp/pump.h`, `pumpGainDb` | host BPM-synced envelope | Project-specific | High |
| COMP/EXPAND | band dynamics | `src/dsp/dynamics.h` | linked detector on the analysis bus | Custom | High |
| CLIP | band saturation | `src/dsp/clip.h`, `clip_stage.h`, `halfband.h` | 16F nested oversampling, parallel corrections | Custom | High |
| Output valve | line colour | `src/dsp/valve.h` (D03.3) | solve p + ρ(p^1.5 − 1) = 1 + s·x | Project-specific | High |
| Auto Gain | loudness match | `C3`, `src/dsp/kweight.h` | K-weighted stereo-linked power, 10 ms ticks | Standard method, project code | High |

**What creates the "analog" colour.** The magnetic input branch and the output valve. They are always on and are bypassed only by the internal diagnostic `linearizeLine`. The COMP "thickness" valve and CLIP add colour only when those modes are used.

## 5. Actual UI

<figure><img src="../../src/MQ-5/docs/v0.3.0-beta.1/editor_photoreal_live.png"><figcaption>Figure 2 — <b>Project-supplied</b> real-Windows capture (<code>docs/v0.3.0-beta.1/editor_photoreal_live.png</code>, committed 8021a42 "real-Windows captures of the re-lit editor", 2026-12-11). Editor code is identical to the audited fa737a0. Host/harness: the project's Windows editor test on CI (exact harness and scaling not recorded in the commit). It shows the Init* preset with extreme band values. The right edge appears cropped. Not captured by this audit.</figcaption></figure>

<figure><img src="../../src/MQ-5/docs/v0.3.0-beta.1/editor_photoreal_modes.png" style="max-width:85%"><figcaption>Figure 3 — Project-supplied capture of band modes (same commit and provenance as Figure 2).</figcaption></figure>

**Missing (capture steps).** Install 0.3.0-beta.2 via the launcher or setup. In FL Studio, insert MQ-5 and capture the full editor at 100 % and 150 % plugin scaling, plus the compact view, the settings overlay and the preset menu. Record the FL version and Windows display scaling.

## 6. Engineering status

| Topic | Status | Evidence |
|---|---|---|
| State | Tagged binary records: banks A/B, active bank, view, sound revision, view size; presets: meta / sound / revision | `src/engine/state.cpp:11-200` |
| Identity | Processor CID `C81D6B2B35804301B1F215EBB9BF5C93`, controller `0FA5229EE14E4434B8250139C8FE90F3`; categories Fx\|EQ | moduleinfo |
| Latency | 353 samples @ 48 kHz (mq5_render). Residual fractional delay 0.5 sample measured. | `out/MQ-5/n/` |
| Neutral | Gain 0.000 dB; H2 −66 dB, H3 −95 dB @ 1 kHz, −6 dBFS peak; null −23.7 dB (phase −3.75° @ 1 kHz) | this audit |
| Preset recall | Init == default (identical render); Air Lift changes the response | this audit |
| Tests | 2659 unit checks; sine tests; host test; validator (all pass here). CI additionally runs mingw/MSVC builds and editor tests. | `out/MQ-5/*.log` |
| CPU | Project bench: neutral 274 µs mean per 512-sample callback (v0.1.0); 5 × CLIP at 192 kHz exceeds the deadline (Q1) | `docs/RELEASE_v0.1.0.md`, OWNER_QUESTIONS |

**Rename must preserve.**
- Processor and controller CIDs.
- All 93 numeric parameter IDs.
- The state tag layout and the sound-revision mechanism (old sessions keep the rev-0 laws).
- Launcher ID `r4n.mq5` and NSIS uninstall key "R4N MQ-5".
- The VST3 bundle `MQ-5.vst3`: renaming it needs an installer step that removes the old bundle.

## 7. Decision page

| Track | Finding | Severity | Next action |
|---|---|---|---|
| **Naming** | "MQ-5" is consistent across code, binary and manifest. The beta suffix appears only in the class version string. | Low | Rename display strings only; keep the CIDs and IDs. |
| **UI** | Photoreal Win32 editor; only project captures exist; possible right-edge crop. | Low | Verify in FL. |
| **Engine** | Specified, traceable, heavily tested. Neutral has a 0.5-sample offset. | Low | **Keep.** **Tune**: fix the latency rounding (a narrow, measurable change). Acceptance: null ≤ −80 dB at 1 kHz after compensation, with the line linearised. |

**FL Studio listening test (≈15 min).**
1. Insert neutral MQ-5 on a mix bus and A/B against bypass at equal level. Listen for the line colour on bass.
2. Stack three instances: does the colour accumulate pleasantly or turn muddy?
3. B3 COMP −25 % on a vocal bus.
4. B1 PUMP −5 dB, quarter note, at 140 BPM.
5. B4 DECLIP on a clipped drum loop.
6. Load each of the 8 factory presets and mark approve or reject.

**Pending owner decisions.**
1. Q1: CPU at high sample rates (CLIP 16F).
2. Q6: publish 0.3.0 and the EQ bandwidth convention.
3. Approve the factory presets.
4. Is the always-on colour acceptable at "neutral"?

## 8. Evidence index

| Claim | Evidence (fa737a0) | Kind |
|---|---|---|
| Module order | `src/engine/engine_line.cpp` L95-698 | Verified (code) |
| Always-on colour by spec | `docs/spec/MQ-5_v0.1.0_Claude_Code_Master_Prompt.md:13,70` | Verified (document) |
| Neutral gain / H2 / fractional delay | `work/out/MQ-5/n/` renders + analysis (this audit) | Verified (this build) |
| Preset recall | same | Verified |
| Tests pass | `work/out/MQ-5/{unit,sine,host_test,validator}.log` | Verified (Linux) |
| 93 parameters | `host_test.log`; `mq5_render --list` | Verified |
| UI images | repo captures at 8021a42 | Project-supplied, not re-captured |
| CPU at 192 kHz | `docs/OWNER_QUESTIONS.md` Q1 | Project-reported |
| FL behaviour | – | Unknown |

# MQ-5 0.3.0-beta.1 · First milestone: the conventional EQ

Master Prompt Phase 1 report. All numbers come from commands in this repository; each section names its fixture.
Measurements run on a Linux container (4 vCPU Xeon VM), not on R4N's i5-11600K, and not inside FL Studio.

## 0 · Which build R4N tested (Phase 0)

| Item | Finding | Evidence |
|---|---|---|
| Tested insert | Behaves exactly like the **0.2.0-beta.2 engine** (tag `v0.2.0-beta.2`, commit 7017d26). Below 1 kHz, R4N's FL render and a headless beta.2 render of the same dry file agree to 0.001 dB / 0.1°, with no lag. Above 5 kHz FL's export differs slightly from both MQ-5 and the dry file (+0.2 dB at 10 kHz, +0.9 dB at 20 kHz, coherence < 1). The Pro-Q 4 render shows the same kind of deviation, so it is in the FL export path, not MQ-5. The binary hash and version string of the installed copy are **unverified**: no access to the owner's machine. | `lab/listening/compare_renders.py`, diagnosis in this file §1 |
| beta.2 identity | VST3 class IDs unchanged (`src/vst3/mq5_ids.h`), 93 parameters, IDs per `src/engine/params.h`. State schema 1 (MQ5S) with records A/B/active/view. EQ (bells, shelves, pass filters) runs at **R = 2F** (internal 2× line), CLIP at 16F, latency D = 353 samples at 48 kHz (unchanged in 0.3.0). | `src/math/core.h`, T02 test |
| Frozen comparator | `git worktree` of `v0.2.0-beta.2` built separately (`/home/user/mq5-beta2`, not committed) for renders and benchmarks; a real beta.2 project state and user preset are frozen as fixtures. | `lab/fixtures/beta2_project_state.mq5s` (sha256 f4984668…), `beta2_user_preset.mq5p` (sha256 4a6b1902…) |
| Supplied audio | `piano_dry.wav` 48 kHz float32 stereo 345 000 frames; MQ-5 render 301 364 frames; Pro-Q 4 render 298 364 frames. FL delay compensation intact: both renders align with the dry file within 0.4 samples. | `lab/listening/analyze_owner_renders.py` |

## 1 · Why MQ-5 sounded nasal, phasey and dull next to Pro-Q 4 (S1)

Transfer functions measured from R4N's three files (H1 estimator, 32 768-point Welch, coherence ≥ .99 from 30 Hz to 5 kHz):

| | Best-fit analog bell | −9 dB (half-depth) points | gain at 100 / 150 / 300 / 400 Hz | non-linear residual |
|---|---|---|---|---|
| MQ-5 beta.2 | Q **0.900** (= the beta.2 proportional law, Qe .9007), −18.01 dB, fit RMS .078 dB | 117 / 340 Hz | −6.95 / −12.93 / −10.91 / −6.94 dB | −40.9 dB |
| Pro-Q 4 (Warm, Zero Latency) | Q **0.493** (≈ 0.7/√2), −18.00 dB, +0.56 dB level offset, fit RMS .073 dB | 85 / 472 Hz | −10.43 / −15.21 / −13.83 / −10.44 dB | −48.8 dB |

* **Bandwidth is the cause.** At the same knob labels MQ-5 left about **3.5 dB more at 100 Hz and at 350–500 Hz**, the nasal region. The centre depth was identical.
* **Phase is not a defect.** Each plugin's phase matches the minimum-phase response of its own curve to 0.5° RMS (MQ-5) / 0.7° (Pro-Q) after delay removal. There is no extra all-pass, comb or PDC error. "Phasey" is the narrower curve's steeper phase swing (−46° vs −32° at 150 Hz).
* **Colour is secondary.** MQ-5's always-on line adds a −41 dB residual, Pro-Q Warm −49 dB. This was left unchanged (D4: a coloration change needs its own preference test).

## 2 · Candidates and the chosen voicing

Score = RMS / max dB of the shape against the Pro-Q render over 60–700 Hz, centre and depth fixed (`lab/listening/bell_law_candidates.py`):

| Bell law at −18 dB, Q 0.7 | Qe | RMS | max | Outcome |
|---|---:|---:|---:|---|
| beta.2: Qe = q + .32 q (1−(q−.2)/4.8)(d/18)² | .9007 | 3.39 dB | 4.06 dB | legacy, kept for old sessions |
| pack candidate β = .16 | .8003 | 2.74 | 3.29 | rejected (fails ≤ .25 dB) |
| pack candidate β = 0 (fixed physical Q) | .7000 | 1.99 | 2.45 | rejected (fails ≤ .25 dB) |
| **0.3.0: Qe = q / √2, sign-symmetric, no gain interaction** | **.4950** | **.045** | **.178** | **new instances, Init, factory presets** |

Through the real engine on the actual piano file (headless render, same dry WAV): 100 / 200 / 400 Hz = **−10.93 / −18.00 / −10.99 dB**, shape vs Pro-Q **.054 dB RMS** (max .26 dB). See `eq_owner_case_200Hz.png`.

Boost and cut stay exact complex reciprocals (worst |H(+d)H(−d) − 1| = 8.6e-15). The law is calibrated on one owner reference point. **Open question for R4N:** two more Pro-Q renders, for example +6 dB @ 2 kHz Q 2 and −6 dB @ 400 Hz Q 1.4, would show whether the reference's bandwidth convention is constant across gain and Q. Shelves keep their beta.2 shape law: there is no evidence about them.

## 3 · Top-octave accuracy (D3.3, at the existing 2× clock)

Slope-matched minimum-phase factorization (guarded form) feeding the existing two-state cell in state-increment form. No added latency, filter order or oversampling. Worst magnitude error against the analog target, 20 Hz–20 kHz, 8 centres × 5 Q × 6 gains (`mq5_unit --filter EQ1`):

| Host rate (EQ at 2F) | Bells: centre-prewarped → **0.3.0** | Shelves: centre-prewarped → **0.3.0** |
|---|---|---|
| 44.1 kHz | 2.191 dB → **.069 dB** | 1.234 dB → **.041 dB** |
| 48 kHz | 1.825 dB → **.048 dB** | 1.025 dB → **.028 dB** |
| 96 kHz | .433 dB → **.003 dB** | .241 dB → **.002 dB** |

The pack's reference case reproduces exactly: on the 12 kHz +12 dB Q .7 bell at 48 kHz/2× the worst error is 1.07311 → .03059 dB, and the gain at 18 kHz is 7.25 → 8.12 dB. With b = 0 the descriptor reproduces beta.2's filters to 1.8e-15, which is how rev 0 keeps legacy sessions identical.

## 4 · Precision, motion, pass filters (EQ2 / EQ3)

| Check | Result | Fixture |
|---|---|---|
| Section vs its own digital law, 10 Hz…12 kHz, R up to 384 kHz, ±0.1 dB gains | 4.5e-7 dB, 6.1e-6° | EQ2 |
| Centre gain, ±.01…18 dB | ≤ 5.5e-12 dB | EQ2 |
| Moving F/Q/gain, 4096 vs 32 vs irregular 1/7/64/513/3 blocks | **bit-identical** | EQ3 |
| 35 Hz HP 12 → 24 dB/oct on a held bass, extra error vs warmed blend | **−147 dBFS** (beta.2 cold start −16.2 dBFS; pack −14.64) | EQ3 |
| 6 → 18 dB/oct | −151 dBFS | EQ3 |
| Display curve vs measured engine response (with converters) | within .05 dB to 20 kHz | T15 |
| Old beta.2 project: rev 0 recall | 100 Hz through its saved cut −6.99 dB (beta.2 −6.95); rev 1 −10.98 dB | ST6 |

## 5 · Cost, latency, recall

* Latency: unchanged (353 @ 48 kHz; the EQ runs inside the existing 2× line).
* CPU: see `REPORT.md` §CPU (beta.2 vs 0.3.0, ABBA on this VM).
* Recall (D3.7): the per-bank sound revision is an optional state record. Beta.2 readers skip it, and its absence means legacy laws. User presets saved by beta.2 also recall rev 0. New instances, Init and factory presets use rev 1. A/B with one legacy bank and one new bank is supported (revision per bank).

## 6 · Pending

* **EQ5 (owner listening)**: pending. The four D3.8 listening pairs are prepared as render commands in `REPORT.md`, but no stems other than the piano were supplied.
* EQ4: parallel 50 % sums inside FL, mono sums after M/S, and CPU on the i5-11600K need R4N's machine.

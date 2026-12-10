# Requirement traceability (live copy of Master Prompt §5)

Status: pending · verified · failed · blocked. Only **verified** means complete.
Owner status column records R4N sign-off; "—" means not yet requested.

| ID | Requirement | Spec | Phase | Status | Evidence / result link | Owner | Rev |
|---|---|---|---|---|---|---|---|
| R01 | Identity, version, independent engine | D01,11,12 | 0–5,8 | **partial**: headless engine verified; Linux VST3 moduleinfo shows R4N / MQ-5 / 0.1.0 / Fx|EQ / permanent CIDs; validator 537/537; Windows binary pending | `lab/results/vst3_validator_linux.txt` | — | Phase 5 |
| R02 | Analog warmth and bass definition | D03,17 | 1–4,7 | **partial**: T03 circuit residual verified; stack plots logged; listening pending | `docs/PHASE_LOG.md` T03 | listening pending | Phase 2 |
| R03 | Musical EQ and edge filters | D04 | 1–4 | **verified (primitives)**: T01 response, resonance, reciprocal, slopes | T01 | — | Phase 2 |
| R04 | Four modes and center | D01,10 | 2–5 | **verified (engine)**: T02 centre bit-identical, stored amounts per mode, pass retained | T02 | — | Phase 3 |
| R05 | Channel selection and overlap | D05 | 2–4 | **verified (engine)**: T04 leak 0, dual mono, coincident overlap | T04 | — | Phase 3 |
| R06 | Tempo PUMP | D06,12 | 2–5 | **partial**: engine timeline exact (T05); host T13 pending | T05 | — | Phase 3 |
| R07 | Optical compression | D07 | 2–4,7 | **partial**: primitive memory verified | T06 | listening pending | Phase 2 |
| R08 | EXPAND | D07 | 2–4,7 | **partial**: T07 objective checks pass | T07 | listening pending | Phase 3 |
| R09 | CLIP | D08 | 2–4,7 | **partial**: knee, ADAA, converters, 30-sample latency, −103.65 dBc hard case | T08 | listening pending | Phase 2 |
| R10 | DECLIP | D02,09,17 | 1–5,7 | **partial**: detector/bridge, D17 reproduction, negative suite | T09 | listening pending | Phase 2 |
| R11 | Solo, Delta, band bypass | D05,14 | 3,6 | **partial**: engine audition (Solo/LOCAL Δ, 5 ms fades) and band bypass implemented; overlay UI pending | T11 smoke | — | Phase 3 |
| R12 | Input, Output, Auto Gain, bypass | D02,12 | 3–5 | **partial**: bit-exact bypass, latency D verified; Auto Gain implemented, dedicated stability test pending | T02, P00 | — | Phase 3 |
| R13 | Presets, A/B, automation, state | D10–12 | 3–7 | **partial**: MQ5S state, fuzz, 7 factory listening candidates, atomic save; A/B UI pending | T10, T11, T13 | presets need listening | Phase 3 |
| R14 | Default analyzer, compact use | D10,13,14 | 5–7 | **partial**: defaults visible ±6 in state; hidden view cannot affect DSP or produce analyzer frames (T14 engine); editor pending | T14, T11 | — | Phase 6 |
| R15 | Visualization truth, metering | D13 | 6–7 | **partial**: analyzer calibration and passive EQ curve truth verified (T15 objective); rendering/frame pacing pending | T15 | — | Phase 6 |
| R16 | Hardware appearance | D14 | 6–7 | **pending owner**: Blender source + four palette studies rendered; awaiting palette choice (Q2) | `docs/ui_proposals/` | palette pending | Phase 6 |
| R17 | CPU, numerics, stability | D11,15,16 | 2–7 | **partial**: numerics, stability, equivalence verified; CPU over provisional shares on test VM, deadline failures at 192 kHz max CLIP (owner CPU + Q1 pending) | T08 sweep, T10–T12, bench | Q1 | Phase 4 |
| R18 | FL Studio and delivery | D12,16 | 5–8 | **blocked** for Windows/FL; Linux VST3 validator + host boundary test verified | `lab/results/vst3_*_linux.txt` | — | Phase 5 |

## Test status

| Test | Status | Notes |
|---|---|---|
| T01 | verified (primitive level) | engine-level linearized cell impulses pending Phase 3 |
| T02 | verified (engine) | latency, bypass, centre, pass |
| T03 | verified (primitive level) | owner comparison pending |
| T04 | verified (engine) | |
| T05 | verified (engine) | host transport T13 pending |
| T06 | verified (objective) | listening pending |
| T07 | verified (objective) | listening pending |
| T08 | verified (objective) | sweep: alias ≤ −97.3 dBc, harmonics ≤ 0.08 dB, oracle 64×/128× converged |
| T09 | verified (objective) | recordings/confusion table pending |
| T10 | verified | |
| T11 | verified | ASan/UBSan clean |
| T12 | partial | standalone measured (provisional VM); deadline failure 192 kHz max CLIP; target-host run pending |
| T13 | partial | validator 537/537 and host boundary test pass on Linux build; FL Studio/Windows blocked |
| T14 | partial | engine view-independence verified; editor/host portion blocked |
| T15 | partial | objective analyzer/curve truth verified; screenshots/frame pacing blocked; palette sign-off pending |
| T16 | blocked | owner listening |

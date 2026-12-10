# Requirement traceability (live copy of Master Prompt §5)

Status: pending · verified · failed · blocked. Only **verified** means complete.
Owner status column records R4N sign-off; "—" means not yet requested.

| ID | Requirement | Spec | Phase | Status | Evidence / result link | Owner | Rev |
|---|---|---|---|---|---|---|---|
| R01 | Identity, version, independent engine | D01,11,12 | 0–5,8 | **partial**: headless engine build verified; T13 pending | `CMakeLists.txt`, `docs/INVENTORY.md` | — | Phase 2 |
| R02 | Analog warmth and bass definition | D03,17 | 1–4,7 | **partial**: T03 circuit residual verified; stack plots logged; listening pending | `docs/PHASE_LOG.md` T03 | listening pending | Phase 2 |
| R03 | Musical EQ and edge filters | D04 | 1–4 | **verified (primitives)**: T01 response, resonance, reciprocal, slopes | T01 | — | Phase 2 |
| R04 | Four modes and center | D01,10 | 2–5 | pending (engine) | — | — | — |
| R05 | Channel selection and overlap | D05 | 2–4 | pending (engine) | — | — | — |
| R06 | Tempo PUMP | D06,12 | 2–5 | **partial**: envelope T05 verified; host timeline pending | T05 | — | Phase 2 |
| R07 | Optical compression | D07 | 2–4,7 | **partial**: primitive memory verified | T06 | listening pending | Phase 2 |
| R08 | EXPAND | D07 | 2–4,7 | pending | — | listening pending | — |
| R09 | CLIP | D08 | 2–4,7 | **partial**: knee, ADAA, converters, 30-sample latency, −103.65 dBc hard case | T08 | listening pending | Phase 2 |
| R10 | DECLIP | D02,09,17 | 1–5,7 | **partial**: detector/bridge, D17 reproduction, negative suite | T09 | listening pending | Phase 2 |
| R11 | Solo, Delta, band bypass | D05,14 | 3,6 | pending | — | — | — |
| R12 | Input, Output, Auto Gain, bypass | D02,12 | 3–5 | **partial**: K-weighting coefficients verified | P00 | — | Phase 2 |
| R13 | Presets, A/B, automation, state | D10–12 | 3–7 | **partial**: parameter maps round trip 2.2e-16 | P00 | — | Phase 2 |
| R14 | Default analyzer, compact use | D10,13,14 | 5–7 | pending | — | — | — |
| R15 | Visualization truth, metering | D13 | 6–7 | pending | — | — | — |
| R16 | Hardware appearance | D14 | 6–7 | blocked (Blender not available; palette decision owner) | — | palette pending | — |
| R17 | CPU, numerics, stability | D11,15,16 | 2–7 | pending | — | — | — |
| R18 | FL Studio and delivery | D12,16 | 5–8 | blocked (no Windows/FL in this environment) | — | — | — |

## Test status

| Test | Status | Notes |
|---|---|---|
| T01 | verified (primitive level) | engine-level linearized cell impulses pending Phase 3 |
| T02 | pending | needs engine |
| T03 | verified (primitive level) | owner comparison pending |
| T04 | pending | |
| T05 | partial | envelope verified; transport timeline pending |
| T06 | partial | primitive verified; engine step traces pending |
| T07 | pending | |
| T08 | partial | primitives + nested stage verified; 64×/128× sweep pending |
| T09 | partial | detector/bridge verified; routing/weighting pending |
| T10–T12 | pending | |
| T13 | blocked | Windows host |
| T14–T15 | pending / blocked | interface |
| T16 | blocked | owner listening |

# R4N MQ-5 v0.1.0 | Claude Code Master Prompt

**Start here.** Act as the lead implementation engineer for R4N. Read this entire file and `MQ-5_v0.1.0_Engineering_and_DSP_Data_Pack.md` before changing code. The owner has approved the product brief. Treat these documents together as the implementation contract. D01–D18 below denote the matching numbered sections of the Data Pack. T01–T16 are its tests. The product name may change later. Keep identifiers and stored state stable.

## 1 · Mission

Deliver a functioning Windows x64 VST3 audio effect called **MQ-5**, vendor **R4N**, release **0.1.0**. Primary host FL Studio. Engineer the custom, standalone DSP engine first. Verify it before full integration. Build the VST3 around it, then the interface and delivery package. A development version includes the complete approved workflow. Prioritize sound quality, stability, efficient execution and exact user interaction. Keep a log of remaining listening and aesthetic decisions for R4N.

**The analyzer is visible by default at ±6 dB.** Hiding the complete upper section is optional. New instances must never inherit another instance's hidden state. A saved project can reopen its own compact view. Do not let sound presets silently hide the graph. Make the frequency controls physical and keep the analyzer view-only. Require both expanded and compact host screenshots.

### 1.1 Mandatory behavior

1. Always-on, input-sensitive, restrained analog character when processing is enabled. Low-end definition, controlled harmonics, natural density, broad musical equalization and smooth high frequencies. No Analog knob. Global bypass returns the aligned raw input. No generated hum or hiss.
2. Five columns, one mode per column, independent route and settings. B1 low shelf or high-pass. B2–4 bells. B5 high shelf or low-pass. HP/LP stays active while creative processing operates around cutoff. Slopes 6/12/18/24 dB per octave, resonance where physically meaningful.
3. Physical rows in order are Amount, Frequency and Q. Use mode selection and a contextual settings button per band. In the overlays only, provide Stereo/Mid/Side/Left/Right routing, Solo, Delta, individual bypass and detailed meters. Keep creative controls accessible in compact mode.
4. EQ left/right means cut/boost. PUMP left/right means synchronized attenuation/lift. COMP left means optical compression, right means EXPAND for fine detail. CLIP left means hard-to-soft variable clipping, right means DECLIP restoration. Four selectors total. No separate expansion selector. Use dB for EQ and PUMP, labeled intensity for the other two. At center no selected creative contribution, including stored makeup or pending reconstruction.
5. A creative curve selects intensity and region. A 400 Hz compression request must not leave a 400 Hz EQ cut when reduction is idle. Retain deliberate HP/LP and global line behavior. Store separate amounts by mode. No additional stacking within a band.
6. PUMP is tempo only, one envelope with attack, release, straight, dotted and triplet timing and offset. COMP uses program-dependent optical memory, thickness and makeup. EXPAND targets low-level texture, air and articulation with noise and harshness control. CLIP includes continuously adjustable softness and containment. DECLIP estimates lost information from incoming evidence with a confidence gate. Never promise perfect reconstruction.
7. Input, Output, Auto Gain, global bypass, A/B, compact digital input/output peak metering, initialize, presets, favorites and analyzer controls. Include a small curated set and user saving. Seek owner listening before calling factory sounds approved.
8. Realistic Blender-rendered knobs and materials. Use the owner's layout sketch and CL-1B knob crop per D14. Pro-Q 4 informs display clarity and overlay behavior. Conventional EQ stays monochrome. Color belongs to active creative visualization. Do not import another product's graphics, logo, code or skin.

## 2 · Authority and working rules

- **Must** means a product requirement or release gate. **Baseline** means implement and measure the supplied method first. **Experiment** means run a comparison and retain evidence. The Data Pack specifies baselines and tests. Evidence-backed tuning within the approved sound and workflow is expected.
- Correct recoverable issues independently. If an algorithm fails, isolate the earliest mismatch, build a failing fixture, compare credible alternatives and retest. Preserve prior useful work. Do not silently remove modes, downgrade fidelity, restrict automation or mark a placeholder complete.
- Ask R4N when measured evidence would require changing approved behavior, a material latency difference, a new user action, incompatible state or a major sound tradeoff. Show the conflict, evidence and recommended resolution. The palette decision in Phase 6 belongs to R4N. Proceed with other independent work while awaiting it.
- Keep defining DSP in original, auditable C++. Standard infrastructure for the host, platform, UI, math and justified FFT use is allowed. Document license, pinned revision and purpose for each dependency. No external compressor, EQ, clipper, restoration service or generic effects chain as a stand-in.
- Use controlled test signals and recordings authorized for the evaluation. Use repeatable input, measured level matching and blinded evaluation. Separate reference calculations, builds, standalone tests, actual host results and owner judgments. Do not infer listening or host success from compilation.
- Preserve unrelated files and the user's existing installation. Inspect the actual repository before proposing layout changes. Do not publish, push or overwrite a live copy without appropriate authorization.

## 3 · Execution sequence

For every phase record commit, compiler, environment, commands, relevant test IDs, failing fixtures, measured results and unresolved limitations. Maintain a live copy of the matrix in §5 in the project. Status values are pending, verified, failed and blocked. Only verified entries may be reported as complete. Engineering development can continue after the independent objective gate with listening explicitly pending.

| Phase | Dependencies and required work | Data Pack | Output and gate |
|---|---|---|---|
| 0 · Prepare | Read both documents, inspect repository, policies, original images, build system, host tools, SDK and license availability. Pin revisions and define IDs. | D01, D10–12, D14, D18 | Reproducible build presets, inventory, checklist and empty test runner. Record missing resources without asserting access. |
| 1 · Reference math | After 0, reproduce D17, derive independent responses, build dimensional circuit oracle and high-rate nonlinear reference. Establish deterministic inputs, timing and tolerances. | D02–04, D07–09, D16–18 | Equations, golden vectors and discrepancy report. Match probe scope, investigate numerical deviations. |
| 2 · Primitives | After 1, implement cells, route projections, magnetic and loaded valve solvers, knee integrals, photoresistor states, timing, FIR stages and bridge detector. | D03–09 | Unit fixtures including overload, identity, phase, rail evidence and branch edges. Pass applicable T01–09 before composition. |
| 3 · Engine | After 2, assemble logical source-time pipeline, per-mode memories, shared detectors, overlap, monitors, fades, auto gain, PDC and standalone harness. | D02, D05–12 | Executable headless renderer and fixture generator. All features callable without a DAW. Exercise T01–11. |
| 4 · Validate and optimize | After 3, compare scalar and optimized versions, stress rates, automation, restoration, idle DSP, presets, simultaneous instances and CPU tails. | D15–17 | Objective engine gate below. Preserve reports, measured limitations and unresolved subjective review. |
| 5 · VST3 | Only after 4. Configure buses, normalized queues, transport, state and latency, package and validate. Test host scanning, recall and export. | D10–12, D16 | Working VST3 and validator log. Run T13. Identify unavailable FL tests explicitly. |
| 6 · Interface | After 5, implement the hardware and analyzer. Produce four material proposals. Request owner selection before final finish. | D13–14 | Blender source and repeatable export, real screenshots, interactions, visual comparison, T14–15. |
| 7 · Product validation | After 5–6, rerun integrated suite, host projects, multi-instance benchmarks, state fuzz, long soak, UI lifetime and controlled listening. | D12–17 | Full evidence matrix T01–16. Fix and rerun regressions. No unsupported release claim. |
| 8 · Delivery | After 7, clean Release build, verify class IDs, vendor, version and tested binary SHA-256. | D12, D15–16 | Installable artifact, reproducible build, results, rollback, owner evaluation plan and limitations. Distinguish test build from approved release. |

### 3.1 Engine acceptance gate

Do not start full VST3 integration until all applicable standalone tests T01–T11 pass, the standalone portion of T12 has measured results, and all seven functions work through the independent harness. Benchmarks on a different CPU are provisional. Include realistic ordinary and maximum workloads. Resolve confirmed numerical failures, real-time violations, crashes and reproducible deadline failures. If the only remaining gaps require the target host or R4N's ears, state those gaps and keep the affected final gates open. Early SDK feasibility checks and visual prototypes are permitted. No wrapper-first substitution.

### 3.2 First decisions to verify

- Start with the D03 reduced magnetic circuit and .04 output valve return. Compare .12, linear reference, and a more detailed model if justified. Check cumulative harmonic buildup. Record the actual effect at matched levels. Do not hardcode unreviewed gain boosts to imitate weight.
- Use the fixed, host-reported D02 delay as the first solution to positive CLIP automation. At 48 kHz it is 353 samples. Verify physically and test a shorter solution as specified. Never change PDC per knob tick. Keep raw history even while CLIP is idle.
- Compare known damage with automatically detected damage. The 50 Hz example in D17 had known rail membership. Passing that demonstration does not establish restoration on recordings. Never fake DECLIP by adding treble, expanding transients or applying inverse saturation indiscriminately.
- Verify D08 nested conversion and measured amplitude bias before tuning CPU. Cache only mathematically equivalent work. Keep an oracle target for every optimized path. No automatic low quality mode.
- Verify a new instance shows the graph, and an editor that is closed or compact cannot require analyzer computation. Reject an implementation whose gain, timing or seeded output changes when hidden.

## 4 · Interface review packet

Use R1 `image.png` and R2 `image(1).png` as specified in D14. Retain five physical columns, all 15 knobs and the compact mode. First submit four same-camera, same-geometry material directions. Include neutral and moving states, knob closeups, one translucent settings overlay and expanded/compact comparison. Ask for palette choice and record it. If originals are temporarily unavailable build against D14 dimensions and request the originals only for reference sign-off. After selection compare actual rendered host output to that direction at several OS scales. Fix reflection, labeling, center alignment, texture, shadow, resize and frame-pacing defects. The main hardware must remain operable without the display. Show only input/output summary metering on the panel.

## 5 · Requirement traceability

The Data Pack test definitions include methods and numeric thresholds. Add a result link, owner status and revision to each row when executing.

| ID | Requirement | Specification | Phase | Verification and pass condition |
|---|---|---|---|---|
| R01 | Identity, version and independent engine | D01,11,12 | 0–5,8 | Headless build without SDK or GUI, T13 verified vendor, class IDs, bundle and version |
| R02 | Analog warmth and bass definition | D03,17 | 1–4,7 | T03,16 circuit residual, stack plots and owner preference |
| R03 | Musical EQ and edge filters | D04 | 1–4 | T01 response, resonance, reciprocal and slope fixtures |
| R04 | Four modes and center | D01,10 | 2–5 | T02,10 all signs, stored settings, no hidden cut, pass retained |
| R05 | Channel selection and overlap | D05 | 2–4 | T04 projection, anti-phase and overlap tests |
| R06 | Tempo PUMP | D06,12 | 2–5 | T05,13 beat, loops, export, no sidechain |
| R07 | Optical compression | D07 | 2–4,7 | T06,16 exposure memory, makeup, reduction and listening |
| R08 | EXPAND | D07 | 2–4,7 | T07,16 texture without unacceptable hiss |
| R09 | CLIP | D08 | 2–4,7 | T08 softness continuity, folded energy and containment |
| R10 | DECLIP | D02,09,17 | 1–5,7 | T09,13 independent detection, missed-case report, latency |
| R11 | Solo, Delta and band bypass | D05,14 | 3,6 | T02,14 overlay only, local alignment, release on close |
| R12 | Input, Output, automatic match and global bypass | D02,12 | 3–5 | T02,10,13 matched timing, stable trim and raw bypass |
| R13 | Presets, A/B, automation and state | D10–12 | 3–7 | T10,11,13 recall, independent amounts, user data, curated set |
| R14 | Default analyzer and optional compact use | D10,13,14 | 5–7 | T14 visible ±6 on fresh instance, every control usable hidden |
| R15 | Visualization truth and metering | D13 | 6–7 | T14,15 passive EQ, creative overlays, measured frame pacing |
| R16 | Hardware appearance | D14 | 6–7 | T15 Blender source, owner palette and screenshot review |
| R17 | CPU, numerical quality and stability | D11,15,16 | 2–7 | T10–12 no RT violations, verified optimization, hardware report |
| R18 | FL Studio and delivery | D12,16 | 5–8 | T13,16 validator, tested host, reopen, export, binary hash, owner review |

## 6 · Delivery message to R4N

State the exact repository revision, artifact location, version, build hash, toolchain and commands. Summarize implemented features against the matrix, measured latency, CPU distributions, active project conditions, sample rates, analyzer rates and known limitations. Attach evidence for tests actually run. Identify any tests you could not run and the reason. Include the shortest practical owner evaluation sequence below.

1. Insert neutral MQ-5, confirm expanded ±6 display, compare level-matched bypass and evaluate bass on one and several instances.
2. Select 400 Hz COMP, turn left then through zero into detail enhancement. Check the overlay meter and listen for a remaining static dip.
3. Select 200 Hz PUMP at −5 dB and quarter notes. Loop and export, then test positive pumping.
4. Sweep CLIP softness and containment. Compare DECLIP on controlled clean and damaged diagnostic signals. Verify latency through zero.
5. Try Mid and Side, pass filters, A/B, Solo and Delta. Hide the spectrum, continue editing, save, reopen and insert another instance.
6. Review visual fidelity, stability, CPU and presets. Collect specific defects and preferences before proposing the next revision.

Treat the owner's listening judgment as decisive for the final sound. Do not present missing evidence as success.

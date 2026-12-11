# Open decisions for R4N

Each item: the conflict, the evidence, and a recommendation. Independent work continues meanwhile.

## Q1 · CPU headroom at high sample rates (CLIP nested 16F)
**Conflict.** D08 fixes CLIP oversampling at 16F for every host rate. At 176.4/192 kHz this is 2.8–3.1 MHz per lane. On the test VM, five stereo CLIP bands at 192 kHz exceed the 2.67 ms deadline (p99 3.4 ms). At 48 kHz the same load is p99 3.6 ms of 10.7 ms.
**Evidence.** `docs/PHASE_LOG.md` Phase 4. Converter quality at 48 kHz: worst alias −97.3 dBc, harmonic error ≤0.08 dB.
**Options.**
1. Keep 16F everywhere and measure on the i5-11600K first (may be sufficient: estimated 2–2.5× faster).
2. *(Recommended if (1) fails)* Rate-dependent nesting that keeps the internal CLIP rate at ≥ 768 kHz (16×48k): 16F at 44.1/48k, 8F at 88.2/96k, 4F at 176.4/192k. Alias performance in absolute frequency is equivalent; PDC stays fixed for a given rate (re-prepare on rate change), and the CLIP pad would shrink at high rates. Requires an alias/IMD comparison at each rate before adoption.
3. Ship an AVX2 (x86-64-v3) build with SSE2 fallback: bit-identical output, ~12–16 % faster in this test.

## Q2 · Palette for the hardware renders (Phase 6, D14.3) — **resolved: midnight** (R4N, 2026-12-10)
Four material directions are rendered with the same camera, geometry, lights and exposure (Blender 5.3.1):
1. **midnight** — midnight enamel with warm ivory print
2. **graphite** — graphite with silver machining (silver knob caps)
3. **champagne** — brushed champagne aluminium with dark print
4. **deepblue** — muted deep blue with white markings
See `docs/ui_proposals/MQ-5_palette_comparison.jpg` and one sheet per palette (expanded neutral/moving, settings overlay,
compact, 2× knob). **Please choose one** (or describe a mix). Functional work continues meanwhile; production materials,
knob atlas and final finish wait for this choice.

## Q3 · VST3 SDK license route — **resolved**
The pinned SDK (3.8.1) is MIT-licensed (`LICENSE.txt` in the SDK). Distribution needs only the notice, which is shipped in
`LICENSES/VST3_SDK_MIT.txt` inside every archive. (An earlier note here wrongly assumed a GPLv3/proprietary dual licence.)

## Q4 · Original R1 sketch file
The uploaded `image.png` has the right size (1200×800) but a different SHA-256 than D14 lists. Please supply the original for reference sign-off.

## Q5 · Listening
All seed values (valve mix .04, COMP/EXPAND/DECLIP constants, factory listening candidates) are objective-verified only. Owner listening per D16 is pending; nothing is marked approved.

## Q6 · 0.3.0-beta.1: publish, and confirm the EQ bandwidth convention
**Publish.** 0.3.0-beta.1 builds and passes CI, but nothing is published. To publish to the R4N Launcher, commit
`.github/r4n/release.json` with `{"version": "0.3.0-beta.1"}` (or ask Claude to).
**Bandwidth.** The new bell law (Qe = q/√2) matches your −18 dB/200 Hz/Q 0.7 Pro-Q 4 render to .05 dB RMS. Two more
Pro-Q renders of `piano_dry.wav` would show whether that holds at other gains and Q: +6 dB @ 2 kHz Q 2.0 and
−6 dB @ 400 Hz Q 1.4 (Warm, Zero Latency, gain-Q interaction off). See `docs/v0.3.0-beta.1/EQ_MILESTONE.md`.

# MQ-5 sine-wave sound tests

Every test is made from **pure sine waves** and rendered by the MQ-5 engine itself (the same code as the plug-in),
48 kHz, 24-bit FLAC, stereo.

## How each file is laid out

    [ A: reference ]  0.5 s silence  [ B: feature on ]

- **Feature tests (01–06):** A is the same sine through MQ-5 at neutral, so the *only* difference you hear is the feature.
- **Box-tone tests (00):** A is the raw sine, so you hear what MQ-5's always-on analog line adds.

Play the files from start to finish and compare the second half with the first. In FL Studio you can drag the FLAC files straight onto
the playlist.

**Turn your volume down before the first file.** Sines are tiring and some B halves are up to 12 dB louder than A
(EQ boosts, positive PUMP). Nothing is above 0 dBFS. One file (03 PUMP +12 dB) was scaled by -0.2 dB to stay below 0 dBFS.
Use headphones for the 02 routing tests.

## What sweeps are
EQ tests use a **sine sweep**: one pure sine that glides from 20 Hz to 20 kHz over 10 s. A steady sine can only get louder
or quieter through an EQ. The sweep lets you hear *where* the EQ acts: the sweep swells or dips as it passes the band.

## The box tone, honestly
At neutral, MQ-5's analog line (magnetic branch and valve return, mixed in at 4 %) adds a **2nd harmonic about 72 dB
below the sine** and changes the level by less than 0.001 dB. On a sine at normal level that is **effectively
inaudible**: you are not expected to hear a difference between A and B in `00_box_tone_*_-12dBFS`. That is the design
(a subtle, always-on colour), not a fault.
To actually hear its character:
- `00_box_tone_100Hz_driven_+24dB`: the line hit 24 dB harder (Input +24, Output -24). The 2nd harmonic rises to -43 dBc.
  This is audible as a slightly fuller, "octave-up" thickening of the 100 Hz tone.
- `00_box_tone_*_ISOLATED_+67dB`: **only** what the box adds (MQ-5 minus MQ-5 with its line made linear), turned up
  67 dB. You hear the box's sound by itself: mainly a tone one octave above the sine (2nd harmonic).
- `00_global_bypass_100Hz`: BYPASS removes the box completely (B is the raw sine, bit-exact).

## Not covered here
Solo / Delta audition are engine features without a control in the current interface. The audio spectrum display is not
built yet. Factory presets are combinations of the features below.

---

## Regenerate

```bash
cmake --preset linux-release && cmake --build build/linux-release --target mq5_sine_tests
./build/linux-release/mq5_sine_tests <out-dir>   # WAV files + REPORT.md (measurements)
```


## 00 Box tone (the always-on analog line)

### 00_box_tone_50Hz_-12dBFS — raw 50 Hz sine vs MQ-5 at neutral

**Listen for:** B is the plug-in with nothing switched on: the magnetic branch and valve return that are always in the signal path. On a pure sine any change is added harmonics (a little warmth/density), not EQ.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- A (raw): H2 -288.0 dBc, H3 -288.0 dBc, H4 -288.0 dBc, H5 -288.0 dBc
- B (MQ-5): H2 -72.2 dBc, H3 -85.7 dBc, H4 -137.5 dBc, H5 -147.2 dBc
- level change at 50 Hz: -0.001 dB

### 00_box_tone_100Hz_-12dBFS — raw 100 Hz sine vs MQ-5 at neutral

**Listen for:** B is the plug-in with nothing switched on: the magnetic branch and valve return that are always in the signal path. On a pure sine any change is added harmonics (a little warmth/density), not EQ.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- A (raw): H2 -288.0 dBc, H3 -288.0 dBc, H4 -288.0 dBc, H5 -288.0 dBc
- B (MQ-5): H2 -72.2 dBc, H3 -102.8 dBc, H4 -138.9 dBc, H5 -169.7 dBc
- level change at 100 Hz: -0.000 dB

### 00_box_tone_1000Hz_-12dBFS — raw 1000 Hz sine vs MQ-5 at neutral

**Listen for:** B is the plug-in with nothing switched on: the magnetic branch and valve return that are always in the signal path. On a pure sine any change is added harmonics (a little warmth/density), not EQ.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- A (raw): H2 -288.0 dBc, H3 -288.0 dBc, H4 -288.0 dBc, H5 -288.0 dBc
- B (MQ-5): H2 -72.2 dBc, H3 -107.3 dBc, H4 -139.3 dBc, H5 -169.7 dBc
- level change at 1000 Hz: -0.000 dB

### 00_box_tone_100Hz_driven_+6dB — raw 100 Hz vs MQ-5 driven: Input +6 dB, Output -6 dB

**Listen for:** Same output level, but the line is hit harder, so the box colour is stronger than at neutral.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- B (MQ-5 driven): H2 -66.2 dBc, H3 -90.9 dBc, H4 -120.7 dBc, H5 -145.5 dBc
- level change: -0.00 dB

### 00_box_tone_100Hz_driven_+12dB — raw 100 Hz vs MQ-5 driven: Input +12 dB, Output -12 dB

**Listen for:** Same output level, but the line is hit harder, so the box colour is stronger than at neutral.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- B (MQ-5 driven): H2 -60.0 dBc, H3 -79.2 dBc, H4 -102.1 dBc, H5 -120.7 dBc
- level change: -0.00 dB

### 00_box_tone_100Hz_driven_+24dB — raw 100 Hz vs MQ-5 driven: Input +24 dB, Output -24 dB

**Listen for:** Same output level, but the line is hit harder, so the box colour is stronger than at neutral.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- B (MQ-5 driven): H2 -43.2 dBc, H3 -66.4 dBc, H4 -69.6 dBc, H5 -68.2 dBc
- level change: -0.10 dB

### 00_box_tone_100Hz_ISOLATED_+67dB — only what the box adds to a 100 Hz sine, amplified 67 dB

**Listen for:** A is the sine; B is the difference between MQ-5 and MQ-5 with its analog line made linear, turned up so you can hear it. This is the box's own sound on its own: its harmonics, at a level you would never hear in isolation.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- unamplified residual peak: -78.9 dBFS (66.9 dB below the sine)
- residual spectrum relative to the sine: H1 -88.0 dB, H2 -72.2 dB, H3 -102.8 dB, H4 -138.9 dB, H5 -169.7 dB

### 00_box_tone_1000Hz_ISOLATED_+67dB — only what the box adds to a 1000 Hz sine, amplified 67 dB

**Listen for:** A is the sine; B is the difference between MQ-5 and MQ-5 with its analog line made linear, turned up so you can hear it. This is the box's own sound on its own: its harmonics, at a level you would never hear in isolation.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- unamplified residual peak: -78.6 dBFS (66.6 dB below the sine)
- residual spectrum relative to the sine: H1 -97.8 dB, H2 -72.2 dB, H3 -107.3 dB, H4 -139.3 dB, H5 -169.7 dB

### 00_box_tone_sweep — raw 20 Hz–20 kHz sine sweep vs MQ-5 at neutral

**Listen for:** The box across the whole range. The analog line's low-frequency behaviour shows most at the start of the sweep.

- A peak -12.0 dBFS, B peak -12.0 dBFS


### 00_global_bypass_100Hz — MQ-5 at neutral vs MQ-5 with BYPASS on

**Listen for:** BYPASS removes the box entirely: B is the raw sine (bit-exact, delayed only). If you hear A and B differ, that difference is the box tone.

- A peak -12.0 dBFS, B peak -12.0 dBFS


## 01 EQ (sweeps: the boost/cut is heard as the sweep passes the band)

### 01_eq_bell_B3_1kHz_+12dB — B3 bell +12 dB at 1 kHz, Q 0.7

**Listen for:** The sweep gets clearly louder around 1 kHz, then falls back.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 1000 Hz sine: left +12.00 dB, right +12.00 dB

### 01_eq_bell_B3_1kHz_-12dB — B3 bell -12 dB at 1 kHz, Q 0.7

**Listen for:** The sweep dips around 1 kHz.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 1000 Hz sine: left -12.00 dB, right -12.00 dB

### 01_eq_bell_B3_1kHz_+12dB_Q5 — B3 bell +12 dB at 1 kHz, Q 5 (narrow)

**Listen for:** A short, sharp swell right at 1 kHz.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 1000 Hz sine: left +12.00 dB, right +12.00 dB

### 01_eq_lowshelf_B1_100Hz_+12dB — B1 low shelf +12 dB at 100 Hz

**Listen for:** Everything below ~100 Hz is louder; the top is unchanged.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 50 Hz sine: left +11.10 dB, right +11.10 dB

### 01_eq_highshelf_B5_5kHz_+12dB — B5 high shelf +12 dB at 5 kHz

**Listen for:** The top of the sweep gets louder from ~5 kHz up.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 10000 Hz sine: left +11.19 dB, right +11.19 dB

### 01_eq_highpass_B1_200Hz_6dBoct — B1 high-pass at 200 Hz, 6 dB/oct

**Listen for:** The start of the sweep is quieter, fading in towards 200 Hz. Steeper slopes cut the lows harder.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 50 Hz sine: left -12.30 dB, right -12.30 dB

### 01_eq_highpass_B1_200Hz_12dBoct — B1 high-pass at 200 Hz, 12 dB/oct

**Listen for:** The start of the sweep is quieter, fading in towards 200 Hz. Steeper slopes cut the lows harder.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 50 Hz sine: left -24.10 dB, right -24.10 dB

### 01_eq_highpass_B1_200Hz_18dBoct — B1 high-pass at 200 Hz, 18 dB/oct

**Listen for:** The start of the sweep is quieter, fading in towards 200 Hz. Steeper slopes cut the lows harder.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 50 Hz sine: left -36.12 dB, right -36.12 dB

### 01_eq_highpass_B1_200Hz_24dBoct — B1 high-pass at 200 Hz, 24 dB/oct

**Listen for:** The start of the sweep is quieter, fading in towards 200 Hz. Steeper slopes cut the lows harder.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 50 Hz sine: left -48.17 dB, right -48.17 dB

### 01_eq_highpass_B1_200Hz_24dB_resonance — B1 high-pass at 200 Hz, 24 dB/oct, Q 5 (resonance)

**Listen for:** A resonant bump just above 200 Hz before the cut.

- A peak -18.0 dBFS, B peak -14.7 dBFS
- level change on a steady 200 Hz sine: left +2.56 dB, right +2.56 dB

### 01_eq_lowpass_B5_2kHz_24dBoct — B5 low-pass at 2 kHz, 24 dB/oct

**Listen for:** The sweep fades out above 2 kHz.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 5000 Hz sine: left -32.10 dB, right -32.10 dB

### 01_eq_band_bypass — B3 +12 dB at 1 kHz but B3 BYPASS on

**Listen for:** No difference: band bypass removes the band.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 1000 Hz sine: left +0.00 dB, right +0.00 dB

## 02 Channel routing (listen on headphones)

### 02_route_left_B3_1kHz_+12dB — B3 +12 dB at 1 kHz on the LEFT channel only

**Listen for:** Only the left ear gets louder at 1 kHz.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 1000 Hz sine: left +12.00 dB, right +0.00 dB

### 02_route_right_B3_1kHz_+12dB — B3 +12 dB at 1 kHz on the RIGHT channel only

**Listen for:** Only the right ear gets louder at 1 kHz.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 1000 Hz sine: left +0.00 dB, right +12.00 dB

### 02_route_mid_B3_1kHz_+12dB — B3 +12 dB at 1 kHz on MID (centred sine)

**Listen for:** Same as stereo for a centred sine: both ears louder.

- A peak -18.0 dBFS, B peak -6.0 dBFS
- level change on a steady 1000 Hz sine: left +12.00 dB, right +12.00 dB

### 02_route_side_B3_1kHz_+12dB_centred — B3 +12 dB on SIDE, centred sine

**Listen for:** No difference: a centred sine has no side signal.

- A peak -18.0 dBFS, B peak -18.0 dBFS
- level change on a steady 1000 Hz sine: left +0.00 dB, right +0.00 dB

### 02_route_side_B3_1kHz_+12dB_leftpanned — B3 +12 dB on SIDE, sine panned hard left

**Listen for:** The sine now has side content: the image gets wider; the right ear hears an out-of-phase copy appear.

- A peak -18.0 dBFS, B peak -10.1 dBFS
- left +7.93 dB, right goes from -300.0 to -14.5 dBFS

## 03 PUMP (tempo-synced ducking, 120 BPM)

### 03_pump_B2_-12dB_quarter — B2 PUMP -12 dB, 1/4 notes

**Listen for:** The tone ducks on every beat (2 per second) and swells back.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 2.00 pumps per second; 40 % of the time in the dip

### 03_pump_B2_-6dB_quarter — B2 PUMP -6 dB, 1/4 notes

**Listen for:** Same rhythm, gentler.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 6.0 dB (-21.0 to -15.0 dBFS RMS); 2.00 pumps per second; 40 % of the time in the dip

### 03_pump_B2_+12dB_quarter — B2 PUMP +12 dB (positive depth), 1/4 notes

**Listen for:** The opposite shape: the tone swells up on the beat.

- A peak -12.0 dBFS, B peak 0.0 dBFS (file scaled -0.2 dB to avoid clipping)
- level swing 12.0 dB (-15.0 to -3.0 dBFS RMS); 2.00 pumps per second; 60 % of the time in the dip

### 03_pump_B2_-12dB_eighth — B2 PUMP -12 dB, 1/8 notes

**Listen for:** Twice as fast.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 4.00 pumps per second; 40 % of the time in the dip

### 03_pump_B2_-12dB_sixteenth — B2 PUMP -12 dB, 1/16 notes

**Listen for:** Fast tremolo-like pumping.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 8.00 pumps per second; 36 % of the time in the dip

### 03_pump_B2_-12dB_half — B2 PUMP -12 dB, 1/2 notes

**Listen for:** Slow: once per second.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 1.00 pumps per second; 39 % of the time in the dip

### 03_pump_B2_-12dB_quarter_dotted — B2 PUMP -12 dB, dotted 1/4

**Listen for:** Dotted rhythm against the beat.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 1.25 pumps per second; 37 % of the time in the dip

### 03_pump_B2_-12dB_quarter_triplet — B2 PUMP -12 dB, 1/4 triplets

**Listen for:** Three pumps per two beats.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 3.00 pumps per second; 39 % of the time in the dip

### 03_pump_B2_-12dB_attack_60pct — B2 PUMP -12 dB, attack 60 %

**Listen for:** The duck arrives slowly instead of snapping down.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 2.00 pumps per second; 50 % of the time in the dip

### 03_pump_B2_-12dB_release_10pct — B2 PUMP -12 dB, release 10 %

**Listen for:** Recovers quickly: short, choppy dips.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 11.9 dB (-26.9 to -15.0 dBFS RMS); 2.00 pumps per second; 8 % of the time in the dip

### 03_pump_B2_-12dB_offset_+50pct — B2 PUMP -12 dB, offset +50 %

**Listen for:** Same pattern shifted by half a step: ducks between the beats.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- level swing 12.0 dB (-27.0 to -15.0 dBFS RMS); 2.00 pumps per second; 40 % of the time in the dip

## 04 COMP and EXPAND (optical dynamics)

### 04_comp_B3_-40pct_steps — B3 COMP 40 % on a 1 kHz sine alternating -30 / -6 dBFS each second

**Listen for:** The loud seconds come down; listen to the edges of each step for the optical attack and release.

- A peak -6.0 dBFS, B peak -6.2 dBFS
- loud/quiet difference: A 24.0 dB, B 20.2 dB (input steps are 24 dB)

### 04_comp_B3_-80pct_steps — B3 COMP 80 %, same signal

**Listen for:** Much stronger levelling: loud and quiet get much closer.

- A peak -6.0 dBFS, B peak -9.2 dBFS
- loud/quiet difference: A 24.0 dB, B 13.1 dB (input steps are 24 dB)

### 04_comp_B3_-80pct_makeup_+6dB — B3 COMP 80 % with makeup +6 dB

**Listen for:** As above, then 6 dB louder overall.

- A peak -6.0 dBFS, B peak -3.4 dBFS
- loud/quiet difference: A 24.0 dB, B 13.1 dB (input steps are 24 dB)

### 04_expand_B3_+80pct_steps — B3 EXPAND 80 % on the stepped sine

**Listen for:** EXPAND restores detail on decaying material; on flat steps the change is small (by design).

- A peak -6.0 dBFS, B peak -3.7 dBFS
- loud/quiet difference: A 24.0 dB, B 20.9 dB (input steps are 24 dB)

### 04_expand_B3_+80pct_plucks — B3 EXPAND 80 % on decaying 1 kHz sine notes

**Listen for:** The notes sound more pronounced: stronger onsets against the decays.

- A peak -10.2 dBFS, B peak -7.6 dBFS
- RMS: A -18.9 dBFS, B -18.1 dBFS

### 04_comp_B3_-80pct_plucks — B3 COMP 80 % on decaying 1 kHz sine notes

**Listen for:** The opposite: onsets held down, decays brought up (longer, flatter notes).

- A peak -10.2 dBFS, B peak -15.9 dBFS
- RMS: A -18.9 dBFS, B -29.5 dBFS

### 04_expand_B3_+100pct_steady — B3 EXPAND 100 % on a steady sine

**Listen for:** No difference on purpose once the tone is steady (only the very first onset is touched): a steady tone has no detail to recover.

- A peak -12.0 dBFS, B peak -10.3 dBFS
- RMS: A -15.0 dBFS, B -15.0 dBFS

## 05 CLIP and DECLIP

### 05_clip_B3_-40pct_200Hz — B3 CLIP 40 % on a 200 Hz sine at -6 dBFS

**Listen for:** Buzzier and brighter: odd harmonics added, peaks flattened.

- A peak -6.0 dBFS, B peak -8.5 dBFS
- A: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc, H8 -214.0 dBc, H9 -236.0 dBc
- B: H2 -69.3 dBc, H3 -28.6 dBc, H4 -95.2 dBc, H5 -37.4 dBc, H6 -103.3 dBc, H7 -46.2 dBc, H8 -109.9 dBc, H9 -59.4 dBc

### 05_clip_B3_-80pct_200Hz — B3 CLIP 80 %

**Listen for:** Strong saturation, close to a square-ish tone.

- A peak -6.0 dBFS, B peak -16.0 dBFS
- A: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc, H8 -214.0 dBc, H9 -236.0 dBc
- B: H2 -78.7 dBc, H3 -25.3 dBc, H4 -103.3 dBc, H5 -31.1 dBc, H6 -111.2 dBc, H7 -34.6 dBc, H8 -116.0 dBc, H9 -37.3 dBc

### 05_clip_B3_-30pct_soft0 — B3 CLIP 30 %, softness 0 % (hard knee)

**Listen for:** Edgier: more high harmonics (compare with soft100).

- A peak -6.0 dBFS, B peak -7.4 dBFS
- A: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc, H8 -214.0 dBc, H9 -236.0 dBc
- B: H2 -67.9 dBc, H3 -30.3 dBc, H4 -94.2 dBc, H5 -42.9 dBc, H6 -103.4 dBc, H7 -70.6 dBc, H8 -114.9 dBc, H9 -53.2 dBc

### 05_clip_B3_-30pct_soft100 — B3 CLIP 30 %, softness 100 % (soft knee)

**Listen for:** Rounder: the high harmonics are much lower.

- A peak -6.0 dBFS, B peak -7.4 dBFS
- A: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc, H8 -214.0 dBc, H9 -236.0 dBc
- B: H2 -67.8 dBc, H3 -33.3 dBc, H4 -96.3 dBc, H5 -50.3 dBc, H6 -113.2 dBc, H7 -63.6 dBc, H8 -133.4 dBc, H9 -66.6 dBc

### 05_clip_B3_-30pct_contain0 — B3 CLIP 30 %, containment 0 %

**Listen for:** Harmonics spread freely upward (compare with contain100).

- A peak -6.0 dBFS, B peak -7.5 dBFS
- A: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc, H8 -214.0 dBc, H9 -236.0 dBc
- B: H2 -68.2 dBc, H3 -27.2 dBc, H4 -91.2 dBc, H5 -39.6 dBc, H6 -100.3 dBc, H7 -111.0 dBc, H8 -115.5 dBc, H9 -56.4 dBc

### 05_clip_B3_-30pct_contain100 — B3 CLIP 30 %, containment 100 %

**Listen for:** Harmonics held closer to the band: less fizz on top.

- A peak -6.0 dBFS, B peak -7.2 dBFS
- A: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc, H8 -214.0 dBc, H9 -236.0 dBc
- B: H2 -67.6 dBc, H3 -33.7 dBc, H4 -96.6 dBc, H5 -50.5 dBc, H6 -111.7 dBc, H7 -125.3 dBc, H8 -132.7 dBc, H9 -72.4 dBc

### 05_clip_B3_-80pct_sweep — B3 CLIP 80 % at 1 kHz on a 100 Hz–10 kHz sweep

**Listen for:** Saturation follows the band: strongest as the sweep passes 1 kHz. No whistling tones moving the wrong way (no aliasing).

- A peak -6.0 dBFS, B peak -5.7 dBFS


### 05_declip_B1_+100pct_clipped_sine — 200 Hz sine hard-clipped 6 dB before MQ-5: as-is vs DECLIP 100 % (B1, full range)

**Listen for:** A is a damaged (clipped) sine: buzzy. B is repaired: the buzz drops and the tone gets closer to a clean sine.

- A peak -12.0 dBFS, B peak -6.4 dBFS
- clean sine: H2 -66.2 dBc, H3 -96.5 dBc, H4 -121.1 dBc, H5 -145.4 dBc, H6 -168.9 dBc, H7 -191.7 dBc
- A clipped: H2 -76.0 dBc, H3 -12.9 dBc, H4 -79.1 dBc, H5 -27.0 dBc, H6 -85.1 dBc, H7 -35.7 dBc
- B declipped: H2 -66.7 dBc, H3 -35.7 dBc, H4 -95.6 dBc, H5 -55.4 dBc, H6 -127.1 dBc, H7 -57.4 dBc

### 05_declip_B1_+100pct_clean_sine — DECLIP 100 % on a clean (unclipped) sine

**Listen for:** No difference: DECLIP only acts on clipped peaks.

- A peak -6.0 dBFS, B peak -6.0 dBFS


## 06 Global strip

### 06_input_+6dB — Input +6 dB

**Listen for:** B is 6 dB louder (and drives the box harder).

- A peak -18.0 dBFS, B peak -12.0 dBFS
- level change: +6.00 dB

### 06_output_-6dB — Output -6 dB

**Listen for:** B is 6 dB quieter.

- A peak -18.0 dBFS, B peak -24.0 dBFS


### 06_autogain_with_+6dB_EQ — B3 +6 dB at 1 kHz: Auto Gain off vs on

**Listen for:** B starts loud and glides back towards the original loudness over about 2 s. Auto Gain corrects at most 9 dB (spec 12.2), so a +12 dB boost ends 3 dB louder than neutral; +6 dB is matched fully.

- A peak -12.0 dBFS, B peak -12.0 dBFS
- neutral -21.0 dBFS RMS; A (off) -15.0; B (on) after 1 s -18.4, settled -21.0

### 06_autogain_with_+12dB_EQ — B3 +12 dB at 1 kHz: Auto Gain off vs on

**Listen for:** B starts loud and glides back towards the original loudness over about 2 s. Auto Gain corrects at most 9 dB (spec 12.2), so a +12 dB boost ends 3 dB louder than neutral; +6 dB is matched fully.

- A peak -6.0 dBFS, B peak -6.1 dBFS
- neutral -21.0 dBFS RMS; A (off) -9.0; B (on) after 1 s -14.0, settled -18.0


# R4N MQ-5 0.3.0-beta.1 (beta, in progress)

Engineering beta for owner evaluation. Not published: publishing needs R4N's go-ahead.

## What changed since 0.2.0-beta.2 (engine)
- **EQ voicing (new instances, Init, factory presets).** Bells use a constant, sign-symmetric bandwidth law
  calibrated on R4N's −18 dB / 200 Hz / Q 0.7 comparison render: at the same knob labels MQ-5 now cuts the same
  shape as the reference (60–700 Hz shape difference .05 dB RMS on the piano; beta.2 left about 3.5 dB more at
  100 Hz and 400 Hz). Bells and shelves follow the analog shape up to the top octave (slope-matched design at the
  existing 2× clock: worst error .07 dB at 44.1 kHz instead of 2.2 dB). No added latency.
- **Old sessions keep their sound.** Projects and user presets saved with 0.2.x carry no sound revision and recall
  the beta.2 EQ and CLIP laws. New instances and Init use the new laws.
- **PUMP** keeps its tempo clock running when FL is stopped (live input), and with no transport at all (120 BPM
  fallback); it re-anchors smoothly when playback starts. The modulation never depends on the audio level.
- **CLIP** (new sounds) shapes the selected band relative to its own level, so the amount knob sets how much the
  waveform is shaped at any level, quiet or loud. Silence stays exactly silent; centre is exactly neutral.
- **HP/LP slope changes** start the new slope from a fully warmed filter: no thump when switching 12↔24 dB/oct on
  a held bass note.

## How it was tested
Engine tests (CTest, Linux), Steinberg VST3 validator and the host boundary test; Windows build and installer in CI.
Not yet confirmed inside FL Studio by R4N.

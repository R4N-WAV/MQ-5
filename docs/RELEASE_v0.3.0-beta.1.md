# R4N MQ-5 0.3.0-beta.1 (beta)

Beta for evaluation. Engineering report: `docs/v0.3.0-beta.1/REPORT.md`.

## EQ
- **Tighter, wider cuts at the same knob settings.** Bells now use a constant bandwidth law, calibrated on R4N's
  −18 dB / 200 Hz / Q 0.7 comparison against Pro-Q 4. The earlier law left about 3.5 dB more at 100 Hz and around
  400 Hz, which gave the nasal, dull result. Boosts and cuts stay mirror images.
- **Accurate top octave.** Bells and shelves follow their intended analog shape up to 20 kHz (worst error .07 dB at
  44.1 kHz instead of 2.2 dB), with no added latency.
- **HP/LP slope changes** start from a fully settled filter: no thump when switching 12↔24 dB/oct under a held bass.
- **Old projects keep their sound.** Projects and presets saved with 0.2.x recall the 0.2 EQ and CLIP behaviour per
  A/B bank. New instances, Init and factory presets use the new laws.

## PUMP and CLIP
- **PUMP keeps time when FL is stopped**, and without any transport (120 BPM). It re-locks smoothly when playback
  starts. The movement never depends on how loud the audio is.
- **CLIP follows the amount, not the level** (new sounds): the left half shapes the selected band by the same amount
  whether the band is quiet or loud. Silence stays silent and the centre stays neutral.

## Interface
- **Real hardware look:** the panel, knobs, mode levers, settings keys and switches are rendered in 3D (Blender/Cycles):
  bead-blasted black aluminium with milled pockets, screen-printed legends, screws, matte moulded knobs, an aged
  white key, smoked glass with fingerprints and dust, and a photographic grain pass so it doesn't look freshly
  rendered. Readouts glow in recessed LCD windows, mode and button LEDs light up, and the meters are LED ladders.
- **The display is a real screen:** a screen module behind cover glass, with a thin bezel lip and a black inactive
  border. The picture is emitted light on true black: a softly glowing response line and a graded spectrum. The
  glass's own reflections, smudges and dust sit over the picture, as on real hardware.
- **Larger by default:** a new instance opens at the width of the old largest Scale, in a wider, lower panel.
  Resize it from the bottom-right corner; the size is saved with the project. The Scale button is gone.
- **All global controls at the top:** Input, Output, Auto Gain, Bypass, one A/B button, Copy, the preset browser,
  meters, display range and Spectrum.
- **Readable:** larger values next to every knob.
- **Five band groups:** Amount upper left, Frequency middle right, Q lower left, all the same size. A detented lever
  selects EQ / PUMP / COMP / CLIP: drag it, use the wheel or arrow keys, or click a stop name; a plain click no
  longer cycles it. A white square key opens the band's settings right over it.
- **Display:** wide and quiet, with a soft gray spectrum and one response line that takes the colour of each active
  PUMP, COMP or CLIP region. It no longer separates from the curve at high Q.
- **Presets:** a browser with Factory, User and Favorites, Init at the top, keyboard navigation and Save As.
- **Smoother display while turning knobs:** analysis runs in the background, and the panel redraws only what changed,
  in step with the screen.

## How it was tested
Engine tests (Linux), the Steinberg VST3 validator and host boundary test, and on Windows (CI): installer, the
editor and live-audio host test with screenshots. Not yet confirmed inside FL Studio by R4N. Built with MinGW-w64.
Not code-signed: Windows may show "Windows protected your PC" (More info > Run anyway).

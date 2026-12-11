# R4N MQ-5 0.2.0-beta.2 (beta)

Beta for evaluation, published as a pre-release.

## Changes since 0.2.0-beta.1
- **Black panel.** The panel is the black-and-white edition (ui/blender/export_assets.py --look mono): matte black
  hardware re-spaced on the "airy" grid, modelled screws and factory-level surface detail, a white-phosphor CRT
  display, lit only faintly by the display. The editor is 900 x 788 at the default size (was 900 x 698).
- **Numbered scales instead of readouts.** Every knob has a printed scale with numbers, drawn live: the AMOUNT scale
  changes with the band's mode (dB for EQ and PUMP; percent with COMP/EXP or CLIP/DECLIP ends for COMP and CLIP).
  Right-click still opens a value field.
- **Spectrum.** The display shows the input (faint field) and output (brighter) spectrum while audio plays, with a
  4.5 dB/oct tilt; it falls away when playback stops.
- **Module curves.** Each band in PUMP, COMP or CLIP mode draws its own curve in its colour (PUMP amber, COMP blue,
  EXPAND green, CLIP red, DECLIP violet), flat at 0 dB until the module acts, live from the processor; the white EQ
  curve includes the live dynamic gain. Colour appears nowhere else.
- **Live data path.** The processor shares the spectrum and per-band activity with the editor through a wait-free
  in-process link (src/vst3/mq5_live.h), announced with an IMessage when the host connects processor and controller.
  A host that runs the processor out of process shows no spectrum and flat module curves; audio is unaffected.
- **Settings buttons** name the band's mode (EQ SETTINGS, PUMP SETTINGS, ...). The band bar is black and white.

## How it was tested
Engine tests (CTest), the Steinberg VST3 validator and the host boundary test on Linux; on Windows (GitHub Actions,
windows-2022): silent install, installed files and Apps & Features entry, the editor and audio host test against the
installed plug-in (including audio played on its own thread with the editor open: spectrum and PUMP curve), silent
uninstall. Not yet confirmed inside FL Studio by R4N. Built with MinGW-w64 (static runtime). Not code-signed: Windows
may show "Windows protected your PC" (More info > Run anyway).

# R4N MQ-5 0.2.0-beta.1 (beta)

Beta for evaluation. Published as a pre-release; the final panel design (black, analog display) is not in this build.

## Changes since 0.1.0
- **Editor.** 0.1.0 had none (FL Studio showed only its wrapper bar). This build has the rendered hardware panel with
  all controls: five bands (Amount, Frequency, Q, mode selector, B1/B5 shape lever, per-band settings bar with channel,
  power, slope, PUMP rate/timing/attack/release/offset, COMP makeup, CLIP softness/containment), Input, Output,
  Auto Gain, Bypass, A/B with copy, factory presets, scale and display visibility, live EQ curve.
- **Knob handling.** Full sweep is 600 px of drag at the default size (Shift: 5x finer), wheel steps 0.5 % (Shift 0.1 %),
  double-click or Ctrl-click resets, right-click opens a value field (Enter applies, Esc cancels; units optional, "k" for kHz).
- **Installer.** The rollback copy of an earlier install is kept in Program Files\R4N\MQ-5\rollback instead of inside the
  VST3 folder (FL Studio scans that folder and could load the old copy as a duplicate); a stale MQ-5.vst3.previous from
  0.1.0 is removed.
- **Version.** One VERSION file feeds the plug-in, the Windows version resource and the installer.

## How it was tested
Engine tests (CTest), the Steinberg VST3 validator and the host boundary test on Linux; on Windows (GitHub Actions,
windows-2022): silent install, installed files and Apps & Features entry, the editor and audio host test against the
installed plug-in, silent uninstall. Not yet confirmed inside FL Studio by R4N. Built with MinGW-w64 (static runtime).
Not code-signed: Windows may show "Windows protected your PC" (More info > Run anyway).

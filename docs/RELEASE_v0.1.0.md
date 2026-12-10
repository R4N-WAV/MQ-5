# R4N MQ-5 v0.1.0 — engineering test build (not owner-approved)

**Status.** This is a *test build* for R4N's evaluation, not an approved release (Master Prompt §3 phase 8:
"distinguish test build from approved release"). Sound, appearance and FL Studio behaviour have not been
signed off. The open gates are listed below.

## Identity
Vendor **R4N** · product **MQ-5** · version **0.1.0** · category **Fx|EQ** · VST3 SDK 3.8.1 (MIT).
Processor CID `C81D6B2B35804301B1F215EBB9BF5C93` · controller CID `0FA5229EE14E4434B8250139C8FE90F3` · 93 parameters (stable IDs, D10).
Latency (fixed, reported to the host): 362 samples @44.1 kHz, 353 @48 kHz, 563 @88.2 kHz, 609 @96 kHz, 1092 @176.4 kHz, 1185 @192 kHz.

## Artifacts (SHA-256 in `SHA256SUMS*.txt` inside each archive and on the release page)
| Archive | Contents | Toolchain | Tested |
|---|---|---|---|
| `MQ-5-0.1.0-win-x64-test.zip` | `MQ-5.vst3/Contents/x86_64-win/MQ-5.vst3` (PE32+ x64, imports only KERNEL32/USER32/ole32/msvcrt; exports GetPluginFactory/InitDll/ExitDll; version resource 0.1.0) | MinGW-w64 GCC 13 (posix), cross-compiled on Linux, static runtime | **Not loaded on Windows or FL Studio** (no Windows host available to the build environment) |
| `MQ-5-0.1.0-linux-x86_64-test.zip` | same source as a Linux VST3 | GCC 13.3.0 | SDK validator 537/537, host boundary test 8/8 (logs included) |

The release toolchain that D12 specifies (MSVC x64, preset `win-msvc-x64`) still needs a Windows machine.

## Build commands
```
cmake --preset linux-release && cmake --build build/linux-release && ctest --preset linux-release
cmake -S . -B build/vst3 -G Ninja -DCMAKE_BUILD_TYPE=Release -DMQ5_BUILD_VST3=ON -DMQ5_VST3_SDK_DIR=<vst3sdk v3.8.1_build_84>
cmake -S . -B build/win-mingw -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release -DMQ5_BUILD_VST3=ON -DMQ5_VST3_SDK_DIR=<sdk> -DMQ5_BUILD_TESTS=OFF -DMQ5_BUILD_LAB=OFF
tools/package_release.sh 0.1.0 build/win-mingw/VST3/MQ-5.vst3 build/vst3/VST3/Release/MQ-5.vst3 <sdk> dist
```

## What is in it
All four selectors on five bands (EQ, PUMP, COMP/EXPAND, CLIP/DECLIP), B1/B5 shelf or HP/LP with 6–24 dB/oct and resonance,
the always-on analog line (reversible magnetic branch + loaded valve return, mix .04), Stereo/Mid/Side/Left/Right per band,
tempo PUMP, optical COMP with exposure memory and thickness, EXPAND detail recovery, CLIP with softness and containment
(16F nested ADAA), DECLIP with evidence/confidence gating, Input, Output, Auto Gain, bit-exact global bypass, per-band bypass,
Solo and LOCAL Δ audition (engine), state with A/B snapshots, and 7 factory **listening candidates** (not approved).

## Evidence (tests actually run, Linux, this commit)
| Area | Result |
|---|---|
| Unit/fixture suite (T01–T15 objective portions) | 55 cases, 2573 checks, 0 failures; ASan+UBSan clean |
| Filters vs independent analytic responses | ≤ 3.4e-11 dB, 2.6e-10° |
| Analog line vs dimensional circuit oracles | magnetic 9.8e-15, valve 4.5e-13; D17 probe reproduced exactly |
| Centre identity / bypass | every mode at 0 bit-identical to neutral; settled bypass == raw delayed D bit-exact (5 ms finite ramp) |
| Latency | linearized impulse peaks exactly at D (44.1/48/96 kHz); reported D through the VST3 interface |
| CLIP aliasing (48 kHz sweep 1–15 kHz, ×1.2–×4) | worst −97.3 dBc in-band; harmonics within 0.08 dB of 128× ideal |
| DECLIP (D17 fixtures) | 24.3/27.1/26.0 dB at 50/200/1000 Hz; 0 false repairs on clean/negative suite |
| Block-size invariance | ≤ 1.5e-14 across 1…4096 and irregular partitions |
| Real-time safety | 0 allocations in process(); NaN/Inf/1e30 contained |
| VST3 | validator (extensive) 537/537; plug-in output bit-identical to the headless engine under sample-accurate automation |
| Display truth | analyzer tone calibration exact; EQ curve within 1e-4 dB of measured response |

## CPU (provisional — shared Xeon 2.1 GHz VM, not the owner's i5-11600K)
48 kHz, 512-sample block, µs per callback mean / p99: neutral 274 / 563 · mixed (EQ+PUMP+COMP+EXPAND) 1126 / 1712 ·
five CLIP bands 2244 / 3634 · five DECLIP bands 751 / 1514. **Known deadline failure on the test VM:** five CLIP bands at
176.4/192 kHz, and ten serial mixed instances at 48 kHz/512. See `docs/OWNER_QUESTIONS.md` Q1.

## Not tested / open gates
- **Windows and FL Studio (T13 host, T12 target CPU):** scan, automation clips, PDC with parallel dry routing, render, reopen,
  multi-instance load. The Windows binary has never been executed.
- **Editor:** no custom UI yet (Phase 6 Win32/Direct2D shell). Hosts show their generic parameter view. The palette choice is
  pending (Q2, `docs/ui_proposals/`).
- **Listening (T16):** no owner listening yet; all seeds and presets are candidates.
- Not code-signed; no installer.

## Owner evaluation sequence (Master Prompt §6)
1. Insert neutral MQ-5, compare level-matched bypass, judge bass on one and several instances.
2. B3 → COMP at 400 Hz, turn left, then through zero into detail enhancement. Listen for any remaining static dip.
3. B2 → PUMP 200 Hz −5 dB at 1/4. Loop and export, then try positive pumping.
4. Sweep CLIP softness and containment. Compare DECLIP on clean and on damaged diagnostic signals. Check latency through zero.
5. Try Mid/Side, pass filters, A/B, bypass. Save, reopen, insert another instance.
6. Note CPU, stability and preset impressions; send specific defects and preferences.

## Rollback
Delete `MQ-5.vst3` from the VST3 folder (Windows `C:\Program Files\Common Files\VST3\`, Linux `~/.vst3/`), restore any
previous copy, rescan.

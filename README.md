# R4N MQ-5 (0.3.0-beta.2, beta)

Windows x64 VST3 audio effect, vendor R4N, primary host FL Studio. This repository
holds the custom DSP engine, independent lab oracles, tests and (later) the VST3
wrapper and hardware interface.

**Status: 0.3.0-beta.2 beta (published to the R4N Launcher, beta channel). Report: [`docs/v0.3.0-beta.1/REPORT.md`](docs/v0.3.0-beta.1/REPORT.md).** See
[`docs/TRACEABILITY.md`](docs/TRACEABILITY.md) for the live verification matrix and
[`docs/PHASE_LOG.md`](docs/PHASE_LOG.md) for per-phase evidence.

Contract documents: [`docs/spec/`](docs/spec/) (Master Prompt and Engineering/DSP Data Pack).

## Layout (Data Pack D11)

| Path | Target | Owns |
|---|---|---|
| `src/math` | mq5_math | transfer functions, maps, units, latency plan |
| `src/dsp` | mq5_dsp | cells, magnetics, valve, optics, filters, converters, clip, declip, routing |
| `src/engine` | mq5_engine | parameters, state, scheduling, transitions, latency, taps |
| `lab/oracle`, `lab/tools` | mq5_lab | independent oracles, FFT, renderer, benchmarks |
| `lab/reference` | — | D17 Python probe (verbatim) |
| `tests` | mq5_unit | fixtures by Data Pack test ID |

The engine builds headless with no plug-in SDK and no GUI (R01).

## Build and test (Linux headless engine)

```bash
cmake --preset linux-release
cmake --build build/linux-release
ctest --preset linux-release
```

Run one test group verbosely: `./build/linux-release/mq5_unit --filter T08`.

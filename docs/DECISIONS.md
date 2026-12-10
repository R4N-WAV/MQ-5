# Decision log

Each entry: decision, reference, evidence, CPU effect, owner response.

| # | Date | Decision | Evidence | Owner |
|---|---|---|---|---|
| 1 | 2026-12-10 | Native VST3 (no JUCE) per D12.1; engine is SDK-free. | D12.1 rationale; R01. | n/a (spec) |
| 2 | 2026-12-10 | Engine processes in binary64 end to end in the first build (host I/O float or double). Optimization only against the scalar oracle. | D02.1, D15. | n/a |
| 3 | 2026-12-10 | Magnetic branch uses analytic sinh root (D03.2) in production; Newton retained as oracle. | T03: analytic vs Newton 1.96e-13; residual 7.6e-16; vs dimensional MNA 9.8e-15. | n/a |
| 4 | 2026-12-10 | Valve uses bracketed Newton (≤4 iterations observed, capped 56). Hermite table deferred to Phase 4 optimization, must match exact law in value and derivative. | T03: vs 2D triode solve 4.5e-13. | n/a |
| 5 | 2026-12-10 | Halfband prototypes: mathematical zeros set exactly to 0. Polyphase DC differs from unity by ≤1e-5 per phase (center coefficient after normalization ≠ .5 exactly), as D08.3 anticipates; interpolation phase not adjusted alone. | T08 DC phases 0.9999954 / 1.0000046 (33 taps). | n/a |
| 6 | 2026-12-10 | Decimator consumes the pair (2t−1, 2t) and keeps the even index; with this pairing the main round trip delay is exactly (L0−1)/2 host samples. | T08 streaming test: peaks at 16/48/80. | n/a |
| 7 | 2026-12-10 | K-weighting derived from the analog prototype at each rate (not reused 48 kHz coefficients). Validated against BS.1770 48 kHz table to 1e-12. 44.1 kHz values are derived, not tabulated in the standard. | P00 K-weighting test. | n/a |
| 8 | 2026-12-10 | Valve return mix mT seed .04 retained as first listening candidate; .12 kept as comparison. | T03 stack log (H2 −66.2 → −34.2 dBc over 1→40 passes at .04). | **listening pending** |

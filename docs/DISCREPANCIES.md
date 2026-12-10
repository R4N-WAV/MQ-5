# Phase 1 discrepancy report

No numerical discrepancy was found between the Data Pack text, the D17 script output and
the independent C++ oracles. Notes that affect interpretation:

1. **Probe rate vs production rate.** D17's line probe runs the magnetic branch at host rate F
   (h = π·35/F). Production runs at R = 2F (h = π·35/(2F), D03.2). D17 numbers are reproduced
   in C++ by running the production code at rate F; production-rate values differ slightly and
   are measured separately (T03).
2. **D17 `core` uses three warm-started Newton steps** without a convergence test. Our production
   path uses the analytic root; results agree to the printed digits.
3. **Converged 9973 Hz fundamental.** D17 quotes 1.23251 at 32× (ideal resampler, centred residual).
   Our 64× ideal oracle gives 1.23190. The production path gives 1.23436 (+0.0173 dB). D08 asks for
   a 64× vs 128× convergence check; scheduled for Phase 4.
4. **Round-trip centre tap.** The main up/down round trip is band-limited near F/2; its centre tap
   is 0.976 (97 taps), not a delta. Bypass therefore uses the raw FIFO (D02), never the converter path.
5. **Polyphase DC.** After DC normalization the interpolator phases have DC gains 1 ± 1e-5 (33 taps)
   and 1 ± 1e-6 (97/161). D08.3 anticipates this; no phase-only correction applied.
6. **R1 hash** differs from D14 (same dimensions). Original requested.
7. **K-weighting at 44.1 kHz** is derived from the analog prototype; BS.1770 tabulates 48 kHz only.

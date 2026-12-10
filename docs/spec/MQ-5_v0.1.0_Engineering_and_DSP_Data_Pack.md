# R4N MQ-5 v0.1.0 | Engineering and DSP Data Pack

**Implementation edition · 10 December 2026 · Windows x64 · VST3 audio effect · FL Studio first**

Companion to `MQ-5_v0.1.0_Claude_Code_Master_Prompt.md`. Read both through once before building. The identifiers below are stable. This is an engineering specification with executable investigations. No production binary, hardware capture, listening verdict or host benchmark is represented as completed.

**First launch shows the live spectrum at ±6 dB.** The owner may hide the entire upper section and continue using all controls by ear. A stored compact instance may reopen compact. Creating another instance must still show the spectrum.

## Contents

[01 — Contract and evidence](#d01) · [02 — Signal graph and timing](#d02) · [03 — Analog line](#d03) · [04 — Filter derivation](#d04) · [05 — Routing and interactions](#d05) · [06 — PUMP](#d06) · [07 — COMP and EXPAND](#d07) · [08 — CLIP and sampling](#d08) · [09 — DECLIP](#d09) · [10 — Controls and state](#d10) · [11 — Implementation and real time](#d11) · [12 — VST3 and FL Studio](#d12) · [13 — Spectrum and meters](#d13) · [14 — Hardware and overlays](#d14) · [15 — Performance](#d15) · [16 — Verification](#d16) · [17 — Reproducible investigations](#d17) · [18 — Sources and decision record](#d18)

<a id="d01"></a>
## 01 · Contract and evidence

**Owner requirements** are binding. **Engineering decisions** define the first build. **Seed values** are reproducible initial calibrations. Change a seed only with the before/after evidence in §16 and a recorded rationale. **Experiments** are comparisons with falsification criteria. Only §17 describes runs made for this handoff. Citations [Sxx] point to §18. All model parameter values below belong to MQ-5 unless explicitly attributed. No claim of a unique invention, measured vintage components or an exact transfer match.

| Selector | Left | Detent | Right | Amount represents |
|---|---|---|---|---|
| EQ | Cut | Unity | Boost | Static dB at bell center or shelf plateau |
| PUMP | Duck | Idle | Lift | Signed maximum dB at envelope peak |
| COMP | Optical compression | Idle | EXPAND | Sensitivity or detail intensity in % |
| CLIP | Variable clipping | Idle | DECLIP | Drive/intensity or restoration weight in % |

One selector per band. EXPAND and DECLIP are independent algorithms on the positive halves. No second static EQ under a creative curve. B1 is low shelf or high-pass. B2–4 are bells. B5 is high shelf or low-pass. A selected HP/LP remains active even at creative zero. In EQ with HP/LP, the Amount control parks at the detent with a clear FILTER ONLY readout and its stored amount is dormant. Resonance belongs to Q. Selecting a shelf restores the shelf amount. Show these rules in tooltips and test automation writing a dormant control.

**Working example.** Switch B3 at 400 Hz, Q 0.8 to COMP and turn left 40%. A quiet signal below the knee must see no permanent dip. A sustained, sufficiently strong signal causes measured gain reduction. Preserve the difference between the requested intensity outline and the measured activity. At zero even a stored makeup value contributes exactly zero. Right 40% brings forward quiet texture. Switching back to EQ restores the last EQ amount, initially zero. There is no hidden EQ cut.

**Scope.** Include all four selectors, creative behavior on filter edges, five independent channel routes, all monitoring, small curated preset set, high-refresh graphics and hardware controls in this version. Exclude sidechain buses, MIDI, envelope drawing, effect chains inside bands, switchable analog strength, generated noise, analyzer editing and automatic load-based quality changes. Sound quality comes first. Efficiency must allow multiple instances in a busy project. Stability is a release condition.

<a id="d02"></a>
## 02 · Signal graph and timing

### 02.1 Clock domains

Let F be host samples/s and R = 2F the main processing rate. Use normalized floating-point audio, unity peak = 0 dBFS. A time index denotes the source sample represented, even when computation occurs later. Stamp parameter frames, transport phase, monitors and audio with this source time. Use double precision in the reference. Maintain a raw L/R ring before Input, nonlinearities, channel transforms and filtering. Mono has one lane.

```mermaid
flowchart TD
    A[Host input] --> B[Raw history]
    B --> C[Clipping evidence]
    C --> D[Candidate correction]
    B --> E[Aligned raw]
    D --> F[Band and route weighting]
    F --> G[Restored input]
    E --> G
    G --> H[Input trim and 2x line]
    H --> I[Magnetic stage]
    I --> J[Pass filters and EQ]
    J --> K[Pump and dynamics]
    K --> L[Parallel clip corrections]
    L --> M[Valve return]
    M --> N[Decimation and gain]
    B --> O[Latency matched bypass]
    N --> P[Output selection]
    O --> P
```

This fixes a potential error in an all-parallel graph. An added repair after a high-pass could put removed bass back. Repair the incoming waveform first, using original L/R evidence. Apply input trim to the restored signal. Interpolate to R. Run magnetic stage, then all enabled pass filters, static bell/shelf EQ, PUMP and COMP/EXPAND, then CLIP and the line output valve. Decimate, compensate level if enabled, apply output trim. Analyzer post tap follows normal output before temporary audition. In each ordered group use B1 through B5. DECLIP is upstream even when its band number is high. CLIP cannot be repaired accidentally by another band in the same instance. A processor operating around a pass cutoff hears the surviving signal except for restoration, whose correction also passes through that filter.

### 02.2 Aligned latency decision

Start with a **fixed delay for an activated instance**, including bypass and zero. This is a design choice supporting sample-accurate crossings into DECLIP without moving audio or requesting PDC renegotiation inside an automation gesture. [S13,S14] The cost is a short delay even on pure EQ. Minimize it through measured evidence. No explicit quality menu. Suppress expensive restoration calculations when unused, while keeping raw history available.

Define M = ceil(0.006 F), H = M + 2 host samples. This covers the first missing sample through two trustworthy samples after a run of M. Store at least 2H + ceil(.1F) + maximumBlock + 8 frames, with absolute tags. Schedule the decision for a run from the oldest undecided sample. Never look past the available input. A raw bypass FIFO holds the **entire** latency.

| Contribution | Host samples |
|---|---:|
| Restore lookahead | H |
| Main linear-phase interpolation and decimation, odd length L0 each | (L0−1)/2 |
| Three additional CLIP rate changes up and back, 33 taps each | 8 + 4 + 2 |
| Centered nonlinear correction, one 16F tick plus 15 ticks of alignment | 1 |

A single 16F tick would be fractional at the host. Pad to 16 ticks total for an exact host sample. Thus CLIP bypass is 30 frames at R and total D = H + (L0−1)/2 + 15. All CLIP branches operate from the same bus with the same delay. Five CLIP bands incur one such stage delay. At 48 kHz L0=97 and D=353 samples, 7.354 ms. At 44.1 kHz L0=161 and D=362 samples, 8.209 ms. Verify by impulses through a linearized diagnostic build and separately a direct bypass. Analog frequency-dependent group delay is physical response, excluded from PDC.

For the production table use the padded value only. Keep matching FIFOs for detectors' UI timestamps, raw reference, pending changes and monitor taps. Filter interpolation delays at each stage affect automation alignment too. Upsample controls from source time rather than sampling current UI atomics downstream. On transport stop flush buffered audio if called with silence. At a discontinuity, invalidate repair spans crossing the cut. Do not fill missing future context with a fabricated peak.

**Latency experiment.** Compare the fixed plan with a shorter bounded predictor and a stopped-transport-only activation scheme in a branch. A shorter replacement must meet low-frequency reconstruction, automation and clean-null gates. Dynamic latency changes require controller-side kLatencyChanged and measured host reconfiguration. No first-peak loss, manual activation step, moving playback offset or unannounced higher delay. Return to owner if a materially different latency/product tradeoff becomes necessary.

<a id="d03"></a>
## 03 · Analog line and component mathematics

### 03.1 Why a reduced circuit

Use an input transformer equivalent with a nonlinear magnetizing branch and a loaded output valve model. The interactive EQ derives from RLC prototypes (§04). COMP adds a light-controlled resistive divider (§07). This gives separate, testable physical mechanisms for bass behavior, density, bandwidth and memory. A static waveshaper alone cannot represent the flux state. A large generic nodal matrix per sample wastes work on linear subgraphs. Eliminate linear unknowns analytically first. Compare the reduced equations with a slow independent trapezoidal modified nodal analysis (MNA) solve. Use a wave-digital realization as an alternative if an implicit loop becomes costly. Compare equal circuit targets and time steps.

Internal convention for calibration is 1 kHz sine at −18 dBFS RMS corresponding to +4 dBu, or 1.228 V RMS approximately. Thus one normalized sample unit corresponds to 1.228 / 10^(−18/20) V. This is a design reference. No assumed interface calibration. Distinguish peak fixtures in §17 from this RMS convention. Test ±24 dB trim, 0 dBFS sine, positive internal headroom, and extremely large finite adversarial buffers. Do not insert a safety limiter into normal audio.

### 03.2 Magnetic branch derivation [S01]

Let a Thevenin source drive an unloaded magnetizing branch through effective resistance Rs. Absorb linear reflected load into the source and resistance. Let λ be flux linkage in volt seconds, L incremental inductance around zero, V0 internal voltage unit, u = Rs λ/(L V0), normalized branch current Rs i/V0 = φ(u) = u + βu³. Then v = dλ/dt and KVL gives

    du/dt = ω [x − φ(u)]          ω = Rs/L
    v/V0  = x − φ(u)             β ≥ 0
    dz/dt = ω [x − z]            linear comparison winding

The linear comparison removes the ordinary high-pass loss of this auxiliary branch. Mix only the nonlinear difference. With h = ω/(2R), initial u=z=xprev=0,

    c = u_prev − h φ(u_prev) + h (x + xprev)
    solve (1+h)u + hβu³ = c
    z = ((1−h)z_prev + h(x+xprev))/(1+h)
    y = x + m [z − φ(u)]

Derivation follows by integrating each ODE using the average of both endpoint slopes. Example equivalent Rs=600 Ω, L=600/(2π·35) H ≈ 2.73 H. Seed β=.24, m=.08. Dimensionless branch parameters control curvature and return level. The 35 Hz time scale places more flux in the bass and reduces high-frequency intermodulation relative to a broadband cubic. No claim of hysteresis. The polynomial models reversible saturation only. The latter distinction matters for repeated low-frequency cycles.

**Proofs and traps.** The residual derivative 1+h+3hβu² is positive and at least one. Exactly one root exists, with sign c and magnitude ≤ |c|/(1+h). On the nonnegative half use this upper bound as Newton start or a verified warm start. Update the bracket, replace any out-of-bracket step with bisection. Stop at |residual| ≤ 2e−13(1+|c|), cap eight Newton and 48 bracket steps in the oracle. In production use the analytic solution or a bounded validated small-signal solver. For p=1+h, b=hβ>0, substitute u=2√(p/3b)sinh(t) and use sinh(3t)=3sinh(t)+4sinh³(t). Then

    u = 2 sqrt(p/(3b)) sinh(asinh((3c/(2p)) sqrt(3b/p))/3).

For b=0 take c/p. Reference this against Newton. Prefer the cheaper verified implementation. At DC, φ(u)=x=z and residual vanishes. At β=0, u=z identically. Near zero the correction is cubic, with low-order harmonic growth. For a continuous perturbation the homogeneous local time constant is positive, 1/(ω φ′). Trapezoidal stiff modes can alternate, so also run overload step and recovery tests. Clamp only the nonlinear model drive to a declared validated domain (seed ±32 normalized) and extend the correction continuously using a bounded shoulder above ±16, e.g. sign(x)[16+16 tanh((|x|−16)/16)]. Feed the same conditioned drive to both windings and pass the original linear x. Flag excursions for diagnostics.

**Comparison required.** Implement the full hysteretic Jiles–Atherton branch [S01] in the lab only after acquiring credible core parameters or clearly marking a synthetic sweep. Compare low-frequency loops, minor-loop memory, DC recovery, 50 Hz + 1 kHz IMD, solver failures and cost. Select it only if preference survives matched-level listening and workload tests. Keep the reduced branch as an independently traceable baseline.

### 03.3 Loaded output stage [S02]

A reduced triode law in the conducting region is I = K[max(Vg + Vp/μ,0)]^(3/2), Vp = B − Rp I. Choose bias with effective voltage E0 > 0 and I0 = K E0^(3/2). Write p = E/E0, s x = ΔVg/E0, ρ = Rp I0/(μ E0). Substitution gives

    p + ρ ([p]+^(3/2) − 1) = 1 + s x
    T(x) = ( [p]+^(3/2) − 1 ) (1 + 1.5ρ)/(1.5s)
    output = x + HP4 { mT (T(x) − x) }

The normalized current is polarity-corrected for the inverting plate voltage. T(0)=0, T′(0)=1 by implicit differentiation. The derivative of the left side is ≥1. For 1+sx+ρ ≤0 the current is zero. Otherwise solve on [0,1+sx+ρ] with safeguarded Newton as above. Constants ρ=.55 and s=.65 are load and drive seeds. An example realizing ρ is 100 kΩ, 1.1 mA, μ=100, E0=2 V. Pick a valid B and grid bias and verify physical headroom before describing any real operating point. This simplified law excludes grid current, Miller capacitance and supply sag. Test an alternate fitted triode model [S02] if overload topology is audible.

Use **mT=.04** as the first listening candidate, compare .12 (§17) and an internal linear control at matched level. No exposed amount. HP4 removes DC from the correction alone. With g=tan(π·4/R), b=1/(1+g), a=(1−g)/(1+g), d[n]=b(e[n]−e[n−1])+a d[n−1]. Reset both states to zero. Apply the bounded drive from §03.2 to the correction only. A small table of T(x)−x with monotonicity checks against the full transfer and cubic Hermite interpolation can eliminate per-sample root work. Explicitly split at cutoff, where higher derivatives are singular. Validate error in both value and first derivative. Retain exact fallback outside fitted intervals.

### 03.4 Independent component checks

Build the comparison using unknown terminal voltage, current and flux, residuals v+Rs i−V0 x, i−V0 φ(Rsλ/(LV0))/Rs and λ−λprev−(v+vprev)/(2R). For the valve solve plate current and plate voltage simultaneously from the two dimensional equations. Use wider precision for the reference and compare states, not only spectra. Sweep Rs and L together at constant ratio to verify normalization. Reject an apparent bass improvement that is just increased RMS or a hidden shelf. Null the isolated electronic correction for m=mT=0, then reintroduce each stage individually. Track H2, H3, H5, phase, crest loss, intermodulation and noise floor. No randomized component variation across instances, mains hum or dither on float outputs.
<a id="d04"></a>
## 04 · RLC-derived shapes, automation and selectors

### 04.1 Prototype and recurrence [S03,S04]

For a series RLC circuit driven by x, divide impedance by Lω0. Define ω0=1/√(LC), k=Rseries/(Lω0)=1/Q, p=s/ω0. The denominator is p²+kp+1. Normalized capacitor, scaled current and inductor outputs are l=1/D, b=p/D, h=p²/D respectively, all times x. Actual resistor voltage is k b. Thus h+k b+l=x. This circuit interpretation gives a useful invariant for code. Ideal control sweeps imply equivalent component changes. They need no literal digitally switched component bank.

Prewarp at processing rate R with g=tan(πfc/R). Trapezoidal integrators yield b=s1+g h and l=s2+g b. Substitute h=x−k b−l, solve for b, then reflect both memory states about their present values. Use this reference, including the signs.

```cpp
#include <cmath>
struct Outputs { double lo, bp, hi; };
struct Cell {
    double s1{},s2{};
    Outputs tick(double x,double g,double k) noexcept {
        const double b=(s1+g*(x-s2))/(1.0+g*(g+k));
        const double l=s2+g*b;
        const double h=x-k*b-l;
        s1=2*b-s1;
        s2=2*l-s2;
        return {l,b,h};
    }
};
```

Compute the reciprocal and coefficient products once per stationary segment. Bilinear mapping takes stable fixed poles to the unit disk for fc in (0,R/2), k>0. This does not prove arbitrary switching stability. Test alternating extremes and finite-time state energy. Use distinct states per band, route lane, filter section, activity detector and transition branch. Flush subnormals. Under silence clear states only after validated inaudibility and lookahead drain.

### 04.2 Static controls

Let d be signed dB, A=10^(d/40), G=A². Use a soft gain-Q interaction confined to ordinary bell EQ. For q in [.2,5], w=(q−.2)/4.8, r=(d/18)²,

    Qe = q + .32 q (1−w) r
    k = 1/(A Qe)
    y = x + (G−1) k b

The gain factor .32 is a tuning seed limiting the relative rise to 32% at extremes. This law is monotone in q throughout the interval and respects Qe≤5. At ±6 dB the relative increase stays below 3.56%. At center p=j the result is G. Equal opposite gains with the same q are reciprocal because numerator and denominator damping exchange. Bilinear warping limits symmetry in Hz near the top. Compare fixed Q, the seed and a stronger curve at ±1, 3, 6, 12, 18 dB. Keep the broadest curve that still allows focused musical control.

**Shelves.** Let K=√2 at the nominal shelf Q of .7. Map q to K=√2 (.7/q)^.18 clamped [1.18,1.9]. Lower K allows a modest shoulder. For low shelf replace g by g/√A and set k=K. Return h+K A b+A² l. For high shelf use g√A and A²h+K A b+l. At fc, substituting p=j√A or j/√A yields |H|=A. Opposite d inverts the transfer. At d=0 explicitly return x and keep desired states warm. Verify endpoint plateaus, overshoot and midgain across Q. Map shelf Q as shape, avoid promising bell-equivalent widths.

**Creative shapes.** Use C=k b with k=1/q on bells and at pass cutoffs. It is unity and real at fc. A static multiplier y=x+(G−1)C has |H|²=1+(G²−1)|C|², since Re C=|C|² on the frequency axis. This guarantees bounded steady response for each such section and accurately anchors the center. It also explains why just adding several deep negative corrections from the same dry bus could invert the signal. For variable-gain shelf processing use the shelf equations at the current signed gain without a permanent shelf. For energy extraction and nonlinear corrections use first-order complementary low or high taps with u=g/(1+g), low=z+u(x−z), z←2low−z, high=x−low. Re C=|C|² also holds here. For Q-responsive shelf detection use effective tap corner f'=fc·2^(σ·.25·log2(q/.7)) clamped to the frequency domain, σ=−1 low and +1 high. This seed focuses the detector with higher Q. Display the actual detector and the affected shelf separately. Test whether that offset is necessary before retaining it. Do not shift the user's static corner.

### 04.3 Pass filters

Use first-order low/high above, followed where necessary by normalized second-order sections outputting l or h. Seed Butterworth pole sets at physical q=.7. Slopes 6, 12, 18, 24 use respectively first order alone, Q=.70710678, first order plus Q=1, and Q=.54119610 followed by Q=1.30656296. For orders ≥2 multiply the last section Q by clamp((q/.7)^.55,.48,1.9). Leave the lower-Q stage fixed to limit internal peaks. This is deliberately a resonance macro. Show true cutoff response, including resonance. At 6 dB/octave the filter itself has no independent resonance. Q still shapes an active creative bell at the cutoff. In filter-only EQ disable Q at 6 dB/octave and explain why. A third-order filter's first section stays first order.

Seed creative cutoff-bell bandwidth from the same q. Maintain a zero intensity creative baseline with pass engaged. Pass slope and shape changes crossfade two independent lanes with the same input and aligned timing. Use raised-cosine complementary weights, not equal power for correlated signal paths. Record worst cancellation on slope changes and compare pole interpolation if objectionable.

<a id="d05"></a>
## 05 · Routing, overlap and audition

For stereo x=(L,R)ᵀ use an orthonormal transform M=(L+R)/√2, S=(L−R)/√2. Use its transpose for reconstruction. A mono route vector a is (1,0), (0,1), (1,1)/√2 or (1,−1)/√2. Project v=aᵀx, process v, add a(y−v). For Stereo process L/R separately and link dynamics using the mean of the two powers. Leave opposite lanes untouched. For M/S use detector normalization /√2 on projected amplitude to match dual mono calibration. Do not scale the reconstructed lane. Test a dual-mono signal through Mid and through Stereo. Global hardware coloration is outside the channel selection. For surgical isolation diagnostics bypass those stages only inside the harness.

For mono buses Stereo, Left and Mid operate on the single channel with unity normalization. Right and Side are silent projections, identity in the main path, labeled unavailable and dormant on restored mono projects. Preserve their stored state when moving back to stereo. No automatic selection changes.

**Interaction policy.** A common post-static analysis bus feeds the COMP and EXPAND detectors so another band's pumping never keys them. Use the current signal for applying the corresponding filter. PUMP and dynamics compose in band order to keep overlapping cuts multiplicative. For two coincident −5 dB PUMP envelopes at full depth expect −10 dB at the center on a steady signal. Ordinary linear static responses compose exactly in a common route. Different channel bases need matrix multiplication. In the analyzer compute H_total=H5…H1 in actual group order with H_i=I+(H−1)aaᵀ for projected lanes. Show L and R or M and S traces and identify crossfeed where applicable. Avoid a fictitious scalar response for a mixed matrix.

**Nonlinear overlap.** Compute CLIP lanes from one common post-dynamics bus. For correction c_i and intensity a_i∈[0,1], render dry + Σ_i [a_i c_i / max(1,Σ_j a_j W_ij)]. W_ij is the cosine similarity of 128 log-spaced |C|² samples multiplied by tr(P_i P_j)/√(tr(P_i²)tr(P_j²)), P=aaᵀ or I. Define W_ii=1. Use the per-lane version in production. Coincident copies at full scale produce one correction, orthogonal channels do not compete. This is a heuristic for partial overlap, not an energy bound. Cross-check against ordered serial and exact small matrix cases. If it causes level breathing during sweeps, test static frequency-partition weights before accepting. Recompute at absolute 128-host-sample ticks only when geometry changes, interpolate old/new W, cache responses and use analytic complex/rational power formulas. DECLIP has a separate shared estimate and the same per-lane weighting among DECLIP lanes only.

**Audition.** Only one audition at a time. Solo monitors the actual selected region, with a pass-edge bell when needed. Delta monitors a time-aligned local y−x, including the selected pass if present. For CLIP and DECLIP use their actual weighted correction. A pass plus creative delta spanning nonadjacent stages is the sum of aligned local changes, explicitly labeled LOCAL Δ. A true end-to-end difference requires a separate shadow run for diagnostics. Keep Solo/Delta momentary with mouse, keyboard and focus-loss release, clear on close, bypass, preset, restore and offline bounce. Do not save or automate audition. Fade monitor changes in 5 ms. Keep master trim and guard audition gain without a hidden limiter. Per-band bypass disables both pass and creative processing on that band.

<a id="d06"></a>
## 06 · PUMP

Use host quarter-note position Qn at the source sample. For division of denominator n and modifier m=1,1.5,2/3 the period P=4m/n quarters. At valid tempo b BPM, cycle time T=60P/b seconds. Positive offset o delays the attack. Compute p=fract(Qn/P−o) using floor, including negative pre-roll. For each valid block anchor at host position and integrate b/(60F) per sample between anchors. If the host provides tempo ramps integrate the piecewise function. A block-only tempo cannot guarantee within-block exactness. Test the same known transport curve across partitions.

Let a,r be attack and release fractions of period. Expose them as percentages and show computed milliseconds. If a+r>1 divide both by a+r, display effective durations. Use a and r positive and define S(t)=t³(10−15t+6t²) on [0,1].

    E = S(p/a)                         for 0 ≤ p < a
        1 − S((p−a)/r)                 for a ≤ p < a+r
        0                               otherwise
    d(t)=Amount_dB E
    G(t)=exp(log(10) d(t)/20)

The quintic satisfies endpoint value, zero slope and zero curvature at both joins. This is one shape with no hidden hold. Default 1/4, 5% attack, 75% release. At 120 BPM, −5 dB and zero offset the full-depth point occurs 25 ms after the beat, gain 0.562341, returning to unity at 400 ms. Offset can move the trough onto the beat. Apply bell or shelf dynamic gain from §04. Keep Q independent of amount. Reject envelope control-rate stair steps. Test sidebands under fastest automation and avoid treating desired rhythmic modulation as aliasing.

When host position disappears maintain phase from the last valid sample and BPM. If never supplied use 120 BPM anchored to stream start and show unsynced state. On detected seek or division change evaluate both phase laws with a 3 ms crossfade, shortened to at most 10% of T. For deterministic loops retain continuity when phases match. When stopped with no position movement return to unity for live monitoring via a 5 ms fade. On offline hosts lacking playing flags but advancing time, use advancing position. Log host limitations in tests. No wall-clock dependence.

<a id="d07"></a>
## 07 · Optical compression and fine detail

### 07.1 Shared detector [S05–S07]

From the isolated selector on the common analysis bus form nonnegative power P following §05. For every one-pole smoother use α(τ)=−expm1(−1/(Rτ)), state += α(target−state). Times below are seconds or explicitly ms. Start histories at zero. Detector L=10 log10(max(smoothed P,1e−15)) dBFS RMS. Increase averaging at bass frequencies to limit gain ripple. Use τE=clamp(.45/fc,.002,.025) s. Evaluate twice-frequency modulation for bass and intermodulation under two tones. A power detector and a light-dependent divider give separate calibration points for sensing and gain. Manual time constants remain internal.

### 07.2 COMP left

Let c=max(0,−signedIntensity), θ=−10−32c dBFS, knee width W=10 dB, r=3.5. For z=L−θ define K(z) as 0 below −W/2, (z+W/2)²/(2W) inside, z above W/2. Request A=min(24,c(1−1/r)K(z)) dB of *potential* reduction. The curve controls sensitivity and depth. The readout reports the actual result separately. Convert to normalized target conductance b=10^(A/20)−1. With series feed resistance Rs and photocell conductance b/Rs the ideal divider is 1/(1+b). Darkness is normalized out so complete darkness is unity.

Integrate fast light response f, persistent exposure e and slow trapped state t. At each sample in order:

    f ← smooth(f,b, b>f ? .009 : .070)
    e ← smooth(e,b/(1+b), .35)
    t ← smooth(t,b, b>t ? .25 : .50 + 2.5e)
    B = (1−.38e)f + .38e t
    reduction = 20 log10(1+B)

This is our engineering approximation of light and memory dynamics. A sustained event fills the slower component, unlike a short peak. The published Gray reference motivates temporal behavior, not these numeric constants. Compare 20 ms, 200 ms and 4 s exposures adjusted to similar initial reductions, then measure recovery to 50%, 90% and within 0.1 dB of rest. Expect longer recovery after long exposure. Record results instead of asserting hardware identity. Compare a single release pole, two independent poles and the exposure-weighted design.

Use engagement η=S(clamp(c/.03,0,1)) with S from §06. Actual dB = η(−reduction + makeup). Makeup can intentionally lift an active band even when the knee is idle. At center the module is an exact identity including makeup and all residues. For thickness feed the gain-controlled tap through a local instance of the loaded valve correction from §03 with mix .04 times η·reduction/(6+reduction), independent DC state. Add only this correction to the dynamic output. Validate aliasing of this local stage versus a high-rate reference. Report gain reduction before makeup. On direction reversal clear residual light at the exact idle state after the fast engagement fade, keep the shared power history warm. No COMP lever in EXPAND.

### 07.3 EXPAND right

Here expansion means fine detail recovery. Classic downward expansion suppresses the weak details the owner wants. An inverse optical gain law cannot infer what part is breath, air, texture or noise. Build this candidate and compare against upward compression and static high shelf baselines matched for level.

Let u=max(0,signedIntensity). Maintain power smoothers for fast, middle and bed with τf=max(.003,.35/fc), τm=max(.032,3τf), τb=.28 s. Convert to dB Lf,Lm,Lb with the detector floor. Estimate a background N as the second-smallest of the last 32 complete 25 ms minimum-Lm buckets. Use a fixed insertion network or bounded scan. Until 8 buckets exist use −84 dBFS. Clamp N to [−100,−48]. Smooth updated N for .15 s. Use absolute tick counters. Exclude startup empty windows. Let U(a,b,x)=S(clamp((x−a)/(b−a),0,1)).

    audible = U(max(−78,N+4), max(−66,N+16), Lm)
    fine    = U(.3,3,abs(Lf−Lm))
    quiet   = U(0,12,Lb−Lm)
    attackGuard = 1−U(3,12,Lf−Lm)
    hissGuard = 1−U(−6,5,Lm−Lwide) * U(3500,7500,fc)
    target = 6 u audible (.65 quiet+.35 fine) attackGuard hissGuard

Lwide is RMS of corresponding unfiltered bus over τm. The high-band guard attenuates dominant bright passages. It cannot reliably identify speech. Smooth positive target rises over 15 ms and returns over 4 ms to reduce emphasis at a new attack. Multiply by S(clamp(u/.03,0,1)) to ensure neutral. Apply positive dB with §04. At steady constant level fine and quiet vanish. At silence the gate closes. Record low-SNR missed detail and bright sustained cymbal behavior. A common failure is breathing when a steady bed follows a loud transient. Compare a cap of 3 versus 6 dB and slower bed release. Reject candidates that mainly increase hiss, spitty consonants, breath pumping or top-end loudness. Include nonvocal material. EXPAND has an activity meter and no additional mode selector.
<a id="d08"></a>
## 08 · CLIP and sample-rate conversion

### 08.1 A knee with a usable integral [S08,S09,S21]

Drive only the selected tap v. Let a=max(0,−signedIntensity), threshold T=10^((−3−33a)/20), softness s∈[0,1], width w=.95s, z=v/T, r=|z|, l=1−w, h=1+w. For nonnegative r the clipped amplitude is r below l, r−(r−l)²/(4w) in the knee and 1 above h. Restore the sign. At w=0 use min(r,1). The knee matches both slopes at the joins. Its first derivative goes from 1 to 0 without a negative slope. Peak amplitude of the tap tends to T. The main bus remains floating-point and may exceed T.

Compute only the clip **residual** f(z)=clip(z)−z. Its even primitive J with J(0)=0 follows by integrating the positive branch.

    J = 0                                           r ≤ l
        −(r−l)³/(12w)                               l < r < h
        −2w²/3 + (r−h) (1−(r+h)/2)                  r ≥ h
    if w=0: J = −.5 max(0,r−1)²

For pair u,v compute D=(J(v)−J(u))/(v−u). For |v−u| ≤ 1e−6(1+max(|u|,|v|)) use f((u+v)/2), splitting across hard corners if needed. In a same-side linear segment use the exact midpoint. In a same-sign quadratic knee use the factorization (B³−A³)/(B−A)=B²+AB+A². Use double. For automation evaluate both endpoints with the **same** center-sample T,w. Avoid differences of antiderivatives belonging to different transfer functions.

At 16F compute c[n]=T(D(z[n−1],z[n])+D(z[n],z[n+1]))/2. Centering removes half-sample skew of the first divided difference. Add the scheduling delay in §02. This modifies the residual's high-frequency amplitude, so measure transfer against a converged high-rate oracle. The dry path is untouched. At a=0, skip and return exactly zero. Apply weight a to the correction exactly once per §05. The combined effect is a drive increase with intensity and a smooth engagement. Compare the control progression on low and high crest-factor sources.

### 08.2 Containment

Let C be the causal selector and c the decimated distortion residual. Compute return (1−b)c + b C(c), with b=Containment/100. C has its own state at R. Do not filter the full dry signal a second time. The correction includes changed fundamental, IMD and harmonics. This affordable approach cannot isolate only newly generated harmonics. Check fundamental-level changes, phase and edge cancellations, especially on a shelf. Show the measured energy of the correction outside the selected region. Label it containment, never claim spectral brick walls. Alternative experiment subtract a least-squares projection onto the selected tap before containing the orthogonal residual, then restore that projection. Use 40 ms stabilized covariance and protect silence. Keep only if it reduces audible tonal drift and survives transients.

### 08.3 Sampling specification

Use even-rate doubling stages with linear-phase odd-length symmetric FIRs. For each input rate f design the rate-2f prototype h[n]=.5 sinc(.5(n−m)) Kaiser(n,10.5), m=(L−1)/2, sinc(x)=sin(πx)/(πx). Normalize DC by the sum. Interpolation inserts zeros and uses 2h. Decimation uses h and takes even time indices. Use integer commutator state across callbacks. Align the dry lanes. Optimize zeros, symmetry and polyphase evaluation. The center coefficient after normalization can differ slightly from .5. Never change only the interpolation phase. Test DC on both polyphases, impulse symmetry, pass ripple, transition and stop rejection.

| Input rate to stage | Taps | Use |
|---|---:|---|
| 44.1 kHz | 161 | Main 2× |
| 48 kHz | 97 | Main 2× |
| ≥88.2 kHz | 33 | Main or nested stage |

For other F ≥ 44.1 kHz below 48 kHz use 161. At 48–88.2 use 97 unless verified shorter. For 32 kHz and other unqualified rates compute a fresh design for pass edge min(20 kHz,.45F) and stop F−pass, test before advertising support. Limit to validated rates, return a clear setup failure outside the supported range. At high sample rates these prototypes protect the **audible** band. Also measure ultrasonic response through .45F. Use a longer first stage if ultrasonic attenuation inside the supported EQ range exceeds .05 dB. Check real filter cost before changing. Use identical processing for offline, except an explicitly tested higher-accuracy render path if it preserves tone, automation and timing. The reference oracle for tests uses 64× or more and a second doubling to check convergence.

The main design runs the line and EQ at 2F. For every active CLIP tap, upsample R→4F→8F→16F, compute centered correction and pad, then reverse through matching stages. Shift the input/control timestamps by the accumulated pre-delay. Up-only latency in these nested stages equals 7 host samples. Delay branch weights and post-containment controls to the logical output time. When inactive maintain dry alignment with the FIFO, never time shift a branch when optimizing. Warm one stage at a time from retained samples before unmuting. Benchmark very low rates, high-Q whistles, rapid threshold motion and intersample peaks. A single synthetic result in §17 cannot establish a universal alias budget.

<a id="d09"></a>
## 09 · DECLIP restoration

### 09.1 Evidence before coloration [S10,S11]

Hard clipping is many-to-one. Restoration is a conditional estimate. Identify candidates on the original L/R samples, before user trim, channel projection, magnetic branch, EQ or resampling. Never treat a loud sample by itself as proof. Mid/Side selects the correction after raw-channel detection. Keep the unaltered baseline. All positive CLIP lanes use one shared estimate per input channel. Expose confidence, accepted run count and correction peak in the overlay. Never report an inferred historical peak as fact.

**Detector seed.** On nonzero same-sign local extrema find runs of 3…M samples within ε=max(2×10⁻⁷,2×10⁻⁵ |T|) of the first sample magnitude T, with |T|≥.01, and two reliable samples each side. Require inward and outward slopes with signed endpoints below T−3ε and no second plateau in the guards. Exclude constant DC spans, long holds, silence, nonfinite boundaries, transport seams and synthetic square-wave plateaus in the negative suite. For a single event require a locally smooth approach and departure. Estimate normalized slope error from differences of the two left/right boundary slopes relative to inward and outward steps. Track recurring positive and negative thresholds independently for 100 ms, matching within max(4ε,.0002 T). Do not assume symmetry or full scale. Retain at most four recent rails per sign, overwrite the oldest. Learned thresholds may raise confidence, never repair a sample without local evidence.

Define signed normalized endpoints a,b before and c,d after a run with positive orientation and unity rail. Set p=b−a, q=c−d, i=1−b, j=1−c. Require p,q,i,j>0. E=(max(0,i−p)+max(0,j−q))/(p+q+i+j+1e−12). The final step into a plateau is censored. Penalize only an implausibly larger step, since a much smaller one may be legitimate. Use Cshape=1−U(.15,.55,E) and Cspan=1−U(.85M,M+1,N). Confidence=Cshape Cspan times 1 for repeated evidence or .65 for an isolated run. Require confidence ≥.35. Cap proposed restoration at twice the rail and attenuate implausible bridges whose unconstrained peak exceeds 2T using 1−U(2,3,peak/T). Validate on uncertain cases. These cutoffs are hypotheses. Keep naturally flattened/square, quantized, noisy, heavily limited and intentionally saturated clean examples in a held-out set. A detector can mistake deliberately clipped input for damage. The user engages repair explicitly.

### 09.2 Bounded reconstruction derived for this engine

For a positive flat run of N samples estimate unknowns y1…yN with known y−1,y0,yN+1,yN+2. Minimize Σ from k=0…N+1 of (y[k−1]−2y[k]+y[k+1])². Differentiation gives the fourth difference stencil [1,−4,6,−4,1] at each unknown. The second-difference operator has only affine null functions, removed by fixed guards, so the restricted Gram matrix is positive definite. The unconstrained solution is the cubic interpolating the four boundary samples. Thus we can replace a matrix solve with four **precomputed basis weights per position** or direct factored polynomials.

    K = {−1,0,N+1,N+2}
    y[t] = sum over j in K of x[j] product over k in K except j of (t−k)/(j−k)

For large N compute normalized Newton divided differences or factored Lagrange weights in double. Use guard indices relative to the run. Bounded-memory alternative evaluate the four cubic basis polynomials from N and t directly. No O(M²) table necessary. For negative clipping invert polarity, solve and restore sign. Project each candidate to [observed magnitude,2T], holding every reliable sample fixed. This pointwise projection is a baseline, **not** the exact constrained minimizer. Compare the exact constrained reference offline by projected gradient with step 1/16 on the half-squared difference loss (operator norm of second difference ≤4), preserving guards each iteration. Stop at relative step 1e−10 or 20,000 iterations and flag nonconvergence. Never run that stopping loop in the callback.

**More difficult inputs.** Prototype bidirectional autoregression as a competitor. Use up to 2M reliable preceding samples and available reliable future within H; never use future beyond H in a real-time candidate. Choose order min(12,floor(reliableRows/4)). Fit only intact lag rows with ridge 1e−4·trace(XᵀX)/order, using Cholesky on the regularized normal equations or QR offline. Predict toward the gap, bound unstable poles by rejecting fits with roots ≥.995, blend forward/backward by distance, enforce observed signs. Cross-validate on withheld adjacent intact samples. Compare sparse time-frequency constrained repair [S10] offline as a ceiling candidate, documenting window, overlap, objective and iteration budget. Accept a more costly method only if held-out recovery improves without additional false edits, deadline misses or latency conflict. Resampled clipping, very short peaks and soft saturation require separate detection studies. Test a regularized inverse of known soft knees on controlled simulations. For unknown soft limiting default to abstention unless validated evidence supports a correction. Do not pretend unobserved waveform history is recoverable.

### 09.3 Applying the estimate

For each accepted sample raw residual e=(estimate−input)·confidence. For each active DECLIP band route and filter that residual with C at F (use effective corner ≤.475F), then blend §05 with positive intensity. Add to the aligned original before Input. This can spread a correction to trustworthy neighboring samples via filter memory. Require exact preservation on the **unfiltered candidate**, then measure spread, correlation, phase and out-of-band energy on the delivered correction. A time-limited correction and ideal frequency confinement cannot both be exact. If no evidence occurs and filter tail has settled, return zero exactly. At center gate all correction including the tail. Reliable channel audio must not be fabricated from the opposite channel. Check M/S remapping with correlated and anti-phase cases.

**Scheduling.** Scan incoming samples once with a bounded run detector. On receiving the second guard attach four boundary values, length and confidence to a descriptor for its start. When that buffered position reaches the read head evaluate one cubic sample per channel per clock. No per-run O(N) write burst, no future reads. If deciding and consuming on the same tick, write detector results first. Oversized runs are discarded through the end of their plateau. Slots are keyed by absolute time, cleared on wrap and reset. At end-of-stream reject unguarded spans. Test runs crossing 1-sample blocks, sample-offset resets, oversize runs and ring wrap. The detection and cubic paths are bounded independently of damage density.

<a id="d10"></a>
## 10 · Parameter, user interaction and persistence contract

### 10.1 Mapping

Use unsigned 32-bit stable ParamIDs. Never assign by widget order. Store a canonical normalized value in [0,1] plus schema version, with values decoded by this version's maps. Round-trip using binary64. Let n be normalized. L(a,b)=a+(b−a)n. Exponential H(a,b)=a(b/a)^n. D(v)=round(n(v−1)) indexes a fixed v-element list. Boolean threshold .5. For bipolar A(B), t=2n−1, physical value=B·t(.45+.55|t|). Inverse follows from |t|=(sqrt(.45²+2.2|value|/B)−.45)/1.1, apply sign. Exact center .5. No dead band in automation. Snap mouse within 2 logical px of center only. Store per-mode amounts separately. Changing mode cannot reinterpret a stored EQ cut as clipping.

**Processing classes.** G smooth continuous dB with 5 ms time constant. FQ smooth log-frequency and log-Q over 8 ms. I smooth signed amount over 4 ms, explicitly land at zero once a centered target is within 1e−6 normalized or at a completed finite 12 ms center ramp. P smooth phase or depth changes per §06. X align and crossfade discrete changes over 10 ms. B use 5 ms aligned bypass. Continuous targets evaluated sample by sample at source timestamps with host interpolation first. Slew controls in the physical domain indicated. All rows below are saved, recalled and automatable unless marked view or transient. Decimals describe readout only. Reset by double-click, Shift for fine motion and right-click or Enter on the numeric field for exact entry. Validate typed units. Clamp only on commit and show the actual accepted value.

| Global ID | Display | Map, unit, default | Class and behavior |
|---|---|---|---|
| 1 | Input | L(−24,24) dB, 0, 0.1 dB | G before hardware, after repair |
| 2 | Output | L(−24,24) dB, 0, 0.1 dB | G after compensation |
| 3 | Auto Gain | Boolean off | X linked reference matching |
| 4 | Bypass | Boolean off | B VST bypass flag, raw delayed |
| 5 | Bank | D(2) A/B, A | view action, local state, host edits for recalled parameters, no automation ID published |

For band i=1…5 use base 1000+100i, plus offset. Prefix host names with B1…B5. Do not register shape or slope for B2–4. Reserve gaps. Keep inactive parameters available for automation. Prefix automation groups by band and mode.

| + | Name and purpose | Mapping, display and initial value | Class |
|---:|---|---|---|
| 0 | Mode | D(4) EQ / PUMP / COMP / CLIP, EQ | X |
| 1 | Shape | D(2) Shelf / Pass, Shelf, direction implied | X |
| 2 | Frequency | H(10,24000) Hz, 70 / 200 / 400 / 3500 / 12000, 3–5 significant digits | FQ |
| 3 | Q | H(.2,5), .70, 2 decimals | FQ |
| 4 | Slope | D(4) 6/12/18/24 dB per octave, 12 | X |
| 5 | Channel | D(5) Stereo/Mid/Side/Left/Right, Stereo | X |
| 6 | Band bypass | Boolean off | B |
| 10 | EQ gain | A(18) dB, 0, 0.1 dB | G with center landing |
| 11 | Pump depth | A(18) dB, 0, 0.1 dB | P with center landing |
| 12 | Comp / Expand | A(100) %, 0, 0.1%, signed direction label | I, divide by 100 for DSP |
| 13 | Clip / Declip | A(100) %, 0, 0.1%, signed direction label | I, divide by 100 for DSP |
| 20 | Rate | D(7) 1/1 through 1/64 by powers of two, 1/4 | P |
| 21 | Timing | D(3) Straight/Dotted/Triplet, Straight | P |
| 22 | Attack | H(.5,100) % of cycle, 5, 0.1% | P, normalize pair |
| 23 | Release | H(.5,100) % of cycle, 75, 0.1% | P, normalize pair |
| 24 | Offset | L(−50,50) % of cycle, 0, 0.1% | P, circular, positive later |
| 30 | Makeup | L(−12,18) dB, 0, 0.1 dB | G, COMP left only |
| 40 | Softness | L(0,100) %, 50, 0.1% | G timing in linear units, left only |
| 41 | Containment | L(0,100) %, 50, 0.1% | G timing in linear units, left only |

Effective fc=min(requested,.475F). Preserve the requested value over rate changes. Display both if limited. Parameter domains never depend on host rate. Initial B1 and B5 are shelves. At zero, no creative contribution even if makeup, softness or other latent amounts were previously nonzero. All four selectors remain independently recallable. On a sign reversal fade the outgoing residual to exact zero before the incoming one grows. Retain aligned dry audio. Never let opposite algorithms audibly stack.

### 10.2 State and presets

Separate view state per instance (spectrumVisible=true, range=6, scale=1, overlay closed), local A/B snapshots, and audio state. Range list ±3/6/12/18/24 dB. Store view state in project only. Factory or user sound presets never hide the spectrum or change UI scale. New instance and full factory reset restore visible ±6. A restored hidden instance remains hidden. No global last-hidden preference. Solo/Delta and temporary meters are transient.

Use little-endian magic MQ5S, u32 schema=1, payload length ≤1 MiB, CRC32 of payload and tagged length-bounded records for ID/value pairs, bank snapshots, active bank and view. Reject duplicate active IDs, nonfinite values, malformed lengths and unsupported major schema transactionally. Skip unknown optional fields by length, apply defaults to missing known ones and record migrations. Serialize targets without filter memories, meters, lookahead contents or pointers. Fuzz truncation and duplicate tags. Validate and publish a complete snapshot, never a partial state. Initially A=B. Switching saves the departing targets and recalls the other through X, with host-compatible parameter notifications. Copy A→B or B→A explicitly. Never write back automated changes recursively. Use a unique stable preset UUID and atomic temporary-file rename for user saves under a per-user R4N/MQ-5 directory. Support browse, favorites, initialize, save-as and explicit overwrite. No disk work on audio thread.

**Listening candidates.** Store factory examples with all unspecified values initialized. Keep trims neutral and A/B compensation optional. Start with B5 EQ +1.5 dB at 12 kHz, B3 COMP −25% at 400 Hz, B1 CLIP −18% at 90 Hz with 80% softness, B4 EXPAND +22% at 7.5 kHz, B2 PUMP −5 dB at 200 Hz, B4 DECLIP +55% at 3 kHz, and a bus example B1 +.8 dB/B5 +.7 dB. Audition separately, adjust and retain only approved examples while preserving the small factory set. Do not quietly enable a pass or audition in a preset.
<a id="d11"></a>
## 11 · C++ implementation and real-time invariants

### 11.1 Ownership boundaries

| Target | Owns | Must not depend on |
|---|---|---|
| mq5_math | transfer functions, coefficient generation, unit conversion | OS, plugin SDK, editor |
| mq5_dsp | cells, magnetics, tube, optics, filters, converter, bridge, channel projection | VST types or graphics |
| mq5_engine | fixed state arrays, schedule, mode transitions, transport, latency, taps | host/global singleton |
| mq5_lab | independent scalar oracles, stimuli, metrics, benchmarks | DAW |
| mq5_vst3 | processor, controller, queues, state, buses | graphics lifetime for audio |
| mq5_view | renderer, Blender assets, analyzer worker, interaction | engine mutability |

Each instance owns all mutable DSP states. Immutable FIR tables and atlas pages may be shared with explicit lifetime management outside processing. Prepare a maximum tile size such as 256 frames and chunk larger host spans. Keep original timestamps and queue cursors across tiles. Use structure-of-arrays for coefficients and state lanes where profiling supports it. Stereo instance processing is sequential across time. SIMD candidate lanes are independent channels, tap sets or parallel residuals. Never vectorize an IIR across time by pretending successive samples are independent.

```cpp
struct Frame { double l, r; };
struct Stamp { long long source; double quarters, bpm; unsigned valid; };
struct Config { double rate; int maxBlock, channels; };
struct Engine {
    bool prepare(Config);                 // inactive, allocate and precompute
    void reset() noexcept;                // bounded state reset
    unsigned latency() const noexcept;
    unsigned tail() const noexcept;
    // Adapter translates host sample spans, gestures and transport.
    // Engine processing never retains pointers into host memory.
};
```

**Scheduler pseudocode**

```text
for each source frame t:
  ingest all automation at t and compute one logical control frame
  read both inputs before any in-place output write
  replace invalid channel sample with 0 and contain fault to that lane
  enqueue raw, transport and controls, complete clipping descriptors
  if t-H valid: reconstruct residual at t-H using its controls
  else: inject a zero input with initialized controls
  feed restored input through trim and polyphase upsampler
  for both output phases:
    fetch time-correct interpolated controls
    step magnetic lane, pass and static cascade
    capture common analysis tap and update needed detectors
    run ordered pump and dynamics, collect clip candidates
    align common dry and all residuals by 30 main-rate samples
    apply containment, weights and valve return
    advance decimator including its phase bit
  align reference and auto gain, output gain, temporary monitor, bypass
  publish compact measurements if requested, commit output
```

Store parameter histories as dense per-sample values only for controls that need them or first implement a fixed ring of complete frames then measure. Count storage as (D+tile+8)·sizeof(ControlFrame) plus lane states and monitor FIFO. Avoid 40 identical FFTs when editors are closed. Keep time-based states in seconds and recompute coefficients on activation. Clear exact-zero contributions and handle transport reset independently of UI events.

### 11.2 Threads and transitions [S15]

Do all allocation, file I/O, FFT planning, image decoding, model fitting and resource disposal outside process(). No logger, waiting, exceptions, unbounded convergence, final shared-pointer destructor, UI dispatch, resizing or mutex in the callback. Use bounded SPSC rings with one actual producer and consumer each. Publish payload then release-store write cursor. Acquire-load before reading. Mirror for read cursor. Require lock-free cursor types with compile-time checks. If full drop visualization frames and publish a gap. Never discard audio or parameter changes to save display work. Keep FIFO storage on the processor side even if no editor exists. Teardown disables capture first and joins worker away from audio before reclaiming its memory. No use of an editor pointer in DSP.

For preset exchange prepare validated POD off-thread in a spare slot. Use a bounded command queue, sequence numbers and audio acknowledgement before slot reuse. Coalesce pending UI requests on the non-RT producer. Distinct VST processor and controller instances need an explicit transport [§12]. A state read must come from a stable snapshot. Avoid data races disguised as seqlocks over non-atomic payload. For RT-readable state use SPSC snapshots or a fixed triple buffer with exclusive ownership. Monitor invalid samples, fallback counts, overflows and worst iterations via counters sampled off-thread. Fault injection must not invalidate sibling channels or future blocks.

Discrete mode/shape/route changes use preallocated A/B rendering graphs and aligned 10 ms complementary fades. Cache common input history. Newly activated paths may pre-roll using bounded retained input for short FIRs. For long detector memory maintain low-cost shared histories or cold-start from the measured local RMS and explicitly ramp engagement. During a transition allow at most one pending newest discrete configuration. Apply the final pending state on completion, preserve continuous automation. Document coalescing for sub-10 ms discrete changes. No callback spikes from replaying seconds of input. Test repeated presets during playback. Headless and open-editor output must null for identical events.

<a id="d12"></a>
## 12 · VST3, DAW integration and release

### 12.1 Host boundary [S12–S16]

Use the native Steinberg VST3 3.8.x SDK family, CMake, C++20, MSVC x64, Win32 child view plus Direct2D/DirectWrite and WIC for image decode. Resolve and pin the exact SDK commit, dependencies and Windows SDK at build time. Check shipped notices and redistribution terms. Native VST3 exposes queue offsets, controller separation and process context directly. JUCE offers convenient editor and cross-format infrastructure, but MQ-5 currently ships one format and needs explicit event timing. Avoid adopting a wrapper without a queue-offset regression test. Stay with native integration unless an existing repository makes an equivalent wrapper materially safer. No third-party EQ, clipping, compressor or restoration engine. A vetted FFT backend for display is allowed with license record and impulse/normalization tests.

Register processor and controller with different permanent 128-bit class IDs generated once and committed with tests. Preserve both and all ParamIDs across renames. Vendor R4N, product MQ-5, version 0.1.0, category Fx|EQ. Offer matching mono→mono and stereo→stereo. Reject other layouts without altering existing state. No event or external sidechain buses. Implement kSample32/kSample64, handle zero-sample parameter flush, null or inactive buses and in-place buffers. Respect silence flags while draining state. Call setup and allocate only at valid lifecycle boundaries. Handle deactivate/reactivate, sample-rate changes and repeated editor swaps. Report exact D via getLatencySamples. Measure tail by impulses followed by silence. Start with a conservative D+ceil(5F) estimate, extend if any audio output remains above −120 dBFS then, distinguish silent detector history and avoid labeling silent recovery audible tail.

Read each IParamValueQueue in place with one cursor per registered ID. Interpolate normalized continuous points from last endpoint at offset −1 to each event, reaching the target at its offset, then hold. Step discrete points exactly at the supplied offset before X. Resolve duplicate offsets last-wins and validate ordering. No allocation or unbounded list construction. Complexity O(samples·activeQueues+events) bounded by supplied data. Use processContextRequirements for tempo, project musical time, continuous time and transport validity as needed. Treat missing context explicitly as §06. Persist controller and processor state separately, synchronize setComponentState. Apply beginEdit/performEdit/endEdit for gestures and full parameter updates for preset changes. Include host context menus where available.

Attach HWND through IPlugView, handle removed(), resizeView requests, onSize, checkSizeConstraint, content scale and host rejection. In same-process operation use a bounded, per-instance telemetry bridge with a validated pairing token and off-thread teardown. Where address spaces differ, transfer decimated display packets from a non-audio timer via connection messages or supported VST data exchange. Do not send raw pointers as messages. No assumption a component and controller share an object. Verify actual FL display transport, close/reopen and fallback. An analyzer stuck waiting on telemetry is a release defect.

### 12.2 Auto Gain

Measure aligned pre-trim dry and post-line wet before output gain with stereo-linked mean power. Start with K weighting per BS.1770-5 [S17], validating coefficients at each rate against the specification or an independent implementation. Do not reuse 48 kHz coefficients at 44.1 kHz. A working alternative comparison uses a 38 Hz second-order HP and +4 dB high shelf at 1.68 kHz. Label any approximation. Use matched 400 ms rolling or exponential energies, compute 10log10((Ed+ε)/(Ew+ε)), ε=1e−12. Freeze when either below −65 dBFS, bound ±9 dB, update on absolute 10 ms ticks with 1.5 s smoothing. For PUMP average over at least two periods when longer than 400 ms. Do not cancel intentional motion. Start at unity. Fade out to unity on disable. This is a matching aid, no standards-compliance claim. Verify it remains stable under silence, sustained bass and tempo changes. Bypass goes straight to the delayed raw stream regardless of trims.

### 12.3 FL and packaging

Pin toolchain in a Windows CMake preset. Suggested targets mq5_unit, mq5_lab, mq5_bench, MQ5_VST3. Build Release and RelWithDebInfo with precise math as reference, warnings high, test sanitizer-compatible builds separately. Run CTest and the matching SDK validator on the final bundle. Verify moduleinfo, class list, architecture, product/version resources, exported factory, clean dependency scan and SHA-256 of the actual shipped PE. Bundle path MQ-5.vst3/Contents/x86_64-win/MQ-5.vst3. Stage locally. Do not overwrite an installed build without authorization. Record identical hashes of tested and delivered binaries. Provide uninstall and rollback instructions. Cross-compilation alone cannot prove FL behavior.

On the owner's Windows FL Studio 25 setup record exact host, wrapper, OS, SSL driver, sample rate, buffer and build hash. Clean scan and rescan. Start with default variable buffers [S16]. Test mixer latency with parallel dry routing and an impulse, align and null with bypass. Record sample offsets across CLIP↔DECLIP and activate multiple instances. Exercise automation clips on every class, rapidly close the editor, reopen, resize, loop off-grid, change tempo, bounce from nonzero start, render silence tails and reopen a saved project after a cold restart. Compare realtime and offline captures using identical input, automation and warm-up. FL-specific wrapper changes are diagnostics only. Repeat key tests in an independent VST3 host if available. Report untested cases.

<a id="d13"></a>
## 13 · Display and metering

**Default acceptance screenshot is the expanded editor with the analyzer ON and ±6 dB scale.** Hide removes the entire top section and its gap, preserving hardware geometry, positions relative to each other, monitor access and current processing. A reachable SHOW SPECTRUM switch remains on the faceplate. If resize is refused use a compact internal view and offer a retry on the next valid size negotiation. No lost overlay access. Spectrum and curve are passive. No nodes, dragging, wheel Q, graph selection or click-to-create behavior. Range/show controls live on the bezel.

### 13.1 Spectrum calculation [S20]

From timestamped stereo post samples use periodic Hann window w[n]=.5−.5cos(2πn/N). At 48 kHz start with N=8192 for bass, 2048 for mids and 1024 for highs. Scale lengths by F/48000 to nearest power of two, cap at 32768. Resolution is F/N, e.g. 5.86 Hz at 8192 and 48 kHz. For a bin-centered non-DC, non-Nyquist sinusoid recover peak amplitude 2|X|/Σw. Use single weight at DC/Nyquist. Stereo average **powers**, not complex channels. For integrated noise use one-sided weighted |X|²/(N Σw²) rather than coherent-tone calibration. Distinguish peak display and integrated noise test. Evaluate anti-phase cancellation explicitly. Interpolate powers on a log grid spanning 10 Hz to min(24 kHz,.475F) using peak-preserving pixel bins, crossfade adjacent analysis windows around 180–360 Hz and 2–4 kHz. Align time centers when comparing levels. Long bass windows necessarily respond later. A fast short-window trace may lead them. Never delay audio for a plot.

Analyzer amplitude axis is separate from EQ scale, seed −96…0 dBFS, readable overload continuation. EQ y/H=.5−dB/(2·range), x/W=ln(f/10)/ln(fmax/10). Clip traces to the bezel with offscale indicators. Smooth display power via elapsed real time, seed 18 ms rise and 220 ms decay. Use an 8 ms analysis hop for short frames, 16/32 ms for mids/bass. Render using the actual display refresh where practical, interpolate only presentation. Benchmark 60/120/144/165 Hz on available hardware and report actual percentiles. Coalesce stale frames, use dirty regions. Disable analysis FIFO writes, FFT work and analyzer paints once hidden. When the editor is absent suspend all optional UI work. A stalled visual worker cannot stall audio.

### 13.2 Semantics

| Element | Rendering rule |
|---|---|
| EQ / HP / LP | White or neutral line calculated from actual coefficients. No band colors. Draw static small-signal response with dynamic stages at unity. |
| PUMP | Depth outline plus rhythmically filled current curve sampled from the engine, including positive movement. |
| COMP | Dotted requested sensitivity, separate live measured reduction excluding makeup, makeup shown in overlay. |
| EXPAND | Requested positive intensity and measured detail-gain region. |
| CLIP | Show selected processing zone and energy of aligned correction, including energy outside. It contains altered fundamentals and intermodulation. Label Δ energy rather than claiming all bins are harmonics. |
| DECLIP | Distinguish requested repair region, actual correction energy and accepted damage. Silence shows no invented activity. |

Use distinct visual colors for active creative functions only, supported by line style and labels. No permanent band color, hardware rainbow rings or false dB conversion for percentages. For percentages normalize vertical outline to a separate labeled intensity axis, 100% = half panel. Decouple it from EQ zoom. For dynamic dB use actual instantaneous frozen transfer, labeled as such. For nonlinear overlays apply time-aligned short FFTs to actual local differences. Send only where active. Digital input and output sample-peak meters remain on the faceplate with 1 s peak hold, over indicator and numeric reset. Detailed reduction, expansion, clipping and repair meters live in settings. A measured peak above zero is not proof of clipping.

<a id="d14"></a>
## 14 · Visual reference inventory and interaction

### 14.1 Supplied references

| Ref | File and SHA-256 | Apply | Exclude or adapt |
|---|---|---|---|
| R1 | `image.png`, 1200×800, `38c12897edc3f783b19dc5e620fa877c1576fe126ab0d2ca47642d3f90bd2be1` | Top graph approximately x=75…1130 y=75…402. Five columns, larger amount and smaller Q. Default ±6. | Original rough spacing and two rows updated to three. No literal sketch text or plain white wireframe finish. |
| R2 | `image(1).png`, 818×365, `64b2578a284c60e0ec3e8236ba6d32f1ef9bfc339ee7e605b32ded5827595725` | Inspect main knob near (196,150), diameter about 60 px. Dark molded faceted body, crisp narrow ivory index, top bevel, irregular reflected highlights and contact shadow. | Knob material and geometry only. No copied pixels, branding, host chrome, wood, meters, controls or mandatory blue panel. |
| R3 | Pro-Q 4 analyzer and settings inspiration [S20] | Fine log grid, clear restrained curves, fluid movement, contextual overlay legibility. | Passive graph, original styling, no copied assets. |

If supplied names differ match by dimensions and content. If the images are missing use the measured inventory for prototypes, continue independent work and obtain originals before claiming reference fidelity. Approved owner feedback overrides previous artwork.

### 14.2 Buildable layout proposal

At 1200 logical px width use 76 px side margins around a 1048×324 graph near the top, bezel plus graph consuming 370 px height. Use a 560 px hardware section with column centers 136,368,600,832,1064. Within hardware use y=34 selector/shape, y=121 Amount Ø100, y=253 frequency Ø86, y=369 Q Ø78, y=447 contextual button and y=516 global strip. Allocate numeric displays beneath each dial with at least 8 px clear between hit regions. Total expanded 930 logical px, compact 560. Fit on 1080p and 768p desktops by selecting initial zoom from available host work area and chrome. Prefer 75–150% with 5% steps, support larger high-DPI scales, host constraints and keyboard access at minimum. Test 100/125/150/200% OS scaling. Never clip the settings button to make the graph fit. Reserve global strip for Input, Output, Auto Gain, Bypass, A/B and copy, digital meters, presets, scale and Spectrum. Preserve identical knob sizes when collapsing. No routing, Solo, Delta or per-band bypass added to hardware.

Contextual button reads EQ SETTINGS, PUMP SETTINGS, COMP SETTINGS or CLIP SETTINGS, switching to EXPAND or DECLIP on the right. Anchor overlay within the hardware rectangle so it works expanded or compact. Semi-transparent scrim and textured glass plate over a cached background, clear focus border, readable typography, active band title, route selector, Solo, Delta, band bypass, applicable mode fields in §10, and live detailed meters. Put slope in edge settings. Visible close, Escape, outside click, restore keyboard focus and release audition. Overlay must not steal FL shortcuts when unfocused. Vertical drag over 180 logical px for a full turn, Shift 10× fine, keyboard arrows, visible readout and manual numeric entry. Preserve pointer capture outside the window, end host gesture on focus loss. Test clicking the bipolar detent and sweeping slowly across zero.

### 14.3 Blender production and owner decision

Make at least four original **renders** using the same camera, geometry and exposure. Suggested studies are midnight enamel with warm ivory print, graphite with silver machining, brushed champagne aluminum, and muted deep blue with white markings. Show expanded, compact and one active overlay at actual size plus a 2× knob crop. Obtain the owner's palette selection before locking production materials. Continue functional work during that decision. No brand-specific assets or actual screenshot skin.

Build in physical units, orthographic camera near panel normal, shallow visible bevels, 10–12 subtly nonuniform grip facets as prototype, molded cap roughly .88 body diameter, inset index about .035 diameter wide from radius .10 to .43. Adjust by overlaying silhouettes against R2. Seed roughness .20–.32 for resin, softer sidewalls, micrograin below a printed mark's width. Broad upper-left key and narrow rim cards to produce controlled rectangular highlights, real occlusion under rim and recesses, consistent light across sizes. Inspect roughness, normals and UV anisotropy at 200%. Color-manage the Blender display transform once, tag exported sRGB, composite premultiplied alpha correctly, test black fringes and small-scale aliasing. Record exact Blender version, scene, lighting and export script [S19].

Render angle frames with geometry rotating under fixed lighting. Start with 181 samples over 270°, compare 271 and adjacent-frame interpolation against true intermediate renders. Separate an analytic antialiased index only if it remains physically convincing. Never rotate a baked shadow with the cap. Share cropped atlas pages across dials and instances. 181 RGBA8 frames at 224² cost about 34.6 MiB before compression, mipmaps and device replicas. Bound decoded caches, lazy-load larger tiers off-thread, recreate device resources after device loss. Cache static faceplate, marks and shadows separately. Compare contact sheet and actual FL screenshots, not just Blender renders. Owner approval remains the aesthetic gate.
<a id="d15"></a>
## 15 · Performance plan and diagnostics

Target the owner's i5-11600K, 16 GB DDR4, RTX 3060 Ti and SSL 2 MKII on Windows x64. Test 512-sample production use and 64/128-sample stress. The DAW graph shares each deadline. Use elapsed callback time divided by N/F, excluding startup only in steady-state plots. Report startup separately. At 48 kHz deadlines are 1.333 ms for 64 and 10.667 ms for 512. For a working goal of 10 serial ordinary instances reserving 70% for everything else, an equal share is .03N/F or 40 and 320 µs respectively. For three heavy instances with the same reservation the shares are 133 and 1067 µs. These are provisional **p99 engineering investigation triggers**, not measured guarantees or evidence that summed percentiles predict a chain. Measure the actual combined path. Any reproducible plugin-attributable underrun in the target project blocks acceptance.

| Case | Exact setup | Bottleneck to isolate |
|---|---|---|
| N | Initial state, silence and seeded noise separately | Line, PDC, idle detectors |
| T | B1 +1, B2 Pump −5, B3 Comp −40%, B4 Expand 25%, B5 +1 | Common detector, coefficient changes |
| C | Five CLIP left 80%, widths 0/.25/.5/.75/1, overlapping taps | Nested converters, primitive differences |
| R | Five DECLIP 100%, run lengths 3, 49, M and M+1, random boundaries | Shared evidence, per-band residuals |
| X | Toggle mode, route and preset every 20 ms and sweep all continuous targets | Duplicate transition work, state handoff |
| V | T plus expanded analyzer at monitor rate, overlay, compact and closed | Frame pacing, GPU, telemetry |

Run 44.1/48/88.2/96/192 kHz × 32/64/128/256/512/1024, plus deterministic irregular partitions including 0,1,7,31,63,127,257,513. Cover N/T/C/R/X headless, V at realistic project settings. Sweep 1,5,10,20,40 instances in both serial and parallel FL layouts, stop and document saturation safely. Screen with short runs then confirm corner cases with ≥100,000 callbacks in the lab and 30 minutes in FL, plus an overnight lifecycle soak on the candidate. Record OS, clock policy, host, driver, compiler flags, commit, affinity, timer overhead, thermal state, active routes, allocation counts, resident and peak memory, graphics memory per editor, mean, median, p95/99/99.9, worst, overruns and gaps. Never print from process(). Compare original and optimized builds on the same machine with identical stimuli, ABBA order and confidence intervals across runs.

**Cost accounting.** Main cells cost O(2FNcells) updates per second per channel. A 33-tap symmetric halfband needs only eight symmetric off-center pairs and a center term for its nontrivial convolution. Benchmark the actual phase kernels. At 48 kHz five stereo clips at 16F reach 7.68 million high-rate stereo-lane sample evaluations per second counting both channels. Reuse previous divided differences for stationary parameters. Skip whole idle residuals, compute unchanged coefficients once, vectorize independent lanes, cache immutable tables, and compare branch and instruction counts. Optimize the largest measured cost first. Compare every candidate against the unoptimized reference. No silent shortcuts. A lower factor requires equal or better full-band transfer, folded error, timing and listening results.

**Troubleshooting order.** For sharp bass noise inspect slow detector ripple, core flux, DC state and discontinuous control lanes. For loss of width null pure Side and verify orthonormal lane reconstruction. For a comb during bypass inspect source timestamps, converter phase and monitor FIFO lengths. For harsh CLIP compare the isolated residual at 16F, the constant threshold case and each decimator. For missed repair inspect confidence, rail length, guard and abstention counters. For CPU spikes trace cold atlas decode, pre-roll work, preset destruction and denormals. For stale FL builds print the loaded module path and externally hash its binary, then rescan with version confirmed.

<a id="d16"></a>
## 16 · Verification and decision gates

Numerical limits below are project tolerances. They buy margin over calculator roundoff, ordinary gain readouts and the measured probe baselines. They are not universal perceptual laws. On failure isolate the earliest divergent stage with matched timestamps, reproduce on a minimized fixture, fix and retain that fixture. A listening failure can reject a passing measurement.

| ID | Procedure and acceptance | Interpretation / corrective path |
|---|---|---|
| T01 | At all rates excite linearized each-cell impulse and complex swept steady tones from 10 Hz to min(20 kHz,.45F), allow ≥12 decay constants. Compare to independently calculated bilinear response within .01 dB and .1° where gain >−80 dB. Check zeros by absolute amplitude ≤1e−6. Opposing bell pair peak residual <1e−10 double. | .01 dB is 1/10 of display step. Check prewarp, signs, Q and shelf midpoint. Avoid unstable phase tests near a null. |
| T02 | Zero each module including stored makeup and compare settled output to the identical analog path with that module dormant. Bit equality for identical paths, otherwise double peak <1e−10. Retain pass filters in both baselines. Global settled bypass equals raw delayed D bit-for-bit for finite float fixtures including in-place operation. | Detect residual EQ, dual dry paths and latency slips. Bypass is independent of color. |
| T03 | Evaluate normalized and dimensional component models from silence, impulses, asymmetric pulses and tone pairs. Solver residual ≤1e−10 relative to 1+drive for normal domain. Sweep trims and repeated 1/10/20/40 stages. Normal-level 50 Hz and 1 kHz seed fundamental change <.1 dB single pass. No static noise or nondecaying offset. | Check reference calibration before judging warmth. Log H2/H3/IMD and owner comparison. |
| T04 | Ideal L/R, Mid, Side, anti-phase, dual-mono and orthogonal inputs. Isolate selected module, linear global line, verify disabled projection leak <1e−10 peak in double, all 25 route pairs, coincident CLIP/repair full corrections equal one copy. | Catches normalization and overlap errors. Test mixed bases as matrices. |
| T05 | 60/120/137/200 BPM, all divisions, triplet/dotted, negative starts, loop, jump, missed flags, tempo ramps. Compare control peak location to independently integrated host timeline within one host sample when time data suffice. Full depth within .01 dB on the control lane. | Check offset units and source delay. Separate filter settling from envelope values. |
| T06 | Stepped 400 Hz, silence, 50 Hz carrier and exposure cases §07. Zero no static gain; increasing c increases settled reduction at a driven level. Longer exposure increases recovery at matched initial reduction. Report step traces and bass ripple. | Inspect knee, history and detector. Reject chatter, pumping or level-only preference by ear. |
| T07 | Compare quiet modulated detail on stable bed vs stationary floor and silence. Enhancement ≤6.01 dB control, silence zero, bright bursts guarded, monotone intensity on identical histories. Test hiss, breathing and consonants independently. | If only noise improves, revisit evidence gate and owner listening. |
| T08 | Sweep knee value and slope, opposite signs, impulses, two tones and 9973 Hz §17. Individual FIR audible pass ripple <.001 dB, stop peak below −95 dB on defined grid. Seek ≤−85 dBc nonfundamental in the §17 hard case on the isolated production tap. Compare 64× and 128× residuals across frequency/level and plot worst cases. | Margin from measured ideal probes, no blanket claim. Examine wanted in-band harmonics separately. Investigate failures before integration. |
| T09 | Run unknown-mask and known-mask tests separately. With known guards reproduce §17 within .05 dB. Clean silence and sine suite no accepted runs; evaluate percussion, square, rounded, quantized and asymmetric inputs with confusion table. Unknown-mask 200 Hz and 1 kHz .8-rail full-band candidate improve error ≥6 dB versus clipped on these isolated fixtures. | 6 dB halves error norm. Report misses, confidence and damage on reliable samples before and after weighting. Reject systematic false repair. |
| T10 | Same input and sample-time events under listed partitions, identical transport. Double peak difference ≤1e−9, float ≤2e−6. At discontinuities examine difference against high-resolution event oracle. Test Auto Gain, A/B, overshoot, rapid complete loops and transitions. | Find callback-dependent coefficients, event cursors and FIR phase resets. No arbitrary click threshold on intentional transients. |
| T11 | Stress silence, denormals, nonfinite injection, +24 dB trim and extreme finite bursts. Allocation instrumentation zero in RT. No invalid output, OOB, races, deadlock or growing memory. Test malformed state and repeated activation. | Use ASan/UBSan where supported, independent race tests, symbolized crash stacks and RT audit. |
| T12 | Validate §15 matrix and under-load UI. Gate on zero confirmed real-time defects and owner-target session, log misses and p99 excursions even if average passes. | Reprofile individual stages and full graph. |
| T13 | SDK validation, actual scan, routing, automation, saved projects, render, sample counts, PDC, version hash per §12. Round-trip all normalized settings within 1e−12 in own double state. | Host rounding reported separately. Never substitute a unit test for FL results. |
| T14 | Clean instance and initialized state expanded at ±6. Hide, use every overlay, recall hidden, new instance visible, load preset, resize, show again. Compare closed/hidden/expanded processing exactly for same timeline. Verify no analyzer frames produced hidden. | UI state must never affect DSP. Verify graph cannot modify audio. |
| T15 | Compare every palette, reference, knob sweep, highlight, frame time, overlay and scale per §14. Include screenshots at actual host size and compact view. | Visual sign-off by R4N required. |
| T16 | Owner listening below, reviewed preset set and release archive. | No subjective sign-off by proxy. |

**Listening protocol.** Use generated diagnostic signals plus owner-authorized recordings for which processing and monitoring are permitted. No music is supplied or required by this handoff. Freeze a single source per comparison. Use same pre-roll and input gain. Independently match perceived level after processing with static gain, target within .1 dB integrated on active sections, report peaks and residual level error. Randomize hidden identities and order. Include hidden repeat and untreated control. For audibility use ABX separately from preference. With 16 preregistered independent binary trials 12 or more correct has one-sided binomial probability 2517/65536≈.0384 under chance. Correct multiple comparisons, record uncertainty and listener fatigue. Do not equate detectability with preference [S18]. For preferences ask R4N to score bass definition, width, transient integrity, detail, harshness, hiss, pumping, restoration plausibility and overall preference. Compare single vs stacked, sparse vs dense, mono vs stereo at safe listening levels. Keep the unprocessed reference. Record decisions and retest regressions.

<a id="d17"></a>
## 17 · Reproducible investigations completed for the handoff

These are small model probes. Python with NumPy 2.3.5 and SciPy 1.17.0, deterministic generated diagnostics only. No DAW, production SIMD, real converters in the nonlinear runs, owner recordings or human listening. Run the block below as a single script. Numeric differences in last digits are expected. Tests isolate specific assumptions.

| Investigation | Observed | Decision |
|---|---|---|
| Bare line, valve mix .12, 48 kHz peak −6 dBFS | 50 Hz fundamental −.00585 dB, H2 −56.62 dBc, H3 −75.20 dBc. 1 kHz −.00135 dB, −56.61 and −85.64 dBc. | Third harmonic is more present in bass in this case. No proof of subjective definition. |
| Serial line, valve mix .04, 50 Hz peak .5 | 1, 10, 20, 40 passes H2 −66.18, −46.19, −40.18, −34.18 dBc. Fundamental −.005, −.049, −.097, −.190 dB. | Prefer .04 for initial comparison. Cascaded harmonics accumulate coherently. Serial stress differs from parallel tracks. |
| Bell analytic center | Worst 2.84×10⁻¹¹ dB over 300 combinations, direct host-rate test. | Supports algebra, not automation. Separate compiled C++ test below. |
| Known-mask curvature, .8 threshold | 2 ms cap missed all 50 Hz runs. 6 ms cap accepted 100 runs of length 197 with 29.870 dB error reduction. 200 Hz 28.923 dB, 1 kHz 26.224 dB, 5 kHz 0 dB. | Use 6 ms initial cap. Short high-frequency runs can be missed. |
| Known-mask two-tone and noise | 6.631 dB and .002 dB improvement respectively. | Highly signal dependent. Require guard evidence. These are upper-level baseline studies before weighting or blind detection. |
| Coherent sine hard clip at 9973 Hz | Ideal in-band folded energy at 4/8/16× direct −45.86/−54.50/−70.65 dBc. Centered residual −77.44/−83.83/−103.69 dBc. | Test 16× nested with centered residual. Fundamental amplitude at 16× centered 1.23431 vs 1.23251 at 32×. Report bias as well as alias. |
| Individual converter grid | Worst stop peak about −102.81 dB and ripple under .0001 dB through 20 kHz for printed cases. | Validate cascades and commutators independently. |

Declipping improvement = 20log10(||original−clipped||₂ / ||original−estimate||₂) over full record. The probe supplies exact rail membership, ignores ambiguous samples and tests only the unconstrained cubic followed by a pointwise clamp. Clip bins use a one-second coherent periodic record, rectangular DFT and ideal bin selection through 20 kHz. Odd multiples above the fundamental exceed that band. This favorable single frequency must be repeated across levels and other frequencies.

**Additional detector experiment.** A two-sided slope mismatch using absolute differences with a .45… .90 guard failed every clipped 1 kHz peak because E≈.856 even on legitimate peaks. With the revised one-sided guard in §09 the detector below accepted 100/400/2000/0 runs at 50/200/1000/5000 Hz. Improvements were 24.253, 27.054, 25.971 and 0 dB respectively. No runs accepted in those four unclipped controls. This tests detection on one repeated rail per polarity without known masks. The batch probe uses a single recent rail per sign, fixed 48 kHz, exact fixtures and no routing, production scheduling or band weighting. Test additional phases, noise, natural recordings and multiple thresholds before drawing conclusions. The short high-frequency case continues to fail. Investigate 1–2 sample repair with repeated matched rails and strict negative controls before expanding eligibility.

**Compiled check.** Using the §04 Cell, g++ -O2 -std=c++20, zero state, rates 44100, 48000, 88200, 96000, 192000, fc={10,200,400,16000,.475F}, q={.2,.7,5}, d={−18,−5,0,5,18}. At 2F cascade the §04 bell at fixed q with its opposite gain on a unit impulse for 5000 samples. Worst absolute residual against the impulse over 375 pairs was 5.135×10⁻¹⁶. This tests the recurrence with constant coefficients, not the full EQ implementation.

```python
import numpy as np
from scipy.signal import lfilter, firwin, freqz
from scipy.linalg import solveh_banded
def db(x): return 20*np.log10(np.maximum(np.abs(x),1.e-16))
def core(x,F):
    h=np.pi*35/F
    u=z=prev=0.
    y=np.empty_like(x)
    for i,a in enumerate(x):
        c=u+h*(a+prev-u-.24*u**3)
        for j in range(3):
            u-=(u*(1+h)+.24*h*u**3-c)/(1+h+.72*h*u*u)
        z=((1-h)*z+h*(a+prev))/(1+h)
        y[i]=a+.08*(z-u-.24*u**3)
        prev=a
    return y
def valve(x,F,mix=.12):
    rho=.55; s=.65
    p=np.maximum(0,1+s*x/(1+1.5*rho))
    for _ in range(6):
        p=np.maximum(0,p-(p+rho*(p**1.5-1)-1-s*x)/(1+1.5*rho*np.sqrt(p)))
    e=mix*((p**1.5-1)*(1+1.5*rho)/(1.5*s)-x)
    k=np.tan(np.pi*4/F)
    return x+lfilter([1/(1+k),-1/(1+k)],[1,(k-1)/(1+k)],e)
F=48000
for f in [50,1000]:
    for level in [-18,-6,0]:
        x=10**(level/20)*np.sin(2*np.pi*f*np.arange(2*F)/F)
        y=valve(core(x,F),F)
        a=np.abs(np.fft.rfft(y[-F:]))*2/F
        print('line',f,level,np.round([db(a[f])-level,db(a[2*f]/a[f]),db(a[3*f]/a[f])],5))
def svf(x,g,k):
    b=l=0.
    for a in x:
        v=(b+g*(a-l))/(1+g*(g+k))
        w=l+g*v
        b,l=2*v-b,2*w-l
        yield v,w
for fs in [44100,48000,96000,192000]:
    err=0.
    for fc in [10,200,400,16000,.475*fs]:
        for q in [.2,.7,5]:
            for gain in [-18,-5,0,5,18]:
                A=10**(gain/40)
                k=1/(A*q); g=np.tan(np.pi*fc/fs)
                z=np.exp(-2j*np.pi*fc/fs)
                p=(1-z)/(g*(1+z))
                err=max(err,abs(db(1+(A*A-1)*k*p/(1+k*p+p*p))-gain))
    print('bell',fs,err)
x=np.random.default_rng(5).normal(size=48000)
v=np.array(list(svf(x,np.tan(np.pi*400/F),1/.7)))[:,0]
print('zero',np.max(abs(x+0*v-x)),'peak bp',max(abs(v)))
def bridge(b):
    n=len(b)-4
    # b = last two valid, clipped run, first two valid, polarity positive
    ab=np.zeros((3,n)); ab[2]=6; ab[1,1:]=-4; ab[0,2:]=1
    r=np.zeros(n)
    r[0]+=4*b[1]-b[0]; r[-1]+=4*b[-2]-b[-1]
    if n>1: r[1]-=b[1]; r[-2]-=b[-2]
    return np.clip(solveh_banded(ab,r),b[2:-2],2*b[2:-2])
def test(x,T):
    u=np.clip(x,-T,T); y=u.copy()
    edges=np.flatnonzero(np.diff(np.r_[False,abs(u)==T,False]))
    lengths=[]
    for a,b in edges.reshape(-1,2):
        if a<2 or b+2>len(x) or b-a<3 or b-a>cap: continue
        if np.any(abs(u[[a-2,a-1,b,b+1]])>=T) or np.any(u[a:b]!=u[a]):continue
        s=np.sign(u[a]); y[a:b]=s*bridge(s*u[a-2:b+2]); lengths.append(b-a)
    print('oracle',len(lengths),max(lengths,default=0),round(db(np.linalg.norm(x-u)/np.linalg.norm(x-y)),3))
t=np.arange(F)/F
for cap in [96,288]:
 for f in [50,200,1000,5000]: test(np.sin(2*np.pi*f*t+.27),.8)
test(.7*np.sin(2*np.pi*437*t)+.27*np.sin(2*np.pi*3239*t+.3),.65)
test(np.random.default_rng(33).normal(size=F)*.55,.65)
for m in [1,2,4,8,16,32,64]:
    n=F*m
    y=np.clip(2.3*np.sin(2*np.pi*9973*np.arange(n)/n),-1,1)
    a=np.abs(np.fft.rfft(y))[:20001]*2/n
    base=a[9973];a[9973]=0
    print('ideal LP clip',m,round(db(np.linalg.norm(a)/base),2))
for fs in [44100,48000,96000,192000]:
    for i in [1,2,4,8]:
        R=fs*i
        L=161 if R==44100 else (97 if R==48000 else 33)
        h=firwin(L,.5,window=('kaiser',10.5))
        w,H=freqz(h,worN=65536,fs=2*R)
        print(R,L,round(max(db(H[w>=R-20000])),2),round(max(abs(db(H[w<=20000]))),6))
import numpy as np
for m in [2,4,8,16,32]:
    n=48000*m
    v=2.3*np.sin(2*np.pi*9973*np.arange(n)/n)
    u=np.roll(v,1)
    def A(t):return -.5*np.maximum(abs(t)-1,0)**2
    d=(A(v)-A(u))/(v-u)
    y=v+.5*(d+np.roll(d,-1))
    a=np.abs(np.fft.rfft(y))[:20001]*2/n
    base=a[9973];a[9973]=0
    print(m,20*np.log10(np.linalg.norm(a)/base),base)
for f in [50,1000]:
    mix=.04
    F=48000
    y=.5*np.sin(2*np.pi*f*np.arange(F)/F)
    for n in range(1,41):
        y=valve(core(y,F),F,mix)
        if n in (1,10,20,40):
            a=np.abs(np.fft.rfft(y[F//2:]))*4/F
            print('stack',f,n,np.round([db(2*a[f//2]),db(a[f]/a[f//2]),db(a[3*f//2]/a[f//2])],3))
def blind(x):
    y=x.copy()
    i=2; count=0; prev={}
    while i+2<len(x):
        T=abs(x[i]); s=np.sign(x[i])
        eps=max(2e-7,2e-5*T)
        j=i+1
        while j<len(x) and abs(x[j]-x[i])<=eps: j+=1
        n=j-i
        if 3<=n<=288 and T>=.01 and j+1<len(x):
            a,b,c,d=s*x[[i-2,i-1,j,j+1]]/T
            p,q,v,w=b-a,c-d,1-b,1-c
            if min(p,q)>0 and min(v,w)*T>3*eps:
                E=(max(0,v-p)+max(0,w-q))/(p+q+v+w+1e-12)
                def gate(l,h,t):
                    z=np.clip((t-l)/(h-l),0.,1.)
                    return 1-z**3*(10-15*z+6*z*z)
                C=gate(.15,.55,E)*gate(.85*288,289,n)
                if s not in prev or i-prev[s][0]>4800 or abs(T-prev[s][1])>max(4*eps,.0002*T): C*=.65
                prev[s]=(i,T)
                k=np.array([-1,0,n+1,n+2],float)
                y0=np.zeros(n); t=np.arange(1,n+1)
                for h,z in zip(k,[a,b,c,d]):
                    u=k[k!=h]
                    y0+=z*np.prod((t[:,None]-u)/(h-u),axis=1)
                C*=gate(2,3,max(y0))
                if C>=.35:
                    count+=1
                    y[i:j]+=C*(s*T*np.clip(y0,1,2)-x[i:j])
        i=j
    return y,count
t=np.arange(48000)/48000
for f in [50,200,1000,5000]:
    x=np.sin(2*np.pi*f*t+.27)
    u=np.clip(x,-.8,.8)
    y,k=blind(u)
    print(f,k,blind(x)[1],round(db(np.linalg.norm(x-u)/np.linalg.norm(x-y)),3))
```

<a id="d18"></a>
## 18 · Sources and decision record

Links checked during planning and handoff research. Product manuals document behavior and UI references. They do not establish that our reduced circuits emulate a specific unit. Technical documentation is version-sensitive. Record the actual pinned versions in the build manifest.

### 18.1 Circuits and response

- **S01** Martin Holters and Udo Zölzer (2016), [Circuit Simulation with Inductors and Transformers Based on the Jiles-Atherton Model of Magnetization](https://www.hsu-hh.de/ant/wp-content/uploads/sites/699/2017/10/Holters_jamodel_DAFx16.pdf), DAFx. Distinguishes a history-dependent magnetic model from the reversible flux baseline. Use for the hysteresis comparison.
- **S02** Riccardo Giampiccolo, Stefano D’Angelo, Alberto Bernardini and Augusto Sarti (2023), [A Quadric Surface Model of Vacuum Tubes for Virtual Analog Applications](https://www.dafx.de/paper-archive/2023/DAFx23_paper_15.pdf), DAFx. Alternative triode fitting and circuit implementation. Our loaded power law is a separate lower-cost hypothesis.
- **S03** Andrew Simper (2014), [Linear Trapezoidal State Variable Filter in state increment form](https://cytomic.com/files/dsp/SvfLinearTrapezoidalSin.pdf). Check integrator state updates independently. Compare increment form if low-frequency precision is inadequate.
- **S04** Robert Bristow-Johnson, [Audio EQ Cookbook](https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html), W3C community draft. Independent biquad reference for bell normalization, shelves and frequency warping. Match Q conventions before comparison.
- **S05** Dimitrios Giannoulis, Michael Massberg and Joshua D. Reiss (2012), [Digital Dynamic Range Compressor Design — A Tutorial and Analysis](https://eecs.qmul.ac.uk/~josh/documents/2012/GiannoulisMassbergReiss-dynamicrangecompression-JAES2012.pdf), JAES 60(6). Benchmark detector topology and soft-knee response against classical controls.
- **S06** Universal Audio, [A History of the Teletronix LA-2A Leveling Amplifier](https://help.uaudio.com/hc/en-us/articles/215779663-A-History-of-the-Teletronix-LA-2A-Leveling-Amplifier). Physical rationale for the light source and photoresistor. No extraction of proprietary coefficients.
- **S07** Universal Audio, [Teletronix LA-2A Leveler Collection Manual](https://help.uaudio.com/hc/en-us/articles/4419496124180-Teletronix-LA-2A-Leveler-Collection-Manual). Gray version and user control reference. Match the intended ease and test temporal response.

### 18.2 Nonlinearity and restoration

- **S08** Stefan Bilbao, Fabián Esqueda, Julian D. Parker and Vesa Välimäki (2017), [Antiderivative Antialiasing for Memoryless Nonlinearities](https://doi.org/10.1109/LSP.2017.2675541), IEEE Signal Processing Letters. First divided differences and their limits. The centered residual variant and knee integral here are project derivations.
- **S09** Julen Kahles, Fabián Esqueda and Vesa Välimäki (2019), [Oversampling for Nonlinear Waveshaping: Choosing the Right Filters](https://doi.org/10.17743/jaes.2019.0012), JAES 67(6). Motivates measuring both converter cost and rejected images. MQ-5 taps were selected by the grid in §17.
- **S10** Pavel Záviška, Pavel Rajmic, Alexey Ozerov and Lucas Rencker (2021), [A Survey and an Extensive Evaluation of Popular Audio Declipping Methods](https://doi.org/10.1109/JSTSP.2020.3042071), IEEE JSTSP 15(1). Distinguish assumptions on damage, consistency and reconstruction quality. Use sparse alternatives as comparison methods.
- **S11** A. J. E. M. Janssen, R. N. J. Veldhuis and L. B. Vries (1986), [Adaptive Interpolation of Discrete-Time Signals That Can Be Modeled as Autoregressive Processes](https://doi.org/10.1109/TASSP.1986.1164824). See also Ondřej Mokrý, Peter Balušík and Pavel Rajmic (2025), [Janssen 2.0](https://eurasip.org/Proceedings/Eusipco/Eusipco2025/pdfs/0000301.pdf). Compare model-assisted interpolation against the curvature bridge. Inpainting lacks the sign inequalities available from hard clipping.

### 18.3 Host, measurement and presentation

- **S12** Steinberg, [VST 3 SDK 3.8.x](https://github.com/steinbergmedia/vst3sdk/blob/master/README.md) and [IParamValueQueue](https://steinbergmedia.github.io/vst3_doc/vstinterfaces/classSteinberg_1_1Vst_1_1IParamValueQueue.html). Build, validation, sample-offset changes.
- **S13** Steinberg, [Processing FAQ](https://steinbergmedia.github.io/vst3_dev_portal/pages/FAQ/Processing.html) and [process context requirements](https://steinbergmedia.github.io/vst3_dev_portal/pages/Technical%2BDocumentation/Change%2BHistory/3.7.0/IProcessContextRequirements.html). Avoid host latency renegotiation on every polarity change.
- **S14** JUCE, [AudioProcessor](https://docs.juce.com/develop/classjuce_1_1AudioProcessor.html). Alternative wrapper boundary for blocks and latency. Verify sample-accurate delivery independently if adopted.
- **S15** PortAudio, [Writing a Callback Function](https://portaudio.com/docs/v19-doxydocs/writing_a_callback.html). General callback hazards. The plugin uses VST3 and does not open a second audio device.
- **S16** Image-Line, [FL Studio Plugin Wrapper](https://www.image-line.com/fl-studio-learning-content/fl-studio-online-manual/html/plugins/wrapper.htm). Variable block stress and diagnosis of fixed-size buffering overhead.
- **S17** ITU-R (2023), [BS.1770-5](https://www.itu.int/rec/R-REC-BS.1770-5-202311-I). Weighting and true peak measurement reference. MQ-5 automatic level control is separate.
- **S18** ITU-R, [BS.1116](https://www.itu.int/rec/R-REC-BS.1116/). Controlled assessment of small impairments. Owner preference tests here are informal unless the full protocol is implemented.
- **S19** Blender Foundation, [Color Management](https://docs.blender.org/manual/en/4.2/render/color_management.html), 4.2 documentation. Verify the actual display transform with the version used.
- **S20** FabFilter, [Pro-Q 4 Spectrum Analyzer](https://www.fabfilter.com/help/pro-q/using/analyzer) and [manual](https://prod.fabfilter.com/downloads/pdf/help/ffproq4-manual.pdf). Visual reference and bell gain interaction. The owner explicitly chose a passive display.
- **S21** SIR Audio Tools, [StandardCLIP Manual](https://siraudiotools.com/manual.php?id=standardclip). Continuous softness as an interaction reference. The mathematical family is specified in §08.
- **S22** Hardware comparison reading — [API The BOX manual, p.22](https://apiaudio.com/docs/manuals/TheBOX_Manual_ver0.pdf#page=22), [Neve 1073 DPX-D, p.15](https://www.ams-neve.com/wp-content/uploads/2026/01/1073-DPX-D-User-Manual-Issue-1-1.pdf#page=15), [SSL Native classic curves, p.44](https://eu1.download.solidstatelogic.com/Plug%20ins/SSL%20Native%20v6.5%20-%20User%20Guide.pdf#page=44), [UAD Pultec controls, p.478](https://media.uaudio.com/support/downloads/UADManual_61.pdf#page=478). Fixed-Q, gain-dependent focus and manually controlled bandwidth are different design choices. §04 deliberately uses mild interaction only on conventional bells.

### 18.4 Change control

Keep class IDs, schemas, center semantics and audible preset calibration stable. Reserve new IDs for extensions. A new circuit revision requires versioned migration or an explicit compatibility story. Maintain a decision log for each seed, including the reference, counterexample, measured delta, CPU effect and owner response. Return a material conflict to R4N before changing approved behavior. Full traceability lives in the companion Master Prompt.

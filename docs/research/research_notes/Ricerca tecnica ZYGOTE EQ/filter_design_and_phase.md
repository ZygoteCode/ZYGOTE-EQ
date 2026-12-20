# Digital filter design and phase for a professional EQ: filter library and "Phase Integrity Engine" of ZYGOTE EQ

Research date: 2026-12-20. Scope: IIR biquad design and numerical robustness, parameter smoothing, high-/low-pass slopes, linear-phase and minimum-phase FIR design, mixed phase, partitioned FFT convolution, group-delay measurement.

**Labels.** [ESTABLISHED] textbook or widely agreed fact; [PAPER: x] peer-reviewed or technical paper; [VENDOR DOC] manufacturer or framework documentation or source code; [LORE] forum posts, blogs, library docs, informal claims; [HYPOTHESIS] our own inference or proposal, not yet verified. **[COMPUTED]** marks a number we measured in this session with Python 3.11.9 and numpy 2.4.6 (no scipy). The scripts are `zeq_measure.py`, `zeq_fir.py` and an inline mapping check, kept in the session scratchpad, not in the repository. Every [COMPUTED] entry gives its method, so it can be reproduced. All [COMPUTED] numbers come from simulations, not from measurements of a plugin.

**Formula provenance.** Text extraction from the Vicanek and Simper PDFs lost the Greek symbols. The formulas below were reconstructed from the extracted structure and then **verified numerically** (see the [COMPUTED] checks): the designs meet their stated constraints to machine precision, and the SVF reproduces the RBJ responses to about 1e-14.

---

## 1. Biquad design: RBJ cookbook definitions, bilinear "cramping" near Nyquist, and matched remedies (Orfanidis, Vicanek, Massberg, oversampling)

### Takeaway
The RBJ/BLT bell matches gain and centre frequency exactly, but it is forced to 0 dB at Nyquist. At 44.1 and 48 kHz this squashes bells placed above about 5 kHz: we computed deviations of −1.1 dB (5 kHz), −3.8 dB (10 kHz) and −7.5 dB (15 kHz) from the analog prototype at 44.1 kHz, Q = 1, +12 dB. Vicanek's 2016 "matched" peaking design (impulse-invariant poles plus a closed-form numerator) did much better in the cases we tested:
- within 1.25 dB at 44.1 kHz (≤0.96 dB for every boost; −1.25 dB for an 18 kHz Q 2 cut);
- within 0.76 dB at 48 kHz;
- within 0.03 dB at 96 kHz.

It is also cheap enough to update per sample. The Orfanidis prescribed-Nyquist-gain design matches DC, Nyquist, centre gain and bandwidth exactly. However, it develops large lower-skirt errors (up to +6.7 dB) when the analog band edge would fall above Nyquist.

### Cited Findings
- **RBJ cookbook source and status.** W3C Working Group Note, 8 June 2021, edited by Raymond Toy and adapted from Robert Bristow-Johnson's Audio-EQ-Cookbook.txt. The designs are BLT-digitised analog prototypes, with pre-warping of the "significant frequency" and bandwidth readjustment [VENDOR DOC] — [W3C Audio EQ Cookbook](https://www.w3.org/TR/audio-eq-cookbook/)
- **Cookbook intermediate variables** [VENDOR DOC] — [W3C](https://www.w3.org/TR/audio-eq-cookbook/):
  - A = 10^(dBgain/40), used for peaking and shelving only.
  - ω0 = 2π f0/Fs.
  - Q form: α = sin ω0/(2Q).
  - BW form: α = sin ω0 · sinh( (ln2/2) · BW · ω0/sin ω0 ).
  - Shelf-slope form: α = (sin ω0/2) · √((A + 1/A)(1/S − 1) + 2).
- **Cookbook coefficients** (H(z) = (b0 + b1 z⁻¹ + b2 z⁻²)/(a0 + a1 z⁻¹ + a2 z⁻²)) [VENDOR DOC] — [W3C](https://www.w3.org/TR/audio-eq-cookbook/):
  - LPF: b = ((1−cos ω0)/2, 1−cos ω0, (1−cos ω0)/2), a = (1+α, −2cos ω0, 1−α).
  - HPF: b = ((1+cos ω0)/2, −(1+cos ω0), (1+cos ω0)/2), same a.
  - Notch: b = (1, −2cos ω0, 1), same a.
  - APF: b = (1−α, −2cos ω0, 1+α), same a.
  - BPF, constant 0 dB peak: b = (α, 0, −α), same a.
  - peakingEQ: b = (1+αA, −2cos ω0, 1−αA), a = (1+α/A, −2cos ω0, 1−α/A).
  - lowShelf: b0 = A[(A+1) − (A−1)cos ω0 + 2√A α]; b1 = 2A[(A−1) − (A+1)cos ω0]; b2 = A[(A+1) − (A−1)cos ω0 − 2√A α]; a0 = (A+1) + (A−1)cos ω0 + 2√A α; a1 = −2[(A−1) + (A+1)cos ω0]; a2 = (A+1) + (A−1)cos ω0 − 2√A α.
  - highShelf: the same with the signs of the (A−1)cos ω0 terms flipped, b1 = −2A[(A−1) + (A+1)cos ω0] and a1 = 2[(A−1) − (A+1)cos ω0].
- **Parameter definitions** [VENDOR DOC] — [W3C](https://www.w3.org/TR/audio-eq-cookbook/):
  - Q follows the EE definition, except for peakingEQ, where A·Q is the "classic" Q. This makes an N dB boost followed by an N dB cut with the same Q and f0 cancel exactly.
  - BW is in octaves. For BPF and notch it is measured between the −3 dB points; for peakingEQ, between the dBgain/2 points.
  - Shelf S = 1 is the steepest slope that stays monotonic. 1/Q = √((A+1/A)(1/S−1)+2).
  - Q–BW relation: analog 1/Q = 2 sinh((ln2/2)·BW); digital (BLT) 1/Q = 2 sinh((ln2/2)·BW·ω0/sin ω0).
- **Q for standard graphic-EQ bands.** Q ≈ 4.32 corresponds to 1/3 octave and Q ≈ 1.41 to 1 octave. A 30-band 1/3-octave GEQ spans 25 Hz–20 kHz [PAPER: Välimäki & Reiss 2016] — [Applied Sciences 6(5):129](https://www.mdpi.com/2076-3417/6/5/129/htm)
- **BLT warping, peaks and stability** [PAPER: Vicanek 2016, "Matched Second Order Digital Filters", 14 Feb 2016] — [vicanek.de](https://vicanek.de/articles/BiquadFits.pdf)
  - The BLT warps frequencies toward Nyquist. A resonant low-pass falls off more steeply than nominal and its peak narrows at high cutoffs; other types show similar effects. "Oversampling provides remedy but at a high CPU cost."
  - Biquad stability triangle (with a0 = 1): |a1| < 2 and |a1| − 1 < a2 < 1. Poles are complex when a2 > a1²/4.
- **Asymmetric skirts at high centre frequencies.** For a 10 kHz centre frequency at 44.1 kHz, the peak's upper skirt is steeper than the lower one. Oversampling reduces warping but adds latency and needs anti-aliasing filters [PAPER: Välimäki & Reiss 2016] — [MDPI](https://www.mdpi.com/2076-3417/6/5/129/htm)
- **Orfanidis prescribed-Nyquist-gain design.** S. J. Orfanidis, "Digital Parametric Equalizer Design With Prescribed Nyquist-Frequency Gain", JAES 45(6):444–455, June 1997; the convention version dates from 1996. The analog prototype is modified so that its gain at s = ∞ is not unity, so the digital response tracks the analog one over the whole Nyquist interval [PAPER] — [Vicanek's summary and reference list](https://vicanek.de/articles/BiquadFits.pdf); [AES listing](https://secure.aes.org/forum/pubs/journal/?elib=7854)
  - Specifications: ω0, Δω, G0 (DC gain), G1 (Nyquist gain), G (peak gain), GB (band-edge gain).
  - W² = √((G²−G1²)/(G²−G0²)) · tan²(ω0/2).
  - ΔΩ = (1 + √((GB²−G0²)/(GB²−G1²)) · W²) · tan(Δω/2).
  - C = ΔΩ²|GB²−G1²| − 2W²(|GB²−G0G1| − √((GB²−G0²)(GB²−G1²))).
  - D = 2W²(|G²−G0G1| − √((G²−G0²)(G²−G1²))).
  - A = √((C+D)/|G²−GB²|), B = √((G²C + GB²D)/|G²−GB²|).
  - b0 = (G1 + G0W² + B)/(1+W²+A), b1 = −2(G1 − G0W²)/(1+W²+A), b2 = (G1 + G0W² − B)/(1+W²+A).
  - a1 = −2(1 − W²)/(1+W²+A), a2 = (1 + W² − A)/(1+W²+A).
  - Restricting to the RBJ-type prototype gives G0 = 1, Δω = ω0/Q, GB = √G.
  - Feasibility requires G0 < G1 < GB < G for a boost (reversed for a cut). In practice this means f0 < (1 − 1/(2Q)) f_Nyquist.
- **Massberg.** M. Massberg, "Digital Low-Pass Filter Design with Analog-Matched Magnitude Response", AES 131st Convention, paper 8551, 6 Oct 2011, Brainworx. It uses pre-warped first- and second-order low-pass prototypes, derived from a shelving prototype, to obtain a prescribed Nyquist gain. The closed-form steps are restated as eqs. (20)–(23) in Vicanek [PAPER] — [AES e-Library](https://secure.aes.org/forum/pubs/conventions/?elib=16077); [Vicanek](https://vicanek.de/articles/BiquadFits.pdf)
- **Vicanek's matched-biquad method** (closed form, intended for "near sample rate" coefficient modulation) [PAPER] — [Vicanek 2016](https://vicanek.de/articles/BiquadFits.pdf):
  - Poles by impulse invariance. For an analog denominator s² + 2qω0 s + ω0²:
    - a1 = −2e^(−qω0) cos(√(1−q²) ω0) if q ≤ 1, or −2e^(−qω0) cosh(√(q²−1) ω0) if q > 1;
    - a2 = e^(−2qω0).
  - Magnitude form: |H|² = (B0φ0 + B1φ1 + B2φ2)/(A0φ0 + A1φ1 + A2φ2), with:
    - φ1 = sin²(ω/2), φ0 = 1 − φ1, φ2 = 4φ0φ1;
    - A0 = (1+a1+a2)², A1 = (1−a1+a2)², A2 = −4a2;
    - B0 = (b0+b1+b2)², B1 = (b0−b1+b2)², B2 = −4b0b2.
  - Minimum-phase numerator from (B0, B1, B2): W = ½(√B0 + √B1), b0 = ½(W + √(W²+B2)), b1 = ½(√B0 − √B1), b2 = −B2/(4b0).
  - **Matched peaking EQ.** Prototype (ω0² + sω0√G/Q + s²)/(ω0² + sω0/(√G Q) + s²), where G is the linear peak gain, so the pole q = 1/(2Q√G). Conditions: H(1) = 1, |H(e^{jω0})| = G, and an extremum at ω0. With φ evaluated at ω0:
    - B0 = A0;
    - R1 = (A0φ0 + A1φ1 + A2φ2)G², R2 = (−A0 + A1 + 4(φ0−φ1)A2)G²;
    - B2 = (R1 − R2φ1 − B0)/(4φ1²), B1 = R2 + B0 + 4(φ1−φ0)B2.
    - No condition is imposed at Nyquist.
  - **Matched LP** (b2 = 0): B0 = A0; B1 = (Q²(A0φ0+A1φ1+A2φ2) − B0φ0)/φ1; b0 = ½(√B0 + √B1); b1 = √B0 − b0.
  - **Matched HP:** b0 = Q√(A0φ0+A1φ1+A2φ2)/(4φ1), b1 = −2b0, b2 = b0.
  - **"Even simpler" LP fit:**
    - r0 = 1+a1+a2;
    - r1 = (1−a1+a2) f0²/√((1−f0²)² + f0²/Q²), with f0 = ω0/π;
    - b0 = (r0+r1)/2, b1 = r0 − b0.
  - Vicanek notes that the full matched LP and HP formulas need **double precision**.
- **Särkkä & Huovilainen, "Accurate Discretization of Analog Audio Filters with Application to Parametric Equalizer Design"** (IEEE TASLP, to-appear version) [PAPER] — [Aalto](https://users.aalto.fi/~ssarkka/pub/eq-article.pdf)
  - The Orfanidis design matches the analog gain at Nyquist but does not match the analog phase.
  - In their example (44.1 kHz, f0 = 11,025 Hz, Q = 2.5, ±12 dB), the bilinear and Orfanidis phase responses diverge from the analog from about 13 kHz.
  - Their Shannon-reconstruction discretisation matches magnitude and phase up to about 19 kHz (10th order), at the cost of a delay "of order tens of samples".
  - In their Table I, RMSE over 0–20 kHz is 0.0384 (magnitude) and 7.14 (phase) for Orfanidis versus 0.0044 and 0.455 for their 10th-order method. Units are not visible in our text extraction.

### Inferences
- **[COMPUTED] The reconstructed formulas are correct** (fs = 48 kHz).
  - Orfanidis implementation:
    - |H(0)| = 1.000000;
    - |H(π)| equals the analog Nyquist gain (for example, 1.375243 for 10 kHz, Q = 1, +12 dB);
    - |H(ω0)| = 12.0000 dB;
    - bandwidth at GB = √G equals ω0/Q to 5 digits (1.30898 against 1.30900 rad).
  - Vicanek peak: |H(0)| = 1, |H(ω0)| = target to 4 decimals, extremum at f0, zeros inside the unit circle.
  - Vicanek LP and HP: |H(ω0)| = Q exactly.
  - Vicanek's Nyquist gain is not matched. For 10 kHz, Q = 1, +12 dB it gives 3.985 dB, against 2.768 dB for the analog prototype.
- **[COMPUTED] Maximum magnitude deviation from the analog prototype**, evaluated over 20 Hz–20 kHz (4000 log-spaced points). Bells are +12 dB unless marked; each cell gives the deviation and the frequency where it occurs.

  | fs | f0 / Q | RBJ (BLT) | Orfanidis | Vicanek matched |
  |---|---|---|---|---|
  | 44.1 k | 1 k / 1 | −0.05 dB @ 6.8 k | −0.02 | +0.02 |
  | 44.1 k | 5 k / 1 | −1.11 @ 14.1 k | −0.26 | +0.34 |
  | 44.1 k | 10 k / 1 | −3.82 @ 18.3 k | +0.75 @ 5.5 k | +0.84 @ 20 k |
  | 44.1 k | 10 k / 0.5 | −6.52 @ 20 k | **+6.68 @ 2.3 k** | +0.96 |
  | 44.1 k | 15 k / 1 | −7.48 @ 20 k | **+4.01 @ 7.1 k** | +0.75 |
  | 44.1 k | 15 k / 2 | −5.76 @ 17.8 k | +0.88 | +0.72 |
  | 44.1 k | 18 k / 2, −12 dB | +8.43 @ 20 k | −2.52 @ 12.1 k | −1.25 |
  | 48 k | 5 k / 1 | −0.95 | −0.23 | +0.22 |
  | 48 k | 10 k / 1 | −3.30 | +0.61 | +0.53 |
  | 48 k | 10 k / 0.5 | −5.28 | +1.60 | +0.63 |
  | 48 k | 15 k / 1 | −6.07 | +1.41 | +0.41 |
  | 48 k | 18 k / 2, −12 dB | +6.70 | −1.03 | −0.76 |
  | 96 k | 10 k / 1 | −0.85 | −0.14 | +0.02 |
  | 96 k | 15 k / 2 | −1.17 | +0.13 | +0.01 |
  | 96 k | 18 k / 2, −12 dB | +1.04 | −0.19 | −0.02 |

- **[HYPOTHESIS] Why Orfanidis fails on wide, high bells.** The large Orfanidis errors appear where the analog prototype's upper band edge lies above Nyquist. For 10 kHz with Q = 0.5, the analog GB-edges are at about 4.1 and 24.1 kHz. The digital specification then cannot reproduce the analog skirt, and it broadens the lower skirt instead. Vicanek's design does not have this failure mode, but it leaves the Nyquist gain unmatched.
- **[COMPUTED] Low-pass and high-shelf deviation from analog** (Q = 0.707):
  - RBJ LP, 10 kHz at 44.1 kHz: −23.54 dB at 20 kHz, because the BLT puts a zero at Nyquist.
  - Vicanek matched LP: +1.52 dB. Vicanek "simple" LP: −1.26 dB.
  - RBJ LP at 48 kHz: −15.18 dB (10 kHz), −9.79 dB (15 kHz), −4.25 dB (18 kHz).
  - RBJ high shelf, 12 kHz, +6 dB at 44.1 kHz: +1.03 dB at 16.5 kHz. Shelves warp much less than bells and low-passes.
- **[HYPOTHESIS] Recommended bell design.** Use Vicanek matched bells as the default zero-latency design, optionally with an Orfanidis-style Nyquist constraint when f0 < (1 − 1/(2Q)) f_Ny and the analog band edges lie below Nyquist. At 96 kHz (computed), plain RBJ stayed within 1.17 dB and the matched design within 0.03 dB for f0 ≤ 18 kHz. 88.2 kHz was not computed.

### Gaps
- The original Orfanidis (1997) and Massberg (2011) papers are paywalled and were not read. Orfanidis's equations come from Vicanek's restatement and were verified numerically. Massberg's equations were **not** implemented or verified here.
- Vicanek gives no matched **shelf** or **notch**. A matched shelf design (for example, matching DC, Nyquist and midpoint gain with impulse-invariant poles) would have to be derived and tested.
- The Särkkä table units and the full row alignment could not be confirmed from the text extraction.

---

## 2. Numerical robustness: structures (DF-I, DF-II, TDF-II, TPT/SVF), coefficient sensitivity, float vs double, denormals, stability checks

### Takeaway
In our float32 simulations, low-frequency filters were much less accurate in every direct form than in the TPT state-variable filter. For a 30 Hz, Q 4.32, +12 dB bell the direct forms reached 37–61 dB SNR, against 107–109 dB for the SVF. At 192 kHz, rounding the direct-form coefficients alone to float32 moved the gain at f0 by −1.32 dB. The Simper/Cytomic TPT SVF is exactly equivalent to the RBJ/BLT designs, and our derived mapping lets it realise any stable biquad, including the matched designs. It is the recommended core structure. Denormals must be disabled in the audio callback; JUCE's ScopedNoDenormals sets MXCSR 0x8040 (FTZ|DAZ) on x86 and the FZ bit on ARM.

### Cited Findings
- **Simper/Cytomic linear trapezoidal SVF.** A. Simper, Cytomic, 2013, last updated 2013, typo corrected 2016, allpass added November 2016 [PAPER/VENDOR DOC] — [cytomic.com](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf)
  - Derived from trapezoidal integration of the capacitor equations (the "iceq" state form).
  - Per sample, with g = tan(π fc/fs), k = 1/Q, a1 = 1/(1 + g(g+k)), a2 = g·a1, a3 = g·a2:
    - v3 = v0 − ic2eq;
    - v1 = a1·ic1eq + a2·v3;
    - v2 = ic2eq + a2·ic1eq + a3·v3;
    - ic1eq = 2v1 − ic1eq; ic2eq = 2v2 − ic2eq;
    - y = m0·v0 + m1·v1 + m2·v2.
  - Output mixing coefficients:
    - LP: (0, 0, 1). BP: (0, 1, 0). HP: (1, −k, −1). Notch: (1, −k, 0). All-pass: (1, −2k, 0).
    - Bell: k = 1/(Q·A), m = (1, k(A²−1), 0).
    - Low shelf: g = tan(π fc/fs)/√A, m = (1, k(A−1), A²−1).
    - High shelf: g = tan(π fc/fs)·√A, m = (A², k(1−A)A, 1−A²).
    - A = 10^(dB/40) throughout.
  - The paper states that, with suitable interpolation, the filter "will remain stable and smooth even with audio rate modulation". Aliasing can still occur if the modulation sidebands exceed Nyquist.
  - Note: the formulas above were reconstructed and then verified; see the [COMPUTED] checks below.
- **Precision.** Vicanek states that his full matched LP and HP formulas need double precision for the coefficient computation [PAPER] — [Vicanek 2016](https://vicanek.de/articles/BiquadFits.pdf)
- **Denormal handling in JUCE** [VENDOR DOC] — [ScopedNoDenormals docs](https://docs.juce.com/master/classScopedNoDenormals.html); [JUCE source](https://raw.githubusercontent.com/juce-framework/JUCE/master/modules/juce_audio_basics/buffers/juce_FloatVectorOperations.cpp)
  - `ScopedNoDenormals` is an RAII helper that temporarily disables denormals.
  - On x86 SSE it sets mask `0x8040` in MXCSR, which is FTZ (bit 15) plus DAZ (bit 6).
  - On ARM it sets bit 24 (FZ) of FPCR (AArch64) or FPSCR (32-bit NEON).
  - The previous register state is restored in the destructor.
- **Denormal penalty** [LORE] — [Launchpad bug 1404401](https://bugs.launchpad.net/bugs/1404401); [carlh.net](https://carlh.net/plugins/denormals.php); [de Soras, denormal.pdf](https://musicdsp.readthedocs.io/en/latest/_downloads/d81fc9af8a9fa63332b248772fbb4a54/denormal.pdf)
  - Feedback structures, IIR filters above all, are the main source of denormals.
  - A user benchmark on Intel CPUs reported 10–24× slowdowns without the flags; one plugin developer reports up to 100×.
  - In that benchmark DAZ alone removed the penalty.

### Inferences
- **[COMPUTED] SVF equivalence with RBJ.** The SVF formulas reproduce the RBJ biquads (float64 impulse responses, 4096 samples, fs 48 kHz) with max |Δh| ≤ 2.2e-14 for: bell 1 kHz; bell 50 Hz, Q 4.32, −12 dB; low shelf 200 Hz; high shelf 6 kHz; HP 30 Hz; LP 15 kHz. This verifies both the reconstruction and the claim that the TPT SVF with g = tan(πfc/fs) is the same transfer function as the cookbook BLT design.
- **[COMPUTED] Float32 SNR of output error versus a float64 DF-I reference.** Test setup: white noise, uniform ±0.5, 32,768 samples. Every add and multiply was rounded to float32 (no FMA), and the coefficients were rounded to float32.

  | fs | filter | DF-I | DF-II | TDF-II | SVF (TPT) | DF coefficient-only error at f0 |
  |---|---|---|---|---|---|---|
  | 48 k | bell 30 Hz Q4.32 +12 | 55.6 dB | 61.0 | 58.3 | **109.1** | −0.0024 dB |
  | 48 k | bell 1 kHz Q1 +12 | 111.8 | 115.6 | 114.6 | 136.7 | 0.0000 |
  | 48 k | HP 20 Hz Q0.707 | 65.8 | 68.1 | 71.9 | 141.8 | −0.0001 |
  | 48 k | low shelf 40 Hz +9 | 67.8 | 69.6 | 69.4 | 126.3 | +0.0046 |
  | 192 k | bell 30 Hz Q4.32 +12 | 36.8 | 43.3 | 41.5 | **107.4** | **−1.3213 dB** |
  | 192 k | bell 1 kHz Q1 +12 | 92.3 | 95.2 | 94.2 | 129.6 | 0.0000 |
  | 192 k | HP 20 Hz | 50.4 | 48.4 | 52.4 | 129.9 | −0.0279 |
  | 192 k | low shelf 40 Hz +9 | 51.4 | 54.6 | 56.5 | 123.6 | −0.0224 |

  - In float64, TDF-II and SVF both reach 215–286 dB SNR.
  - For the 30 Hz bell, the pole radius is 1 − r = 2.28e-4 at 48 kHz and 5.70e-5 at 192 kHz. This pole clustering near z = 1 is what makes the direct-form coefficients and states ill-conditioned.
- **[COMPUTED] Biquad-to-SVF mapping.** Any stable biquad (b0, b1, b2; 1, a1, a2) can be realised exactly in the TPT SVF with:
  - g = √((1+a1+a2)/(1−a1+a2));
  - k = 2(1−a2)/((1−a1+a2)·g);
  - d0 = 1 + gk + g²;
  - m0 = d0(b0−b1+b2)/4;
  - m2 = d0(b0+b1+b2)/(4g²) − m0;
  - m1 = d0(b0−b2)/(2g) − k·m0.

  This algebra was derived here: it matches the BLT-SVF denominator (1+gk+g², 2(g²−1), 1−gk+g²) and solves three linear equations for m. We verified it on Vicanek matched bells (1 kHz/48 k, 15 kHz/44.1 k, 30 Hz/192 k, 18 kHz/48 k cut). The impulse responses match the direct form to ≤1.5e-13, and the float32 SVF SNR was 111–140 dB. **This combines analog-matched magnitude with SVF robustness.**
- **[HYPOTHESIS] Precision policy.** Use double-precision coefficients and state for every recursive section. The cost is small at about 15 operations per section per sample. Allow a float32 SVF only if profiling demands it: it still kept ≥107 dB SNR in the worst tested case. Never use float32 direct forms below about 200 Hz at high sample rates.
- **[HYPOTHESIS] Stability checks.** For cascades of second-order sections, checking each section against the triangle |a1| < 2, |a1| − 1 < a2 < 1 is sufficient (this is the 2nd-order Jury condition). Equivalently, require 0 < g and k > 0 in SVF form. Add a debug assertion and a unit test over the parameter grid.

### Gaps
- Zavalishin's *The Art of VA Filter Design* was not consulted in this session; the TPT claims rest on Simper's paper and on our checks.
- Coupled-form or normalised-ladder structures, DF-I with error feedback (Dattorro 1988) and fixed-point behaviour were not evaluated.
- FMA effects were not simulated: our float32 emulation rounds after every operation.
- No primary source was found that quantifies x86 or ARM denormal penalties on current CPUs.

---

## 3. Time-varying filters: zipper noise, coefficient interpolation vs parameter smoothing, stability under modulation, smoothing constants

### Takeaway
Direct-form biquads can become unstable under fast coefficient changes even when every frozen filter is stable. We found a period-2 switching pair with spectral radius 5.2, and the state overflowed to NaN in 2,000 steps. The TPT SVF state matrix has spectral norm exactly 1 for any g > 0 and k ≥ 0, so its free state can never grow under arbitrary modulation. This is consistent with Wishnick's (DAFx-14) published stability proof for the SVF. Published, authoritative smoothing-time recommendations were not found; the practical numbers are lore and framework defaults (about 5 ms one-pole; JUCE uses a 50 ms linear crossfade for IR swaps).

### Cited Findings
- **Laroche 2007.** J. Laroche, "On the Stability of Time-Varying Recursive Filters", JAES 55(6):460–471, June 2007. The paper derives two simple BIBO-stability criteria based on the state-transition matrix, argues that some topologies suit time variation better than others, and gives stabilisation techniques. Abstract only; full text paywalled [PAPER] — [AES e-Library](https://www.aes.org/e-lib/browse.cfm?elib=14168)
- **Wishnick 2014.** A. Wishnick, "Time-Varying Filters for Musical Applications", DAFx-14, Erlangen, 1–5 Sept 2014. Proposes the SVF for time-varying musical filtering, with "a novel proof of its stable time-varying behavior". It reports that the SVF has good audio quality and that time-varying techniques from speech coding are unsuitable for music. Abstract only; the DAFx server timed out [PAPER] — [DAFx archive](https://dafx.de/paper-archive/details/yfd4LbdXr2Cywsqxfby8ug)
- **Simper SVF under modulation.** Interpolating cutoff, Q and output mix keeps the SVF "stable and smooth even with audio rate modulation" [PAPER/VENDOR DOC] — [Cytomic](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf)
- **Vicanek's matched coefficients** are closed form and simpler than earlier treatments, "suitable for modulation where fast coefficients updating is needed" [PAPER] — [Vicanek 2016](https://vicanek.de/articles/BiquadFits.pdf)
- **JUCE IR crossfade.** `dsp::Convolution` swaps impulse responses with a `CrossoverMixer`, a linear ramp reset with `smoother.reset(sampleRate, 0.05)`, which is 50 ms. The old engine fades out while the new one fades in, and new IRs are built on a background thread. The same 0.05 s ramp is used for dry/wet changes [VENDOR DOC] — [JUCE source](https://raw.githubusercontent.com/juce-framework/JUCE/master/modules/juce_dsp/frequency/juce_Convolution.cpp)
- **Smoothing practice** [LORE] — [math-dsp smoothing.rs](https://docs.rs/math-dsp/0.5.20/src/math_audio_dsp/smoothing.rs.html); [KVR thread](https://www.kvraudio.com/forum/viewtopic.php?p=8638179); [musicdsp one-pole smoother](https://musicdsp.readthedocs.io/en/latest/Filters/257-1-pole-lpf-for-smooth-parameter-changes.html)
  - One-pole parameter smoothers use the coefficient e^(−1/(τ fs)), reaching about 63% of the target after τ and about 95% after 3τ.
  - One library defaults to about 5 ms.
  - One library recommends exponential smoothing for dB values and logarithmic smoothing for always-positive values such as frequency.
  - A KVR thread argues that one-pole smoothing is "lop-sided" and that linear ramps are often better against zipper noise.
  - Interpolating raw coefficients can be a problem for some structures.

### Inferences
- **[COMPUTED] Coefficient-switching stability.** Test: 20,000 random pairs of 2-pole low-pass filters at fs 48 kHz, with f from 20 Hz to 20 kHz and Q from 0.5 to 30, alternating every sample.
  - Direct form (companion matrix; DF-I, DF-II and TDF-II share these eigenvalues): worst ρ(A2A1) = **5.209**, for f1 = 19,962 Hz, Q1 = 26.6 and f2 = 105 Hz, Q2 = 7.1. The state became NaN after 2,000 alternations.
  - TPT SVF: worst ρ = 0.999864, maximum ‖A‖₂ = 1.000000. The state norm decayed to 2.9e-5.
- **[HYPOTHESIS] Analytic derivation of the SVF norm** (consistent with Wishnick's abstract and our numerics):
  - With zero input, the SVF state update is A = (1/D)·[[1−g²−gk, −2g], [2g, 1−g²+gk]], where D = 1+g²+gk.
  - AᵀA has eigenvalues 1 and ((1+g²−gk)/D)², so the singular values are exactly 1 and r², where r² is the squared pole radius.
  - Hence ‖x[n+1]‖ ≤ ‖x[n]‖ for **any** sequence of (g, k) with k ≥ 0. The SVF is non-expansive under arbitrary modulation.
- **[HYPOTHESIS] Recommended smoothing scheme for the zero-latency mode:**
  1. Smooth the *user parameters* per sample in perceptual domains: frequency in log2 (octaves), gain in dB, Q in log Q. Use a linear ramp of fixed duration, default 20 ms, user range 5–50 ms. Alternatively use a one-pole smoother with τ ≈ 5–10 ms, followed by snap-to-target.
  2. While a parameter is moving, recompute (g, k, m0, m1, m2) every sample or every 8–32-sample sub-block, with linear interpolation of the SVF coefficients inside the sub-block. Thanks to the ‖A‖ = 1 property this interpolation is safe; direct-form coefficient interpolation is not.
  3. When all parameters have converged, freeze the coefficients and spend no CPU.
  4. Treat changes of filter *type* or slope (which change the order) as a crossfade between two filter instances. Use about 20–50 ms; JUCE's 50 ms IR crossfade is a precedent.
- **[HYPOTHESIS] Tests for the smoothing scheme:**
  - (a) Step tests (gain 0→+12 dB; f0 100 Hz→1 kHz; Q 1→10) on sine and noise inputs. Measure the click residual as the difference from an ideal crossfade between the two steady-state outputs, high-passed above 5 kHz. Require it to stay below a threshold such as −90 dBFS.
  - (b) A random audio-rate modulation stress test (60 s, float32 and float64), asserting that the output stays bounded.

### Gaps
- Full texts of Laroche (2007) and Wishnick (2014) were not read, so their exact criteria and proofs are not reproduced.
- No peer-reviewed study was found that gives smoothing time constants for EQ parameters with audibility thresholds for zipper noise. The 20 ms default above is a hypothesis to be validated by the click test and by listening.

---

## 4. High-/low-pass filters with variable slope: Butterworth and Linkwitz–Riley cascades (6–48 dB/oct)

### Takeaway
An order-N Butterworth is a cascade of ⌊N/2⌋ biquads, plus one first-order section when N is odd. The section Q values follow Q = 1/(2 sin((π/N)(n + ½))). For example, 24 dB/oct uses Q = 0.5412 and 1.3066; two Q = 0.707 sections are **not** a 4th-order Butterworth. A Linkwitz–Riley filter of order 2N is two cascaded Butterworth filters of order N. Near Nyquist, BLT low-passes are far too steep (−23.5 dB error at 20 kHz for a 10 kHz cutoff at 44.1 kHz), so matched sections are preferable for high cutoffs.

### Cited Findings
- **Section Q formula.** Butterworth section Q = 1/(2 sin((π/N)(n + ½))); for order 4 this gives 0.54 and 1.31 [LORE/derivation] — [Henquist filter functions](https://henquist.github.io/0.3.1/filterfunctions.html)
- **Two Q = 0.707 sections are not a 4th-order Butterworth.** A DSP forum post notes that they cannot reproduce the true 4th-order Butterworth (Q 0.541 plus Q 1.31) [LORE] — [comp.dsp via dsprelated](https://www.dsprelated.com/showthread/comp.dsp/111366-1.php)
- **Linkwitz–Riley.** An LR crossover of order 2N equals a cascade of two Butterworth filters of order N, so its outputs are −6 dB at the crossover and sum flat in magnitude. Source: S. H. Linkwitz, "Active Crossover Networks for Noncoincident Drivers", JAES 24(1):2–8, 1976 [ESTABLISHED; not fetched in this session].
- **BLT low-pass near Nyquist.** BLT low-passes fall off more steeply than 12 dB/oct at high cutoffs and their resonant peaks narrow. Vicanek's matched LP and HP avoid this [PAPER] — [Vicanek 2016](https://vicanek.de/articles/BiquadFits.pdf)
- **Loudspeaker high-pass targets.** Typical targets are 2nd-order Butterworth (about 12 dB/oct) for closed-box speakers and 4th-order (24 dB/oct) for vented ones [PAPER: Välimäki & Reiss 2016] — [MDPI](https://www.mdpi.com/2076-3417/6/5/129/htm)

### Inferences
- **[COMPUTED] Butterworth section Q values** (from the analog pole angles):

  | Order (slope) | Section Q values | First-order section |
  |---|---|---|
  | 1 (6 dB/oct) | — | yes |
  | 2 (12 dB/oct) | 0.7071 | no |
  | 3 (18 dB/oct) | 1.0 | yes |
  | 4 (24 dB/oct) | 0.5412, 1.3066 | no |
  | 5 (30 dB/oct) | 0.618, 1.618 | yes |
  | 6 (36 dB/oct) | 0.5176, 0.7071, 1.9319 | no |
  | 7 (42 dB/oct) | 0.555, 0.8019, 2.247 | yes |
  | 8 (48 dB/oct) | 0.5098, 0.6013, 0.9000, 2.5629 | no |

- **[HYPOTHESIS] Linkwitz–Riley section Qs.** By the squaring rule:
  - LR2 = two first-order sections;
  - LR4 = two sections at Q 0.7071;
  - LR8 = sections at Q 0.5412, 0.5412, 1.3066, 1.3066.
- **[COMPUTED] BLT low-pass error near Nyquist** (Q 0.707): RBJ/BLT LP deviates from analog at 20 kHz by −23.5 dB (10 kHz cutoff at 44.1 kHz) and −4.3 dB (18 kHz at 48 kHz). Vicanek's matched LP stays within +1.52 dB at 44.1 kHz and +0.91 dB at 48 kHz.
- **[HYPOTHESIS] Implementation.** Realise HP/LP slopes as SVF cascades with the Qs above. Map the first-order section as a one-pole TPT. For cutoffs above about fs/8, substitute matched LP sections mapped to SVF form, using the Section 2 mapping. Smoothly crossfade changes of slope, because the order changes.

### Gaps
- Cascading individually matched sections does not guarantee that the whole high-order response matches the analog prototype near Nyquist. This must be measured.
- Higher-order designs such as Holters & Zölzer Butterworth shelves and Orfanidis high-order EQs are cited in Välimäki & Reiss but were not examined here.

---

## 5. Linear-phase FIR design for EQ: method, length vs low-frequency resolution, pre-ringing audibility, edges, latency

### Takeaway
Low-frequency accuracy needs long filters. In our computation, a 1/3-octave (Q 4.32) +12 dB bell at 25 Hz realised by truncating the ideal zero-phase response needs a half-length of L = 8192 samples at 48 kHz (171 ms latency) for ≤1 dB error, and L = 16384 (341 ms) for 0.14 dB. The required length scales as L ≈ Q/f0 seconds for about 1 dB and ≈ 2Q/f0 for about 0.1 dB. Commercial and academic linear-phase EQs show the same scale: Pro-Q latencies are 3,072–66,560 samples at 44.1 kHz, and a linear-phase octave GEQ has 4,599 samples of latency at 48 kHz. Pre-ringing of linear-phase low-frequency boost bells extends about 11–20 ms above −60 dB re peak (about 5 ms for a −12 dB cut). Evidence on its audibility is thin and mixed.

### Cited Findings
- **Required FIR length** [PAPER: Välimäki & Reiss 2016] — [MDPI](https://www.mdpi.com/2076-3417/6/5/129/htm)
  - A single-FIR graphic EQ needs "at least several thousand" taps for the lowest band; McGrath used 1024 taps at 48 kHz.
  - FIR equalisers "typically exhibit higher latency for the same performance".
  - Fast-convolution latency is "generally twice the impulse response length". Our reading, unverified: this refers to unpartitioned block convolution.
  - Some engineers doubt linear-phase filters because of possible pre-echo/ringing (refs. 76–78 of the review).
- **Bruschi, Välimäki, Liski, Cecchi, "Linear-Phase Octave Graphic Equalizer"**, JAES 70(6):435–445, 2022 [PAPER] — [Aalto repository PDF](https://acris.aalto.fi/ws/portalfiles/portal/89040683/Bruschi2022_Linear_phase_GEQ.pdf)
  - Design: an IFIR structure with a half-band prototype designed by the window method.
  - Kaiser design: 0.79 dB maximum error, 4,599 samples of latency (95.8 ms at 48 kHz).
  - Blackman design: 0.05 dB error, 13,797 samples (287 ms).
  - An equivalent single FIR has 9,199 taps; the FFT overlap-add comparison used FFT length 16,384 (frame 8,192).
  - Errors below 1 dB are treated as acceptable, citing listening tests.
  - Sharper transitions lengthen the impulse response and give "more audible pre-ringing".
- **FabFilter Pro-Q processing modes** [VENDOR DOC] — [FabFilter Pro-Q help](https://www.fabfilter.com/help/pro-q/using/processingmode)
  - Linear-phase latency at 44.1 kHz:

    | Resolution | Latency |
    |---|---|
    | Low | 3,072 samples (about 70 ms) |
    | Medium | 5,120 (about 116 ms) |
    | High | 9,216 (about 209 ms) |
    | Very High | 17,408 (about 395 ms) |
    | Maximum | 66,560 (about 1,509 ms) |

  - Latency in samples scales with sample rate, keeping low-frequency resolution and latency in ms roughly constant.
  - Higher resolutions "can add pre-ring" that dulls transients such as kick drums, and Maximum carries "possible pre-echo problems".
  - The "Natural Phase" mode matches analog magnitude *and* phase without noticeable pre-ringing or long latency. No latency figure is given.
- **Smith's demonstration** [PAPER/book: J. O. Smith, *Introduction to Digital Filters*] — [CCRMA](https://ccrma.stanford.edu/~jos/filters/Linear_Phase_Really_Ideal.html)
  - Zero-phase filters spread ringing equally before and after the main pulse; minimum-phase filters put all of it after.
  - Demo setup: an order-8 elliptic LP with a 2 kHz passband edge, fs 8192 Hz, applied as h∗h versus h∗flip(h).
  - The zero-phase pre-ring was audible as a "chirp" before the click, and most listeners preferred the minimum-phase click.
  - Because forward masking is stronger than backward masking, a small amount of pre-ringing (enough to be masked) with the rest after the pulse may be optimal ("arguably").
- **Mwambakale & Hipperson**, "Perception of Time Distortions Caused by Loudspeaker Crossover Filters", AES 2023, paper 103. No statistically significant difference in impairment between minimum-phase phase distortion and linear-phase pre-ringing for monophonic headphone playback. Abstract only [PAPER] — [AES e-Library](https://aes2.org/publications/elibrary-page/?id=22125)
- **Pre-masking duration: sources conflict** [VENDOR DOC]
  - National Instruments: pre-masking is measurable for only about 20 ms and post-masking for about 100 ms — [NI](https://www.ni.com/docs/en-US/bundle/labview-sound-and-vibration-toolkit/page/time-masking.html)
  - An audio-coding text: significant pre-masking lasts only about 1–2 ms and post-masking 50–300 ms, citing Zwicker — [O'Reilly, ISBN 9780471791478](https://oreilly.com/library/view/audio-signal-processing/9780471791478/ch005-sec005.html)
  - The 20 ms figure is a measurement limit and the 1–2 ms figure describes *significant* masking, so they may not truly contradict each other.
- **FIR types** [ESTABLISHED] — A. V. Oppenheim & R. W. Schafer, *Discrete-Time Signal Processing*, 3rd ed., Pearson, 2010 (generalised linear phase; not fetched in this session)
  - Symmetric odd-length (type I) FIRs can realise any gain at DC and at Nyquist.
  - Even-length symmetric (type II) FIRs have a forced zero at Nyquist.
  - Group delay is (N−1)/2 samples.

### Inferences
- **[COMPUTED] Maximum |dB error| versus FIR half-length L** (filter length 2L+1). Method: the target is the analog prototype magnitude. Ideal zero-phase IR on a 2^21-point grid at fs 48 kHz; truncation to 2L+1 taps with a rect, Hann or Kaiser(β = 8) window; error over 20 Hz–20 kHz on the 0.023 Hz grid. Latency is L samples.

  | Case | Window | L = 1024 (21 ms) | 2048 (43 ms) | 4096 (85 ms) | 8192 (171 ms) | 16384 (341 ms) | 32768 (683 ms) |
  |---|---|---|---|---|---|---|---|
  | bell 25 Hz Q4.32 +12 | rect | 7.09 | 4.75 | 2.51 | **0.97** | 0.14 | 0.00 |
  | bell 25 Hz Q4.32 +12 | Hann | 9.22 | 7.39 | 5.15 | 2.96 | 1.32 | 0.45 |
  | bell 25 Hz Q4.32 −12 | rect | 8.41 | 5.68 | 2.50 | 0.57 | 0.05 | 0.00 |
  | bell 31.5 Hz Q4.32 +12 | rect | 6.23 | 4.33 | 1.90 | 0.58 | 0.06 | 0.00 |
  | bell 63 Hz Q1.41 +12 | rect | 1.63 | 0.20 | 0.01 | 0.00 | 0.00 | 0.00 |
  | bell 100 Hz Q4.32 +12 | rect | 2.51 | 0.97 | 0.14 | 0.00 | 0.00 | 0.00 |
  | bell 100 Hz Q4.32 +12 | Hann | 5.15 | 2.96 | 1.32 | 0.45 | 0.12 | 0.03 |
  | bell 1 kHz Q4.32 +12 | rect | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |
  | low shelf 60 Hz +6 | rect | 0.01 | 0.00 | 0.00 | 0.00 | 0.00 | 0.00 |
  | HP 20 Hz 12 dB/oct | rect | 1.15 | 0.09 | 0.00 | 0.00 | 0.00 | 0.00 |

  - Kaiser(β = 8) is slightly worse than Hann throughout.
  - At equal length, plain truncation (rect) beats tapered windows for these exponentially decaying targets. The tapers shorten the effective response, which smears the low-frequency band.
- **[COMPUTED/HYPOTHESIS] Rule of thumb for bells.** Required half-length in seconds ≈ Q/f0 for about 1 dB of error and ≈ 2Q/f0 for about 0.1 dB, with rect truncation:
  - 25 Hz, Q 4.32 → 0.17 s and 0.35 s;
  - 100 Hz → a quarter of that.

  Scale L in samples with fs to keep the same ms; for example, L(192 kHz) = 4·L(48 kHz).
- **[COMPUTED] Pre-ringing of ideal linear-phase bells** at 48 kHz. Spans are measured before the main peak where |h| exceeds the peak by the stated level; the last column is pre-peak energy as a share of total energy.

  | Bell | > −40 dB | > −60 dB | > −80 dB | Pre-peak energy |
  |---|---|---|---|---|
  | 50 Hz Q1 +12 | 0 ms | 12.8 ms | 41.6 ms | −23.1 dB |
  | 50 Hz Q4.32 +12 | 0 | 11.5 | 110.7 | −29.4 |
  | 100 Hz Q4.32 +12 | 0 | 20.4 | 70.5 | −26.4 |
  | 100 Hz Q4.32 −12 | 0 | 4.8 | 25.7 | −35.1 |
  | 1 kHz Q4.32 +12 | 2.0 | 7.0 | 12.6 | −16.9 |
  | 1 kHz Q1 +12 | 1.1 | 2.2 | 3.7 | −12.1 |
  | 5 kHz Q4.32 +12 | 1.0 | 2.1 | 3.2 | −11.8 |

  Low-frequency pre-ringing is low in level but long: it exceeds the 1–20 ms pre-masking figures above. Boosts ring longer than cuts.
- **[HYPOTHESIS] Pro-Q latency structure.** Every Pro-Q latency figure equals a power of two plus 1024: 2048+1024, 4096+1024, 8192+1024, 16384+1024 and 65536+1024. This suggests an FIR half-length of 2^k plus a fixed 1024-sample processing block. It is an inference only; FabFilter does not document it.
- **[HYPOTHESIS] Edge behaviour.** Using odd lengths (type I) avoids forced zeros at Nyquist. A linear-phase FIR can follow the analog magnitude all the way to Nyquist, without cramping. The DC gain should be checked exactly: the sum of taps must equal the target DC gain.

### Gaps
- Least-squares and Parks–McClellan designs were not compared numerically. For smooth EQ targets, frequency sampling plus truncation already reaches ≤0.1 dB at sufficient length; whether least-squares designs shorten L for a given error is untested.
- No controlled listening study was found on pre-ringing of linear-phase **EQ bells** at low frequencies. The available evidence is Smith's informal demo, one AES study with a null result (mono headphones), and vendor and author warnings.
- Fastl & Zwicker's *Psychoacoustics* could not be accessed to settle the pre-masking duration.

---

## 6. Minimum-phase FIR from a magnitude response (real cepstrum) and mixed/intermediate-phase designs

### Takeaway
The cepstral (homomorphic) method gives the exact minimum-phase counterpart of any magnitude response, provided the FFT is long enough to avoid cepstral time-aliasing. For a 30 Hz bell at 48 kHz, a 16,384-point FFT gave 4.6° of phase error and 0.74 dB of magnitude error between bins; 65,536 points gave 0.005° and 0.0008 dB. Scaling the odd part of the cepstrum by α ∈ [0, 1] gives a magnitude-preserving family from linear phase (α = 0) to minimum phase (α = 1). Pre-ringing shrinks and group-delay spread grows linearly with α. By contrast, linearly blending the impulse responses of the two designs wrecks the magnitude response: a 50/50 blend produced dips down to −84.6 dB in our test.

### Cited Findings
- **Cepstral method** [PAPER/book: J. O. Smith] — [Converting Desired Amplitude Response](https://ccrma.stanford.edu/~jos/pasp04/Converting_Desired_Amplitude_Response.html); [Creating Minimum Phase Filters](https://ccrma.stanford.edu/~jos/filters/Creating_Minimum_Phase_Filters.html); [mps.m listing](https://ccrma.stanford.edu/~jos/filters05/Matlab_listing_mps_m.html). These details come from search-result summaries of the pages; the pages were not fetched individually.
  - Take the IFFT of the log-magnitude to get the real cepstrum, fold its anti-causal part onto the causal side, then exponentiate the FFT.
  - Minimum-phase zeros give causal cepstral exponentials and maximum-phase zeros give anti-causal ones, so folding reflects zeros inside the unit circle while keeping the magnitude.
  - The cepstrum is always somewhat time-aliased. Smith's script checks the RMS energy in the outer 20% of the cepstrum (about 0.09% in his example) and advises increasing the FFT size or smoothing the spectrum if it exceeds about 1%.
  - Spectral notches give non-decaying cepstral terms. Clipping the magnitude about 100 dB below peak, or smoothing it, mitigates this.
- **Pei & Lin 2006** (IEEE TCAS-II): designing arbitrary-length minimum-phase FIRs from a prototype via the real cepstrum while preserving magnitude [PAPER] — [typeset.io PDF](https://typeset.io/pdf/minimum-phase-fir-filter-design-using-real-cepstrum-143s2ru75f.pdf)
- **"Interpolation Between Minimum-Phase and Linear-Phase Frequency Responses"**, AES Journal Forum entry. The phase can be varied smoothly from minimum to linear and on to maximum phase. Authors and year not visible; paywalled [PAPER] — [AES e-Library 7772](https://www.aes.org/e-lib/browse.cfm?elib=7772)
- **Patents** [PAPER: patents]
  - "Filters and filter chains" (US 11889280, US 12114137) describe blending a minimum-phase and a linear-phase impulse response with a tuning factor — [USPTO 11889280](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/11889280); [USPTO 12114137](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/12114137)
  - US 5572443 describes minimum phase below f1, a gradual transition to linear phase between f1 and f2, and linear phase above. Its example uses a 5 ms delay, minimum phase below 400 Hz and linear phase above 2 kHz — [USPTO 5572443](https://image-ppubs.uspto.gov/dirsearch-public/print/downloadPdf/5572443)
- **Quasi-linear-phase GEQ.** Bruschi, Välimäki, Liski, Cecchi (DAFx 2022) describe a low-latency quasi-linear-phase octave GEQ that uses an IIR filter for the lowest band. Phase is non-linear at low frequencies, but latency drops by 50% compared with the linear-phase design [PAPER] — [Aalto PDF](https://acris.aalto.fi/ws/portalfiles/portal/88897160/DAFx20in22_paper_32.pdf) (from search summary)
- **Phase between linear and minimum.** Smith suggests that a phase response between linear and minimum phase may be better in some cases [PAPER/book] — [CCRMA](https://ccrma.stanford.edu/~jos/filters/Linear_Phase_Really_Ideal.html)

### Inferences
- **[COMPUTED] Cepstral minimum-phase accuracy versus FFT size.**
  - Reference: the RBJ bell at 30 Hz, Q 4.32, +12 dB, fs 48 kHz. Because the IIR is itself minimum phase, it is the exact answer.
  - Pole radius r = 0.99977, so 1/(1−r) = 4,390 samples. The impulse response falls below 1e-6 of its maximum after 31,336 samples.

  | FFT size | Max phase error (20 Hz–20 kHz) | Relative IR error | Magnitude error between bins |
  |---|---|---|---|
  | 4,096 | 26.5° | 7.4e-4 | 7.27 dB |
  | 8,192 | 11.8° | 3.8e-4 | 2.64 dB |
  | 16,384 | 4.62° | 6.5e-5 | 0.74 dB |
  | 65,536 | 0.0054° | 8.2e-8 | 8.2e-4 dB |
  | 262,144 | ≈0 | 2e-14 | 7e-10 dB |

  Magnitude on the bins is exact by construction. The aliasing appears as phase error and as error between bins.
- **[HYPOTHESIS] FFT sizing rule.** Use FFT ≥ about 15/(1 − r_max), or ≥ 2× the length to −120 dB of the slowest-decaying band. Also apply Smith's <1% outer-cepstrum energy check.
- **[COMPUTED] Fractional-phase (cepstral α) family.**
  - Construction: c_α[0] = c[0]; c_α[n] = (1+α)c[n] for positive quefrencies and (1−α)c[n] for negative ones. This is equivalent to H_α = |H|·e^{jαφ_min}.
  - Target: the analog bell, fs 48 kHz. The magnitude error was ≤3e-14 dB for every α.
  - The main peak stays at n = 0. Group-delay spread is measured over 20 Hz–20 kHz with Smith's ramp method.

  | Bell | α = 0 (linear) | α = 0.25 | α = 0.5 | α = 0.75 | α = 1 (minimum) |
  |---|---|---|---|---|---|
  | 100 Hz Q4.32 +12: pre-energy / span >−60 dB / GD spread | −26.4 dB / 20.4 ms / 0 | −28.7 / 15.3 / 5.7 ms | −32.0 / 5.9 / 11.5 | −37.8 / 0.08 / 17.2 | none / 0 / 22.9 |
  | 1 kHz Q1 +12 | −12.1 / 2.17 / 0 | −14.4 / 2.10 / 0.18 | −17.8 / 1.65 / 0.36 | −23.7 / 1.17 / 0.54 | none / 0 / 0.72 |
  | 60 Hz Q2 −12 | −34.0 / 1.71 / 0 | −36.9 / 1.12 / 4.6 | −40.9 / 0 / 9.3 | −47.5 / 0 / 13.9 | none / 0 / 18.6 |

  Group-delay spread scales exactly linearly with α, as the construction predicts. Pre-ringing falls faster than linearly: at α = 0.75 the −60 dB pre-ring is under 0.1 ms in the 100 Hz case.
- **[COMPUTED] Linear IR blending destroys the magnitude.** A 50/50 blend of the linear-phase (delay 2,048 samples) and minimum-phase IRs of a 100 Hz Q 4.32 +12 dB bell deviated from the target magnitude between −84.6 dB and 0 dB. The two phases interfere and produce comb notches; mathematically, |H|·|(1−t)e^{−jωD} + t·e^{jφ}| ≤ |H|. **Phase interpolation must happen in the cepstral or phase domain, never by mixing impulse responses.** This also differs technically from the IR-blending patents above; a freedom-to-operate check is still recommended.

### Gaps
- No published, measured trade-off data (pre-ringing energy versus group-delay deviation) for mixed-phase EQ was found. The table above is our own computation.
- The method of the AES "interpolation between minimum and linear phase" paper is unknown (paywall).
- FabFilter's "Natural Phase" implementation is undocumented.
- Frequency-dependent α (minimum phase at low frequencies, linear at high, as in US 5572443) was not simulated.
- The patent claims were not read; IP status is unverified.

---

## 7. Efficient convolution: uniform and non-uniform partitioned FFT convolution, latency vs CPU, crossfading on filter change

### Takeaway
Uniformly partitioned overlap-save (UPOLS) with block B has an I/O latency of about B and costs roughly O(log B + N/B) per sample. Non-uniform schemes (Gardner 1995; Garcia's optimal partition, 2002; Wefers 2015) give low or zero latency for long filters at a higher implementation cost. For linear-phase EQ the FIR's own delay (N−1)/2 dominates, so a plain UPOLS with B = 512–1024 at 48 kHz is efficient: our cost model gives about 250–370 flops per sample for a 16k-tap filter, against 32,770 for direct form. Report a total latency of (N−1)/2 + B. JUCE's `dsp::Convolution` already implements uniform and head/tail partitioning with 50 ms IR crossfades.

### Cited Findings
- **Gardner 1995.** W. G. Gardner, "Efficient Convolution without Input-Output Delay", JAES 43(3):127–136, 1995; an earlier version is AES 97th Convention preprint 3897, 1994. It describes a hybrid of direct-form and block-FFT processing that gives zero I/O delay at a cost well below direct form. Abstract only [PAPER] — [AES e-Library](https://aes2.org/publications/elibrary-page/?id=7957)
- **Garcia 2002.** G. Garcia, "Optimal Filter Partition for Efficient Convolution with Short Input/Output Delay", AES 113th Convention, paper 5660, Oct 2002. Finds the non-uniform partition that minimises cost for a given delay and filter length; the related patent US 6,625,629 uses dynamic programming [PAPER] — [AES e-Library](https://www.aes.org/e-lib/browse.cfm?elib=11275); [patent](https://patents.google.com/patent/US6625629)
- **Wefers 2015.** F. Wefers, *Partitioned Convolution Algorithms for Real-Time Auralization*, RWTH Aachen dissertation, 2015 (Logos Verlag, Aachener Beiträge zur Technischen Akustik vol. 20). Compares unpartitioned, uniformly partitioned and non-uniformly partitioned filters, and transform-, interpolation- and number-theoretic fast convolution. Open-access PDF [PAPER] — [RWTH record](https://publications.rwth-aachen.de/record/466561/files/?ln=en)
- **JUCE `dsp::Convolution` behaviour** [VENDOR DOC] — [JUCE docs](https://docs.juce.com/master/classdsp_1_1Convolution.html)
  - Partitioned frequency-domain convolution; zero-latency uniform partitioning by default.
  - The `Latency` option trades latency for CPU. The `NonUniform` option uses a head size; ≥256 samples is recommended for IRs ≥4096.
  - `getLatency()` excludes the latency inherent in the IR, for example a linear-phase delay.
  - IR loading is asynchronous on a background thread, and the buffer overload avoids audio-thread allocation.
- **JUCE convolution internals** [VENDOR DOC] — [JUCE source](https://raw.githubusercontent.com/juce-framework/JUCE/master/modules/juce_dsp/frequency/juce_Convolution.cpp)
  - blockSize = nextPowerOfTwo(maxBlockSize).
  - fftSize = 2·blockSize if blockSize > 128, otherwise 4·blockSize.
  - Head size is rounded to a power of two, with a minimum of 64.
  - Tail engines use the added-latency path.
  - Fixed latency = max(64, nextPowerOfTwo(request)).
  - IR swaps use a 50 ms linear crossfade between the old and new engines.
- **FFT-based EQ reference point.** An FFT-based EQ matched to a linear-phase GEQ used overlap-add with FFT 16,384 and frame 8,192 [PAPER: Bruschi et al. 2022] — [Aalto PDF](https://acris.aalto.fi/ws/portalfiles/portal/89040683/Bruschi2022_Linear_phase_GEQ.pdf)

### Inferences
- **[COMPUTED, cost model, not a benchmark] UPOLS cost.** Model: two real FFTs of size 2B per block (≈2.5·2B·log2(2B) flops each), plus ⌈N/B⌉ complex multiply-accumulates over B+1 bins (8 flops each), all divided by B.

  | Taps N | B = 256 | B = 512 | B = 1024 | B = 2048 | Direct form |
  |---|---|---|---|---|---|
  | 4,097 | 227 | 172 | 150 | 144 | 8,194 |
  | 8,193 | 355 | 236 | 182 | 160 | 16,386 |
  | 16,385 | 612 | 365 | 246 | 192 | 32,770 |
  | 32,769 | 1,126 | 621 | 374 | 256 | 65,538 |
  | 65,537 | 2,154 | 1,134 | 631 | 384 | 131,074 |

  Figures are flops per sample per channel.
- **[HYPOTHESIS] Partitioning plan for the linear-phase mode.**
  1. Use UPOLS with B fixed in samples, scaled with fs: 512 at 44.1/48 kHz, 1024 at 88.2/96 kHz, 2048 at 176.4/192 kHz.
  2. Host blocks smaller than B are buffered internally.
  3. Report the latency to the host as L + B.
  4. Non-uniform partitioning (Gardner/Garcia) is unnecessary here, because the inherent L ≥ 2048 already dwarfs B. It would matter only for a low-latency hybrid mode.
- **[HYPOTHESIS] Filter updates.**
  1. Recompute the FIR on a worker thread whenever the band settings change, rate-limited to about 30–60 Hz while the user drags.
  2. Swap it in with a crossfade between two convolution engines (about 20–50 ms, linear or equal-gain). Both engines contain the same linear-phase delay, so the crossfade is phase-coherent and comb-free.
  3. Alternatively, crossfade in the frequency domain (partition spectra), which is cheaper but needs care with overlap-save aliasing.
  4. JUCE's built-in swap (50 ms) is a usable baseline.

### Gaps
- The exact cost and latency formulas of Gardner, Garcia and Wefers were not extracted: AES papers are paywalled, the thesis PDF was not opened, and the Wefers & Vorländer DAFx 2011 paper timed out.
- No measured CPU figures for JUCE's convolution engine were found.

---

## 8. Group delay and phase measurement methods for validating EQ filters

### Takeaway
Compute group delay without phase unwrapping using Smith's "ramped-time" DFT ratio, D(ω) = Re{DFT(n·h[n]) / DFT(h[n])} samples. For IIR sections, first form C = B·Ã (the flip-conjugate trick). Results are unreliable near unit-circle zeros (notch centres), and frequency sampling must be dense.

### Cited Findings
- **Group-delay computation** [PAPER/book: J. O. Smith, *Introduction to Digital Filters with Audio Applications*, Sept 2007 ed.] — [CCRMA](https://ccrma.stanford.edu/~jos/fp/Numerical_Computation_Group_Delay.html)
  - Group delay is D(ω) = −dΘ/dω = −Im{H′/H}.
  - For an FIR B: D = T·Re{B_r/B}, where B_r has coefficients i·b_i. In MATLAB: `D = real(fft(B.*[0:M]) ./ fft(B))`.
  - For H = B/A: form C = conv(B, fliplr(conj(A))), then D = T·Re{C_r/C} − N·T.
  - Caveats:
    - The FFT samples the DTFT losslessly when the FFT length exceeds the order, but the *ratio* of two sampled DTFTs is generally undersampled.
    - Zeros on the unit circle cause division by zero; the grpdelay utility sets D = 0 there.
    - Values near poles or zeros close to the unit circle are unreliable.

### Inferences
- **[COMPUTED] The ramp method works on long FIRs.** In Section 6 we used it on 2^21-sample responses. Group-delay spreads scaled exactly with α (for example 5.726, 11.453, 17.179 and 22.905 ms), which is a consistency check on the method.
- **[HYPOTHESIS] Validation procedure:**
  1. Capture each mode's impulse response from the actual processing code: unit impulse in, double precision, length ≥ the latency plus the decay to −140 dB.
  2. Compute magnitude, phase and group delay by FFT and the ramp method, and compare against the analytic target |H(e^{jω})| and the IIR group delay obtained with the C = B·Ã method.
  3. For linear-phase mode, assert that the group delay equals the reported latency (±1e-6 samples) across 20 Hz–20 kHz, and that the taps are symmetric.
  4. For minimum-phase mode, compare the phase with the analytic IIR phase.
  5. For black-box tests in a host, use exponential sine sweeps or MLS, window the IR, then apply the same analysis.
  6. Avoid differentiating unwrapped phase on coarse grids. If unwrapping is needed, unwrap on a grid at least 8× denser than the reciprocal of the IR length.

### Gaps
- No dedicated literature on measurement uncertainty of group delay for EQ plugins was reviewed. Swept-sine methodology (Farina) was outside this session's scope.

---

## 9. Implications for ZYGOTE EQ

### Takeaway
Build the filter library on a double-precision TPT SVF core fed with analog-matched coefficients: Vicanek matched bells and LP/HP mapped to SVF form, and RBJ/BLT shelves until a matched shelf exists. Smooth perceptual parameters per sample and rely on the SVF's proven non-expansiveness for modulation. The Phase Integrity Engine keeps **one target magnitude** — the actual magnitude of the zero-latency chain — and realises it in three phase modes:
- minimum phase (IIR, 0 latency);
- linear phase (FIR from the same magnitude, latency L + B, quality presets defined in ms);
- a hybrid "fractional phase" mode (cepstral α scaling), which preserves magnitude exactly and trades pre-ringing against group-delay spread.

Every display curve must be computed from the realised filter, not from the ideal target.

### Cited Findings
- The TPT SVF is equivalent to the cookbook BLT design and is described as stable under audio-rate modulation — [Cytomic](https://cytomic.com/files/dsp/SvfLinearTrapOptimised2.pdf). Its time-varying stability has a published proof (abstract) — [Wishnick DAFx-14](https://dafx.de/paper-archive/details/yfd4LbdXr2Cywsqxfby8ug).
- Matched biquads avoid "the notorious cramping near the Nyquist frequency" with closed-form coefficients suited to fast updates — [Vicanek 2016](https://vicanek.de/articles/BiquadFits.pdf).
- Commercial linear-phase latencies are 3,072–66,560 samples at 44.1 kHz, scaled with fs to keep the same ms — [FabFilter](https://www.fabfilter.com/help/pro-q/using/processingmode). Academic linear-phase GEQs use 4,599–13,797 samples at 48 kHz, with errors of 0.79–0.05 dB — [Bruschi et al. 2022](https://acris.aalto.fi/ws/portalfiles/portal/89040683/Bruschi2022_Linear_phase_GEQ.pdf).
- JUCE provides partitioned convolution with background IR preparation and 50 ms crossfades. Its reported latency excludes the IR's own delay — [JUCE docs](https://docs.juce.com/master/classdsp_1_1Convolution.html); [JUCE source](https://raw.githubusercontent.com/juce-framework/JUCE/master/modules/juce_dsp/frequency/juce_Convolution.cpp).
- Denormal protection is available as `juce::ScopedNoDenormals` (FTZ|DAZ / FZ) — [JUCE source](https://raw.githubusercontent.com/juce-framework/JUCE/master/modules/juce_audio_basics/buffers/juce_FloatVectorOperations.cpp).

### Inferences
**A. Structures and precision** [HYPOTHESIS, backed by the Section 2 numbers]
- Core section: a TPT SVF in `double`, covering coefficients, states and mix.
- Arbitrary biquads, including matched ones, use the Section 2 mapping (g, k, m0, m1, m2).
- First-order sections use a one-pole TPT.
- Place `ScopedNoDenormals` at the top of `processBlock`.
- Never use float32 direct forms. If a float32 SVF path is ever needed for CPU reasons, require ≥100 dB SNR in the test suite; our worst case was 107 dB.

**B. Coefficient designs (zero-latency mode)** [HYPOTHESIS]
- **Bell:** Vicanek matched peaking EQ mapped to SVF.
  - Expected deviation from analog: ≤1.25 dB at 44.1 kHz, ≤0.76 dB at 48 kHz, ≤0.03 dB at 96 kHz, based on the test grid.
  - Document that the Nyquist gain is not matched; for example, +3.99 against +2.77 dB for 10 kHz, Q 1, +12 at 48 kHz.
  - Keep RBJ as an optional "classic digital" variant if desired.
- **Shelves:** RBJ (BLT) with the S or Q parameter, as an SVF.
  - Measured warping: ≤1.03 dB for a 12 kHz +6 dB high shelf at 44.1 kHz.
  - Research item: a matched shelf design.
- **Notch:** RBJ notch (exact null), as an SVF.
- **HP/LP, 6–48 dB/oct:** Butterworth section Qs from the Section 4 table; LR options via squared Butterworth.
  - Above about fs/8, use matched LP and HP sections and verify the whole cascade against analog.
- **Parameter meaning:** define Q and BW exactly as the cookbook does (A·Q classic Q for bells; BW between half-dB-gain points). Then boost/cut symmetry holds, and the display can label bandwidth in octaves with the analog relation 1/Q = 2 sinh((ln2/2)BW).

**C. Smoothing** [HYPOTHESIS]
- Smooth log2(f), dB gain and log Q, with a default 20 ms linear ramp; 5–50 ms user-selectable or fixed.
- Recompute the SVF every sample, or every 8–32-sample sub-block with interpolated SVF coefficients, only while a parameter moves.
- Crossfade 20–50 ms on topology changes (type, slope, phase mode).
- Do not interpolate direct-form coefficients: the period-2 test reached ρ = 5.2.

**D. Linear-phase mode** [HYPOTHESIS, backed by the Section 5 numbers]
- **Target:** the realised minimum-phase chain magnitude |H_IIR(e^{jω})| on a fine grid. Switching modes then changes only phase, never tonal balance.
- **Design:** frequency sampling of the zero-phase target on an FFT of ≥4× the FIR length, IFFT, truncation to an odd length 2L+1 (type I), and DC-gain normalisation.
- **Taper:** prefer truncation, or only a short taper over the last ≤10%, rather than full Hann or Kaiser windows, which were 2–3× worse at equal length.
- **Quality presets,** with L defined in ms:

  | Preset | L at 44.1/48 kHz | L at 88.2/96 kHz | L at 176.4/192 kHz | Expected max error (rect, from Section 5) |
  |---|---|---|---|---|
  | Low | 2048 (about 43–46 ms) | 4096 | 8192 | ≤1 dB for 1/3-octave bells down to 100 Hz; 0.2 dB for octave bells at 63 Hz |
  | Medium | 4096 (85–93 ms) | 8192 | 16384 | ≤0.14 dB at 100 Hz Q4.32; 2.5 dB at 25 Hz Q4.32 |
  | High | 8192 (171–186 ms) | 16384 | 32768 | ≤0.97 dB at 25 Hz Q4.32; 0.58 dB at 31.5 Hz |
  | Very High | 16384 (341–372 ms) | 32768 | 65536 | ≤0.14 dB at 25 Hz Q4.32 |
  | Maximum | 32768 (683–743 ms) | 65536 | 131072 | ≈0 dB for all tested cases |

- **Auto mode / resolution meter:** compute the realised FIR's response with an FFT of the actual taps. Show it as the drawn curve and display the maximum deviation from the target. Recommend the smallest preset with L_seconds ≥ 2·max_b(Q_b/f_b) for bands at or below 200 Hz.
- **Latency reported to the host:** L + B_conv. Example: Medium at 48 kHz = 4096 + 512 = 4,608 samples (96 ms).
- **Convolution:** UPOLS with B = 512, 1024 or 2048 at the 48, 96 and 192 kHz families (model: about 365 flops per sample for 16k taps at B = 512). The FIR is rebuilt on a worker thread and swapped with a 20–50 ms crossfade.
- Using `juce::dsp::Convolution` with a fixed latency is acceptable, provided the plugin adds the IR's own delay L to the latency it reports.

**E. Hybrid ("fractional phase") mode** [HYPOTHESIS, backed by the Section 6 numbers]
- H_α = |H|·exp(jα·φ_min(ω)), obtained by scaling the cepstrum: causal parts by (1+α), anti-causal parts by (1−α).
- The cepstrum FFT must be ≥ about 15/(1 − r_max), typically 2^16–2^18 at 48 kHz for low-frequency bands. Scale it with fs.
- Latency is set by the pre-ring span at a chosen threshold (for example −60 dB) plus B.
- Example, 100 Hz Q 4.32 +12 bell:
  - α = 0.5: pre-ringing about 5.9 ms (against 20.4 ms for linear phase), group-delay spread 11.5 ms (against 22.9 ms for minimum phase);
  - α = 0.75: pre-ringing under 0.1 ms, group-delay spread 17.2 ms.
- Possible extension, to evaluate: frequency-dependent α (more minimum-phase at low frequencies, where linear-phase ringing is longest).
- **Never** implement "mix" by blending impulse responses (dips down to −84.6 dB). Run an IP/FTO review of the "Filters and filter chains" patents before shipping any min/linear interpolation feature.

**F. Verification tests** [HYPOTHESIS: proposed test suite]
1. *Design unit tests* (double precision, tolerance 1e-9):
   - Vicanek peak: H(1) = 1, |H(ω0)| = G, dH/dω(ω0) = 0, zeros inside the unit circle.
   - Matched LP/HP: |H(ω0)| = Q.
   - Orfanidis, if used: DC = G0, Nyquist = G1, centre = G, bandwidth at GB = Δω.
   - Every section: stability triangle satisfied over a parameter grid (f 10 Hz–0.49 fs, Q 0.1–40, gain ±30 dB, all supported fs).
2. *Equivalence:* SVF versus direct-form impulse responses, ≤1e-12 in double, for all designs and for the biquad-to-SVF mapping.
3. *Analog deviation regression:* recompute the Section 1 table at 44.1, 48, 88.2, 96, 176.4 and 192 kHz and fail on regressions. Example thresholds for matched bells up to 18 kHz: ≤1.3 dB at 44.1 kHz, ≤0.8 dB at 48 kHz, ≤0.1 dB at ≥88.2 kHz (the 88.2 kHz value is still to be confirmed).
4. *Float robustness:* the Section 2 SNR test, with ≥100 dB for any float32 path; denormal CPU test (signal followed by 60 s of silence, no CPU rise).
5. *Time variance:* random-switching stress test (bounded output) and step-change click test (residual below the chosen threshold).
6. *Linear-phase:* symmetric taps; group delay = L ± 1e-6 samples; magnitude error versus target ≤ the preset specification; DC gain exact.
   - Host null test: with all gains at 0 dB, the output minus the dry signal delayed by the reported latency must be below −120 dBFS in double.
   - Mode-switch test: the magnitude responses of the minimum-phase, linear-phase and hybrid modes agree within 0.05 dB.
7. *Cepstrum:* outer-20% cepstral energy <1%, and phase error <0.1° against the IIR for the slowest band at every supported fs.
8. *Hybrid:* magnitude invariance across α ≤0.01 dB; pre-ring energy and span reported per α; group-delay spread linear in α.
9. *Measurement method:* group delay by the ramp method on captured impulse responses, compared against analytic IIR group delay.

### Gaps
- A matched shelf design and the accuracy of high-order matched HP/LP cascades still need derivation and measurement.
- The smoothing times (20 ms default) and pre-ringing thresholds (−60 dB) are engineering hypotheses without listening-test support. Plan an ABX or MUSHRA check before freezing the defaults.
- The CPU figures are model estimates, not benchmarks. Benchmark UPOLS and the SVF on the target CPUs (24 bands × stereo at 192 kHz).
- The full texts of Laroche, Wishnick, Gardner, Garcia, Orfanidis and Massberg were not read; their cited claims rest on abstracts or secondary restatements.

# Analysis-side features for ZYGOTE EQ: spectrum analyser, deterministic resonance detection, adaptive (dynamic) EQ, spectral problem finder, gain compensation, loudness metering and level-matched A/B

Label legend: **[ESTABLISHED]** textbook/standardised fact or exact mathematics; **[PAPER: x]** published research; **[VENDOR DOC]** public manufacturer documentation (no claims about internal algorithms beyond what is written); **[HYPOTHESIS]** a proposal or inference not yet validated; **[LORE]** practitioner rule of thumb. "Verified numerically" means the claim was recomputed during this study with Python 3.11 + numpy 2.4.6 from the cited coefficients/formulas (throw-away scripts in the session scratchpad; the method is described inline so it can be reproduced as unit tests). Primary documents actually read in full or in relevant part: ITU-R BS.1770-5 (Word version), BS.1116-3, BS.1534-3, EBU Tech 3341 (V4, 2023) and Tech 3342, libebur128 `ebur128.c`, pyloudnorm `meter.py`/`iirfilter.py`, Heinzel et al. 2002, van Waterschoot & Moonen 2010 (TR 09-207), Pestana et al. 2013, Moore et al. 2008 (Byrne LTASS columns, via PubMed/PMC), PARSHL and CCRMA SASP pages, FabFilter Pro-Q 4 help + Pro-Q 3 manual, oeksound soothe2 manual, TDR Nova manual, Välimäki & Reiss 2016, Cartwright & Pardo 2013, Ronan & Sazdov 2014.

---

## 1. Spectrum analyser design (FFT size, windows, overlap, averaging, peak hold, fractional-octave smoothing, display tilt, visual separation from the filter curve)

### Takeaway
A professional analyser is a chain of independently specified, testable stages: framing (N, hop), window (Hann for display, Blackman-Harris 92 dB for high-dynamic-range detection, flat-top for calibrated tone levels), power-domain averaging, peak hold, log-frequency fractional-octave smoothing and a display-only tilt (FabFilter's documented default is 4.5 dB/oct around 1 kHz; +3 dB/oct flattens pink noise). All window figures below were re-derived numerically and match Heinzel et al. (2002) exactly.

### Cited Findings
**Resolution and calibration**
- Bin spacing is f_res = fs/N; equivalent noise bandwidth ENBW = NENBW · f_res, with NENBW = N·S2/S1² (S1 = Σw, S2 = Σw²). Power spectrum (for tone amplitudes) and power spectral density (for noise) differ by exactly ENBW; this is the key to correct dB scaling [ESTABLISHED] — [Heinzel, Rüdiger & Schilling 2002, MPI Hannover report](https://pure.mpg.de/rest/items/item_152164_1/component/file_152163/content).
- Time/frequency trade-off at 48 kHz (computed from fs/N and the Hann 3-dB bandwidth of 1.44 bins): N = 2048 → 23.4 Hz bins, 42.7 ms frame, Hann 3-dB BW 33.8 Hz; N = 4096 → 11.7 Hz, 85.3 ms, 16.9 Hz; N = 8192 → 5.86 Hz, 170.7 ms, 8.4 Hz; N = 16384 → 2.93 Hz, 341 ms, 4.2 Hz; N = 32768 → 1.46 Hz, 683 ms, 2.1 Hz. At 44.1 kHz: 8192 → 5.38 Hz, 186 ms; 4096 → 10.8 Hz, 92.9 ms [ESTABLISHED arithmetic; Hann bandwidth from Heinzel 2002 above].
- FabFilter Pro-Q 4's analyser offers Resolution Low/Medium/High/Maximum = 1024/2048/4096/8192 points; the manual notes that higher resolution improves low-frequency precision but lowers the update rate and slows the apparent attack; it recommends High or Maximum to see low-frequency peaks [VENDOR DOC] — [Pro-Q 4 help: Spectrum analyzer](https://www.fabfilter.com/help/pro-q/using/analyzer).

**Window figures (Heinzel 2002 Table 2; independently verified numerically on 4096-point DFT-even windows with 64× zero-padding: NENBW, scalloping and peak sidelobe agree to all printed digits)** — [Heinzel et al. 2002](https://pure.mpg.de/rest/items/item_152164_1/component/file_152163/content)

| Window | Peak sidelobe (dB) | Sidelobe decay | NENBW (bins) | 3-dB BW (bins) | Max amplitude error / scalloping (dB) | Recommended overlap (ROV) |
|---|---|---|---|---|---|---|
| Rectangular | −13.3 | f⁻¹ (6 dB/oct) | 1.0000 | 0.8845 | −3.9224 | 0 % |
| Hann | −31.5 | f⁻³ (18 dB/oct) | 1.5000 | 1.4382 | −1.4236 | 50 % |
| Hamming | −42.7 | f⁻¹ | 1.3628 | 1.3008 | −1.7514 | 50 % |
| Blackman-Harris 4-term (BH92) | −92.0 | f⁻¹ | 2.0044 | 1.8962 | −0.8256 | 66.1 % |
| HFT90D flat-top | −90.2 | f⁻³ | 3.8832 | 3.8320 | −0.0039 | 76.0 % |

- Worst-case processing loss (scalloping + 10·log10 NENBW, the Harris 1978 figure of merit; F. J. Harris, "On the use of windows for harmonic analysis with the discrete Fourier transform," Proc. IEEE 66(1):51–83, 1978 — bibliographic, not re-read) computed from the table: rectangular 3.92 dB, Hann 3.18 dB, Hamming 3.10 dB, BH92 3.85 dB, HFT90D 5.90 dB [ESTABLISHED, verified numerically].
- Heinzel defines ROV as the overlap maximising the distance between amplitude flatness and overlap correlation; for Hann this is 50 % [PAPER: Heinzel 2002].

**Averaging, peak hold, ballistics**
- Pro-Q 4: "Speed" sets the release speed of the displayed spectrum (fast shows dynamics, slow eases inspection); "Freeze" stops the fall and accumulates a maximum over time (i.e. infinite peak hold); vertical range 60/90/120 dB, default 90 dB; pre-, post- and external (side-chain or another instance) spectra can be shown simultaneously, the external one with a light-red outline [VENDOR DOC] — [Pro-Q 4 help: Spectrum analyzer](https://www.fabfilter.com/help/pro-q/using/analyzer). No numeric time constants are published.
- First-order IIR averaging is applied to squared samples in BS.1771-style momentary loudness; Tech 3341 explicitly states the IIR low-pass must act on the squared signal, not on a dB value [PAPER/STANDARD] — [EBU Tech 3341 V4 (2023), §2.10](https://tech.ebu.ch/docs/tech/tech3341.pdf).
- Averaging in the dB domain is biased: for a Gaussian-noise periodogram bin |X|² is exponentially distributed, so E[10·log10|X|²] = 10·log10 E[|X|²] − 10·γ/ln10 = −2.51 dB (γ = Euler–Mascheroni constant) [ESTABLISHED, derivation]. Average power, then convert to dB.

**Fractional-octave smoothing**
- Hatziantoniou & Mourjopoulos, "Generalized fractional-octave smoothing of audio and acoustic responses," JAES 48(4):259–280, April 2000: a general mathematical framework for smoothing complex transfer functions with standard or arbitrary fractional-octave profiles, from which modified impulse responses can be derived that keep the initial transient and perceptual attributes while reducing complexity (abstract-level only; equations not accessible) [PAPER] — [AES e-library 12070](https://www.aes.org/e-lib/browse.cfm?elib=12070), [JAES TOC Apr 2000](https://aes.org/journal/toc/apr00.html).
- Tylka, Boren & Choueiri, JAES 65(3):239–245, 2017 (doi 10.17743/jaes.2016.0053): conventional methods either use a window symmetric on a linear frequency axis or interpolate to a log grid first; they derive an analytic window applied directly in the FFT domain that preserves log-frequency symmetry (formula not accessible here) [PAPER] — [AES e-library 18558](https://www.aes.org/e-lib/browse.cfm?elib=18558).
- Reference implementation (B. Bank, `tfplots.m`): 2¹⁸-point FFT, resampling to 100 log-spaced bins per octave, then convolution with a Hann window whose total length is twice the 1/n-octave distance (HL = 2·round(100/n) log-bins), with selectable averaging of power, magnitude or complex values (power is the default there) [PAPER/CODE] — [tfplots.m](https://home.mit.bme.hu/~bank/parfilt/tfplots.m).
- Band edges of a 1/n-octave band centred on f are f·2^(−1/(2n)) … f·2^(+1/(2n)): 1/1 oct ×0.7071…×1.4142 (equivalent Q 1.41); 1/3 ×0.8909…×1.1225 (Q 4.32); 1/6 ×0.9439…×1.0595 (Q 8.65); 1/12 (Q 17.3); 1/24 (Q 34.6) [ESTABLISHED, computed].
- Perceptual alternative: ERB(f) = 24.7·(4.37·f/1000 + 1) Hz (Glasberg & Moore, Hear. Res. 47:103–138, 1990 — bibliographic): 35.5 Hz at 100 Hz, 133 Hz at 1 kHz, 457 Hz at 4 kHz, 1104 Hz at 10 kHz (computed) [ESTABLISHED].

**Display tilt**
- Pro-Q 4 tilts the measured spectrum around 1 kHz by a user slope in dB/oct; the default 4.5 dB/oct is described by the vendor as giving a natural-looking spectrum that best resembles perceived loudness [VENDOR DOC] — [Pro-Q 4 analyzer help](https://www.fabfilter.com/help/pro-q/using/analyzer). A FabFilter forum thread mentions 3, 4.5 and 6 dB/oct options (forum, not manual) — [FabFilter forum](https://prod.fabfilter.com/forum/add-comment?id=6750).
- Pink noise has PSD ∝ 1/f, i.e. −10·log10(2) = −3.01 dB per octave in a constant-bandwidth (FFT-bin) display, while its 1/n-octave band powers are flat; a +3.01 dB/oct tilt therefore renders pink noise flat [ESTABLISHED].
- Pro-Q 4's Spectral Dynamics applies a 3 dB/oct tilt to the trigger spectrum by default because full mixes often resemble pink noise [VENDOR DOC] — [Pro-Q 4 help: Spectral dynamics](https://www.fabfilter.com/help/pro-q/using/spectral-dynamics).
- 772 US/UK number-one singles (1950–2010) show a roughly linear decay of about 5 dB/oct between 100 Hz and 4 kHz, steeper above, and a severe low cut around 60 Hz [PAPER: Pestana, Ma, Reiss, Barbosa & Black, AES 135th Conv., paper 8960, 2013] — [PDF](https://joshreiss.github.io/documents/2013/Pestana%20Ma%20Reiss%20-%20AES135.pdf).

**Keeping analyser and filter response visually distinct**
- Pro-Q 4 distinguishes pre/post/external spectra by colour and outline, dims existing EQ bands while "Spectrum Grab" freezes the spectrum, marks potential masking "collisions" with a red glow and warns that collision detection is only an indication, not exact science, and that the ear must decide [VENDOR DOC] — [Pro-Q 4 analyzer help](https://www.fabfilter.com/help/pro-q/using/analyzer).

### Inferences
- A single FFT size cannot match the ear's roughly constant relative resolution: 8192 points at 48 kHz gives a Hann 3-dB width of 8.4 Hz (≈1/8 octave at 100 Hz, ≈1/800 octave at 10 kHz). Multi-resolution stitching or log-domain smoothing is needed for a perceptually even display [HYPOTHESIS based on the table above].
- Since commercial mixes fall ≈5 dB/oct (Pestana 2013) and pink noise 3 dB/oct, a default tilt of 4.5 dB/oct (FabFilter) is a defensible middle ground; it must stay display-only and be labelled on screen [HYPOTHESIS].
- The analyser should show power-averaged, ENBW-calibrated data, with the choice between "tone level" (divide by coherent gain) and "noise density" (divide by ENBW) stated explicitly, so that numeric read-outs are verifiable [HYPOTHESIS from Heinzel 2002].

### Gaps
- Exact Hatziantoniou–Mourjopoulos and Tylka et al. window equations were not accessible (paywalled); only abstracts and an independent implementation were used.
- No vendor publishes numeric averaging/peak-decay constants; Voxengo SPAN's default slope was not verified.
- IEC 61260-1 (fractional-octave filter banks, base-10 band edges) and ISO 266 (preferred frequencies) were not fetched.

---

## 2. Resonance detection (peak picking, Q estimation, interpolation, tracking, persistence, fixed resonances vs moving partials, howling-detection features)

### Takeaway
The building blocks are mature and deterministic: quadratic interpolation of dB-magnitude peaks (QIFFT), PARSHL/McAulay-Quatieri style nearest-frequency peak tracking with hysteresis, and the six howling-detection features formalised by van Waterschoot & Moonen (PTPR, PAPR, PHPR, PNPR, IPMP, IMSD). The best published conjunction (PHPR & PNPR & IMSD) reached a partial AUC of 0.92 and a false-alarm rate as low as 3 % at 95 % detection on their data. For music, "fixed resonance vs musical partial" needs extra evidence: frequency stability across different notes, a non-harmonic relationship to the current F0, and decay consistent with the measured bandwidth. A known pitfall: long-term spectra of tonal music show comb peaks at equal-tempered note frequencies.

### Cited Findings
**Peak interpolation**
- QIFFT: with α, β, γ = dB magnitudes at bins k−1, k, k+1, the peak offset is p = ½(α − γ)/(α − 2β + γ), p ∈ [−½, ½], frequency (k + p)·fs/N, interpolated peak level β − ¼(α − γ)p; the fit is exact for a Gaussian window, whose dB transform is a parabola [ESTABLISHED] — [J. O. Smith, SASP: Quadratic interpolation of spectral peaks](https://ccrma.stanford.edu/~jos/sasp/Quadratic_Interpolation_Spectral_Peaks.html).
- PARSHL found frequencies about twice as accurate when interpolating dB magnitude rather than linear magnitude; plain peak picking with a rectangular window would need about 1000× zero-padding for 0.1 % accuracy, hence modest zero-padding plus quadratic interpolation; after each peak is found the whole local maximum is removed and the search repeats up to a user-set number of peaks [PAPER: Smith & Serra, ICMC 1987] — [PARSHL: Peak detection](https://ccrma.stanford.edu/~jos/parshl/Peak_Detection_Steps_3.html).
- Measured bias of QIFFT on dB magnitude (verified numerically in this study, single noise-free sinusoid, N = 1024, offsets 0…0.5 bin): Hann without zero-padding max frequency error 0.016 bin and level error 0 … +0.32 dB; Hann with 2× zero-padding 0.0016 bin / 0.014 dB; with 4× 0.0002 bin / 0.001 dB; BH92 without zero-padding 0.0032 bin / 0.032 dB [ESTABLISHED method, numbers computed here].

**Peak tracking**
- PARSHL step 5: each existing track claims the closest peak in the next frame if the jump is below a maximum Δ(f), which may be frequency-dependent (e.g. a relative limit); unmatched tracks are turned off (kept at zero amplitude and can be revived within their capture range); conflicts go to the closer track, recursively; unclaimed peaks start new tracks; hysteresis is sometimes needed to stop tracks "burbling" on and off, and the authors advise detecting many more peaks than tracks [PAPER: Smith & Serra 1987] — [PARSHL: Peak matching](https://ccrma.stanford.edu/~jos/parshl/Peak_Matching_Step_5.html).
- The same birth/continuation/death sinusoidal tracking idea underlies R. J. McAulay & T. F. Quatieri, "Speech analysis/synthesis based on a sinusoidal representation," IEEE Trans. ASSP 34(4):744–754, 1986, and X. Serra & J. O. Smith, "Spectral Modeling Synthesis," Computer Music Journal 14(4):12–24, 1990 (bibliographic references; content not re-read in this study) [PAPER].

**Howling-detection features (van Waterschoot & Moonen, "Comparative evaluation of howling detection criteria in notch-filter-based howling suppression," JAES 58(11):923–940, 2010)** — [KU Leuven TR 09-207 full text](https://lirias.kuleuven.be/retrieve/425246); review context: [van Waterschoot & Moonen, "Fifty years of acoustic feedback control," Proc. IEEE 99(2):288–327, 2011 (TR 08-13)](https://ftp.esat.kuleuven.be/pub/sista/vanwaterschoot/reports/08-13.pdf)
- Framing: the paper uses M = 4096, hop P = 2048 at 44.1 kHz; it notes 25–50 % overlap as a good compromise, frames as short as 128 samples in low-latency work, and that a Blackman window has been used successfully; 1–10 candidate peaks per frame are picked first; all features are defined so that thresholds do not depend on M and P [PAPER].
- PTPR: candidate peak power relative to a fixed absolute threshold P0 (e.g. 85 dB SPL at 1 m in cited work). PAPR: peak power relative to mean spectrum power; published thresholds include 6 dB and 10 dB [PAPER].
- PHPR: peak power relative to the power at m·ω (harmonics and sub-harmonics), exploiting the fact that voiced speech/tonal music is harmonic and howling is not (unless the system saturates); cited settings: m ∈ {0.5, 1.5, 2, 3, 4} with 33 dB threshold, or m = {2}; PHPR gave the largest AUC of the single features [PAPER].
- PNPR: peak power relative to bins ±m away; tonal source components are damped sinusoids spread over several bins while howling is concentrated in one bin; using the immediate neighbours (±1) degrades performance because of leakage [PAPER].
- IPMP: fraction of the last Q_M frames in which the frequency was a candidate; common threshold 1 (present in all frames) with Q_M = 3, or 3/5 with Q_M = 5. IMSD: deviation over Q_M frames of the averaged dB-magnitude slope; small values indicate the steady exponential growth of howling; a 0.05 dB threshold with Q_M = 7 had been proposed [PAPER].
- Single-feature AUC (partial AUC at P_FA ≤ 5 %): PTPR 0.83 (0.36); PAPR 0.89 (0.19); PHPR m = {2}: 0.93 (0.59), {2,3}: 0.94 (0.68); PNPR ±2…±4: 0.73–0.77 (0.00); IPMP (Q_M = 4) 0.73 (0.05); IMSD (Q_M = 4) 0.88 (0.20). Conjunctions: PHPR & IMSD (Q_M = 16, T_IMSD 0.5 dB) PAUC 0.84; PHPR & PNPR & IMSD (m = {2,3}, neighbours ±2,±3,±4, Q_M = 16, T_IMSD = 0.5 dB) PAUC 0.83/0.85/0.88/0.92 for T_PNPR = −∞/6/7/8 dB [PAPER].
- Conclusion: at P_D = 95 % the minimum P_FA was 33 % (single-feature) and 24 % (existing multi-feature criteria), versus as low as 3 % for the new conjunctions; the simulations stress that threshold choice strongly affects sound quality (too loose → many false notches, too strict → detection lag) [PAPER].
- The FEP criterion (Osmanovic et al., AES 123rd Conv.) uses the time-averaged probability over 8 frames that the PNPR averaged over 6 neighbours on each side (excluding the nearest) exceeds 15 dB [PAPER, as summarised in vWM 2010].

**Musical-signal pitfalls and resonance physics**
- In recent decades the long-term average spectrum of chart music shows comb-like peaks at every equal-tempered note frequency; older decades emphasise some notes more than others [PAPER: Pestana et al. 2013, Fig. 3] — [PDF](https://joshreiss.github.io/documents/2013/Pestana%20Ma%20Reiss%20-%20AES135.pdf).
- A second-order resonance with −3 dB bandwidth B (Hz) has impulse-response envelope e^(−πBt): decay rate 20·log10(e)·π·B = 27.3·B dB/s and T60 = 60/(27.3·B) ≈ 2.2/B s; Q = f0/B [ESTABLISHED, derivation from the Lorentzian line shape].
- F0 estimation reference: A. de Cheveigné & H. Kawahara, "YIN, a fundamental frequency estimator for speech and music," JASA 111(4):1917–1930, 2002 (bibliographic) [PAPER].

### Inferences
- The measurable Q is limited by the analysis window: a resonance is only resolved if its bandwidth exceeds the window's 3-dB width (8.4 Hz for Hann at N = 8192, 48 kHz). That caps measurable Q near f/8.4 (≈12 at 100 Hz, ≈120 at 1 kHz). An approximate correction is B_res ≈ √(B_meas² − B_win²) [HYPOTHESIS; exact only for Gaussian-like shapes].
- PHPR in reverse is the key music discriminator: a peak that is the 2nd/3rd harmonic of a strong lower peak, or whose own harmonics are present, is probably a note partial, not a resonance [HYPOTHESIS adapted from vWM 2010].
- PNPR with neighbours ±2…±4 bins is unsuitable for room modes and drum rings with Q of roughly 5–30, which span many bins. Prominence must be measured against a smoothed local floor (e.g. a ±1/3-octave median) rather than adjacent bins [HYPOTHESIS].
- Fixed resonances keep their frequency while notes change; partials move with F0. A long-horizon (10–30 s) log-frequency evidence map, gated by "not explained by the current F0" and "seen under ≥3 different F0s", separates them deterministically. The 12-TET comb (Pestana) means a resonance coinciding with a note frequency gets lower confidence by design [HYPOTHESIS].
- The decay relation offers an independent consistency check: a peak claimed to have bandwidth B̂ should, after an offset, decay at about 27.3·B̂ dB/s [HYPOTHESIS].

### Gaps
- No published, peer-reviewed algorithm for detecting resonances in music (as opposed to feedback) was found; commercial products (soothe2, Pro-Q 4 Spectral) do not disclose theirs.
- Abe & Smith's zero-padding/bias design criteria (AES 2004) were not retrieved; the bias numbers above are this study's own simulations without noise or interference.
- The vWM Table 4 threshold sets for simulations were only partly legible in the extracted text.

---

## 3. Adaptive / dynamic EQ (published designs, vendor descriptions, absolute vs relative detection, attack/release, modulation artefacts and their measurement)

### Takeaway
Dynamic EQ = a parametric band whose gain is driven by a compressor-style side chain (threshold, ratio/range, knee, attack, release), normally fed by a band-limited copy of the input. Vendors document behaviour, not algorithms: Pro-Q 4 uses program-dependent automatic attack/release/knee with an optional automatic threshold. TDR Nova uses a parallel band structure. soothe2 detects resonances automatically, with frequency-dependent "referential" attack/release, and warns that fast, deep adaptive cuts produce audible phase distortion. Modulation artefacts are amplitude-modulation sidebands plus coefficient-switching transients, and both can be measured with deterministic test signals.

### Cited Findings
**Published designs**
- A dynamic equaliser adds compressor ballistics (threshold, attack, release) to an equaliser so that the curve varies with input level; uses include restoration, hearing-loss correction and broadcast compliance; some variants gate the modulation (de-hum, de-ess); Wise's General Dynamic Parametric Equalizer (JAES 57:16–28, 2009) controls each band with gain, threshold, attack and release and can subsume conventional EQ, compressor and multiband compressor [PAPER: Välimäki & Reiss, "All about audio equalization: solutions and frontiers," Applied Sciences 6(5):129, 2016] — [MDPI open access](https://www.mdpi.com/2076-3417/6/5/129).
- The same review describes automatic multitrack EQ aiming at equal average perceptual loudness across frequencies (Perez-Gonzalez & Reiss) and a masking-based intelligent EQ using best-practice rules (Hafezi & Reiss) [PAPER] — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129).

**FabFilter Pro-Q 4 / Pro-Q 3** [VENDOR DOC] — [Pro-Q 4 help: Dynamic EQ](https://www.fabfilter.com/help/pro-q/using/dynamic-eq), [Spectral dynamics](https://www.fabfilter.com/help/pro-q/using/spectral-dynamics), [Pro-Q 3 manual](https://www.fabfilter.com/help/ffproq3-manual.pdf)
- Dynamic range per band from −30 to +30 dB (cut/compression or boost/expansion), available for Bell, Shelf and Flat Tilt shapes; by default the trigger is a band-limited version of the input matching the band ("Band"), or a user low/high-cut range ("Free"), optionally from the external side chain, with an audition button for the trigger signal.
- Auto mode sets attack and release automatically, and the threshold continuously follows the level of the band-limited trigger; manual threshold uses an internal soft knee (it may start acting slightly below threshold); attack/release knobs at 50 % equal auto behaviour.
- The vendor states that attack, release and knee depend on the audio, the band's frequency range and the current dynamic range ("highly program dependent"); no numeric time constants are given.
- Dynamic EQ also works in linear-phase mode but only up to "High" processing resolution, with slightly different attack/release behaviour.
- Spectral dynamics (Pro-Q 4) triggers on individual frequencies inside the band that exceed the threshold instead of moving the whole band gain; a Spectral Density control sets selectivity (wide vs very narrow triggered areas); a 3 dB/oct trigger tilt is on by default; spectral bands require linear-phase processing with resolution-dependent latency; Low/Medium resolution is suggested above ~1 kHz.

**TDR Nova** [VENDOR DOC] — [Nova manual](https://docs.tokyodawn.net/nova-manual/)
- A parallel dynamic equaliser: apart from the input HP/LP filters the structure is fully parallel; the vendor states that this severely reduces side-effects of the non-linear (dynamics) operations; a "W-Band" carries the part of the signal not covered by the bands.
- Each band can have its own detector listening to its own band (SPLIT) or follow the W-Band detector; controls are threshold, ratio (with an implicit ratio-dependent knee, smooth at low ratio), attack and release; GR DELTA solos the changes made by the dynamics processors.

**oeksound soothe2** [VENDOR DOC] — [soothe2 manual/FAQ PDF](https://storage.googleapis.com/oeksound-downloads/soothe2/soothe2_ManualFAQ.pdf), [online manual](https://oeksound.com/manuals/soothe2/)
- Described as a dynamic resonance suppressor that automatically detects resonances across the spectrum and reduces only harsh/resonant parts where and when needed.
- Soft mode (more autonomous, less level-dependent) vs hard mode. Depth is displayed as −18…+18 dB, which the vendor calls referential, not the absolute amount; at maximum it can produce notches up to 60 dB.
- Sharpness sets the width/Q of the cuts (higher = deeper, narrower; very high values can sound distorted as non-resonant residue remains). Selectivity sets whether only the most prominent resonances are cut (high) or reduction is general (0).
- Attack/release are referential constants with frequency-dependent real times (attack always relatively faster at high frequencies); the release can reduce artefacts because fast-moving adaptive filters can create audible phase distortion with drastic cuts.
- "Oversampling" is spectral oversampling for finer frequency resolution, needed for accurate low-frequency handling; "resolution" sets how often the internal reduction filter is refreshed (smoother time response at higher settings, especially with fast attack/release). The stereo link at 100 % sums the channels for analysis and applies one correction.

**Time-varying filter artefacts**
- BIBO stability of time-varying recursive filters can be analysed through the state-transition matrix (singular values); some filter topologies are better suited to time variation than others, and stabilisation techniques exist [PAPER: J. Laroche, "On the stability of time-varying recursive filters," JAES 55(6):460–471, 2007 — abstract via AES record] — [AES e-library 14168](https://aes2.org/publications/elibrary-page/?id=14168).
- Scaling a narrow-band component cos(ω0t) by g(t) = g0(1 + m·cos ωm t) creates sidebands at ω0 ± ωm, each at 20·log10(m/2) relative to the carrier: gain modulation is amplitude modulation [ESTABLISHED].
- A peaking filter can be written as a fixed band-pass scaled by a scalar: H(z) = ½[1 + A(z)] + K·½[1 − A(z)] = 1 + (K − 1)·½[1 − A(z)], with A(z) an all-pass (Regalia & Mitra, IEEE Trans. ASSP 35(1):118–120, 1987 — bibliographic). Varying only K moves no recursive coefficient [ESTABLISHED].

### Inferences
- **Absolute vs relative detection.** Pro-Q's documented model is absolute (band-limited level vs threshold, or an auto threshold tracking that level). soothe2 and Pro-Q Spectral are described in relative terms (prominent resonances, selectivity/density) without disclosing the reference. For a deterministic EQ, "relative" can be defined explicitly as band level minus a local reference (flanking bands or a smoothed spectral floor), which makes detection invariant to input gain [HYPOTHESIS].
- **Minimum attack.** A band of bandwidth B cannot be modulated much faster than its own envelope time constant 1/(πB) without the AM sidebands spreading beyond the band. A deterministic lower bound τ_attack ≥ 1/(π·f_c/Q) follows, and it is automatically faster at high frequencies, the same direction soothe2's manual describes [HYPOTHESIS derived from the resonator relation in §2].
- **Structure choice.** The Regalia–Mitra form (fixed all-pass, scalar K) or a parallel "x + (K−1)·BP(x)" path keeps the recursive part time-invariant, which addresses Laroche's stability concern by construction. Shape caveat: the plain Regalia–Mitra form has boost/cut bandwidth asymmetry [HYPOTHESIS/ESTABLISHED mix].

### Gaps
- No vendor publishes attack/release ranges in milliseconds or the reference used for relative detection; Nova's attack/release ranges were not in the retrieved text.
- No peer-reviewed measurement study of dynamic-EQ modulation artefacts (sideband levels vs attack time, topology) was found; the measurement procedures in the Implications section are proposals.

---

## 4. Spectral problem finder (LTAS references with numbers; commercial-music spectra; descriptor frequency ranges)

### Takeaway
Numeric references exist for speech (Byrne et al. 1994 LTASS, reproduced at 65 dB SPL in Moore et al. 2008, with talker SDs of 2–3 dB in 125–2000 Hz) and for commercial music in parametric form (≈5 dB/oct fall from 100 Hz to 4 kHz, steeper above, low cut near 60 Hz; genre centroids 603–963 Hz). Descriptor ranges ("mud", "boxy", "harsh", "sibilance", "air") are practitioner lore and disagree between sources by up to an octave. A deterministic problem finder should flag measured deviations from a reference and attach descriptor names as soft, user-editable labels.

### Cited Findings
**Speech LTAS**
- Byrne et al., "An international comparison of long-term average speech spectra," JASA 96(4):2108–2120, 1994: speech recorded in many localities/languages (usually 10 male + 10 female talkers each). The LTASS was similar across languages despite statistically significant differences, and a "universal" LTASS is proposed for hearing-aid prescription and Articulation Index use [PAPER] — [Macquarie record](https://researchers.mq.edu.au/en/publications/an-international-comparison-of-long-term-average-speech-spectra/).
- According to PubMed/PMC, Moore et al. 2008 (Ear & Hearing; PMID 18685497; [DOI](https://doi.org/10.1097/AUD.0b013e31818246f6); [PMC2688776](https://pmc.ncbi.nlm.nih.gov/articles/PMC2688776/)) give in Table 1 the Byrne et al. (1994) spectrum levels (dB re 20 µPa per Hz) for normal conversational speech scaled to 65 dB SPL overall [PAPER]. Byrne columns:

| CF (Hz) | 100 | 125 | 160 | 200 | 250 | 315 | 400 | 500 | 630 | 800 | 1000 | 1250 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Male | 35.8 | 38.1 | 36.1 | 36.5 | 37.1 | 36.4 | 37.7 | 37.0 | 34.0 | 28.0 | 24.5 | 24.1 |
| Female | 18.9 | 20.5 | 32.7 | 40.5 | 38.3 | 34.5 | 37.0 | 36.1 | 33.8 | 30.3 | 25.7 | 22.7 |

| CF (Hz) | 1600 | 2000 | 2500 | 3150 | 4000 | 5000 | 6300 | 8000 | 10000 | 12500 | 16000 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Male | 21.6 | 17.0 | 16.3 | 13.3 | 11.3 | 8.8 | 6.7 | 4.7 | 3.3 | 0.1 | −0.3 |
| Female | 21.0 | 17.1 | 14.7 | 13.1 | 10.6 | 9.0 | 8.6 | 7.2 | 6.4 | 3.2 | 0.4 |

- Same source, Table 2: overall mean conversational-speech spectrum at 65 dB SPL as 1/3-octave band levels (dB SPL): 100 Hz 39.8; 125 43.9; 160 49.3; 200 53.5; 250 54.6; 315 55.5; 400 56.2; 500 57.0; 630 56.1; 800 52.5; 1 k 48.8; 1.25 k 48.6; 1.6 k 48.9; 2 k 47.2; 2.5 k 46.3; 3.15 k 45.1; 4 k 41.9; 5 k 41.5; 6.3 k 40.8; 8 k 40.0; 10 k 37.4; 12.5 k 33.0; 16 k 29.2. Consistency check: band level = spectrum level + 10·log10(bandwidth), e.g. 1 kHz: 25.2 + 10·log10(231.6 Hz) = 48.85 dB ✓ [PAPER; check computed here] — [DOI](https://doi.org/10.1097/AUD.0b013e31818246f6).
- Same source: male spectrum level roughly 31–38 dB up to 500 Hz then declining, reaching 0 dB somewhere between 6.3 and 12.5 kHz depending on the data set. The SD across their male talkers was typically 2–3 dB for 125–2000 Hz and 3–5 dB outside [PAPER] — [DOI](https://doi.org/10.1097/AUD.0b013e31818246f6).

**Commercial music**
- Pestana et al. 2013: 772 songs (US/UK number ones, about half of all number ones 1950–2010; 71/156/129/193/96/127 per decade 50s…2000s), mono (L+R)/2, 44.1 kHz, 4096-sample windows (~10 Hz), mean magnitude over time; spectra normalised to unit bin-sum and averaged via the cumulative distribution (this avoids an isolated strong peak distorting the comparison); 95 % CIs very narrow; average SD of normalised cumulative values 0.044 [PAPER] — [PDF](https://joshreiss.github.io/documents/2013/Pestana%20Ma%20Reiss%20-%20AES135.pdf).
- Findings: ≈5 dB/oct fall between 100 Hz and 4 kHz, steeper higher up, severe low cut ~60 Hz, consistent with acoustic-ensemble spectra apart from the artificial low-end boost. Over time: overall level up, more extended low end with a lower resonant peak, shallower presence slope (1.5–4 kHz), flatter spectra (partly due to compression). Genre: electronica/hip-hop have extended lows; R&B/jazz lighter bottoms; top-end differences exceed 10 dB [PAPER].
- Genre descriptors (spectral centroid Hz / log-log slope 100 Hz–10 kHz): Pop 868/−0.943; Rock 858/−0.979; Electronic 845/−0.746; Hip-hop 662/−0.814; Jazz 785/−1.293; Folk 603/−1.182; Disco 963/−0.804; R&B 811/−1.034; Soul 760/−1.030 [PAPER: Pestana et al. 2013 Table 2].

**Descriptor vocabulary research**
- SocialEQ learned 324 descriptors in 731 sessions, each as a 40-band ERB-spaced relative EQ curve normalised across bands. Agreement ranges from broad (e.g. "loud") to group-specific (e.g. "warm") to idiosyncratic, and the learner is biased toward smooth curves, so narrow boosts/cuts are poorly captured [PAPER: Cartwright & Pardo, ISMIR 2013, pp. 395–400] — [PDF](https://archives.ismir.net/ismir2013/paper/000173.pdf).

**Descriptor ranges (all [LORE]; sources disagree)**
- iZotope (C. Wainwright, vocal EQ guide): rumble 1–100 Hz; body/warmth 100–400 Hz (excess → boomy/muddy; FAQ gives mud 200–500 Hz); hollow/boxy 400–800 Hz; nasal/honk 800 Hz–1.5 kHz; presence/intelligibility 1.5–5 kHz (excess → harsh; FAQ: presence 3–5 kHz); sibilance 5–8 kHz; sparkle 8–12 kHz; air 12–20 kHz (FAQ 10–15 kHz) [LORE/VENDOR EDUCATION] — [iZotope](https://www.izotope.com/en/learn/how-to-eq-vocals).
- J. Strong, *Home Recording For Dummies*: 20–100 Hz warmth/boominess; 100–200 Hz muddiness or fullness; 350–450 Hz boxiness; 750–850 Hz depth/body; 1–2 kHz attack or nasal; 2–5 kHz presence; 5–8 kHz harshness in some instruments; ≥8 kHz air/brightness. Vocals: mud 200–250 Hz, sibilance 7.5–10 kHz, air 10 kHz. Boxiness: kick 400–600 Hz, snare/acoustic guitar 800–1000 Hz [LORE] — [Dummies](https://www.dummies.com/article/technology/software/music-recording-software/general-music-recording-software/home-recording-eq-frequency-guidelines-179779/).

### Inferences
- The disagreements (harshness 1.5–5 kHz vs 5–8 kHz; sibilance 5–8 kHz vs 7.5–10 kHz; boxiness 350 Hz to 1 kHz depending on instrument) show that descriptor labels cannot be the detection criterion. Detection should be "excess energy relative to a reference, in a band, for a fraction of time", and the label should be a soft, instrument-dependent annotation [HYPOTHESIS].
- Speech references are absolute-shape references (normalise by overall level). The Moore/Byrne talker SD (2–3 dB mid-band, 3–5 dB outside) is a defensible z-score denominator for voice material [HYPOTHESIS].
- For music, the Pestana trend fits a parametric reference: roughly −5 dB/oct (magnitude-average domain, 100 Hz–4 kHz), steeper above 4 kHz, high-pass near 60 Hz, with genre-specific centroids for sanity checks. Their averaging used mean magnitude, so a power-averaged LTAS may differ slightly in slope [HYPOTHESIS].

### Gaps
- ANSI S3.5-1997 standard speech spectrum values, the original Byrne 1994 table, Pestana's numeric curve data (on the paper's companion website) and the textbook charts (Owsinski, Katz, Izhaki) were not retrieved; textbook ranges therefore remain unverified.
- No validated mapping from measured spectral excess to perceived "mud/boxiness/harshness" severity was found.

---

## 5. Loudness metering (ITU-R BS.1770-5 K-weighting and gating, EBU R 128 / Tech 3341 / Tech 3342, true-peak)

### Takeaway
BS.1770-5 (11/2023, in force) specifies two biquads at 48 kHz and requires other sample rates to reproduce the same response. The analog-prototype parameters used by libebur128 reproduce the 48 kHz table to all 14 printed digits (verified), so they are the right basis for any-fs coefficients. pyloudnorm's default "K-weighting" is a cookbook approximation off by up to 0.04 dB. Momentary = 400 ms, short-term = 3 s (both ungated), integrated = 400 ms blocks with 75 % overlap, −70 LKFS absolute and −10 LU relative gates. LRA = 10th–95th percentile of gated 3 s values (−20 LU relative gate). EBU conformance tolerances are ±0.1 LU (loudness), ±1 LU (LRA) and +0.2/−0.4 dB (true peak).

### Cited Findings
**Standard status and algorithm** — [ITU-R BS.1770-5 record](https://www.itu.int/rec/R-REC-BS.1770-5-202311-I), [Word text](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!MSW-E.docx)
- BS.1770-5 approved 22 Nov 2023 and in force; ITU working-party documents mention a preliminary draft revision of 1770-5 (2024–2025), not yet published as far as found [STANDARD].
- Stage 1 (head-model high shelf) at 48 kHz: b0 = 1.53512485958697, b1 = −2.69169618940638, b2 = 1.19839281085285, a1 = −1.69065929318241, a2 = 0.73248077421585. Stage 2 (RLB high-pass): b = [1.0, −2.0, 1.0], a1 = −1.99004745483398, a2 = 0.99007225036621. For other sample rates, coefficients must give the same frequency response as at 48 kHz; the algorithm is reported as insensitive to small coefficient variations [STANDARD].
- Loudness L_K = −0.691 + 10·log10 Σ G_i·z_i (LKFS), z_i = mean square of the K-filtered channel. The −0.691 cancels the K-weighting gain at 997 Hz. Weights G: L, R, C = 1.0; Ls, Rs = 1.41 (≈ +1.5 dB); LFE excluded; for BS.2051 advanced layouts the weight depends on loudspeaker azimuth/elevation (1.41 for some positions). The measure is not in general suitable for estimating the loudness of pure tones [STANDARD].
- Gating: blocks T_g = 400 ms (to the nearest sample), overlap 75 %; incomplete final blocks discarded; absolute threshold Γa = −70 LKFS; relative threshold Γr = (loudness of blocks above Γa) − 10 [STANDARD].

**Analog prototype (libebur128) and verification** — [libebur128 ebur128.c](https://github.com/jiixyj/libebur128/blob/master/ebur128/ebur128.c)
- Shelf: f0 = 1681.974450955533 Hz, G = 3.999843853973347 dB, Q = 0.7071752369554196, K = tan(π·f0/fs), Vh = 10^(G/20), Vb = Vh^0.4996667741545416, a0 = 1 + K/Q + K²; b0 = (Vh + Vb·K/Q + K²)/a0, b1 = 2(K² − Vh)/a0, b2 = (Vh − Vb·K/Q + K²)/a0, a1 = 2(K² − 1)/a0, a2 = (1 − K/Q + K²)/a0. High-pass: f0 = 38.13547087602444 Hz, Q = 0.5003270373238773, b = [1, −2, 1], a1 = 2(K² − 1)/(1 + K/Q + K²), a2 = (1 − K/Q + K²)/(1 + K/Q + K²) [CODE].
- Verified numerically: at 48 kHz these formulas give exactly the BS.1770 Table 1/2 values to 14 decimals. Computed (non-normative) values for tests: 44.1 kHz stage 1 b = [1.53084123005035, −2.65097999515473, 1.16907907992159], a = [1, −1.66365511325602, 0.71259542807323], stage 2 a = [1, −1.98916967362980, 0.98919903578704]; 96 kHz stage 1 b = [1.55971422897580, −2.92674157825108, 1.37826120231582], a = [1, −1.84460946989011, 0.85584332293064], stage 2 a = [1, −1.99501754472472, 0.99502375904092]. K-gain at 997 Hz: 0.6910 dB (48 k, matching the −0.691 note), 0.6938 dB (44.1 k), 0.6737 dB (96 k) [ESTABLISHED, computed].
- libebur128 also implements: LRA from short-term energies with a −20 dB relative gate and the 10th/95th percentiles; a 1000-bin, 0.1 dB energy histogram starting at −70 LUFS; true-peak via a 49-tap Hann-windowed-sinc polyphase interpolator, 4× for fs < 96 kHz, 2× for 96–192 kHz, none at ≥192 kHz [CODE].
- pyloudnorm default `K-weighting` = RBJ-cookbook high shelf (G = 4 dB, Q = 1/√2, fc = 1500 Hz) + high-pass (Q = 0.5, fc = 38 Hz); a separate `DeMan` class uses the libebur128-like parameters; block 0.4 s, overlap 0.75, gains [1, 1, 1, 1.41, 1.41], Γa = −70 [CODE] — [pyloudnorm meter.py](https://github.com/csteinmetz1/pyloudnorm/blob/master/pyloudnorm/meter.py), [iirfilter.py](https://github.com/csteinmetz1/pyloudnorm/blob/master/pyloudnorm/iirfilter.py). Verified numerically: the default class deviates from the libebur128/BS.1770 response by at most 0.043 dB (48 kHz) / 0.047 dB (44.1 kHz) over 20 Hz–20 kHz, −0.041 dB at 1 kHz [computed].

**EBU Mode (Tech 3341 V4, Nov 2023)** — [EBU Tech 3341](https://tech.ebu.ch/docs/tech/tech3341.pdf)
- M: sliding rectangular 0.4 s, ungated. S: sliding rectangular 3 s, ungated, live update ≥10 Hz. I: BS.1770 gating, live update ≥1 Hz. No extra smoothing of the attack or release is allowed in EBU Mode. BS.1771's IIR "momentary" (0.4 s time constant) can differ from EBU M by up to 2 LU [STANDARD].
- Gating summary as above; relative gate changed from −8 to −10 LU in V2 (2011). Max M and max S must be displayable (reset with I). LRA per Tech 3342, flagged as not yet stable for the first 60 s [STANDARD].
- Scales: "EBU +9" (−18…+9 LU, i.e. −41…−14 LUFS, default) and "EBU +18" (−36…+18 LU, −59…−5 LUFS); target −23.0 LUFS = 0 LU; at most 1 decimal in readouts; units always shown [STANDARD].
- Calibration: 1 kHz stereo sine at −18 dBFS peak per channel must read −18.0 LUFS. The document notes 1 kHz sits on a filter slope, so frequency errors of the test tone matter [STANDARD].
- Minimum-requirement tests (all at 48 kHz, meter reset each time): (1) stereo 1 kHz −23 dBFS 20 s → M, S, I = −23.0 ±0.1; (2) −33 dBFS → −33.0 ±0.1; (3) 10 s −36 / 60 s −23 / 10 s −36 → I = −23.0 ±0.1; (4) adds 10 s −72 at both ends → I = −23.0 ±0.1; (5) 20 s −26 / 20.1 s −20 / 20 s −26 → I = −23.0 ±0.1; (6) 5.0-ch 1 kHz: L/R −28, C −24, Ls/Rs −30 dBFS → I = −23.0 ±0.1; (7)/(8) authentic narrow/wide-LRA programmes → I = −23.0 ±0.1; (9) [1.34 s −20 / 1.66 s −30] ×5 → S = −23.0 ±0.1 constant after 3 s; (10)/(11) max-S stepping tests (file/live); (12) [0.18 s −20 / 0.22 s −30] ×25 → M = −23.0 ±0.1 constant after 1 s; (13)/(14) max-M stepping tests; true-peak (15) fs/4 sine 0.50 FFS phase 0° → −6.0 dBTP +0.2/−0.4; (16) fs/4, 45°; (17) fs/6, 60°; (18) fs/8, 67.5° → all −6.0 +0.2/−0.4; (19) fs/4, 1.41 FFS, 45° → +3.0 +0.2/−0.4; (20)–(23) an fs/6 tone containing one period of an fs/4 full-scale burst, synthesised at 4·fs, low-passed and decimated with 0/1/2/3-sample offsets → 0.0 dBTP +0.2/−0.4 [STANDARD].
- If LFE is ever included it should be weighted +10 dB and the meter flagged as non-EBU-Mode [STANDARD].

**Loudness Range (Tech 3342)** — [EBU Tech 3342](https://tech.ebu.ch/docs/tech/tech3342.pdf)
- Short-term (3 s) values sampled at ≥10 Hz (≥2.9 s overlap); absolute gate −70 LUFS; relative gate −20 LU below the absolute-gated level; LRA = 95th − 10th percentile. Example: absolute-gated level −21.6 LUFS → relative gate −41.6 → LRA 25 LU [STANDARD].
- Tests (±1 LU): (1) 20 s −20 then 20 s −30 dBFS → 10; (2) −20/−15 → 5; (3) −40/−20 → 20; (4) −50/−35/−20/−35/−50, 20 s each → 15; (5) authentic narrow programme → 5; (6) authentic wide programme → 15; results unchanged if the signal is repeated [STANDARD].

**True-peak (BS.1770-5 Annex 2)** — [BS.1770-5 text](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!MSW-E.docx)
- Steps: optional 12.04 dB attenuation (headroom for integer arithmetic only), 4× oversampling from 48 kHz (2× suffices at 96 kHz; higher ratios preferred), interpolation low-pass, absolute value, maximum, +12.04 dB compensation, result in dB TP [STANDARD].
- Example order-48, 4-phase FIR (phase p, taps k = 0…11): Phase 0 = [0.0017089843750, 0.0109863281250, −0.0196533203125, 0.0332031250000, −0.0594482421875, 0.1373291015625, 0.9721679687500, −0.1022949218750, 0.0476074218750, −0.0266113281250, 0.0148925781250, −0.0083007812500]; Phase 1 = [−0.0291748046875, 0.0292968750000, −0.0517578125000, 0.0891113281250, −0.1665039062500, 0.4650878906250, 0.7797851562500, −0.2003173828125, 0.1015625000000, −0.0582275390625, 0.0330810546875, −0.0189208984375]; Phase 2 = time-reverse of Phase 1; Phase 3 = time-reverse of Phase 0 [STANDARD; column order checked by the test below].
- Worst-case under-read of an n× oversampled peak meter = 20·log10(cos(π·f_norm/n)): n = 4 → 0.554 dB (f_norm 0.45) / 0.688 dB (0.5); 8 → 0.136/0.169; 16 → 0.034/0.042; 32 → 0.008/0.010 (formula re-verified). Sample-peak meters can under-read an unluckily phased fs/4 tone by 3 dB [STANDARD].
- Verified numerically (this study): the example FIR passes Tech 3341 cases 15–19 (−6.02, −5.98, −6.31, −6.03, +3.03 dBTP). Its phase DC gains are 1.0016/0.9730/0.9730/1.0016 (phases 1–2 ≈ −0.24 dB); passband up to +0.21 dB (0–20 kHz at 48 kHz); image rejection only ≈ −39.7 dB above 28 kHz. Case 17 lands 0.31 dB low, near the −0.4 dB limit [computed].
- EBU R 128 (v5, Nov 2023) limits the production maximum true peak to −1 dBTP measured per BS.1770/Tech 3341 (seen via search snippet of the R 128 PDF, not read in full) [STANDARD] — [EBU R 128 v5](https://tech-qual.ebu.ch/files/live/sites/tech/files/shared/r/r128v5_0.pdf).

### Inferences
- Implement K-weighting from the analog prototype for every sample rate and unit-test it against the 48 kHz table (|Δ| < 1e-12) and the computed 44.1/96 kHz sets above [HYPOTHESIS: test design].
- Computing 100 ms sub-block energies (as libebur128 does) gives M (4 sub-blocks), S (30 sub-blocks) and the 75 %-overlap gating blocks exactly, at a 10 Hz update rate [HYPOTHESIS based on the code structure].
- The BS.1770 example FIR is only a minimum: a longer or 8× interpolator would cut the worst-case under-read from ≈0.55–0.69 dB to ≈0.14–0.17 dB, leaving margin inside the +0.2/−0.4 dB tolerance [HYPOTHESIS, from the under-read formula].

### Gaps
- ITU-R BS.2217 compliance material and the EBU test WAV files themselves were not downloaded; R 128 tolerance figures (±0.5/±1 LU) were not checked in the primary text.
- The 2024–2025 draft revision of BS.1770 may change details; not checked.

---

## 6. Gain compensation for EQ (curve-based vs measured auto-gain, RMS vs loudness weighting, limitations)

### Takeaway
Two documented vendor philosophies exist. FabFilter's Auto Gain is an estimate computed from the EQ settings (curve-based, explicitly not a measurement of the actual levels), refined in Pro-Q 3 with "channel weighting" and an estimate for dynamic bands. TDR Nova automatically compensates loudness changes of static EQ and has a loudness-compensated "EL bypass". A deterministic and accurate middle ground predicts the output loudness change from the measured input spectrum and the exact EQ magnitude response (Parseval), without feeding back from the output.

### Cited Findings
- Pro-Q 4: Auto Gain compensates gain changes after EQ; the applied make-up gain is described as an educated guess based on the current EQ settings, not a dynamic process based on measured levels. "Gain Scale" scales the gains of all Bell/Shelf/Flat Tilt bands at once (useful for automating the overall EQ amount); output gain from −∞ to +36 dB; unlimited internal headroom [VENDOR DOC] — [Pro-Q 4 help: Output options](https://www.fabfilter.com/help/pro-q/using/output).
- Pro-Q 3 introduced "improved Auto Gain with channel weighting and an estimated correction of dynamic gain" [VENDOR DOC] — [Pro-Q 3 manual](https://www.fabfilter.com/help/ffproq3-manual.pdf).
- TDR Nova: loudness changes from static equalisation are compensated automatically; "EL BYPASS" is a click-free, latency- and loudness-compensated bypass; the vendor presents equal-loudness functions as a way to avoid being misled by loudness differences [VENDOR DOC] — [Nova manual](https://docs.tokyodawn.net/nova-manual/).
- K-weighting = ≈+4 dB high shelf (prototype f0 ≈ 1.68 kHz) × RLB high-pass (prototype f0 ≈ 38 Hz); BS.1770 calls it unsuitable for pure tones; it was validated against subjective loudness matching of broadcast programme material [STANDARD] — [BS.1770-5](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1770-5-202311-I!!MSW-E.docx).
- For an LTI filter and a stationary input with PSD S(f), the output mean square of the K-weighted signal is ∫|H_K|²·|H_EQ|²·S df (Parseval), so the ungated loudness change equals 10·log10[∫W·S·|H_EQ|² / ∫W·S], with W = |H_K|² [ESTABLISHED].

### Inferences
- Curve-only compensation (assumed reference spectrum) is deterministic, instantaneous and automation-safe, but wrong when the programme spectrum differs from the assumption (e.g. a +6 dB bell at 60 Hz on a hi-hat track changes almost nothing) [HYPOTHESIS].
- Output-measured auto-gain is accurate for the actual signal but turns into a slow level compressor (gain moves with the music), and it feeds back on itself if the measurement includes the compensation [HYPOTHESIS].
- Predicting from the measured long-term input spectrum (input-side only, slow time constant, frozen below a gate) is exact for static bands under the stationarity assumption and avoids both problems. Dynamic bands need either their time-averaged gain or Pro-Q-style estimates [HYPOTHESIS].
- K-weighting vs flat RMS: K-weighting discounts sub-bass and emphasises highs by ≈4 dB, so the same EQ move gets different compensation under the two measures. K-weighting is the better-validated loudness proxy for programme material, but no published validation for EQ-move compensation was found [HYPOTHESIS].

### Gaps
- No vendor discloses its auto-gain formula (weighting curve, reference spectrum, handling of dynamic bands).
- No listening-test validation of any EQ auto-gain method (curve vs measured vs K vs RMS) was found.

---

## 7. Level-matched comparisons (level JNDs, loudness bias in preference, ITU-R BS.1116 / BS.1534 level alignment)

### Takeaway
Louder is reliably judged "better", and level JNDs for programme material are about 0.5 dB within the same programme (1.24 dB between programmes, Norcross et al. 2003). ITU methods therefore loudness-align all items before testing. An EQ A/B must remove level differences well below 0.5 dB; a 0.1 LU target matches meter precision. Claims of audible "spaciousness" differences at 0.2 dB are anecdotal (attributed to Katz).

### Cited Findings
- Loudness bias: two identical tracks at different levels lead to the louder being perceived as better, attributed to the ear's non-linear frequency response (more low/high content audible when louder). Sound-quality judgements are biased by loudness, hence strict loudness control in perceptual experiments [PAPER: Ronan & Sazdov, ICMC|SMC 2014, citing Vickers (AES 129th, 2010; JAES 59(5):346–351, 2011), Fletcher & Munson 1933, BS.1116, Bech & Zacharov 2006] — [PDF](https://speech.di.uoa.gr/ICMC-SMC-2014/images/VOL_2/0920.pdf).
- Same source: expert listeners have been reported to hear enhanced spaciousness/depth for level differences as small as 0.2 dB (Katz, as cited in Vickers 2010) — anecdotal [LORE]. Norcross, Soulodre & Lavoie (AES 115th, 2003): average JND 1.24 dB between different programmes and 0.5 dB within the same programme [PAPER, via secondary source]. Robinson, Lyman & Riedmiller (AES 115th, 2003): a +2 to +3 dB increase pushes listeners out of their comfort zone, while −6 dB is needed to prompt action. Benjamin (AES 117th, 2004): +2.91/−3.78 dB judged noticeably louder/quieter [PAPER, via secondary source] — [Ronan & Sazdov 2014](https://speech.di.uoa.gr/ICMC-SMC-2014/images/VOL_2/0920.pdf).
- A ±0.5 dB range is cited as the loudness JND for broadband noise (secondary, citing a textbook p. 144) [PAPER, secondary] — [ITU Journal ICT Discoveries 3(1), 2020, p. 103](https://www.itu.int/en/publications/Documents/tsb/2020-ITU_Journal-ICT_Discoveries/Vol3-No1/files/basic-html/page125.html).
- Intensity-discrimination reference: Jesteadt, Wier & Green, "Intensity discrimination as a function of frequency and sensation level," JASA 61(1):169–177, 1977 (pulsed tones, 200–8000 Hz, 5–80 dB SL; values not retrieved) [PAPER] — [doi](https://doi.org/10.1121/1.381278).
- ITU-R BS.1116-3: relies on short-term memory with near-instantaneous switching and a triple-stimulus hidden-reference method. Before the test, a group of skilled listeners subjectively adjusts the loudness of each excerpt and agrees on relative levels and absolute playback SPL; loudspeaker level alignment uses pink noise at the alignment signal level (−18 dBFS per EBU) to a reference SPL [STANDARD] — [BS.1116-3](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1116-3-201502-I!!MSW-E.docx).
- ITU-R BS.1534-3 (MUSHRA): same expert-panel loudness adjustment of excerpts; reference listening level L_ref = 78 ± 0.25 dB(A) for the alignment signal; individual level adjustment by a subject allowed within a session but limited to a 4 dB range relative to the BS.1116 reference level (sign lost in text extraction, presumably ±4 dB) [STANDARD] — [BS.1534-3](https://www.itu.int/dms_pubrec/itu-r/rec/bs/R-REC-BS.1534-3-201510-I!!MSW-E.docx).
- TDR Nova's EL BYPASS (loudness- and latency-compensated) is a vendor precedent for level-matched A/B inside an EQ [VENDOR DOC] — [Nova manual](https://docs.tokyodawn.net/nova-manual/).

### Inferences
- Matching to |ΔL| ≤ 0.1 LU puts residual differences five times below the 0.5 dB within-programme JND and equal to the display precision of an EBU-Mode meter [HYPOTHESIS].
- When toggling highly correlated signals (bypass vs processed), an equal-gain crossfade keeps the level constant; an equal-power crossfade of identical signals bumps the midpoint by +3 dB (2·cos 45° = 1.414) [ESTABLISHED, arithmetic].
- K-weighted matching can still leave large sub-bass boosts sounding "bigger", because the RLB stage discounts the lowest octave; offering a flat-RMS alternative and reporting both offsets is the honest approach [HYPOTHESIS].

### Gaps
- Primary texts of Norcross et al. 2003, Vickers 2010/2011, Clark's ABX papers and the AES study "Hyper-compression in music production: testing the 'louder is better' paradigm" (AES e-library 19791) could not be accessed (403/paywall); bias magnitudes therefore rest on a secondary review.
- No study quantifying preference bias versus level difference specifically for EQ comparisons was found.

---

## Implications for ZYGOTE EQ

### Takeaway
Every "intelligent" function can be built from deterministic, testable measurements whose intermediate values are shown to the user: spectral prominence, persistence, frequency stability, harmonicity, decay consistency, deviation from a reference LTAS, and BS.1770 loudness. Each proposal below gives default parameters, a confidence formula built from displayed sub-scores, and an acceptance test. All parameters marked [HYPOTHESIS] must be tuned and validated on labelled material before any performance claim.

### Cited Findings
- Proposals rely on: Heinzel 2002 window/ENBW figures (§1); FabFilter analyser conventions (§1); QIFFT/PARSHL (§2); vWM 2010 feature definitions and ROC methodology (§2); the resonator decay relation (§2); Pestana 2013 music slope and the 12-TET comb pitfall (§1, §2, §4); Byrne/Moore speech LTASS and talker SDs (§4); BS.1770-5, Tech 3341/3342 and libebur128 (§5); Pro-Q/Nova auto-gain precedents (§6); level-JND and ITU alignment practice (§7).

### Inferences
**A. Analyser [HYPOTHESIS unless noted]**
- Framing: default N = 8192 at 44.1/48 kHz (scale N with fs to keep ≈5.4–5.9 Hz bins); options 2048…32768, matching the 1024–8192 range used by Pro-Q plus a high-LF option. Hop = min(N/4, fs/60), giving 60 updates/s. Optional multi-resolution stitch: 16384 (20–250 Hz), 4096 (250 Hz–2.5 kHz), 1024 (>2.5 kHz), crossfaded over 1/3 octave at each seam.
- Window: Hann for display; BH92 for the resonance detector (−92 dB sidelobes); HFT90D in a "Measure tone" mode (0.004 dB scalloping) [ESTABLISHED figures].
- Scaling: per-bin power; label as dBFS for tones (amplitude = 2|X|/ΣW) or dB/Hz for noise (divide by fs·ΣW²) [ESTABLISHED, Heinzel].
- Averaging: P̄_k[m] = a·P̄_k[m−1] + (1−a)·P_k[m], a = exp(−hop/(τ·fs)); τ ∈ {0.05, 0.15, 0.3 (default), 1, 3 s}. Average power, never dB (avoids the −2.51 dB noise bias).
- Peak hold: per-bin max with decay {3, 6, 12 (default), 24 dB/s, ∞ = Freeze}.
- Smoothing: resample to 96 log-bins/oct, then convolve a Hann kernel of total width 2/n octave (Bank-style) in the power domain; n ∈ {off, 24, 12, 6 (default), 3}; ERB option.
- Tilt: display-only, pivot 1 kHz, {0, 3, 4.5 (default), 6} dB/oct, shown on screen.
- Visual separation: the EQ curve is computed from the actual DSP coefficients (|H(e^jω)| of the running biquads or FIR), drawn as a thick high-contrast line on its own right-hand dB axis. The spectrum is a low-saturation filled area on the left-hand dBFS axis. Pre/post/side-chain layers have distinct hues, and a legend states smoothing, averaging and tilt.
- Tests: (1) sine at bin centre and at +0.5 bin, Hann: raw read-out error ≤ 1.43 dB, with QIFFT ≤ 0.33 dB (N-limited), with 2× zero-padding ≤ 0.02 dB; (2) pink noise, 60 s, tilt +3.01 dB/oct: display flat within ±0.5 dB from 50 Hz to 16 kHz after 1/6-oct smoothing; (3) averaging step response reaches 63 % at τ (±5 %); (4) leakage floor for a −1 dBFS tone with BH92 ≤ −90 dB at ≥5 bins away.

**B. Deterministic resonance detector [HYPOTHESIS]**
- Front end on the pre-EQ input (optional post-EQ verification view): BH92, N = 8192 (16384 when f < 150 Hz matters), 2× zero-padding, hop 2048, power spectrum L_k in dB.
- Local floor F_k = running median of L over ±1/3 octave, excluding ±3 bins around the candidate. Prominence π = L − F.
- Candidates: local maxima with π ≥ 6 dB, ≤32 per frame, minimum spacing 2 mainlobe widths. QIFFT for f̂ and L̂. −3 dB width by interpolated crossings; B̂ = √(B_meas² − B_win²); Q̂ = f̂/B̂, reported as "≥ Q_max" when B_meas ≤ 1.2·B_win.
- Tracking: PARSHL rules with Δ(f) = max(1 bin, f·(2^(1/48) − 1)) (25 cents); on after 3 consecutive hits, off after 5 misses.
- Evidence map: log-frequency bins of 1/48 octave with leaky integration τ_map = 20 s, only while the K-weighted short-term level exceeds the BS.1770 −70 LUFS absolute gate.
- F0 / harmonicity: harmonic sieve over the frame's peaks (F0 grid 40–1000 Hz, 1/96 oct; tolerance ±30 cents; ≥3 matched harmonics), or YIN as a cross-check. A peak within tolerance of h·F0 (h ≤ 20) of a confident F0 counts as "explained".
- Sub-scores (all displayed):
  - S_prom = logistic((π̄ − 6 dB)/2 dB)
  - S_pers = fraction of gated frames in the last 10 s where the bin was detected (IPMP-like)
  - S_stab = exp(−(σ_cents/10)²), with σ_cents the SD of f̂ over detections
  - S_harm = 1 − (fraction of detections explained as harmonics of the current F0)
  - S_xnote = min(1, N_F0classes/3), where N_F0classes = number of distinct F0 values (>1 semitone apart) seen while the peak was present
  - S_decay = exp(−((R_meas − 27.3·B̂)/(0.5·27.3·B̂))²), with R_meas the measured post-offset decay in dB/s (neutral 1.0 if no offset was observed)
- Confidence C = S_prom · S_pers · S_stab · S_harm · S_xnote · S_decay. "Suggest" if C ≥ 0.6, "strong" if C ≥ 0.8. Suggested cut = −min(π̄ − 3 dB, 12 dB) at Q̂ clamped to 2…30 (or, in the graphic-EQ context, mapped onto the nearest ZPBA band set).
- Tests (vWM-style ROC: report AUC and partial AUC at P_FA ≤ 5 %):
  1. Pink noise + fixed resonance (+9 dB, Q 8, 315 Hz): f̂ within ±1 %, Q̂ within ±20 %, C ≥ 0.8 within 10 s.
  2. Sawtooth melody across 12 pitch classes without resonance: "strong" detections in < 5 % of frames.
  3. Same melody through the resonance: the resonance detected, partials not.
  4. Vibrato voice ±50 cents: S_stab < 0.2.
  5. Silence/noise floor: no detections.
  6. Level invariance: ±20 dB input gain leaves the results identical.
  7. Labelled real corpus (room modes, snare ring, nasal formants) for final thresholds.

**C. Adaptive (dynamic) bands [HYPOTHESIS]**
- Detector: band-limited copy (same centre and Q as the band) → mean square → dB.
  - Absolute mode: L_det = L_band (dBFS).
  - Relative mode: L_det = L_band − L_ref, where L_ref is the power mean of two flank bands at f_c·2^(±0.5) with the same Q, or the analyser's local floor; this makes the trigger independent of input gain.
  - Optional side chain; audition of the trigger.
- Gain computer (cut): g_dB = −Range·clamp((L_det − T)/W, 0, 1), with Range ≤ 24 dB and knee width W = 6 dB. Boost/expand mirrors this.
- Ballistics in the dB domain: τ_att ≥ max(user value, 1/(π·f_c/Q)), τ_rel ≥ 4·τ_att. Defaults: attack 5 ms, release 120 ms; ranges attack 0.5–100 ms, release 10–2000 ms.
- Structure: Regalia–Mitra / parallel form y = x + (K(t) − 1)·BP(x) with fixed BP coefficients; per-sample K from the smoothed gain. No recursive coefficient is modulated (stable by construction).
- Artefact tests:
  1. AM sideband test: 1 kHz carrier in band, trigger modulated at f_m = 2, 8, 32 Hz; measured sidebands vs the AM prediction 20·log10(m/2); excess ≤ 1 dB.
  2. Two-tone out-of-band test: 1 kHz trigger tone at −6 dBFS, 5 kHz probe at −30 dBFS outside the band; products around 5 kHz ≤ −100 dBFS.
  3. Gain-step test: 0 → −12 dB step; HF click energy above 10 kHz compared against the smoothed case.
  4. Null test: a static band at the dynamic band's mean gain vs the dynamic band on stationary noise; residual reported.

**D. Problem finder [HYPOTHESIS]**
- Gated LTAS: power average of 1/6-octave band levels over the analysis span, using blocks above BS.1770 gates (−70 LUFS absolute, −10 LU relative), normalised so that the K-weighted band sum = 0 dB.
- References:
  - Speech: Byrne/Moore 1/3-octave curve (Table 2 above, male/female/mixed), normalised the same way.
  - Music: parametric curve, −5 dB/oct (100 Hz–4 kHz), −7 dB/oct above 4 kHz, 2nd-order high-pass at 60 Hz, with genre centroid priors 600–960 Hz.
  - User reference track: same pipeline, i.e. match mode.
- Deviation D_b = L_b − R_b; z_b = D_b/σ_b, with σ_b = 2.5 dB for 125–2000 Hz and 4 dB outside (from Moore's talker SDs for speech; to be estimated from a music corpus for music). Temporal share T_b = fraction of short-term (3 s) frames in which D_b > 3 dB.
- Flag if |z_b| ≥ 1.5 and T_b ≥ 0.5. Confidence C = logistic(|z| − 1.5) · T_b.
- Descriptor names come from overlapping, user-editable ranges labelled [LORE], with the source shown; for example mud 200–500 Hz, boxiness 300–800 Hz (instrument-dependent), nasal 800 Hz–1.5 kHz, harshness 2–5 kHz, sibilance 5–10 kHz, air ≥10 kHz.
- Each flag shows its numbers (e.g. "+4.2 dB at 250–400 Hz vs reference, z = 1.7, present 78 % of the time").
- Tests:
  1. The reference itself yields no flags.
  2. Pink-weighted noise with known ±6 dB 1/3-octave deviations: band and magnitude recovered within ±0.5 dB.
  3. ±20 dB input gain gives identical flags.
  4. Labelled mixes (an engineer marks problems blind) give the precision/recall to report.

**E. Gain compensation [HYPOTHESIS]**
- Mode "Curve": ΔL = 10·log10[Σ_k W_K(f_k)·S_ref(f_k)·|H_EQ(f_k)|² / Σ_k W_K(f_k)·S_ref(f_k)], with S_ref ∝ f^−1.5 (≈ −4.5 dB/oct, consistent with the display tilt) and an HP at 60 Hz; g_out = −ΔL. Deterministic and automation-safe.
- Mode "Program": the same formula with S_ref = the measured long-term input PSD (τ = 5 s, frozen below the gates), input-side only, so there is no feedback loop. Dynamic bands enter with their time-averaged gain.
- Mode "Off". Always display ΔL and the weighting used (K or flat).
- Tests:
  1. Pink noise through random static curves: measured |ΔL_K(out vs in)| ≤ 0.1 LU in Program mode and ≤ 0.3 LU in Curve mode.
  2. Music: report the error distribution; no audible pumping (gain-trajectory SD ≤ 0.2 dB over 30 s for stationary music).

**F. Loudness meter [ESTABLISHED algorithm; implementation choices HYPOTHESIS]**
- K-weighting from the libebur128 analog prototype at any fs. 100 ms sub-blocks drive M (400 ms), S (3 s), I (gated 400 ms blocks, 75 % overlap, −70/−10) and LRA (Tech 3342: 3 s at 10 Hz, −70/−20, 10th–95th percentiles). Channel weights 1.0/1.41; LFE excluded. Max M/S; EBU +9/+18 scales; one decimal; −23 LUFS = 0 LU option.
- True-peak: 4× for fs < 96 kHz, 2× for 96–192 kHz (BS.1770/libebur128 practice). Preferably use an in-house linear-phase polyphase FIR (e.g. 8× with ≥80 dB image rejection and ≤0.05 dB ripple to 20 kHz) rather than the BS.1770 example filter (≈ −40 dB rejection, 0.24 dB phase-gain error).
- Tests: Tech 3341 cases 1–23 and Tech 3342 cases 1–6 synthesised at 44.1, 48 and 96 kHz (except the authentic-programme files, which must be downloaded from EBU), tolerances ±0.1 LU / ±1 LU / +0.2 −0.4 dB; K-filter coefficient regression tests against the values in §5; the BS.2217 material when obtained.

**G. Level-matched A/B [HYPOTHESIS]**
- "Match" measures K-weighted short-term loudness of the bypass and processed paths on the same audio (or uses the §E prediction for an instant estimate) and applies the offset to the bypass path, so the processed sound is never altered. Target |ΔL| ≤ 0.1 LU; the offset is shown; a warning appears if a non-matched comparison differs by > 0.5 dB.
- Switching: latency-compensated, 20 ms equal-gain crossfade.
- Optional blind mode: randomised X/Y assignment of matched A/B, logged choices, exact binomial p-value p = Σ_{k≥c} C(n,k)/2ⁿ, displayed after n ≥ 10 trials.
- Tests:
  1. Pink noise through a ±6 dB curve, after matching: measured ΔL_K ≤ 0.1 LU.
  2. Toggling a signal against itself: measured level step < 0.05 dB and no click above −90 dBFS.
  3. Blind-mode statistics checked against simulated coin-flip users (p-values uniform).

### Gaps
- Thresholds, weights and the confidence-formula shapes in A–G are unvalidated design proposals; they need a labelled test corpus (real resonances, problem mixes, blind engineer annotations) and listening tests before any performance claim, as the project's own "no undeclared measurement" principle requires.
- Commercial references (Pro-Q, soothe2, Nova) can only be used as black-box comparisons; their internal algorithms are not public.
- Music reference spectra beyond Pestana's parametric description (numeric per-band data, genre curves) still need to be sourced or measured on a licensed corpus.

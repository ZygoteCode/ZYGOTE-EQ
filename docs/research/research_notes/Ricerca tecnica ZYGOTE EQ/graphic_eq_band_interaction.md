# Graphic EQ architectures and the band-interaction problem (research notes for ZYGOTE EQ)

Scope: how slider (command) gains of a graphic EQ relate to the frequency response actually obtained, and which methods make the overall response match a target curve. Covers analog designs, band-centre standards, interaction-compensation algorithms and their measured accuracy, target-curve interpolation, and perceptual frequency scales and audibility thresholds. Accessed 2026-12-20.

Label legend: [ESTABLISHED] = textbook or standard knowledge, confirmed by a cited source; [PAPER: x] = peer-reviewed or conference result; [VENDOR DOC] = manufacturer or retailer documentation, i.e. a claim, not an independent measurement; [STANDARD] = standards text or a direct adoption of it; [HYPOTHESIS] = my inference or proposal, not yet measured; [LORE] = informal or expert opinion; [COMPUTED] = value I computed in this session from the cited formula (Python 3.11, double precision). These are not literature values.

Terminology used throughout: *command gain* s_k = slider value (dB) at band k; *filter gain* g_k = gain (dB) actually given to the band filter; *design points* = frequencies where the error is controlled; *interaction (leakage) matrix* B = normalised dB response of each band filter sampled at the design points.

---

## 1. Analog graphic EQ history and topologies: constant-Q versus proportional-Q, combining and ripple

### Takeaway
Every graphic EQ "combines" its bands: analog parallel units sum the filter outputs, and cascades add the dB responses. The actual curve therefore always departs from the slider positions. How far it departs depends on the band shape and the bandwidth definition. Proportional-Q (variable-Q) designs give broad, smooth, strongly interacting curves; two adjacent +6 dB sliders give about +9 dB. Constant-Q designs keep the nominal bandwidth and reduce interaction, but they show ripple between boosted bands. The only commercial "the response matches the sliders" design found is Rane's DSP-based Perfect-Q (2003, patented), which compensates interaction after the user's settings are known.

### Cited Findings
**History**
- [PAPER: Välimäki & Reiss 2016] Cinema Engineering introduced the first graphic equalizer: six bands, ±8 dB in 1 dB steps. The Langevin EQ-251A, with slide controls, is described as a precursor. In the API 550A (around 1967), gain changes the bandwidth of the peak or notch at fixed frequencies. Bohn (1988) is cited as the overview of the analog era. — [Välimäki & Reiss, "All about audio equalization: Solutions and frontiers", Appl. Sci. 6(5):129, 2016](https://www.mdpi.com/2076-3417/6/5/129) (DOI [10.3390/app6050129](https://doi.org/10.3390/app6050129))
- [PAPER: Liski & Välimäki 2017] The first application of graphic EQs was movie-theatre sound in the 1950s; digital designs date from the 1980s. Most analog GEQs used the **parallel** structure: a bank of bandpass filters, all fed the same input, with outputs weighted by the command gains and summed. Magnitude and phase interference between neighbouring bands often produced **notches in the transition regions or gain accumulation from leakage**, and early digital GEQs inherited the structure. — [Liski & Välimäki, "The quest for the best graphic equalizer", Proc. DAFx-17, pp. 95–102, 2017](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)
- [PAPER: Schlecht, Sinjanakhom & Välimäki 2025] The first GEQs were built for cinemas in the 1950s to improve dialogue intelligibility. Digital GEQs have existed since the late 1970s, mainly as conversions of analog designs into parallel or cascade biquads. — [Schlecht, Sinjanakhom & Välimäki, "Multi-shelf graphic equalizer", Signal Processing 226:109630, 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf) (DOI [10.1016/j.sigpro.2024.109630](https://doi.org/10.1016/j.sigpro.2024.109630))

**Conventional (proportional/variable-Q) versus constant-Q**
- [VENDOR DOC: Rane, Bohn, RaneNote 101, 1982/rev. 2005] Conventional GEQs use LRC or gyrator topologies, and their bandwidth changes with slider position: narrowest at the extremes, widening toward centre. At all modest boost/cut positions the bandwidths **exceeded one octave**, and a conventional 1/3-octave slider "affects over three times the bandwidth expected". Constant-Q designs isolate parametric-style sections from the slider, so the bandwidth stays at 1/3 octave at every position. Rane pioneered constant-Q in 1982. — [RaneNote 101 "Constant-Q Graphic Equalizers"](https://www.ranecommercial.com/legacy/note101.html)
- [VENDOR DOC: RaneNote 101] Rane defines bandwidth between the points **3 dB below the centre-frequency gain**. Worked example: a 1 kHz 1/3-octave filter has −3 dB points at 891 Hz and 1123 Hz, BW 232 Hz, Q 4.31. — [RaneNote 101](https://www.ranecommercial.com/legacy/note101.html) ([COMPUTED] check: an analog band-pass with Q = 4.318 has −3 dB edges at 890.9 Hz and 1122.5 Hz.)
- [VENDOR DOC: RaneNote 101] A constant-Q design "will allow small ripples to develop between two adjacent bands", described as a very small dip between the peaks. The *interpolating* constant-Q design (Rane GE 30) avoids this by making bandwidths only slightly wider than a conventional real-time analyser band. Its figure shows the combined 800 Hz + 1 kHz peak at the same level as the individual peaks. — [RaneNote 101](https://www.ranecommercial.com/legacy/note101.html)
- [VENDOR DOC: Rane, Bohn, RaneNote 115 "Exposing Equalizer Mythology", 1986/rev. 1998]
  - All equalizers combine their filter outputs by electronically summing them.
  - The way the combining is done, together with the filter bandwidths, sets the amount of ripple; the filter type does not.
  - The "combining filter" is called a myth.
  - Constant-Q means the bandwidth stays constant with boost/cut amount, and is unrelated to boost/cut symmetry.
  - Broad, smooth designs "make poor room equalizers, and good tone modifiers".
  — [RaneNote 115](https://www.ranecommercial.com/legacy/note115.html)
- [VENDOR DOC: Rane, Jeffs, Miller & Bohn, RaneNote 154, 2003] Quantified interaction and the Perfect-Q concept:
  - **Proportional-Q:** two adjacent sliders at +6 dB give about **+9 dB** of actual output.
  - **Constant-Q:** interaction is reduced but ripple increases.
  - **Interpolating constant-Q:** less ripple, but nearly +9 dB again for the same two-slider boost.
  - **Constant-Q skirt non-linearity:** successive 4 dB steps at the centre raise the point 1/3 octave away by about 1, about 2, then nearly 3 dB.
  - **Perfect-Q (2003):** a "proprietary method for linearizing filter band interaction using variable-Q techniques". Q is varied with boost/cut so that interaction becomes linear, the two directly adjacent filters are prioritised, and the linearised interaction is then subtracted. Iterative "equalizing the equalizer" approaches are said to cause a time lag.
  - **Patent and products:** US Patent 7,266,205 (inventor Ray Miller, assigned to Rane). The DEQ 60L (2-channel, 30-band, 1/3-octave) offers a selectable Perfect-Q or Proportional-Q response. In the DEQ 60 example, the proportional-Q curve is 6 dB off at 1.25 kHz.
  - **Related work and naming:** the footnote credits ART IEQ Smartcurve and TC 1128 (both 1987) and Lake's 2002 work for Clair Brothers (Clair iO, later Lake Contour). The authors note that "constant bandwidth" and "proportional bandwidth" would have been more accurate names.
  — [RaneNote 154 "Perfect-Q: The Next Step in Graphic EQ Design"](https://ranecommercial.com/legacy/note154.html); DEQ 60L product page: [ranecommercial.com/legacy/deq60l.html](https://ranecommercial.com/legacy/deq60l.html)
- [PAPER: Bohn, JAES 1986, full text not accessed] According to search snippets, the JAES paper "Constant-Q Graphic Equalizers" shows that all equalizers combine equally for the same bandwidths. The 1985 AES Convention version claims that only constant-Q designs are true "graphic" equalizers. — [AES E-Library id 5252](https://aes2.org/publications/elibrary-page/?id=5252); [AES E-Library id 11490](https://aes2.org/publications/elibrary-page/?id=11490) (volume and pages not verified)
- [VENDOR DOC: API 560, retailer spec pages] The API 560 has 10 octave bands at 31, 63, 125, 250, 500, 1k, 2k, 4k, 8k and 16k Hz, "Proportional Q", ±12 dB. Bandwidth widens at small settings and narrows at large ones, and boost and cut curves are identical. The original design dates from the late 1960s (one retailer says 1969). Q values are not published. — [Musician's Friend spec](https://www.musiciansfriend.com/pro-audio/api-api-560-10-band-graphic-eq/l83816000000000); [Sweetwater](https://www.sweetwater.com/store/detail/API560--api-560-500-series-graphic-equalizer)
- [VENDOR DOC: Klark Teknik DN370/DN360]
  - The DN370 uses an "enhanced" proportional-Q response derived from the DN27, and in the DN360 Q rises as boost/cut increases.
  - KT argues that constant-Q filters remove more spectrum than needed at deep cuts, and that narrowing them to compensate introduces ripple at small settings.
  - Mix reports that KT calls its version "symmetrical Q".
  - The DN370 adds swept notch filters, giving up to 45 dB of attenuation together with the graphic bands.
  — [DN370 spec sheet](https://www.markertek.com/Attachments/Specifications/Klark/DN370-Specifications.pdf); [zZounds DN370](https://www.zzounds.com/item--KLTDN370); [Mix Online](https://www.mixonline.com/?p=98007); [DN360 listing](https://m.markertek.com/product/kt-dn360/klark-teknik-dn360-two-channel-30-band-1-3-octave-classic-graphic-eq)

**Bandwidth and Q of standard spacings**
- [VENDOR DOC: Rane, Bohn, RaneNote 170, 2008] Q for −3 dB bandwidths: 1/6 oct = 8.651, 1/3 oct = **4.318**, 1/2 oct = 2.871, 2/3 oct = **2.145**, 1 oct = **1.414**, 2 oct = 0.667. — [RaneNote 170 "Bandwidth in Octaves Versus Q"](https://www.ranecommercial.com/legacy/note170.html)
- [ESTABLISHED; COMPUTED] With band-edge ratio R = 2^N (N in octaves), Q = √R/(R − 1). This gives 4.3185 for N = 1/3, 2.1449 for 2/3 and 1.4142 for 1, matching Rane's table. With base-10 ratios (R = 10^(0.1N·3)) the values are 4.3334, 2.1524 and 1.4193.
- [PAPER: Välimäki & Reiss 2016] For log-spaced bands, adjacent bands share crossover frequencies, and Q is about 1.41 for octave and 4.32 for third-octave bands. The centre is close to the geometric mean of the crossovers. For bilinear-warped digital designs the exact relation is tan²(ωc/2) = tan(ωu/2)·tan(ωl/2). — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)

**How overlapping bands sum**
- [PAPER: Välimäki & Reiss 2016] Cascade versus parallel:
  - A cascade's total response is the product of the band responses (a dB sum). It is minimum phase if the band filters are, and its lowest and highest bands are usually shelves.
  - A parallel structure sums complex responses, so phase matters and accuracy requires optimising both gain and phase for each setting.
  - The two structures are theoretically equivalent but must be designed differently.
  - Example: an octave cascade with filter gains equal to command gains (all +10 dB) overshoots by about 5 dB at several centres. At 63 Hz, the low shelf adds 2.4 dB, the 125 Hz peak 2.1 dB and the higher bands a few tenths, for **5.0 dB of buildup**.
  - Narrowing the bands reduces buildup but deepens the valleys (ripple) between command frequencies.
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Välimäki & Rämö 2019] A simplistic cascade in which each filter gain equals its target gain "is doomed to be very inaccurate". Rämö et al. show interaction errors **as large as 10 dB** in selected cases. — [Välimäki & Rämö, "Neurally controlled graphic equalizer", IEEE/ACM TASLP 27(12):2140–2149, 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf) (DOI [10.1109/TASLP.2019.2935809](https://doi.org/10.1109/TASLP.2019.2935809))
- [PAPER: Liski & Välimäki 2017] Cascade GEQs suffer the same neighbour interference as parallel ones. Classic remedies are:
  - variable-Q designs: R. Miller, "Equalization methods with true response using discrete filters", AES 116th Conv., 2004;
  - higher-order band filters at extra cost: McGrath, Baird & Jackson, AES 117th Conv., 2004; Holters & Zölzer, DAFx 2006; Rämö & Välimäki, IEEE SPL 21(3), 2014.
  — [Liski & Välimäki 2017](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)

### Inferences
- [HYPOTHESIS] The analog constant-Q versus proportional-Q debate is a choice of *basis function family*, not of combining principle. Both combine. Proportional-Q trades accuracy for smoothness, and constant-Q trades smoothness (ripple) for locality. This maps naturally onto ZYGOTE's "Musical" and "Classic" modes.
- [HYPOTHESIS] Vendor statements about "constant Q" cannot be compared unless the bandwidth definition is stated: Rane uses −3 dB below the peak, RBJ uses the midpoint (dB/2) gain, and ACGE uses the gain at the neighbouring centre (§4). KT's claim that constant-Q filters "remove more spectrum" at deep cuts is consistent with measuring width at a fixed dB level rather than relative to the peak. This is my reading, not a KT statement.
- [HYPOTHESIS] A "Classic" mode with filter gain equal to slider gain will reproduce several dB of buildup on broad boosts. The literature reports 5 dB (octave, all +10 dB) and about +9 dB for two adjacent +6 dB proportional-Q sliders. This must be documented as intended behaviour, not presented as accuracy.
- Prior art for "response equals sliders" exists commercially: Rane Perfect-Q, with US 7,266,205, plus earlier ART/TC/Lake products. ZYGOTE's precision mode should be framed as building on the *academic* least-squares interaction-matrix line (§3), and its patent status should be checked (see Gaps).

### Gaps
- No primary technical documents (schematics, measured Q-versus-gain curves) were found for the API 560, Klark Teknik DN360/DN370, UREI/Altec or BSS graphic EQs. The material found is marketing text, so no quantitative proportional-Q law Q(g) is available from these products.
- The Rane notes give no dB ripple figures for constant-Q adjacent bands.
- Not accessed: Bohn's 1986 JAES paper; Greiner & Schoessow, "Design aspects of graphic equalizers" (JAES 31(6):394–407, 1983, cited by Liski & Välimäki 2017); and Rane's "Why DSP boxes set the same way differ", which turned up in search but was not read.
- The claims, filing date and expiry of US 7,266,205 were not checked.

---

## 2. Band-centre standards: ISO 266, IEC 61260-1, and the 10-, 15- and 31-band lists

### Takeaway
IEC 61260-1:2014 (base-ten system) defines exact mid-band frequencies from G = 10^(3/10) and f_r = 1000 Hz:
- f_m = f_r·G^(x/b) when b is odd;
- f_m = f_r·G^((2x+1)/(2b)) when b is even;
- band edges are f_m·G^(±1/(2b)).

Panel labels (31.5, 63, 125 … or 20, 25, 31.5 …) are rounded nominal values. The digital GEQ literature (ACGE, SGE) uses **base-two** exact centres (31.25, 62.5, 125 …), which differ from base-ten by up to about 0.55%. The 15-band 2/3-octave layout used by industry is every other 1/3-octave nominal frequency from 25 Hz to 16 kHz.

### Cited Findings
- [STANDARD, via a published implementation of IEC 61260-1:2014] Definitions:
  - REFERENCE_FREQUENCY = 1000 Hz; OCTAVE_FREQUENCY_RATIO G = 10^(3/10) ≈ 1.9953.
  - Exact centre: f_m = f_r·G^(x/b) for odd b, and f_m = f_r·G^((2x+1)/(2b)) for even b.
  - Edges: f₁ = f_m·G^(−1/(2b)) and f₂ = f_m·G^(+1/(2b)).
  - Nominal octave centres: 31.5, 63, 125, 250, 500, 1000, 2000, 4000, 8000, 16000 Hz.
  - Nominal 1/3-octave centres: 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1000, 1250, 1600, 2000, 2500, 3150, 4000, 5000, 6300, 8000, 10000, 12500, 16000, 20000 Hz.
  - Outside the audio range, the nominal-value rules are flagged in the code as unclear in the standard.
  — [python-acoustics, iec_61260_1_2014 module](https://python-acoustics.github.io/python-acoustics/_modules/acoustics/standards/iec_61260_1_2014.html); standard: [IEC 61260-1:2014 (paywalled)](https://webstore.iec.ch/en/publication/5063)
- [ESTABLISHED: Wikipedia "Octave band"] Base two: f_c = 1000·2^(n/3), edges ×/÷ 2^(1/6). Base ten: f_c = 10^(0.1n), edges ×/÷ 10^(1/20). The nominal 1/3-octave list also includes 16 and 20 Hz; the nominal octave list runs from 16 Hz to 16 kHz. — [Wikipedia: Octave band](https://en.wikipedia.org/wiki/Octave_band)
- [STANDARD: IS 6964:2001, Indian adoption of IEC 61260, seen via search snippet] Worked example: for nominal 5000 Hz, the exact 1/3-octave mid-band frequency is 5011.872 Hz in the base-ten system and 5039.684 Hz in the base-two system. — [IS 6964:2001](https://law.resource.org/pub/in/bis/S04/is.6964.2001.pdf) ([COMPUTED] reproduced exactly: x = 7, b = 3.)
- [PAPER: Välimäki & Reiss 2016] Octave GEQs usually have 10 bands from about 31 Hz to 16 kHz. Third-octave GEQs usually have **30** bands from 25 Hz to 20 kHz, at ISO preferred frequencies (the review's Tables 1–2 cite ISO). — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Liski & Välimäki 2017; Välimäki & Rämö 2019] ACGE uses the "recommended" octave centres 31.25, 62.50, 125.0, 250.0, 500.0, 1000, 2000, 4000, 8000 and 16000 Hz. The third-octave ACGE has **31** bands: 19.69, 24.80, 31.25, 39.37, 49.61, 62.50, 78.75, 99.21, 125.0, 157.5, 198.4, 250.0, 315.0, 396.9, 500.0, 630.0, 793.7, 1000, 1260, 1587, 2000, 2520, 3175, 4000, 5040, 6350, 8000, 10080, 12700, 16000 and 20160 Hz. These are base-two values, 1000·2^(k/3). — [DAFx-17 Table 1](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf); [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)
- [VENDOR DOC] 15-band products:
  - The Ashly GQX-1502 has 15 bands "centered on standard ISO frequencies at intervals of 2/3 octave", 25 Hz–16 kHz.
  - A dbx spec sheet lists "15 ISO Standard, 2/3 octave bands … from 25 Hz to 16 kHz" (25, 40, 63, 100, 160, 250, 400 … visible in the snippet).
  - The Samson S curve 215 uses constant-Q filtering.
  - Boost/cut range is typically switchable between ±6 and ±12 dB (dbx 215s, Behringer FBQ1502HD).
  — [Ashly GQX-1502 manual](https://www.manualsdir.com/manuals/33902/ashly-gqx-1502.html); [dbx spec sheet](https://www.fullcompass.com/common/files/1686-DBX3215ProductInformation.pdf); [Samson 215 manual](https://www.manualsdir.com/manuals/147665/samson-215.html?page=5)
- [COMPUTED from the IEC formula, base ten]
  - **31-band (1/3 oct, x = −17…13):** 19.95, 25.12, 31.62, 39.81, 50.12, 63.10, 79.43, 100.0, 125.9, 158.5, 199.5, 251.2, 316.2, 398.1, 501.2, 631.0, 794.3, 1000, 1259, 1585, 1995, 2512, 3162, 3981, 5012, 6310, 7943, 10000, 12589, 15849, 19953 Hz. Nominal labels: 20, 25, 31.5, 40, 50, 63, 80, 100, 125, 160, 200, 250, 315, 400, 500, 630, 800, 1k, 1.25k, 1.6k, 2k, 2.5k, 3.15k, 4k, 5k, 6.3k, 8k, 10k, 12.5k, 16k, 20k.
  - **15-band (2/3 oct, every second 1/3-octave band, f = 1000·10^(0.2x), x = −8…6):** 25.12, 39.81, 63.10, 100.0, 158.5, 251.2, 398.1, 631.0, 1000, 1585, 2512, 3981, 6310, 10000, 15849 Hz. Nominal labels: 25, 40, 63, 100, 160, 250, 400, 630, 1k, 1.6k, 2.5k, 4k, 6.3k, 10k, 16k.
  - **10-band (octave, x = −5…4):** 31.62, 63.10, 125.9, 251.2, 501.2, 1000, 1995, 3981, 7943, 15849 Hz. Nominal labels: 31.5, 63, 125, 250, 500, 1k, 2k, 4k, 8k, 16k.
  - Third-octave edge ratio: G^(1/6) = 1.122018 in base ten versus 2^(1/6) = 1.122462 in base two.

### Inferences
- [HYPOTHESIS] Use nominal labels in the UI and exact base-ten centres in the DSP. This aligns ZYGOTE's bands with IEC-compliant real-time analysers and measurement filters, and it is fully determined by a formula. If base-two centres are chosen instead, for compatibility with published ACGE/SGE parameter tables, document the choice. The ≤ 0.55% shift is acoustically negligible but matters for bit-reproducible tests.
- [HYPOTHESIS] 2/3 octave corresponds to b = 3/2, which is not an integer designator, so the IEC odd/even formula does not apply directly. The 15-band set should be defined as a decimated 1/3-octave set, with ratio 10^(0.2) = 1.5849 in base ten (versus 2^(2/3) = 1.5874).
- [HYPOTHESIS] A 31-band layout from 20 Hz to 20 kHz puts its top centre (about 20 kHz) at 0.83 × Nyquist at 48 kHz and 0.905 × Nyquist at 44.1 kHz, where bilinear-transform band shapes become strongly asymmetric (§4). Sample-rate-dependent handling of the top bands is mandatory.

### Gaps
- The text of ISO 266:1997 ("Acoustics — Preferred frequencies") and the nominal-value rounding rules of IEC 61260-1 (an annex) were not accessed, because both are paywalled. The relation of nominal values to the ISO 3 R10 preferred-number series is standard knowledge but **unverified** in this session.
- No standard was found that specifies 2/3-octave nominal centres; the 15-band list is industry convention documented in vendor manuals.

---

## 3. Digital graphic EQ design literature: structures, interaction-compensation algorithms and measured accuracy

### Takeaway
Since Abel & Berners (2004), accurate cascade GEQs rest on one observation: the **dB** response of a second-order peaking filter at a fixed centre and bandwidth is nearly *self-similar* as its gain changes. The response is therefore approximately linear in the filter gains, ĥ ≈ B·g, and the filter gains can be found by (weighted) least squares on an interaction matrix.

State of the art with one biquad per band:
- **ACGE** (Välimäki & Liski 2017): in the octave case, under 1 dB after one refinement in the hardest of the 1024 binary ±12 dB settings, saturating at 0.87 dB with more iterations; 0.41 dB (zigzag) and 0.98 dB (hard case) in the third-octave case.
- **SGE**, with log-symmetric band filters (Liski, Rämö & Välimäki 2019; Rämö, Liski & Välimäki 2020): 0.81 dB maximum for third-octave bands over 10,000 random ±12 dB settings, and 1.26 dB for a 24-band Bark GEQ.

The **parallel PGE** (Rämö, Välimäki & Bank 2014) reaches similar accuracy (0.64–0.66 dB) but needs two sections per band and a heavier design. Neural surrogates replace the solver 80–250× faster. A 2025 **shelving-only** GEQ covers more than 60 dB of dynamic range for smooth curves but fails on alternating (zigzag) settings.

### Cited Findings
**3.1 Structures**
- [PAPER: Liski & Välimäki 2017] The same transfer functions can be realised as parallel or cascade filters (W. Chen, "Performance of cascade and parallel IIR filters", JAES 44(3):148–158, 1996), but their parameter design differs. Cascade design can ignore phase; in parallel designs each band's phase is critical. — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)
- [PAPER: Välimäki & Reiss 2016] The parallel form avoids accumulating phase errors and, potentially, quantisation noise, and suits parallel computing. Hybrid structures (cascades of parallel sets) also exist. — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)

**3.2 Interaction-compensation lineage before 2014**
- [PAPER: Abel & Berners 2004, as described by Välimäki & Reiss 2016] Abel & Berners interaction-matrix method:
  - **Venue correction:** this is an ICMC paper, not an AES paper: J. S. Abel and D. P. Berners, "Filter design using second-order peaking and shelving sections", Proc. Int. Computer Music Conf., Miami, Nov. 2004, pp. 1–4.
  - Peak/notch dB responses at fixed centre and Q are self-similar, so they serve as basis functions.
  - Model ĥ = B·g, where B is an M×M interaction matrix estimated by setting each filter gain to 10 dB and dividing the response by 10.
  - The solution g = B⁻¹t can be precomputed, but every filter gain changes when any slider changes.
  - Crossovers are placed where the gain is the square root of its extreme value (the dB midpoint), which preserves self-similarity slightly better.
  - Octave example from the review: the B diagonal is 0.80 for the lowest band, 1 for the inner bands and 0.94 for the highest, with off-diagonal leakage up to about 0.2. For 10 dB commands the peak filter gains come out at about 6 dB, the maximum error is 0.5 dB (at 125 Hz), and about 2 dB peak-to-peak ripple remains between command points.
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129); reference details from [DAFx-17 refs](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf) and [Schlecht et al. 2025 refs](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf)
- [PAPER: Oliver & Jot 2015, AES 139th Conv.] Oliver & Jot design:
  - "Efficient IIR filter sections tuned with a closed form algorithm" (AES abstract).
  - Linear equations solved at the **10 command frequencies only**.
  - Global gain G0 set to the **median** of the command gains, with the band gains offset accordingly, which mitigates ripple.
  - Uses a prototype-gain basis.
  - Their reported worst case combines steep ±12 dB transitions with plateaus, with the largest error near 1 kHz.
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129); [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf); [AES E-Library 17963](https://secure.aes.org/forum/pubs/conventions/?elib=17963)
- [PAPER: Jot 2015, AES 139th Conv. paper 9358, abstract seen only via search snippet] "Proportional parametric equalizers": a simple modification of the classic Regalia–Mitra design gives tunable first- and second-order shelving and peaking EQs whose **dB response scales with the gain setting**. A follow-up (Audfray, Jot & Dicker, AES 145th, 2018) builds dual-shelving tone controls from them. — AES E-Library listing ([elib 19780](https://www.aes.org/e-lib/browse.cfm?elib=19780); [id 17916](https://aes2.org/publications/elibrary-page/?id=17916)). The mapping of these IDs to the 2015 and 2018 papers is uncertain.
- [PAPER: Välimäki & Reiss 2016] Other early fixes, reported without numbers:
  - Azizi inserts "opposite" filters between bands to reduce ripple.
  - Lee et al. use a band Q that varies with gain.
  - McGrath et al. build each band from several cascaded biquads approximating a raised-cosine pulse one band wide ("Raised cosine equalization utilizing log scale filter synthesis", AES 117th Conv., 2004).
  - Chen et al. iteratively optimise cascaded biquad coefficients for minimum MSE; this needs good initial values and target points between the command frequencies.
  - Virgulti et al. use a multirate cosine-modulated filterbank.
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Schlecht et al. 2025] Holters–Zölzer higher-order band-shelving filters:
  - Rämö & Välimäki (IEEE SPL 21(3):301–305, 2014) needed band filter orders of about **20 or more** to reach 2 dB accuracy over a ±20 dB range.
  - Fourth-order Holters–Zölzer band filters *without* gain optimisation were less accurate than *optimised* second-order filters.
  — [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf) (refs: Holters & Zölzer, DAFx 2006, pp. 37–40; Holters & Zölzer, EUSIPCO 2006)

**3.3 High-precision parallel GEQ (PGE)**
- [PAPER: Rämö, Välimäki & Bank 2014, IEEE/ACM TASLP 22(12):1894–1904, as summarised by Välimäki & Reiss 2016] Design:
  - Fixed-pole parallel filter (Bank's method). Each section has a second-order denominator and a first-order numerator.
  - Poles are fixed so that neighbouring responses meet at their −3 dB points. The octave design uses **20 poles**: the 10 centres, the 9 geometric midpoints and one extra pole at 20 Hz.
  - Least-squares fit of G0 and the numerators with weight W = 1/|H_t|², so that cuts are as accurate as boosts.
  - The target is a **Hermite-interpolated** curve, which does not overshoot, evaluated at 10× as many points as there are poles. The target phase is minimum phase, obtained by Hilbert transform of the log magnitude.
  - Octave example with ±10 dB commands: the largest deviation at a command point is **0.64 dB** (at 31.5 Hz).
  - The review says the operation count is "only 23% larger" than a biquad cascade.
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Liski & Välimäki 2017] The PGE has a maximum error below 1 dB in all tested settings but is "difficult to design", because it needs a high-resolution target magnitude, a phase estimate and a large pseudoinverse. Third-octave comparison:

  | Measure | PGE | ACGE |
  |---|---|---|
  | Zigzag max error | 0.65 dB | 0.41 dB |
  | Hard case max error | 0.66 dB | 0.98 dB |
  | Operations per sample | 496 (248 add + 248 mult) | 279 (124 add + 155 mult) |
  | Gain-update time (MATLAB, mean of 1000 random updates) | 24 ms | 6.0 ms |

  — [DAFx-17 Tables 2–3](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf). *Discrepancy:* the review's "+23%" and DAFx-17's 496 versus 279 (+78%) appear to use different baselines (octave versus third-octave, and a different cascade reference); the baselines are not reconciled in the sources read.

**3.4 Accurate cascade GEQ (ACGE), octave**
- [PAPER: Välimäki & Liski 2017, IEEE SPL 24(2):176–180 (DOI 10.1109/LSP.2016.2645280), as detailed in Liski & Välimäki 2017 and Välimäki & Rämö 2019] Design steps:
  1. One Orfanidis peak/notch biquad per band, with DC reference gain 1 (formula in §4).
  2. **Bandwidth definition:** the dB gain at the band edges is g_B = c·g with **c = 0.3**; accuracy holds for c between 0.28 and 0.38. In effect, "30% of the dB-gain of each parametric equalizer leaks to its neighboring center frequencies".
  3. **Bandwidth:** B_m = 1.5·ω_c,m, i.e. the distance between the neighbouring centres, so the response is pinned at both neighbours.
  4. **Near-Nyquist correction:** the three top bands (4, 8 and 16 kHz) are asymmetric. Their bandwidth is set so that the 0.3·g point falls only on the lower neighbour: f_B = 5580, 9360 and 12160 Hz instead of 6000, 12000 and 24000 Hz (B8 = 1.395·ω_c, B9 = 1.170·ω_c, B10 = 0.760·ω_c).
  5. **Design grid:** 19 points, the 10 centres plus 9 geometric midpoints (44.19, 88.39, 176.8, 353.6, 707.1, 1414, 2828, 5657 and 11314 Hz). Oliver & Jot used only the 10 centres.
  6. **Interaction matrix:** B (19×10) holds each filter's dB response divided by the **prototype gain g_p = 17 dB**.
  7. **Least squares:** g = B⁺t₁ = (BᵀB)⁻¹Bᵀt₁, where t₁ holds the command gains at the centres and **linearly interpolated (dB-average)** values at the midpoints.
  8. **One iteration:** B₁ is rebuilt using the first-pass g as the filter gains, and the system is solved again.

  — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf); [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)
- [PAPER: Välimäki & Rämö 2019] Initial interaction matrix (17 dB prototype, centres only): adjacent-band leakage is 0.30, then 0.081, 0.021, 0.0053, 0.0014 and 3.3×10⁻⁴ moving away from the diagonal. The last three rows differ because of the near-Nyquist asymmetry. — [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)
- [PAPER: Liski & Välimäki 2017] Accuracy:
  - The first iteration changes the filter gains by up to about 0.4 dB, the second by about 0.05 dB or less, and later ones practically not at all.
  - In the hardest octave case the error falls below 1 dB after one iteration and **saturates at 0.87 dB**.
  - Proposed test protocol: all **1024 binary ±12 dB settings** of a 10-band GEQ.
  - The worst cases combine steep ±12 dB transitions with plateaus, with the largest ACGE error near 9 kHz.
  — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)
- [PAPER: Välimäki & Rämö 2019] The reported maximum error of ACGE is approximately ±0.9 dB. — [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)

**3.5 ACGE, third-octave (31 bands)**
- [PAPER: Liski & Välimäki 2017] Design:
  - 61 design points (31 centres plus 30 midpoints), a 61×31 matrix, pseudoinverse, g_p = 17 dB and one iteration.
  - B_m = (2^(1/3) − 2^(−1/3))·ω_c,m ≈ 0.4662·ω_c,m. The six highest bands are hand-tuned to f_B = 2846, 3502, 4253, 5038, 5689 and 5573 Hz for centres 6350, 8000, 10080, 12700, 16000 and 20160 Hz.
  - **c = 0.3 makes the filters too narrow:** the response droops between command points, and with all bands at +12 dB the error exceeds 1 dB at high frequencies. c = 0.38–0.40 works, and **c = 0.4** is used.
  - For the third-octave design the error is **not evaluated at the midpoints**, although they are used in the design, because undulations in the narrow steep transition bands are "not expected to be perceivable".
  - The 31-element hard-case vector is given in full in the paper.
  — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)
- [PAPER: Liski & Välimäki 2017] "Remaining research challenge": reach sufficient accuracy **without the iteration step**, for example with data- or frequency-dependent c and g_p, so that the interaction matrix and its pseudoinverse need not be recomputed on every slider change. MATLAB code is published on the companion page (research.spa.aalto.fi/publications/papers/dafx17-geq/). — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)

**3.6 Neurally controlled GEQ (NGEQ)**
- [PAPER: Välimäki & Rämö 2019] Neural surrogate for the octave ACGE gain solve:
  - A 10-20-10 MLP (430 parameters) trained on ACGE input/output gain pairs with Bayesian regularisation. At least 20 hidden units are needed to stay within 0.1 dB of ACGE, using more than about 500–600 training pairs.
  - On 10,000 random ±12 dB settings, the error relative to the user's targets stays within **±0.7 dB**.
  - Gain computation takes about 6.8 µs versus 1700 µs for the ACGE solve (about 250×). Coefficient computation for the 10 biquads takes about 24 µs, for 31 µs in total, against a sample period of 22.7 µs at 44.1 kHz (MATLAB). The µ symbol was lost in text extraction; microseconds is inferred from the stated sample period.
  — [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf)

**3.7 Symmetric-band-filter GEQ (SGE): octave, third-octave and Bark**
- [PAPER: Liski, Rämö & Välimäki 2019, IEEE WASPAA, pp. 55–59, as described by Schlecht et al. 2025] Octave SGE:
  - Peak/notch filters with an approximately **log-symmetric** magnitude response over the whole range. They are Orfanidis-based, with DC gain 1 and the gain at both band edges and at **Nyquist** adjusted as a function of peak gain to keep self-similarity.
  - **Per-band prototype gains** of 13.8, 14.5, 14.5, 14.6, 14.5, 14.5, 14.6, 14.6, 14.5 and 13.6 dB, giving 1 dB accuracy for gains up to 12 dB.
  - 19 design points with weight **1.0 at the centres and 0.5 at the midpoints**.
  — [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf)
- [PAPER: Rämö, Liski & Välimäki 2020, Appl. Sci. 10(4):1222] Third-octave and Bark SGE:
  - **Band filter:** a symmetric biquad with adjustable Nyquist gain G_Nq,m. The Nyquist gain is a cubic polynomial in the peak gain, g_Nq = q₀ + q₁g + q₂g² + q₃g³, fitted to a 10 MHz-oversampled reference evaluated at 22.05 kHz (fs = 44.1 kHz).
  - **Third-octave design:** c = 0.38, g_p = 11 dB, one iteration, all weights 1. Bandwidths are reduced for the upper bands, and the Nyquist polynomial is used for bands 23–31. Parameters were tuned on 8192 configurations: half extreme, half random integers in [−12, 12].
  - **Bark design:** 24 bands with centres from 50 Hz to 13.5 kHz. c = 0.36 for band 1 and 0.42 for the others; g_p = 1 dB; two refinement steps. The weighting matrix is rendered on the HTML page as diag(1, 0.5, …), to be verified against the PDF.
  - The general solution is g = (BᵀWB)⁻¹BᵀWt₁. Further iterations sometimes *reduced* third-octave accuracy.
  - **Results on 10,000 random ±12 dB settings** (maximum / mean of maximum):

    | Design | Max error | Mean max error |
    |---|---|---|
    | ACGE3 | 0.97 dB | 0.53 dB |
    | NGEQ3 | 1.05 dB | 0.54 dB |
    | **SGE3** | **0.81 dB** | 0.50 dB |
    | NSGE3 | 0.86 dB | 0.50 dB |
    | **SGEB** (Bark) | **1.26 dB** | 0.60 dB |
    | NSGEB | 1.32 dB | 0.61 dB |

  - **Timing** (MATLAB, 2017 MacBook Pro): SGE3 gain solve 408 µs plus coefficients 126 µs; NSGE3 5.1 µs plus 126 µs; SGEB 526 µs plus 101 µs; NSGEB 4.4 µs plus 101 µs.
  - **Limitations:**
    - Bark spacing is non-logarithmic, which forces a frequency-dependent c and non-standard bandwidths.
    - There are only **2 Bark bands below 200 Hz**, versus 11 third-octave bands.
    - Bark filter gains can exceed **30 dB**.
    - The third-octave design has a long impulse response with **group delay above 30 ms at low frequencies**; the Bark design's maximum group delay is about 3.5 ms.
    - Errors are largest between command points with steep slopes.
  — [Rämö, Liski & Välimäki 2020](https://www.mdpi.com/2076-3417/10/4/1222) (some formulas garbled on the HTML page; the abstract figures of 0.81 and 1.26 dB are confirmed on the [Aalto record](https://aaltodoc.aalto.fi/items/e1a3f9b6-7a2a-4763-a725-b0886ef0424d))

**3.8 Multi-shelf GEQ (2025)**
- [PAPER: Schlecht, Sinjanakhom & Välimäki 2025]
  - **Formulation:** a *constrained* linear least-squares design (filter gains limited to ±g_max) using cascaded **shelving** filters, with break frequencies at the geometric midpoints between control frequencies. Peak-filter GEQs are said to be "typically limited to 24 dB" of dynamic range.
  - **Self-similarity:** with a 1 dB prototype gain, second-order shelving self-similarity error stays below ±1 dB up to about 18 dB of filter gain. Order switching up to 5 gives g_max = 50 dB, and the dynamic range exceeds 60 dB. Normalised shelving responses get *steeper at lower gains*, whereas peak filters get steeper in the transition region at *higher* gains.
  - **Linear −60 dB slope:** shelving GEQ error is below 1.5 dB (second order); the SGE (peak-based) shows errors above 30 dB between control points.
  - **Reverberator loop-loss target:** shelving error is below 0.3 dB at the control frequencies. The SGE is below 0.6 dB there but deviates by about 1.5 dB between 500 and 1000 Hz.
  - **Zigzag:** the second-order shelving GEQ reaches about **7 dB** error, while the SGE stays below 1 dB.
  - Code: github.com/SebastianJiroSchlecht/MultiShelfGEQ, as printed in the paper.
  — [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf)

**3.9 Other recent directions**
- [PAPER: cited in Schlecht et al. 2025]
  - Series-to-parallel conversion of an accurate cascade GEQ: Liski, Bank, Smith & Välimäki, IEEE TSP 67(14):3785–3795, 2019.
  - Multicore parallel GEQ: Belloch et al., J. Supercomput. 78:15715–15729, 2022.
  - Low-order accurate parallel GEQ: Li, Yang, Feng & Ling, JAES 70(4):284–293, 2022.
  - Sparse GEQ, which removes inactive filters before design: Antonelli, Liski & Välimäki, IEEE SPL 29:1659–1663, 2022.
  - Linear-phase octave GEQ: Bruschi, Välimäki, Liski & Cecchi, JAES 70(6):435–445, 2022.
  — [Schlecht et al. 2025 references](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf)
- [PAPER: Bruschi, Välimäki, Liski & Cecchi, DAFx 2022] Low-latency quasi-linear-phase octave GEQ: an eighth-order IIR low shelf handles band 1 and an interpolated-FIR (IFIR) tree handles bands 2–10. This halves the latency (255D versus 511D samples), at the cost of non-linear phase at low frequencies. — [DAFx20in22 paper 32](https://acris.aalto.fi/ws/portalfiles/portal/88897160/DAFx20in22_paper_32.pdf)
- [PAPER: Välimäki & Reiss 2016] FIR GEQs:
  - A single FIR needs "at least several thousand" taps to resolve the lowest band.
  - Fast-convolution latency is generally twice the impulse-response length.
  - Examples: Schöpp & Hetzel (512 control points, FFT length 1024); Ries & Frieling (31 bands, 32768-point FFT).
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Välimäki & Reiss 2016; Liski & Välimäki 2017] Typical GEQ gain range is ±12 dB (about 0.25 < G < 4). — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129); [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)

### Inferences
- [HYPOTHESIS] Every accurate method published since 2004 fits one template: (i) a basis of self-similar band responses; (ii) a design grid (centres, or centres plus midpoints); (iii) target values on that grid; (iv) weights; (v) a prototype gain or gains; (vi) optional refinement iterations; and (vii) optional constraints. The methods differ only in those choices, so the honest "original" space for ZYGOTE lies in principled, documented choices for (i)–(vii) and in extending them, for example to 2/3-octave layouts, regularisation, perceptual weighting and non-iterative gain-scheduled bases. It does not lie in the template itself.
- [HYPOTHESIS] With one biquad per band and ±12 dB commands, accuracy saturates around 0.8–1.0 dB maximum error: 0.87 dB octave (ACGE), 0.81 dB third-octave (SGE3). Going below that needs a better basis (log-symmetric filters near Nyquist), more sections per band, or a different structure.
- [HYPOTHESIS] The problem is ill-conditioned for alternating settings: zigzag filter gains come out "much larger than the user-set target gains" (Välimäki & Rämö 2019), and Bark designs exceed 30 dB. Unconstrained least squares can therefore demand large internal boosts, which cost headroom and add noise. Regularisation or box constraints (the 2025 paper uses constrained least squares) are an engineering necessity, not just a refinement.
- [HYPOTHESIS] Cost is concentrated in the refinement step (rebuilding B from the new gains); the first stage is a precomputable matrix–vector product. This is why the authors list "no iteration" as the open problem, and why NN surrogates exist.

### Gaps
- Not read in full: the ACGE IEEE SPL paper (details taken from DAFx-17 and NGEQ); the Abel & Berners ICMC paper; the Holters & Zölzer DAFx paper (no accuracy figure found); the Oliver & Jot paper (**no maximum-error figure** found); the PGE TASLP paper; and the octave SGE WASPAA 2019 paper (its own error figure was not seen).
- **No published accurate design for a 15-band 2/3-octave GEQ** was found.
- No published accuracy results were found for peak-filter cascades with **±15, ±18 or ±24 dB** command ranges (the multi-shelf paper states about a 24 dB dynamic-range limit), or at sample rates other than 44.1 kHz (most papers design at 44.1 kHz).

---

## 4. Prototype band filters: peaking-filter definitions, bandwidth conventions, self-similarity and boost/cut symmetry

### Takeaway
The most consequential design variable is the *definition* of band shape and bandwidth: −3 dB below peak (Rane), midpoint gain at dB/2 (RBJ, Abel & Berners), or a fraction c of the dB gain at the neighbouring centres (ACGE and SGE). Pinning each band's leakage at its neighbours to c·g, with c ≈ 0.3 for octave and 0.38–0.4 for third-octave bands, is what made accurate one-biquad-per-band designs possible. Bilinear-transform peaking filters with unity Nyquist gain become asymmetric near Nyquist, which requires hand-tuned bandwidths (ACGE) or an adjustable Nyquist gain (SGE).

### Cited Findings
- [ESTABLISHED: RBJ Audio EQ Cookbook, W3C-hosted edition] Peaking EQ:
  - A = 10^(dBgain/40); w0 = 2π·f0/Fs; α = sin(w0)/(2Q), or α = sin(w0)·sinh((ln 2)/2 · BW · w0/sin(w0)).
  - Coefficients: b0 = 1 + αA, b1 = −2cos(w0), b2 = 1 − αA, a0 = 1 + α/A, a1 = −2cos(w0), a2 = 1 − α/A.
  - For the peaking EQ, BW is measured "between midpoint (dBgain/2) gain frequencies" (−3 dB points apply only to band-pass and notch filters).
  - The digital relation is 1/Q = 2·sinh((ln 2)/2 · BW · w0/sin(w0)), with BLT warping accounted for.
  - Q was chosen so that "a boost of N dB followed by a cut of N dB for identical Q and f0/Fs results in a precisely flat unity gain filter", i.e. exact boost/cut reciprocity.
  — [Audio EQ Cookbook (R. Bristow-Johnson; eds. Toy, Schepers)](https://webaudio.github.io/Audio-EQ-Cookbook/audio-eq-cookbook.html). See also R. Bristow-Johnson, "The equivalence of various methods of computing biquad coefficients for audio parametric equalizers", AES 97th Conv., 1994 (cited in [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)).
- [PAPER: Liski & Välimäki 2017, eqs. (1)–(2), after S. J. Orfanidis, *Introduction to Signal Processing*, 2010] Orfanidis peak/notch with DC reference gain 1:
  - H(z) = [(1 + Gβ) − 2cos(ω_c)z⁻¹ + (1 − Gβ)z⁻²] / [(1 + β) − 2cos(ω_c)z⁻¹ + (1 − β)z⁻²]
  - β = tan(B/2) if G = 1; otherwise β = √(|G_B² − 1| / |G² − G_B²|)·tan(B/2)
  - G is the linear peak gain, G_B the linear gain at the bandwidth edges, B = 2πf_B/fs and ω_c = 2πf_c/fs. The response is unity at DC and Nyquist.
  — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf). The equation was reconstructed from garbled PDF text extraction; verify against the original before implementing.
- [PAPER: Välimäki & Reiss 2016] Peaking filters are defined with unity gain at DC and Nyquist, so high-centre-frequency filters are asymmetric. For shelves, using the *midpoint* (dB-mean) gain at the crossover gives symmetric G and 1/G responses. The "3 dB below the filter gain" convention is criticised as confusing when the gain is under 3 dB. — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Liski & Välimäki 2017] The ACGE value c = 0.3 is "unusual" relative to the traditional −3 dB definition (0.7× linear gain) but "appears to be crucial for accurate automatic design". Normalised responses at peak gains of 2, 17 and 24 dB cross at the pinned neighbour points once the top-band bandwidths are adjusted, which demonstrates self-similarity. — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)
- [PAPER: Schlecht et al. 2025] Self-similarity accuracy depends on the filter design, the prototype gain and the filter gain, and it "usually … degrades the more different the prototype gain and the filter gain are". Prior peak-filter GEQs therefore re-derived the basis at the current gains iteratively. — [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf)
- [PAPER: Rämö, Liski & Välimäki 2020] Earlier designs forced the Nyquist gain to 0 dB, which produced very asymmetric peaks near Nyquist. The symmetric design lets the Nyquist gain follow a cubic polynomial in peak gain. Prototype gains differ by design: 17 dB for octave ACGE, 11 dB for third-octave SGE, 1 dB for Bark SGE, and per band (13.6–14.6 dB) for octave SGE. — [Rämö, Liski & Välimäki 2020](https://www.mdpi.com/2076-3417/10/4/1222); [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf)
- [PAPER: Välimäki & Reiss 2016] Narrower bands reduce gain buildup but deepen valleys between command points: the ripple-versus-locality trade-off. — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)

### Inferences
- [HYPOTHESIS] For an *uncompensated* Classic mode, the bandwidth convention directly sets the buildup and ripple users see. The same nominal "1/3 octave" gives different shapes under different conventions. At a +12 dB boost, a band whose width 3 dB below the peak (the +9 dB level) is 1/3 octave (Rane's convention) is *broader* at its +6 dB midpoint level than a band whose midpoint width is 1/3 octave (RBJ). For boosts under 3 dB, the "3 dB below peak" definition becomes ill-defined, as the review notes. ZYGOTE must therefore state its convention in the manual and in the measurement reports.
- [HYPOTHESIS] For a compensated (Precision) mode, use an ACGE-style "gain c·g at the neighbouring centre" parametrisation, because it ties the basis shape directly to the interaction terms the solver must cancel. c and g_p are empirical constants that must be tuned and documented per layout (10/15/31) and per sample rate.
- [HYPOTHESIS] The RBJ peaking filter is exactly reciprocal under boost/cut (cookbook statement), so its normalised dB basis is identical for +g and −g. If ZYGOTE uses a reciprocal band filter, a gain-scheduled basis table needs only |g|. Whether the Orfanidis/ACGE parametrisation with G_B = 10^(c·g/20) is also exactly reciprocal was not established in the sources read and should be tested numerically.
- [HYPOTHESIS] Top-band asymmetry is unavoidable with unity-Nyquist bilinear peaking filters at 44.1/48 kHz. Options are: (a) SGE-style adjustable Nyquist gain (prior art); (b) analog-matched biquad designs (not researched here; another research track may cover them); (c) internal oversampling for design or processing; (d) making the top band a high shelf (the review notes that end bands are usually shelves).

### Gaps
- No closed-form theory for optimal c or g_p was found; the values are empirical (a curve sweep of c in DAFx-17).
- No source compared RBJ, Orfanidis, SGE-symmetric and analog-matched biquads *within* a GEQ at several sample rates (44.1–192 kHz).
- Boost/cut symmetry of the ACGE/SGE bases was not documented.

---

## 5. Target-curve reconstruction between sliders, and how to measure "curve accuracy"

### Takeaway
How the target should look *between* command points is a design choice, not a given. The ACGE/SGE line uses one intermediate point per interval: the geometric-mean frequency with the dB-mean gain. Parallel designs (PGE) need a dense target, interpolated with monotone (Hermite) curves to avoid overshoot. The accepted metric is the maximum absolute dB error at the command points, plus midpoints and plateau intervals, tested on exhaustive binary settings (10 bands), large random sets (10,000 settings) and named hard cases. Errors in steep transitions between third-octave bands are typically excluded.

### Cited Findings
- [PAPER: Liski & Välimäki 2017] Target and error rules:
  - In hi-fi audio a **1 dB accuracy** requirement at the command points is typical.
  - Smooth, *monotone* transitions between command points are desirable.
  - For an octave cascade of second-order filters a high-resolution target is unnecessary, because the band filters cannot deviate much between points. One intermediate point at the **geometric-mean frequency** with the **average of the adjacent dB gains** guarantees monotone transitions.
  - When neighbouring commands are equal, the response must stay within 1 dB of that value at **all** frequencies between them. In plateaus the error is evaluated at 16 frequencies per interval.
  - Test settings: all 1024 binary ±12 dB settings (octave); for third-octave, 2³¹ settings are too many, so hand-picked hard settings are used.
  - The third-octave error excludes the midpoints because of narrow steep transitions.
  — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)
- [PAPER: Välimäki & Reiss 2016] The PGE target is built by **Hermite interpolation (no overshoot)** at 10× the number of pole frequencies. A cheaper linear-plus-constant-segment method costs some accuracy. In the octave PGE example, accuracy was evaluated on **100 log-spaced points from 20 Hz to 22,050 Hz**. — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)
- [PAPER: Belloch & Välimäki 2016] "Efficient target-response interpolation for a graphic equalizer", ICASSP 2016, pp. 564–568, DOI 10.1109/ICASSP.2016.7471738. Cubic Hermite and spline interpolation give good accuracy but are expensive. The proposed Linear Interpolation with Constant Segments (LICS) cuts target-computation time by 55% and is parallelisable; it was evaluated on an ARM Cortex-A7. — [Aalto research portal](https://research.aalto.fi/en/publications/efficient-target-response-interpolation-for-a-graphic-equalizer/)
- [ESTABLISHED] Monotone piecewise-cubic Hermite interpolation (PCHIP) preserves monotonicity of the data and avoids overshoot: F. N. Fritsch and R. E. Carlson, "Monotone Piecewise Cubic Interpolation", *SIAM J. Numer. Anal.* 17(2):238–246, 1980 (DOI 10.1137/0717021). Bibliographic details are given from memory and were not re-verified online in this session.
- [PAPER: Rämö, Liski & Välimäki 2020] Evaluation protocol: maximum error and **mean of maximum error** over 10,000 random settings, plus zigzag, all-+12 dB and worst-case examples. Parameter tuning used 8192 (third-octave) or 2048 (Bark) configurations mixing extreme and random integer values. — [Rämö, Liski & Välimäki 2020](https://www.mdpi.com/2076-3417/10/4/1222)
- [PAPER: Välimäki & Reiss 2016; Liski & Välimäki 2017; Rämö, Liski & Välimäki 2020] End bands and edges:
  - The lowest and highest bands are usually shelves (review).
  - The PGE's largest command-point error was at the *lowest* band (31.5 Hz).
  - The ACGE and PGE responses differ mainly *below the first command point*.
  - The SGE3 zigzag error peaks at about 0.4 dB near 20 Hz.
  — [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129); [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf); [Rämö, Liski & Välimäki 2020](https://www.mdpi.com/2076-3417/10/4/1222)
- [PAPER: Schlecht et al. 2025] Extra guard points also appear in the literature: the PGE adds a pole at 20 Hz, and the multi-shelf GEQ adds "one frequency close to the Nyquist limit" to its control set. — [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf); [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)

### Inferences
- [HYPOTHESIS] Two different target notions are needed:
  - a **design target**: sparse, at centres and midpoints, used by the solver;
  - a **reference target**: dense, for display and RMS metrics.

  For the reference, PCHIP through (log f_k, s_k) is a defensible, documented choice: monotone, no overshoot, local. Beyond the end bands, use flat extension, or a documented shelf continuation if the end bands are shelves.
- [HYPOTHESIS] Gaussian-kernel smoothing on a log or ERB axis gives smoother "musical" curves, but it does **not** pass through the slider values, so it fits a Musical mode rather than Precision. No GEQ paper evaluating Gaussian-kernel targets was found.
- [HYPOTHESIS] Metrics should be reported separately, never as one blended "accuracy" number: command-point error, midpoint error, plateau error, dense-grid RMS against the reference target, and maximum filter gain (headroom).

### Gaps
- No source compared cubic spline, PCHIP, LICS and Gaussian kernels *perceptually* for GEQ targets.
- Behaviour at the end bands (below the first and above the last centre) is under-specified in the literature, beyond the use of shelves.

---

## 6. Perceptual frequency scales and audibility thresholds for EQ errors

### Takeaway
Exact formulas exist for Bark (Zwicker & Terhardt 1980; Traunmüller 1990), ERB/ERB-rate (Glasberg & Moore 1990) and Mel (O'Shaughnessy 1987). They are useful for **weighting errors and for display**. A 24-band Bark GEQ has been built (1.26 dB maximum error), but it is less accurate than a 31-band third-octave GEQ and has only two bands below 200 Hz. On audibility, peaks are more audible than dips (Bücklein 1981). Detection thresholds rise as peaks and notches become narrower, and notches are harder to detect than peaks (Moore, Oldfield & Dooley 1989). Resonance audibility depends on Q, frequency, level and programme; noise reveals resonances more easily than music or speech (Toole & Olive 1988). Numeric dB thresholds from these studies could not be retrieved, because the full texts are paywalled.

### Cited Findings
**Scales**
- [ESTABLISHED: Wikipedia "Bark scale"] Bark formulas and band table:
  - z = 13·arctan(0.00076·f) + 3.5·arctan((f/7500)²). The page gives no attribution; it is commonly attributed to Zwicker & Terhardt, JASA 68(5):1523–1525, 1980 (citation unverified in this session).
  - Traunmüller 1990: z = 26.81·f/(1960 + f) − 0.53 (H. Traunmüller, "Analytical expressions for the tonotopic sensory scale", JASA 88(1):97, 1990, doi:10.1121/1.399849). The low- and high-end corrections (z + 0.15(2 − z) for z < 2 and z + 0.22(z − 20.1) for z > 20.1) are **not** on the page and are unverified here.
  - Wang, Sekey & Gersho 1992: z = 6·asinh(f/600).
  - Zwicker's 24-band table (values "generously rounded"): centres 50, 150, 250, 350, 450, 570, 700, 840, 1000, 1170, 1370, 1600, 1850, 2150, 2500, 2900, 3400, 4000, 4800, 5800, 7000, 8500, 10500 and 13500 Hz; edges 20, 100, 200, 300, 400, 510, 630, 770, 920, 1080, 1270, 1480, 1720, 2000, 2320, 2700, 3150, 3700, 4400, 5300, 6400, 7700, 9500, 12000 and 15500 Hz.
  — [Wikipedia: Bark scale](https://en.wikipedia.org/wiki/Bark_scale)
- [ESTABLISHED: Wikipedia "Equivalent rectangular bandwidth"] ERB formulas:
  - Glasberg & Moore 1990: ERB = 24.7·(4.37F + 1) Hz with F in kHz, valid at moderate levels for about 100 Hz–10 kHz.
  - ERB-rate (ERBS, "Cam") = 21.4·log10(1 + 4.37F).
  - Older Moore & Glasberg 1983 polynomial: ERB = 6.23F² + 93.39F + 28.52 Hz (100–6500 Hz).
  - References: Glasberg & Moore, *Hearing Research* 47(1–2):103–138, 1990; Moore & Glasberg, JASA 74:750–753, 1983.
  — [Wikipedia: ERB](https://en.wikipedia.org/wiki/Equivalent_rectangular_bandwidth)
- [ESTABLISHED: Wikipedia "Mel scale"] Mel formulas:
  - m = 2595·log10(1 + f/700) = 1127·ln(1 + f/700); inverse f = 700·(10^(m/2595) − 1). This is O'Shaughnessy, *Speech Communication: Human and Machine*, 1987, p. 150.
  - The scale originates with Stevens, Volkmann & Newman, JASA 8(3):185–190, 1937.
  - Variants: Fant 1949, Lindsay & Norman 1977 (2410·log10(1 + f/625)) and Slaney's Auditory Toolbox (linear below 1 kHz).
  — [Wikipedia: Mel scale](https://en.wikipedia.org/wiki/Mel_scale)
- [LORE: expert opinion quoted on Wikipedia] Greenwood, a former student of Stevens who worked on the mel experiments, considers the mel scale biased by experimental flaws (2009 mailing-list post). — [Wikipedia: Mel scale](https://en.wikipedia.org/wiki/Mel_scale)
- [COMPUTED from Glasberg & Moore 1990]
  - ERB(100 Hz) = 35.5 Hz, ERB(1 kHz) = 132.6 Hz, ERB(10 kHz) = 1104 Hz.
  - The 1/3-octave bandwidth equals the ERB at about **200 Hz**: third-octave bands are *narrower* than an ERB below about 200 Hz and *wider* above.
  - The equal points for 2/3-octave and octave bandwidths are about 69 Hz and 41 Hz.
  - 20 Hz–20 kHz spans about 40.9 ERB-rate units (Cams) and about 24.4 Bark (Zwicker–Terhardt formula).
- [PAPER: Rämö, Liski & Välimäki 2020] The first Bark-band GEQ with one biquad per band (their claim) has 24 bands and a 1.26 dB maximum error, versus 0.81 dB for third-octave. Non-logarithmic spacing forced a frequency-dependent c and non-standard bandwidths, and only 2 bands fall below 200 Hz. — [Rämö, Liski & Välimäki 2020](https://www.mdpi.com/2076-3417/10/4/1222)

**Audibility of response errors (for setting tolerances)**
- [PAPER: Bücklein 1981] R. Bücklein, "The audibility of frequency response irregularities", JAES 29(3):126–131, 1981. Listening-panel tests with music, speech and white noise found that **peaks are far more audible than equivalent dips**. In a telephone-band intelligibility test, peaks also reduced intelligibility more than valleys. — [AES E-Library 10291](https://www.aes.org/e-lib/browse.cfm?elib=10291) (abstract level only)
- [PAPER: Moore, Oldfield & Dooley 1989] According to PubMed, detection thresholds for spectral peaks and notches in noise at 1 and 8 kHz:
  - Peak or notch bandwidths of 0.125, 0.25 and 0.5 × f_c were tested.
  - Thresholds **increased as bandwidth decreased**, especially for notches.
  - Discrimination was worse for notches than for peaks, especially at narrow bandwidths.
  - Roving the overall level impaired performance at 8 kHz, and performance was generally worse at 8 kHz than at 1 kHz.
  — JASA 85(2):820–836, 1989, [DOI 10.1121/1.397554](https://doi.org/10.1121/1.397554) ([PubMed 2925997](https://pubmed.ncbi.nlm.nih.gov/2925997/))
- [PAPER: Toole & Olive 1988, abstract via search snippet] "The modification of timbre by resonances: perception and measurement" reports audibility thresholds of resonances as a function of frequency, Q and relative amplitude, and of programme and listener. A later paper (Horner et al. 2004, JASA) summarises it as finding resonances more easily heard with noise than with speech or music. — [AES E-Library 5163](https://www.aes.org/e-lib/browse.cfm?elib=5163); [Horner et al. 2004](https://www.ieda.ust.hk/dfaculty/so/pdf/Horner-et-al-2004-JASA.pdf). JAES volume and pages were not verified.
- [PAPER: Liski & Välimäki 2017] The 1 dB hi-fi tolerance is a field convention, citing Holters & Zölzer 2006, the PGE paper and the review. The authors also *assume*, without a listening test, that undulations in narrow transition bands are imperceptible. — [DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf)

### Inferences
- [HYPOTHESIS] Keep the slider layouts on ISO centres, which is what users expect. Use perceptual scales only to (a) **weight** the optimisation error, and (b) optionally space the display axis or smooth the analyser. Do not use them to place bands: the Bark GEQ evidence shows a loss of accuracy and of low-frequency resolution.
- [HYPOTHESIS] The asymmetric audibility of peaks versus dips (Bücklein) suggests an *asymmetric* error weight, with positive deviations (overshoot) weighted more than negative ones, especially in plateaus. This would be an original element. It needs a deterministic implementation, such as a fixed number of iteratively reweighted least-squares passes, and must be validated by listening tests.
- [HYPOTHESIS] Thresholds rise for narrower deviations (Moore et al.), which is consistent with tolerating larger errors inside steep, narrow transition regions (as DAFx-17 does for third-octave) while holding broad plateau errors tightly. An ERB-rate-based weight provides a principled scale for "narrow".
- [HYPOTHESIS] Above about 200 Hz, 1/3-octave bands are wider than an ERB, so a 31-band GEQ's resolution is coarser than auditory frequency resolution there. Below about 200 Hz the bands are finer than the ERB. Accuracy effort at the lowest bands therefore buys less audible benefit per band than at mid frequencies. This is an inference only.

### Gaps
- **No numeric dB detection thresholds** were obtained from Bücklein 1981, Toole & Olive 1988 or Moore et al. 1989, because only the abstracts were accessible. A follow-up study, Olive et al. (JAES 1997, low-frequency resonance thresholds with pink noise and pulses), was found only as a search snippet. Fazenda, Stephenson & Goldberg (JASA 2015) reportedly cite Bücklein, but the paper was not accessible ([HUD eprint](https://eprints.hud.ac.uk/id/eprint/24317/1/FazendaStephensonGoldberg-PerceptualThresholdsModalDecay.pdf) blocked automated access).
- The Zwicker & Terhardt 1980 citation details and Traunmüller's end corrections were not verified online.
- No study was found linking GEQ approximation error (in dB) to perceived accuracy or preference in a listening test.

---

## 7. Implications for ZYGOTE EQ: proposed, testable formulation of the "ZYGOTE Perceptual Band Architecture" (ZPBA)

### Takeaway
Build all three modes on **one deterministic, stateless solver** that maps a slider vector s to band-filter gains g and then to closed-form biquad coefficients. The modes differ only in the documented choice of basis, target, weights and regularisation:
- **Classic:** g = s, so the deviations are reproduced and published.
- **Precision:** regularised, weighted least squares on an interaction matrix over centres and geometric midpoints, with a fixed number of refinements and box constraints. Accuracy targets: ≤ 1 dB at command points and midpoints for ±12 dB.
- **Musical:** the same solver with wider basis filters, a monotone smooth target and stronger smoothness regularisation, optionally with gain-dependent bandwidth.

Everything used up to the plain WLS solver is citable prior art. The original contributions would be:
- the regularised, perceptually weighted objective;
- a non-iterative gain-scheduled basis;
- the 2/3-octave (15-band) extension;
- a unified multi-rate parameter set;
- a published, reproducible test suite.

### Cited Findings
Prior art to cite in the ZPBA documentation, with what each contributes:
- Self-similar dB basis and interaction-matrix least squares: Abel & Berners, ICMC 2004 (via [Välimäki & Reiss 2016](https://www.mdpi.com/2076-3417/6/5/129)).
- Median global-gain offset; prototype-gain basis; centres-only grid: Oliver & Jot, AES 139th, 2015 ([AES 17963](https://secure.aes.org/forum/pubs/conventions/?elib=17963)).
- Gain-proportional parametric EQ sections: Jot, AES 139th, 2015 (AES E-Library, see §3).
- ACGE elements: c·g leakage at the neighbouring centres; B = distance between neighbouring centres; g_p = 17 dB; 2M − 1 points with dB-mean midpoints; one refinement; 1024-case binary test protocol. Välimäki & Liski, IEEE SPL 2017, and [Liski & Välimäki, DAFx-17](http://www.dafx17.eca.ed.ac.uk/papers/DAFx17_paper_94.pdf).
- Symmetric band filters with adjustable Nyquist gain; per-band prototype gains; weights 1/0.5 on centres/midpoints; third-octave c = 0.38 and g_p = 11 dB; Bark layout: Liski, Rämö & Välimäki, WASPAA 2019, and [Rämö, Liski & Välimäki 2020](https://www.mdpi.com/2076-3417/10/4/1222).
- Box-constrained least squares; shelving-basis alternative for large dynamic range: [Schlecht et al. 2025](https://acris.aalto.fi/ws/portalfiles/portal/154638738/1-s2.0-S0165168424002494-main.pdf).
- Surrogate (neural) solvers, if ever considered (optional only; ZYGOTE must not *require* AI): [Välimäki & Rämö 2019](https://acris.aalto.fi/ws/portalfiles/portal/40860405/V_lim_ki_Neurally_Controlle_Graphic_Equalizer.08809819_1.pdf).
- Commercial precedents for mode switching and interaction compensation: Rane Perfect-Q / Proportional-Q (DEQ 60L; US 7,266,205) — [RaneNote 154](https://ranecommercial.com/legacy/note154.html); constant-Q / interpolating constant-Q — [RaneNote 101](https://www.ranecommercial.com/legacy/note101.html).
- Band-centre formulas: IEC 61260-1:2014 (via [python-acoustics](https://python-acoustics.github.io/python-acoustics/_modules/acoustics/standards/iec_61260_1_2014.html)).
- Monotone target interpolation: Fritsch & Carlson 1980 (PCHIP); [Belloch & Välimäki 2016](https://research.aalto.fi/en/publications/efficient-target-response-interpolation-for-a-graphic-equalizer/) (LICS).
- Audibility asymmetry of peaks versus dips: [Bücklein 1981](https://www.aes.org/e-lib/browse.cfm?elib=10291). Bandwidth dependence of peak/notch detection: Moore, Oldfield & Dooley 1989 ([DOI](https://doi.org/10.1121/1.397554)).

### Inferences
Everything in this subsection is [HYPOTHESIS] unless marked otherwise: a proposed formulation to implement, measure and then document.

**A. Common definitions (all modes)**
1. **Layouts.** M ∈ {10, 15, 31}. Exact centres f_k use IEC 61260-1 base ten: octave f = 1000·10^(0.3x), x = −5…4; 2/3-octave f = 1000·10^(0.2x), x = −8…6; 1/3-octave f = 1000·10^(0.1x), x = −17…13. UI labels are the ISO nominal values (§2). The choice of base ten over the base two used in ACGE/SGE is a ZYGOTE design decision and must be documented.
2. **Design grid.** ν = {f_1, √(f_1f_2), f_2, …, f_M}, i.e. 2M − 1 points (prior art: ACGE). Optionally add low-weight guard points at about 20 Hz and at min(20 kHz, 0.45·fs) to control the edges (precedent: a PGE pole at 20 Hz and a near-Nyquist control point in the multi-shelf design).
3. **Band filter H_k(z; g).** A second-order peak/notch with log-symmetric response, i.e. SGE-type with adjustable Nyquist gain, or an alternative evaluated per sample rate. Its shape parameter is the leakage fraction c: the response at the neighbouring centres equals c·g dB. The end bands are optionally shelves (Classic and Musical options).
4. **Basis.** b_k(ν; γ) = 20·log10|H_k(e^{j2πν/fs}; γ)| / γ. The interaction matrix B(γ) ∈ R^{(2M−1)×M} is built from the columns b_k.
5. **Statelessness and determinism (engineering requirement).** g must be a pure function of (s, layout, fs, mode, constants). There is no dependence on automation history, no random initialisation and a fixed iteration count, so offline bounces and recalls reproduce exactly. The design runs in double precision. Bit-exact cross-platform tests need control over compiler FMA contraction; otherwise use tolerance-based tests.

**B. Classic mode (honest uncompensated summation)**
- g_k = s_k, with a constant-Q basis whose bandwidth equals the band spacing under a *stated* convention. Recommendation: RBJ midpoint BW = 1, 2/3 or 1/3 octave, i.e. Q ≈ 1.414, 2.145 or 4.318. The end bands are peaking, not shelves, to match analog "graphic" behaviour.
- Deliverable: published measured responses for the canonical cases (single slider ±12; two adjacent sliders +6/+6 and +12/+12; all +12; zigzag ±12), stating the buildup in dB. The literature expectation is several dB: 5 dB in the review's octave example and +9 dB for two +6 dB proportional-Q sliders (Rane). No accuracy claim is made.

**C. Precision mode (ZPBA core solver)**
1. **Target.** t = [s_1, (s_1 + s_2)/2, s_2, …, s_M] (ACGE prior art). Optional median offset: s′ = s − median(s), with output gain G0 = median(s) (Oliver & Jot prior art). This makes uniform settings exact and reduces the burden on the basis.
2. **Objective.** Minimise ‖W^{1/2}(B g − t)‖² + λ‖g‖² + λ_D‖D g‖², where:
   - W = diag(w_j): 1 at centres and 0.5 at midpoints (SGE prior art), optionally multiplied by a perceptual factor ρ(ν_j) (original);
   - λ is a Tikhonov term that limits internal filter gains (original in GEQ context);
   - D is the first-difference operator; λ_D = 0 in Precision and > 0 in Musical (original);
   - subject to |g_k| ≤ G_max (prior art: constrained least squares, 2025). Use a deterministic active-set method with at most M passes.
3. **Stage 0 (non-iterative).** g⁽⁰⁾ = P₀·t with P₀ = (B₀ᵀWB₀ + λI + λ_DDᵀD)⁻¹B₀ᵀW, precomputed per (layout, fs) at the prototype gain(s) γ₀. Cost: M(2M − 1) multiply–adds, i.e. 1891 for M = 31 (computed).
4. **Stage 1 (fixed refinement count N_it).** N_it = 1 as the starting point for 10 bands (ACGE: one iteration is enough; the second changes gains by ≤ 0.05 dB). Choose 1 or 2 for 15 and 31 bands **by measurement**, since SGE found extra iterations can hurt third-octave accuracy. Rebuild B₁ = B(g⁽⁰⁾) column-wise, either by exact DTFT evaluation of each band filter at its own gain, or (original) by **interpolating precomputed basis tables b_k(ν; γ) over a grid of |γ|** such as {1, 3, 6, 9, 12, 15, 18, 24} dB. The table variant has no transcendental evaluation at run time and directly answers the "no iteration" challenge in Liski & Välimäki 2017. Then solve the M×M normal equations by Cholesky. A rough estimate is of order 10⁵ flops per full refinement for M = 31 (my estimate, not measured).
5. **Coefficients.** Closed-form biquad coefficients from g (Orfanidis/SGE formulas). Recompute only when sliders change, and smooth in the *gain* domain over a short ramp to avoid zipper noise. The smoothing method is outside this research scope.

**D. Musical mode (smooth, proportional-Q-like behaviour)**
- **Recommended variant (M1), same solver with:**
  - (i) a wider basis, c_M > c_P (more overlap, less ripple), to be tuned;
  - (ii) a target sampled from a **monotone PCHIP** curve through (log f_k, s_k), so no overshoot appears beyond neighbouring sliders;
  - (iii) λ_D > 0 to prefer smooth filter-gain profiles and avoid alternating large internal gains;
  - (iv) optionally a gain-dependent bandwidth (wider at small |s_k|), emulating proportional-Q designs such as the API 560 and KT DN-series as described qualitatively in vendor documents.

  Zigzag settings will intentionally *not* be matched. This is the documented price of smoothness.
- **Alternative (M2):** pure analog-style proportional-Q with g = s and a published Q(|g|) law. No Q(g) law was found in any source, so it would be an original definition and must be justified by measurement and listening.
- Proposed Musical metrics: (a) no overshoot beyond max(s_k, s_{k+1}) and no undershoot below min(s_k, s_{k+1}) between centres, tolerance ≤ 0.25 dB; (b) plateau ripple ≤ 0.3 dB; (c) command-point error ≤ 1 dB for "smooth" settings, with |s_k − s_{k+1}| ≤ 6 dB as a starting definition. All thresholds are HYPOTHESES to calibrate.

**E. Accuracy targets (Precision)**
- **±12 dB slider range, all supported sample rates (44.1, 48, 88.2, 96, 176.4 and 192 kHz):**
  - E_cmd ≤ 1.0 dB at all command points.
  - E_mid ≤ 1.0 dB at midpoints for 10-band. For 15- and 31-band, follow the DAFx-17 convention of excluding midpoints inside steep transitions, but **report them separately**.
  - Plateau rule: where s_k = s_{k+1}, |H_dB(f) − s_k| ≤ 1 dB for all f between the two centres, evaluated at ≥ 16 points per interval.
- **Literature baselines to meet or beat, with the same protocols:** octave under 1 dB after one refinement in the hardest binary case, saturating at 0.87 dB (ACGE; the reported maximum is about ±0.9 dB); third-octave 0.81 dB maximum over 10,000 random cases (SGE3). The 15-band target is ≤ 1.0 dB; with no published baseline, this would be an original result.
- **Beyond ±12 dB** (for example ±15 or ±18 dB sliders): make no accuracy claim until measured. The literature notes peak-filter GEQ dynamic range is "typically limited to 24 dB", and accuracy will degrade.

**F. Validation metrics and test suites (reproducible)**
- **Suites:**
  - all 2¹⁰ = 1024 binary ±12 dB settings (10-band);
  - for 15 and 31 bands, all 2¹⁵ = 32768 binary settings (15-band; feasible) and a seeded set of ≥ 10,000 random settings (31-band), both uniform real and integer in [−12, 12];
  - named hard cases: all ±12, zigzag, and the 31-element DAFx-17 hard vector;
  - musical presets.
- **Metrics per setting:**
  - E_cmd, E_mid and E_plateau;
  - E_rms,dense against the PCHIP reference on a dense log grid (for example 1/48-octave from 20 Hz to min(20 kHz, 0.45·fs));
  - max_k |g_k| (internal headroom);
  - cond(BᵀWB + λI);
  - solve time per update and operations per sample. A 31-biquad cascade costs 155 multiplications and 124 additions per sample, matching ACGE's Table 3.
- **Statistics per suite:** maximum, mean of maximum (as in SGE 2020) and 99th percentile.
- **Regression gate:** first reproduce the published ACGE octave behaviour with ZYGOTE's own reimplementation, written from the equations and not by copying MATLAB code: hardest case of the 1024-case protocol under 1 dB after one iteration, 0.87 dB after saturation, and filter-gain changes of about 0.4 dB at the first iteration and about 0.05 dB at the second. Only then claim improvements.

**G. Phase and latency**
- A cascade of minimum-phase biquads is minimum phase (review), so it has zero latency. Low-frequency group delay can exceed 30 ms for third-octave designs (SGE 2020). Document this and measure it per layout.
- A linear-phase option would need FIR, IFIR or FFT processing with added latency (Bruschi 2022; the review notes fast-convolution latency is about twice the impulse-response length). Keep it out of the core ZPBA claim unless implemented and measured.

**H. Prior art versus original (proposed attribution)**

| Element | Status |
|---|---|
| dB self-similar basis and interaction-matrix least squares | Prior art (Abel & Berners 2004) |
| Neighbour-pinned bandwidth (c·g), 2M − 1 grid, prototype gain, one refinement | Prior art (ACGE 2017) |
| Weights 1/0.5, symmetric Nyquist-adjusted filters | Prior art (SGE 2019/2020) |
| Median offset | Prior art (Oliver & Jot 2015) |
| Box-constrained least squares | Prior art (Schlecht et al. 2025) |
| Interaction-compensated commercial GEQ concept | Prior art (Rane Perfect-Q, patent; check status) |
| Tikhonov + difference regularisation for GEQ gain solving | Candidate original (not found in sources read) |
| Gain-scheduled interpolated basis tables for a non-iterative refinement | Candidate original (addresses the open problem stated in DAFx-17) |
| Perceptual (ERB-rate) and peak/dip-asymmetric error weighting | Candidate original |
| Accurate 15-band 2/3-octave design and multi-rate constant tables | Candidate original (no published design found) |
| Unified Classic/Precision/Musical as one solver with documented parameter sets | Candidate original as a system design |
| Public reproducible test suite with all metrics | Practice contribution |

### Gaps
- **Patent check required:** the claims, priority date and expiry of US 7,266,205 (Perfect-Q, variable-Q linearisation) must be reviewed before release. ZPBA's fixed-shape least-squares approach follows the academic line, but no legal assessment was made here.
- Whether λ-regularisation, perceptual weights or asymmetric weights improve *perceived* accuracy is untested. Listening tests are needed; the cited psychoacoustic studies give only qualitative guidance, and no numeric thresholds were retrieved.
- The c, g_p and G_max values for 15-band designs and for all sample rates other than 44.1 kHz are unknown and must be found by documented offline optimisation.
- Whether the Orfanidis/SGE basis is exactly boost/cut reciprocal (which halves the table size) must be verified numerically.
- No real-time cost was measured in C++. The literature figures are MATLAB timings: 6.0 ms ACGE third-octave update (2017), 408 µs SGE3 gain solve and 126 µs coefficients (2020).

# OVERWATCH wound model: sources (2026-11-23)

Scope is tissue response and medical outcome only. Every value in `Source/TheRange/OverwatchWound.cpp` has its source in a comment beside it. Values with nothing published that fits keep `[VERIFY]`.

## Sources used

1. **ICRC: C. Giannou & M. Baldan, *War Surgery: Working with Limited Resources in Armed Conflict and Other Situations of Violence*, vol. 1, ICRC, Geneva, 2009.** Read in full text, https://www.icrc.org/en/doc/assets/files/other/icrc-002-0973.pdf. Page numbers are PDF pages.
   - Ch. 3.3 (PDF p. 67), phases of the shooting channel:
     - Phase 1 "narrow channel" is "about 1.5 times the calibre" wide and "typically 15-25 cm" long. For the 7.62 mm AK-47 it is 15-20 cm; for the 5.45 mm AK-74 it is under 5 cm.
     - The primary temporary cavity is "between 10 and 15 times the calibre" across.
     - The cavity pulsates "up to 7-8" times in water or gelatine and "usually 3-4" in tissue, collapsing after "a few milliseconds".
     - The bullet tumbles 270 degrees and ends tail first (fig. 3.14).
   - Ch. 3.4.2 (PDF p. 74): the temporary cavity volume is "up to 25 times that of the permanent cavity" and "proportional to the kinetic energy dissipated".
   - Ch. 3.4.3 (PDF p. 74-75), tissue elasticity:
     - Lung and skin have excellent tolerance of stretch; skeletal muscle and empty bowel wall have good tolerance.
     - Brain, liver, spleen and kidney are non-elastic and "shatter when stretched".
     - Fluid-filled organs (heart, full bladder, full stomach) "may even explode".
     - Vessels are elastic and pushed aside.
   - Ch. 3.4.5 (PDF p. 79): bone fragments act as secondary missiles.
   - Ch. 8 (PDF p. 181-182), haemorrhage:
     - Blood volume is 70 ml/kg, 5-5.6 l in a 70 kg male.
     - Class III shock is 30-40 % loss (1.5-2 l). Class IV is >40 % (>2 l), with loss of consciousness past ~50 %.
2. **ICRU Report 44 (1989), *Tissue Substitutes in Radiation Dosimetry and Measurement*.** Densities as tabulated by NIST (Hubbell & Seltzer, *X-Ray Mass Attenuation Coefficients*, Table 2), https://pml.nist.gov/PhysRefData/XrayMassCoef/tab2.html. Values in g/cm³:

   | Tissue | Density |
   |---|---|
   | Adipose | 0.95 |
   | Whole blood | 1.06 |
   | Cortical bone | 1.92 |
   | Brain | 1.04 |
   | Skeletal muscle | 1.05 |
   | Soft tissue | 1.06 |
   | Lung tissue (deflated) | 1.05 |

3. **H.Q. Woodard & D.R. White 1986, "The composition of body tissues", Br J Radiol 59:1209-1218.**
   - Inflated lung 0.26 g/cm³ and skin 1.09 g/cm³. Taken from memory, page/table not checked: `[VERIFY]`. 0.26 is also the lung density specified for the Livermore thoracic phantom.
4. **M.L. Fackler, "What's Wrong with the Wound Ballistics Literature, and Why", Letterman Army Institute of Research, Institute Report No. 239, 1987.** https://www.rkba.org/research/fackler/wrong.html
   - Sec. 1: bowel wall, lung and muscle are "relatively resistant" to stretch damage; solid organs such as liver are not. "Most of the muscle subjected to temporary cavity stretch survives."
   - Sec. 2: a 6 mm steel sphere at ~1000 m/s gave a maximum temporary cavity of 12.5 sphere diameters, against the older claim of "30 times". This is a cross-check on the ICRC 10-15 calibre range.
   - The yaw-onset depths are not in this report. They come from source 5 and source 1.
5. **B.J. Powers & N. Robertson, "Ballistics of gunshot wounds", Oral Maxillofac Surg Clin N Am 17 (2005) 251-259.** Read as a secondary copy, so the citation should be checked against the original.
   - 7.62 mm NATO wound profile, after Fackler: the permanent cavity grows from ~15 cm, and the bullet tumbles at 20-25 cm.
6. **University of Utah, Eccles Health Sciences Library, WebPath, *Firearms Tutorial*, "Ballistics" and "Handgun Ballistics".** https://webpath.med.utah.edu/TUTORIAL/GUNS/GUNBLST.html
   - Crush diameter is "the diameter of the bullet or fragment, up to the long axis".
   - "Liver, spleen, and brain have no elasticity."
   - Bone struck by a bullet forms "numerous secondary missiles".
   - "Immediate incapacitation may occur with gunshot wounds to the brain and upper cervical cord", and "rapid incapacitation may occur with massive bleeding from major blood vessels or the heart."
7. **U.W. Patrick, *Handgun Wounding Factors and Effectiveness*, FBI Academy Firearms Training Unit, 14 July 1989.** https://archive.org/details/fbi-handgun-wounding-factors-and-effectiveness
   - There is "sufficient oxygen within the brain to support full, voluntary action for 10-15 seconds after the heart has been destroyed."
   - Unless the brain or upper spinal cord is hit, incapacitation "can take a long time".
   - Quoted via two secondary articles; the page in the original is not yet checked.
8. **J.E. Hall (Guyton & Hall), *Textbook of Medical Physiology*, 13th ed., 2016, ch. 17, table 17-1, "Blood flow to different organs and tissues under basal conditions".**
   - Cardiac output 5000 ml/min.
   - Liver 1350, kidneys 1100, brain 700, skeletal muscle 750, heart 225 ml/min.
   - Taken from memory of the table: `[VERIFY page]`.
9. **D.W. Holdsworth et al., "Characterization of common carotid artery blood-flow waveforms in normal human subjects", Physiol Meas 20 (1999) 219-240.**
   - Mean common carotid flow ~6 ml/s (~360 ml/min).
   - From memory: `[VERIFY]`.

## What changed and why

| Value | Was | Now | Basis |
|---|---|---|---|
| Yaw onset, ball | 12 cm | 15 cm | ICRC narrow channel 15-25 cm; 7.62 NATO profile ~15 cm (sources 1, 5) |
| Yaw onset, penetrator | 17 cm | 20 cm | middle of the ICRC range `[VERIFY]` |
| Permanent cavity | 1.15 x presented-area radius | 1.5 calibres, growing to the bullet's length as it yaws | sources 1, 6 |
| Temporary cavity | 0.45·√(J/cm), no cap | 0.30·√(J/cm), capped at 7.5 calibres (radius) | volume ∝ energy, peak 10-15 calibres across (source 1). The constant is our fit to that range `[VERIFY]` |
| Lung density | 0.35 | 0.26 inflated | source 3 `[VERIFY]` |
| Cortical bone | 1.85 | 1.92 | ICRU 44 |
| Heart, stomach, bladder | elastic | burst (inelastic) | ICRC 3.4.3 |
| Thoracic cord transection | immediate | paraplegia, not a clock | WebPath: immediate only for brain and upper cervical cord |
| Heart | 6-12 s | 10-13 s | Patrick 1989 |
| Aorta transected | 8 s | 12 s | as heart, Patrick 1989 |
| Vena cava transected | 30 s | ~36 s | 2.0 l (Class IV) at ~3300 ml/min |
| Liver, spleen, kidney | fixed 90-300 s | 2.0 l at organ flow x share opened | sources 1, 8. Share opened is ours `[VERIFY]` |
| Carotid / femoral / iliac / subclavian | fixed | 2.0 l at 3x normal flow (transected) | sources 1, 8, 9. The 3x factor is ours `[VERIFY]` |

## Re-checked numbers

- **The 9 cm temporary cavity was too large.**
  - ICRC puts the high-energy maximum at 10-15 calibres across: 8.6-12.9 cm for an 8.6 mm bullet, so a 4.3-6.5 cm radius.
  - Fackler measured 11-12.5 diameters for steel spheres.
  - The model now peaks at about 6 cm radius for the same shot and cannot pass 6.45 cm.
- **The 22 s vena cava clock was too fast.**
  - With nothing published per vessel, the clock is the time to lose 2.0 l (ICRC Class IV) at the vessel's flow: about 36 s transected, about 73 s lacerated.
  - In the autotest shot the combined clock also includes the liver tear.
  - The vena cava is low pressure, so even 36 s may be short. The flow share is `[VERIFY]`.

## Still [VERIFY]: nothing published that fits

- Drag coefficient of a bullet in tissue, nose-on vs broadside (0.30-1.00).
- The rate at which yaw grows (8 cm to broadside).
- Expanding-bullet growth (1.8 calibres over 3 cm).
- Share of the stretch radius that inelastic tissue loses (0.55). The elastic residue (0.08).
- Number and range of bone fragments.
- Residual-velocity floor at which the round stops in the body (60 m/s).
- Skin and fat thickness (0.3 / 1.2 cm).
- Lung cavity factor (0.6).
- Organ share opened by a tear.
- Transected-artery flow factor (3x).
- Per-vessel flows (subclavian, iliac, femoral, jugular, IVC share).
- Lung, airway and pancreas clocks.

These are game approximations and are labelled so in the code.

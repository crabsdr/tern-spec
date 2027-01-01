# FEC comparison for the Tern narrow frame

Script: `tools/design/fec_compare.py` (run 2026-11-09, seeds fixed in the
script, 46 s on 12 cores). Data: `tools/design/results/fec_compare.csv`,
plot: `output/fec_compare.png`.

Setup: BPSK over AWGN, Es/N0 = SNR per coded channel bit, soft bits as int8
(|LLR| saturates at 127 at |y| = 3 sigma), n = 352 frame bits, rate matching
exactly as SPEC.md section 4 step 3 (uniform puncturing, repetition of the
first n - N bits with soft combining), K - 1 zero tail bits. Every point ran
until 200 frame errors or 20000 frames; all points that bracket a 1 % or 10 %
crossing have at least 93 frame errors, so the crossings are good to about
±0.03 dB. Differences below 0.1 dB are not significant.

Decoder cost: Viterbi = states x trellis steps x 2 branch metrics + traceback;
LDPC = edges x iterations x 4, worst case 30 iterations; the mean number of
iterations actually needed at the 1 % point is given in brackets.

## Voice frame, k = 168 (rate 0.477)

| Cand. | Code | Es/N0 at FER 10 % | Es/N0 at FER 1 % | Gain vs A at 1 % | Decoder cost / frame | Assessment |
|---|---|---|---|---|---|---|
| A | conv K=5 r=1/2, 0x19/0x17 (Tern v1), 8 bits repeated | -0.33 dB | 0.84 dB | - | 5.7 k | Baseline; cheapest, 1.4 dB behind the best. |
| B | conv K=7 r=1/2, 0133/0171, 4 bits repeated | -1.02 dB | 0.03 dB | 0.81 dB | 22 k | Classic middle ground, half the gain for 4x the cost of A. |
| C | conv K=9 r=1/3, 0557/0663/0711, 176 of 528 punctured | -1.29 dB | -0.29 dB | 1.13 dB | 90 k | Uniform puncturing of 3:2 drops the whole third generator, leaving a non-optimal r=1/2 code; 0.27 dB behind D. |
| D | conv K=9 r=1/2, 0561/0753, no rate matching | -1.49 dB | -0.56 dB | 1.40 dB | 90 k | Best at 10 % and tied best at 1 %; same trellis as C, fixed latency, integer arithmetic only. |
| E | LDPC n=352 k=168, PEG dv=3 (dc 5..7, girth 8), norm. min-sum 0.8, 30 it. | -1.21 dB | -0.59 dB | 1.43 dB | 127 k worst (mean 5.5 it. = 23 k) | Tied with D at 1 %, steeper below, but 0.28 dB worse at 10 %; irregular memory access and iteration-dependent latency for no gain. |

Sanity check: A decoded with unquantised LLRs (`A_float`) gives -0.32 / 0.82 dB,
i.e. the int8 quantisation costs 0.02 dB. Nothing.

## Range frame, k = 96 (rate 0.273)

| Cand. | Code | Es/N0 at FER 10 % | Es/N0 at FER 1 % | Gain vs A at 1 % | Decoder cost / frame | Assessment |
|---|---|---|---|---|---|---|
| A | conv K=5 r=1/2, 152 of 200 bits repeated | -1.95 dB | -0.32 dB | - | 3.3 k | Repetition wastes most of the 2.6 dB the lower rate could buy. |
| B | conv K=7 r=1/2, 148 of 204 bits repeated | -2.48 dB | -1.09 dB | 0.77 dB | 13 k | Same picture as B at k = 168. |
| C | conv K=9 r=1/3, 40 of 312 bits repeated | -3.91 dB | -2.91 dB | 2.59 dB | 53 k | Best at both levels; the rate-1/3 mother code is the right tool for rate 0.27. |
| D | conv K=9 r=1/2, 144 of 208 bits repeated | -3.00 dB | -1.60 dB | 1.28 dB | 53 k | 1.3 dB behind C: 70 % repetition cannot replace a lower-rate code. |
| F | LDPC n=352 k=96, PEG dv=3 (dc 4..5, girth 10), norm. min-sum 0.8, 30 it. | -3.51 dB | -2.85 dB | 2.53 dB | 127 k worst (mean 8.0 it. = 34 k) | Tied with C at 1 %, 0.4 dB worse at 10 %, more expensive and a second decoder type. |

## Recommendation

- **Voice frame (k = 168): candidate D**, convolutional K = 9, rate 1/2,
  generators 0561/0753 octal, 176 x 2 = 352 coded bits, no rate matching.
  It beats the Tern v1 code (A) by **1.40 dB at 1 % FER** and 1.16 dB at 10 %.
  The LDPC code E is equal within the noise at 1 % and worse at 10 %, so it
  does not pay for a second decoder type on the Cortex-M33.
- **Range frame (k = 96): candidate C**, convolutional K = 9, rate 1/3,
  generators 0557/0663/0711 octal, 104 x 3 = 312 coded bits plus 40 repeated
  bits. It beats A by **2.59 dB at 1 % FER** and 1.96 dB at 10 %, and the
  rate-1/2 code with repetition (D) by 1.3 dB.
- Both run on the same 256-state Viterbi decoder; only the output table
  (2 or 3 generators) and the rate matching differ, so the firmware carries
  one decoder with two generator sets. Spec change: section 4 step 2 should
  name the mother code per profile (rate 1/2 with 0561/0753 for Voice, rate
  1/3 with 0557/0663/0711 for Range) instead of one rate-1/3 code for all.
- If one single mother code is preferred for simplicity, keep C for both:
  the Voice frame then loses 0.27 dB against D (1.13 dB instead of 1.40 dB
  gain over A). The spec's uniform puncturing of 528 to 352 bits removes
  exactly the third generator, so C-punctured is just the r=1/2 code
  0557/0663; a dedicated r=1/2 code (D) is the better rate-1/2 choice.
- The int8 soft-bit quantisation with saturation at 3 sigma costs 0.02 dB and
  can stay as it is.

The targets of SPEC.md section 4.1 (Voice at <= 6 dB C/N, Range at <= 3 dB)
are stated in C/N of the 12.5 kHz channel; the mapping from C/N to the Es/N0
per coded bit used here comes from the modem simulation and is not part of
this comparison.

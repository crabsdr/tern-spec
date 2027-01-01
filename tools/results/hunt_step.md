# Hunting on every second sample

`tern_demod_hunt_step(d, 2)`: the narrow receiver looks for the preamble and
the sync words (Tern and M17) on every second sample only, the grid the wide
receiver always has (five positions a symbol). The matched filter and a locked
receiver are unchanged.

Why: on a Retevis C62 (tern39, measured on the radio) the idle receiver took
77 % of the processor. On a desktop the same work splits into the sync word
correlation 43 %, the matched filter and the preamble test 28 %, reading the
history 21 %, the M17 fit 6 %. Hunting on half the samples, with the filter
loop without a wrap and the sync words as a table of signs (both give the very
same numbers as before), brings 150 s of noise from 896 ms to 441 ms.

What it costs: nothing that 800 transmissions a point can show. Produced by
`tools/hunt_step.py 400` (24 frames a transmission, random delay, same seeds
for both steps); with 40 ppm of clock error either way, 600 Hz of carrier
offset and inverted polarity the picture is the same.

| Profile | C/N dB | heads, step 1 | heads, step 2 | FER, step 1 | FER, step 2 |
|---|---|---|---|---|---|
| L12 | 2.0 | 10/800 | 12/800 | 0.2692 | 0.2734 |
| L12 | 3.0 | 147/800 | 142/800 | 0.0525 | 0.0552 |
| L12 | 4.0 | 475/800 | 475/800 | 0.0046 | 0.0038 |
| L12 | 5.0 | 716/800 | 716/800 | 0.0015 | 0.0012 |
| L12 | 6.0 | 788/800 | 787/800 | 0.0002 | 0.0004 |
| L12 | 7.0 | 798/800 | 798/800 | 0.0000 | 0.0000 |
| L12 | 8.0 | 799/800 | 800/800 | 0.0000 | 0.0000 |
| L12 | 10.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| L12 | 12.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| L12 | 14.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| C12 | 2.0 | 12/800 | 13/800 | 0.9178 | 0.9174 |
| C12 | 3.0 | 148/800 | 150/800 | 0.5558 | 0.5544 |
| C12 | 4.0 | 471/800 | 467/800 | 0.1511 | 0.1522 |
| C12 | 5.0 | 714/800 | 714/800 | 0.0208 | 0.0216 |
| C12 | 6.0 | 790/800 | 790/800 | 0.0011 | 0.0011 |
| C12 | 7.0 | 799/800 | 799/800 | 0.0002 | 0.0002 |
| C12 | 8.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| C12 | 10.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| C12 | 12.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| C12 | 14.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| O12 | 2.0 | 12/800 | 10/800 | 1.0000 | 1.0000 |
| O12 | 3.0 | 150/800 | 150/800 | 0.9999 | 0.9999 |
| O12 | 4.0 | 481/800 | 479/800 | 0.9933 | 0.9932 |
| O12 | 5.0 | 719/800 | 722/800 | 0.8964 | 0.8965 |
| O12 | 6.0 | 788/800 | 791/800 | 0.5968 | 0.5968 |
| O12 | 7.0 | 796/800 | 795/800 | 0.2527 | 0.2526 |
| O12 | 8.0 | 799/800 | 798/800 | 0.0705 | 0.0705 |
| O12 | 10.0 | 800/800 | 800/800 | 0.0016 | 0.0016 |
| O12 | 12.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| O12 | 14.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| O25 | 2.0 | 15/800 | 15/800 | 1.0000 | 1.0000 |
| O25 | 3.0 | 170/800 | 169/800 | 0.9914 | 0.9914 |
| O25 | 4.0 | 530/800 | 522/800 | 0.7743 | 0.7743 |
| O25 | 5.0 | 750/800 | 750/800 | 0.2903 | 0.2903 |
| O25 | 6.0 | 797/800 | 795/800 | 0.0556 | 0.0556 |
| O25 | 7.0 | 798/800 | 798/800 | 0.0069 | 0.0069 |
| O25 | 8.0 | 798/800 | 798/800 | 0.0023 | 0.0023 |
| O25 | 10.0 | 800/800 | 800/800 | 0.0004 | 0.0004 |
| O25 | 12.0 | 800/800 | 800/800 | 0.0000 | 0.0000 |
| O25 | 14.0 | 800/800 | 800/800 | 0.0004 | 0.0004 |

The tests of the modem (tests/test_modem.c) run every case with both steps:
Tern narrow and wide with offsets, clock error and inversion, M17 from its
start, late, noisy, with the polarity told wrong, and a minute of noise that
must lock on nothing.

# Data link: net bytes per second

`tools/link_sweep.py`: 10 000 bytes from one station to the other through the channel model of
`tools/tern_sim`, segments of up to 32 frames, three runs per point. "no link": no run
delivered the file.

## Steady channel

| C/N | DATA fast, preamble 240 ms | DATA, preamble 240 ms | DATA fast, preamble 80 ms | DATA, preamble 80 ms |
|---|---|---|---|---|
| 4 dB | no link | no link | 36 (1 of 3 runs) | no link |
| 5 dB | 74 (2 of 3 runs) | 101 | no link | 116 |
| 6 dB | 94 | 152 | 102 | 195 |
| 7 dB | 115 | 187 | 130 | 218 |
| 8 dB | 202 | 193 | 232 | 218 |
| 9 dB | 315 | 193 | 315 | 218 |
| 10 dB | 359 | 193 | 406 | 218 |
| 12 dB | 359 | 193 | 406 | 218 |
| 15 dB | 359 | 193 | 406 | 218 |
| 20 dB | 359 | 193 | 406 | 218 |

## Rayleigh fading, preamble 240 ms

| Doppler | mean C/N | DATA fast | DATA |
|---|---|---|---|
| 2 Hz | 15 dB | 90 (2 of 3 runs) | 89 |
| 2 Hz | 20 dB | 160 | 124 |
| 2 Hz | 25 dB | 274 | 156 |
| 20 Hz | 15 dB | 63 (1 of 3 runs) | 63 (1 of 3 runs) |
| 20 Hz | 20 dB | 107 | 141 |
| 20 Hz | 25 dB | 169 | 185 |

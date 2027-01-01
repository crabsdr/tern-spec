# A slower voice profile: what would it buy?

`tools/low_rate.py`, 300 transmissions of 24 voice frames per point, random sampling offset per
transmission. A trial: none of these layouts is in the specification.

C/N in dB **in 12.5 kHz at the same transmit power**, at which 5 % / 1 % of the voice
frames are lost. The 6.25 kHz layouts are the 12.5 kHz system at half speed (see the
script): simulated as they are, 3.0 dB taken off.

## No fading

| Layout | Channel | Information bits per 40 ms | 5 % | 1 % | against L12 at 5 % |
|---|---|---|---|---|---|
| L12 today | 12.5 kHz | 72 | 3.0 | 3.7 |  |
| A: Codec2 1300 | 12.5 kHz | 60 | 2.7 | 3.5 | +0.3 dB |
| A: Codec2 700C | 12.5 kHz | 36 | 2.3 | 3.4 | +0.7 dB |
| B: Codec2 1600 | 6.25 kHz | 68 | 1.0 | 1.7 | +2.0 dB |
| B: Codec2 1300 | 6.25 kHz | 56 | 0.4 | 1.0 | +2.7 dB |
| B: Codec2 700C | 6.25 kHz | 32 | -0.2 | 0.6 | +3.2 dB |

## Rayleigh fading, Doppler 2 Hz

| Layout | Channel | Information bits per 40 ms | 5 % | 1 % | against L12 at 5 % |
|---|---|---|---|---|---|
| L12 today | 12.5 kHz | 72 | 12.6 | 17.3 |  |
| A: Codec2 1300 | 12.5 kHz | 60 | 11.1 | 15.8 | +1.5 dB |
| A: Codec2 700C | 12.5 kHz | 36 | 9.5 | 13.8 | +3.1 dB |
| B: Codec2 1600 | 6.25 kHz | 68 | 11.6 | 15.8 | +1.0 dB |
| B: Codec2 1300 | 6.25 kHz | 56 | 9.4 | 13.9 | +3.2 dB |
| B: Codec2 700C | 6.25 kHz | 32 | 7.5 | 10.9 | +5.2 dB |

## Rayleigh fading, Doppler 20 Hz

| Layout | Channel | Information bits per 40 ms | 5 % | 1 % | against L12 at 5 % |
|---|---|---|---|---|---|
| L12 today | 12.5 kHz | 72 | 9.2 | 12.0 |  |
| A: Codec2 1300 | 12.5 kHz | 60 | 7.6 | 11.2 | +1.5 dB |
| A: Codec2 700C | 12.5 kHz | 36 | 6.8 | 10.2 | +2.4 dB |
| B: Codec2 1600 | 6.25 kHz | 68 | 8.7 | 11.3 | +0.5 dB |
| B: Codec2 1300 | 6.25 kHz | 56 | 7.0 | 9.5 | +2.2 dB |
| B: Codec2 700C | 6.25 kHz | 32 | 5.2 | 8.9 | +3.9 dB |

## Heads

The head frame is not changed by any of this. Share of head frames that decoded,
no fading, C/N as simulated (12.5 kHz layouts; for 6.25 kHz at 3 dB less power):

| C/N | heads decoded |
|---|---|
| -3.0 | 0 % |
| -2.5 | 0 % |
| -2.0 | 0 % |
| -1.5 | 0 % |
| -1.0 | 0 % |
| -0.5 | 0 % |
| 0.0 | 0 % |
| 0.5 | 0 % |
| 1.0 | 0 % |
| 1.5 | 0 % |
| 2.0 | 1 % |
| 2.5 | 6 % |
| 3.0 | 18 % |
| 3.5 | 39 % |
| 4.0 | 61 % |
| 4.5 | 79 % |
| 5.0 | 90 % |
| 5.5 | 96 % |
| 6.0 | 98 % |
| 6.5 | 99 % |
| 7.0 | 100 % |
| 7.5 | 100 % |
| 8.0 | 100 % |
| 8.5 | 100 % |
| 9.0 | 100 % |

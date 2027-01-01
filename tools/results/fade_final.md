# Voice profiles in Rayleigh fading

`tools/fade_sweep.py --final`, 300 transmissions of 24 voice frames per point, random sampling
offset per transmission. Mean C/N in dB at which 5 % / 1 % of the voice frames are lost.

## No fading (reference)

| Frame layout | one antenna each | two receive branches |
|---|---|---|
| L12 | 3.1 / 4.0 | < 3 / < 3 |
| O12 | 7.8 / 9.0 | 4.9 / 6.1 |
| P12 | 7.2 / 8.0 | 4.2 / 5.0 |
| Q12 | 9.2 / 9.8 | 6.2 / 6.9 |
| Q25, 25 kHz | 6.7 / 7.3 | 3.7 / 4.3 |

## Doppler 2 Hz

| Frame layout | one antenna each | two receive branches |
|---|---|---|
| L12 | 12.3 / 18.2 | 5.5 / 8.2 |
| O12 | 21.9 / > 30 | 12.0 / 15.4 |
| P12 | 20.4 / 28.9 | 11.1 / 14.9 |
| Q12 | 22.0 / 29.9 | 13.0 / 17.7 |
| Q25, 25 kHz | 20.7 / 29.7 | 10.8 / 14.6 |

## Doppler 20 Hz

| Frame layout | one antenna each | two receive branches |
|---|---|---|
| L12 | 9.4 / 13.2 | 3.7 / 5.8 |
| O12 | 28.2 / > 30 | 14.1 / 18.8 |
| P12 | 23.4 / 28.8 | 12.2 / 15.6 |
| Q12 | 29.2 / > 30 | 14.9 / 20.7 |
| Q25, 25 kHz | 22.4 / 27.7 | 11.8 / 15.2 |

## Doppler 40 Hz

| Frame layout | one antenna each | two receive branches |
|---|---|---|
| L12 | 9.0 / 12.3 | 3.4 / 6.0 |
| O12 | 28.7 / > 30 | 16.2 / 23.2 |
| P12 | 22.3 / 27.2 | 12.8 / 16.7 |
| Q12 | > 30 / > 30 | 17.7 / > 30 |
| Q25, 25 kHz | 21.9 / 26.4 | 12.2 / 15.8 |

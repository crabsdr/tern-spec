# Eight-level profiles in the channel simulator

`tools/eight_sweep.py`, 250 transmissions of 24 voice frames per point, a random sampling
offset per transmission. C/N in the channel width.

## Deviation, Q12

| Symbol +1 | Outer symbol | Occupied bandwidth (99 %) | C/N at 1 % lost frames | C/N at 10 % |
|---|---|---|---|---|
| 343 Hz | 2400 Hz | 8.4 kHz | 10.9 dB | 9.8 dB |
| 370 Hz | 2590 Hz | 8.8 kHz | 10.3 dB | 9.2 dB |
| 390 Hz | 2730 Hz | 9.1 kHz | 9.9 dB | 8.9 dB |
| 410 Hz | 2870 Hz | 9.5 kHz | 9.6 dB | 8.5 dB |
| 429 Hz | 3000 Hz | 9.7 kHz | 9.5 dB | 8.3 dB |

The four-level signal measured the same way: 8.9 kHz.

## Beside the other Opus profiles

| Profile | Channel | Speech | Code rate | C/N at 1 % lost frames | C/N at 10 % |
|---|---|---|---|---|---|
| O12 | 12.5 kHz | Opus 7 kbit/s, to 6 kHz | 0.864 | 9.1 dB | 7.8 dB |
| Q12 | 12.5 kHz | Opus 10 kbit/s, to 8 kHz | 0.803 | 9.9 dB | 8.9 dB |
| Q25 | 25 kHz | Opus 16 kbit/s, to 20 kHz | 0.601 | 7.7 dB | 6.7 dB |
| P12 | 12.5 kHz | Opus 8 kbit/s, to 8 kHz | 0.652 | 8.2 dB | 7.1 dB |

For the same transmitter power a wide channel has 3 dB more noise.

## Impairments, Q12

| Case | C/N at 1 % lost frames |
|---|---|
| none | 9.9 dB |
| carrier offset +500 Hz | 10.0 dB |
| carrier offset −800 Hz | 10.0 dB |
| sample clock 30 ppm off | 9.9 dB |
| discriminator inverted | 9.9 dB |
| transmitter cuts the deviation off at 3150 Hz | 10.2 dB |
| transmitter's eight-level deviation 10 % low | 10.7 dB |
| transmitter's eight-level deviation 10 % high | 9.5 dB |

## Impairments, Q25

| Case | C/N at 1 % lost frames |
|---|---|
| none | 7.7 dB |
| carrier offset +900 Hz, sample clock 30 ppm off | 7.7 dB |
| transmitter cuts the deviation off at 6300 Hz | 7.7 dB |
| transmitter's eight-level deviation 10 % low | 8.1 dB |
| transmitter's eight-level deviation 10 % high | 7.5 dB |

## Rayleigh fading

| Profile | Doppler | lost frames at mean C/N 20 dB | 25 dB | 30 dB |
|---|---|---|---|---|
| Q12 | 2 Hz | 7.6 % | 2.8 % | 1.2 % |
| Q12 | 20 Hz | 22.9 % | 10.4 % | 4.3 % |
| Q25 | 2 Hz | 5.1 % | 2.5 % | 0.9 % |
| Q25 | 20 Hz | 10.5 % | 2.5 % | 0.7 % |
| P12 | 2 Hz | 5.9 % | 2.6 % | 1.1 % |
| P12 | 20 Hz | 11.8 % | 3.1 % | 0.7 % |
| O12 | 2 Hz | 6.0 % | 2.6 % | 1.1 % |
| O12 | 20 Hz | 20.2 % | 8.6 % | 3.5 % |

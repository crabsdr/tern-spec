# Voice frames in Rayleigh fading

`tools/fade_sweep.py`, 300 transmissions of 24 voice frames per point, random sampling
offset per transmission. Mean C/N in dB at which 5 % / 1 % of the voice frames are lost.

## No fading (reference)

| Frame layout | one antenna each |
|---|---|
| Range + CRC (rate 0.32) | 3.3 / 3.9 |
| Range, side channel 8 bits (rate 0.25) | 3.2 / 4.1 |
| Voice + CRC (rate 0.50) | 4.7 / 5.7 |
| HD narrow + CRC (rate 0.93) | 8.1 / 9.3 |
| HD narrow, side channel 8 bits (rate 0.86) | 7.9 / 9.1 |
| HD + CRC, 25 kHz (rate 0.61) | 6.6 / 7.7 |

## Doppler 2 Hz

| Frame layout | one antenna each | two receive branches | two transmit antennas, 25 Hz | spread over 4 frames | spread over 8 frames | two transmit antennas, 25 Hz, spread over 4 |
|---|---|---|---|---|---|---|
| Range + CRC (rate 0.32) | 15.6 / 22.3 | 6.8 / 10.8 | 13.0 / 17.3 | 13.5 / 18.3 | 11.9 / 15.5 | 11.8 / 14.7 |
| Range, side channel 8 bits (rate 0.25) | 14.5 / 21.6 | 6.5 / 10.3 | 12.2 / 16.6 | 12.4 / 16.7 | 10.7 / 15.1 | 11.1 / 14.3 |
| Voice + CRC (rate 0.50) | 17.0 / 25.8 | 8.4 / 12.1 | 16.9 / 21.0 | 17.8 / 23.4 | 16.3 / 20.2 | 14.8 / 18.0 |
| HD narrow + CRC (rate 0.93) | 21.1 / > 30 | 11.7 / 15.6 | 28.5 / > 30 | 26.0 / > 30 | 29.0 / > 30 | > 30 / > 30 |
| HD narrow, side channel 8 bits (rate 0.86) | 20.9 / > 30 | 11.3 / 15.9 | 28.2 / > 30 | 26.1 / > 30 | 27.3 / > 30 | 28.7 / > 30 |
| HD + CRC, 25 kHz (rate 0.61) | 19.4 / 28.2 | 10.0 / 13.7 | 21.5 / 27.2 | 21.5 / 27.3 | 20.0 / 24.9 | 19.0 / 22.9 |

## Doppler 20 Hz

| Frame layout | one antenna each | two receive branches | two transmit antennas, 25 Hz | spread over 4 frames | spread over 8 frames | two transmit antennas, 25 Hz, spread over 4 |
|---|---|---|---|---|---|---|
| Range + CRC (rate 0.32) | 12.4 / 16.5 | 5.8 / 8.2 | 12.3 / 16.0 | 9.8 / 12.2 | 9.2 / 11.0 | 9.7 / 12.0 |
| Range, side channel 8 bits (rate 0.25) | 11.7 / 15.7 | 4.9 / 7.5 | 11.6 / 15.4 | 9.1 / 11.6 | 8.6 / 10.4 | 9.1 / 11.8 |
| Voice + CRC (rate 0.50) | 16.4 / 20.4 | 8.1 / 11.0 | 16.1 / 20.1 | 13.8 / 16.5 | 13.1 / 15.3 | 13.6 / 16.5 |
| HD narrow + CRC (rate 0.93) | 29.3 / > 30 | 14.5 / 19.4 | 29.6 / > 30 | > 30 / > 30 | 30.0 / > 30 | > 30 / > 30 |
| HD narrow, side channel 8 bits (rate 0.86) | 27.8 / > 30 | 14.2 / 18.4 | 28.7 / > 30 | 29.0 / > 30 | 28.9 / > 30 | 28.8 / > 30 |
| HD + CRC, 25 kHz (rate 0.61) | 21.4 / 27.2 | 10.9 / 14.9 | 21.0 / 27.1 | 18.6 / 21.6 | 17.3 / 20.8 | 18.1 / 21.7 |

## Doppler 40 Hz

| Frame layout | one antenna each | two receive branches | two transmit antennas, 25 Hz | spread over 4 frames | spread over 8 frames | two transmit antennas, 25 Hz, spread over 4 |
|---|---|---|---|---|---|---|
| Range + CRC (rate 0.32) | 11.4 / 14.8 | 5.0 / 7.1 | 11.6 / 14.7 | 9.3 / 11.5 | 8.7 / 10.4 | 9.4 / 11.7 |
| Range, side channel 8 bits (rate 0.25) | 10.7 / 13.7 | 4.3 / 6.7 | 10.4 / 14.3 | 8.7 / 11.1 | 8.3 / 10.1 | 8.8 / 11.0 |
| Voice + CRC (rate 0.50) | 15.4 / 19.1 | 7.8 / 10.2 | 15.4 / 19.1 | 13.2 / 16.0 | 12.9 / 14.9 | 13.4 / 15.9 |
| HD narrow + CRC (rate 0.93) | 29.7 / > 30 | 16.9 / 25.5 | 29.8 / > 30 | > 30 / > 30 | > 30 / > 30 | > 30 / > 30 |
| HD narrow, side channel 8 bits (rate 0.86) | 28.9 / > 30 | 16.4 / 22.9 | 28.8 / > 30 | 29.0 / > 30 | 28.9 / > 30 | 28.9 / > 30 |
| HD + CRC, 25 kHz (rate 0.61) | 21.4 / 26.5 | 11.1 / 14.8 | 21.5 / 26.5 | 17.7 / 21.2 | 17.3 / 20.2 | 17.8 / 20.7 |

# Texts on a weak and on a fading channel

`tools/text_sweep.py`, 400 texts per point, random sampling offset per transmission. A text has
arrived when all its frames are right and a head or end frame was decoded. C/N in 12.5 kHz, with
fading its mean.

## C/N in dB at which nine of ten texts arrive

"As today": a frame counts when one copy of it decodes. "Added": where no copy decodes, the soft
bits of the copies of a frame, and of the head and end frames, are added, weighted with the inverse
of the noise variance of each frame, and decoded again.

### 40 bytes of text, no fading

| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |
|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 3 | 320 ms | 5.3 | 5.3 | 4.4 | 3.5 |
| DATA spread over 4 (rate 0.48) | 4 | 480 ms | 4.9 | 4.9 | 4.2 | 3.4 |
| 128 bits, spread over 4 (rate 0.39) | 4 | 480 ms | 4.3 | 4.2 | 3.5 | 2.9 |
| 112 bits, spread over 4 (rate 0.34) | 4 | 480 ms | 4.1 | 4.0 | 3.3 | 2.6 |
| 96 bits, spread over 4 (rate 0.30) | 5 | 520 ms | 4.1 | 3.8 | 3.4 | 2.7 |
| 80 bits, spread over 4 (rate 0.25) | 6 | 560 ms | 3.9 | 3.7 | 3.2 | 2.6 |
| 80 bits, not spread (rate 0.25) | 6 | 440 ms | 4.2 | 4.1 | 3.5 | 3.0 |

### 40 bytes of text, fading, 2 Hz

| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |
|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 3 | 320 ms | 18.8 | 18.8 | 11.3 | 10.8 |
| DATA spread over 4 (rate 0.48) | 4 | 480 ms | 16.8 | 16.8 | 10.6 | 7.8 |
| 128 bits, spread over 4 (rate 0.39) | 4 | 480 ms | 15.5 | 15.5 | 8.9 | 7.2 |
| 112 bits, spread over 4 (rate 0.34) | 4 | 480 ms | 14.1 | 14.1 | 8.0 | 6.8 |
| 96 bits, spread over 4 (rate 0.30) | 5 | 520 ms | 13.4 | 13.3 | 9.0 | 7.7 |
| 80 bits, spread over 4 (rate 0.25) | 6 | 560 ms | 13.8 | 13.8 | 8.7 | 7.2 |
| 80 bits, not spread (rate 0.25) | 6 | 440 ms | 19.6 | 19.6 | 11.1 | 10.5 |

### 40 bytes of text, fading, 20 Hz

| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |
|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 3 | 320 ms | 19.1 | 19.0 | 13.4 | 11.9 |
| DATA spread over 4 (rate 0.48) | 4 | 480 ms | 14.7 | 14.7 | 11.9 | 9.5 |
| 128 bits, spread over 4 (rate 0.39) | 4 | 480 ms | 13.0 | 12.9 | 10.1 | 8.1 |
| 112 bits, spread over 4 (rate 0.34) | 4 | 480 ms | 12.8 | 12.8 | 9.2 | 8.0 |
| 96 bits, spread over 4 (rate 0.30) | 5 | 520 ms | 12.2 | 12.0 | 9.3 | 7.8 |
| 80 bits, spread over 4 (rate 0.25) | 6 | 560 ms | 12.9 | 12.8 | 8.6 | 7.3 |
| 80 bits, not spread (rate 0.25) | 6 | 440 ms | 16.1 | 16.0 | 10.7 | 9.8 |

### 160 bytes of text, no fading

| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |
|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 10 | 600 ms | 5.8 | 5.8 | 4.6 | 3.7 |
| DATA spread over 4 (rate 0.48) | 10 | 720 ms | 5.3 | 5.3 | 4.3 | 3.3 |
| 128 bits, spread over 4 (rate 0.39) | 13 | 840 ms | 4.5 | 4.5 | 3.6 | 2.9 |
| 112 bits, spread over 4 (rate 0.34) | 15 | 920 ms | 4.2 | 4.1 | 3.4 | 2.6 |
| 96 bits, spread over 4 (rate 0.30) | 18 | 1040 ms | 4.1 | 4.0 | 3.3 | 2.5 |
| 80 bits, spread over 4 (rate 0.25) | 23 | 1240 ms | 4.1 | 4.0 | 3.3 | 2.6 |
| 80 bits, not spread (rate 0.25) | 23 | 1120 ms | 4.5 | 4.4 | 3.3 | 2.9 |

### 160 bytes of text, fading, 2 Hz

| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |
|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 10 | 600 ms | 24.6 | 24.6 | 14.3 | 13.2 |
| DATA spread over 4 (rate 0.48) | 10 | 720 ms | 19.5 | 19.5 | 13.4 | 10.1 |
| 128 bits, spread over 4 (rate 0.39) | 13 | 840 ms | 18.9 | 18.9 | 11.9 | 9.5 |
| 112 bits, spread over 4 (rate 0.34) | 15 | 920 ms | 18.0 | 18.0 | 11.5 | 9.2 |
| 96 bits, spread over 4 (rate 0.30) | 18 | 1040 ms | 17.6 | 17.6 | 10.7 | 9.1 |
| 80 bits, spread over 4 (rate 0.25) | 23 | 1240 ms | 17.1 | 17.1 | 11.0 | 9.1 |
| 80 bits, not spread (rate 0.25) | 23 | 1120 ms | 23.8 | 23.8 | 13.4 | 12.7 |

### 160 bytes of text, fading, 20 Hz

| Frame | Frames | On the air | Sent once, as today | Sent once, added | Sent twice, as today | Sent twice, added |
|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 10 | 600 ms | 20.2 | 20.2 | 14.6 | 12.8 |
| DATA spread over 4 (rate 0.48) | 10 | 720 ms | 16.4 | 16.4 | 12.4 | 9.6 |
| 128 bits, spread over 4 (rate 0.39) | 13 | 840 ms | 13.9 | 13.8 | 10.4 | 8.1 |
| 112 bits, spread over 4 (rate 0.34) | 15 | 920 ms | 13.3 | 13.3 | 9.7 | 7.5 |
| 96 bits, spread over 4 (rate 0.30) | 18 | 1040 ms | 13.0 | 13.0 | 9.7 | 8.2 |
| 80 bits, spread over 4 (rate 0.25) | 23 | 1240 ms | 12.9 | 12.8 | 9.1 | 7.4 |
| 80 bits, not spread (rate 0.25) | 23 | 1120 ms | 18.1 | 18.1 | 11.1 | 10.1 |

## Share of the texts that arrive, in percent

Sent twice; as today / added.

### 40 bytes of text, no fading

| Frame | 1 dB | 2 dB | 3 dB | 4 dB | 5 dB | 6 dB | 7 dB | 8 dB |
|---|---|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 0 / 0 | 0 / 7 | 7 / 64 | 71 / 97 | 98 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| DATA spread over 4 (rate 0.48) | 0 / 0 | 0 / 14 | 5 / 75 | 79 / 98 | 99 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 128 bits, spread over 4 (rate 0.39) | 0 / 2 | 0 / 41 | 50 / 92 | 98 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 112 bits, spread over 4 (rate 0.34) | 0 / 6 | 1 / 55 | 68 / 96 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 96 bits, spread over 4 (rate 0.30) | 0 / 7 | 4 / 63 | 64 / 95 | 99 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, spread over 4 (rate 0.25) | 0 / 8 | 4 / 66 | 69 / 96 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, not spread (rate 0.25) | 0 / 6 | 4 / 53 | 64 / 91 | 98 / 99 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |

### 40 bytes of text, fading, 2 Hz

| Frame | 3 dB | 6 dB | 9 dB | 12 dB | 15 dB | 18 dB | 21 dB |
|---|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 24 / 32 | 56 / 60 | 77 / 80 | 92 / 94 | 96 / 97 | 100 / 100 | 99 / 100 |
| DATA spread over 4 (rate 0.48) | 24 / 35 | 64 / 80 | 85 / 94 | 93 / 98 | 98 / 100 | 99 / 100 | 100 / 100 |
| 128 bits, spread over 4 (rate 0.39) | 31 / 42 | 73 / 81 | 90 / 96 | 98 / 99 | 99 / 100 | 100 / 100 | 100 / 100 |
| 112 bits, spread over 4 (rate 0.34) | 44 / 53 | 75 / 85 | 94 / 97 | 98 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 96 bits, spread over 4 (rate 0.30) | 36 / 49 | 73 / 83 | 90 / 94 | 99 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, spread over 4 (rate 0.25) | 32 / 44 | 68 / 81 | 91 / 96 | 99 / 100 | 99 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, not spread (rate 0.25) | 26 / 32 | 55 / 59 | 81 / 84 | 92 / 94 | 98 / 99 | 99 / 100 | 100 / 100 |

### 40 bytes of text, fading, 20 Hz

| Frame | 3 dB | 6 dB | 9 dB | 12 dB | 15 dB | 18 dB | 21 dB |
|---|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 0 / 0 | 6 / 19 | 38 / 62 | 81 / 90 | 95 / 98 | 100 / 100 | 100 / 100 |
| DATA spread over 4 (rate 0.48) | 0 / 1 | 4 / 40 | 48 / 86 | 91 / 98 | 99 / 100 | 100 / 100 | 100 / 100 |
| 128 bits, spread over 4 (rate 0.39) | 0 / 3 | 17 / 62 | 78 / 94 | 97 / 99 | 99 / 100 | 100 / 100 | 100 / 100 |
| 112 bits, spread over 4 (rate 0.34) | 0 / 10 | 33 / 67 | 88 / 95 | 99 / 99 | 100 / 100 | 100 / 100 | 100 / 100 |
| 96 bits, spread over 4 (rate 0.30) | 0 / 6 | 35 / 71 | 88 / 95 | 99 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, spread over 4 (rate 0.25) | 0 / 10 | 34 / 70 | 92 / 98 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, not spread (rate 0.25) | 0 / 2 | 21 / 40 | 78 / 86 | 94 / 96 | 98 / 99 | 100 / 100 | 100 / 100 |

### 160 bytes of text, no fading

| Frame | 1 dB | 2 dB | 3 dB | 4 dB | 5 dB | 6 dB | 7 dB | 8 dB |
|---|---|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 0 / 0 | 0 / 1 | 0 / 49 | 42 / 96 | 97 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| DATA spread over 4 (rate 0.48) | 0 / 0 | 0 / 2 | 0 / 74 | 58 / 98 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 128 bits, spread over 4 (rate 0.39) | 0 / 0 | 0 / 34 | 29 / 92 | 97 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 112 bits, spread over 4 (rate 0.34) | 0 / 2 | 0 / 56 | 58 / 97 | 99 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 96 bits, spread over 4 (rate 0.30) | 0 / 1 | 0 / 62 | 68 / 98 | 99 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, spread over 4 (rate 0.25) | 0 / 2 | 1 / 65 | 69 / 96 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, not spread (rate 0.25) | 0 / 1 | 1 / 48 | 62 / 92 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |

### 160 bytes of text, fading, 2 Hz

| Frame | 3 dB | 6 dB | 9 dB | 12 dB | 15 dB | 18 dB | 21 dB |
|---|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 4 / 6 | 25 / 33 | 60 / 68 | 80 / 84 | 92 / 95 | 98 / 99 | 100 / 100 |
| DATA spread over 4 (rate 0.48) | 4 / 14 | 28 / 56 | 60 / 84 | 84 / 96 | 94 / 99 | 98 / 100 | 100 / 100 |
| 128 bits, spread over 4 (rate 0.39) | 4 / 16 | 36 / 62 | 65 / 87 | 90 / 98 | 96 / 100 | 99 / 100 | 100 / 100 |
| 112 bits, spread over 4 (rate 0.34) | 3 / 15 | 34 / 58 | 72 / 88 | 92 / 99 | 99 / 100 | 100 / 100 | 100 / 100 |
| 96 bits, spread over 4 (rate 0.30) | 2 / 13 | 30 / 60 | 74 / 90 | 95 / 98 | 98 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, spread over 4 (rate 0.25) | 2 / 7 | 28 / 54 | 71 / 90 | 94 / 99 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, not spread (rate 0.25) | 0 / 3 | 19 / 25 | 58 / 66 | 82 / 86 | 95 / 97 | 98 / 99 | 100 / 100 |

### 160 bytes of text, fading, 20 Hz

| Frame | 3 dB | 6 dB | 9 dB | 12 dB | 15 dB | 18 dB | 21 dB |
|---|---|---|---|---|---|---|---|
| DATA, as today (rate 0.48) | 0 / 0 | 0 / 3 | 12 / 45 | 60 / 85 | 92 / 97 | 99 / 100 | 100 / 100 |
| DATA spread over 4 (rate 0.48) | 0 / 0 | 0 / 22 | 20 / 85 | 86 / 98 | 99 / 100 | 100 / 100 | 100 / 100 |
| 128 bits, spread over 4 (rate 0.39) | 0 / 0 | 2 / 49 | 56 / 95 | 98 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 112 bits, spread over 4 (rate 0.34) | 0 / 1 | 6 / 59 | 83 / 98 | 98 / 99 | 100 / 100 | 100 / 100 | 100 / 100 |
| 96 bits, spread over 4 (rate 0.30) | 0 / 0 | 11 / 66 | 83 / 94 | 98 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, spread over 4 (rate 0.25) | 0 / 0 | 12 / 68 | 89 / 97 | 100 / 100 | 100 / 100 | 100 / 100 | 100 / 100 |
| 80 bits, not spread (rate 0.25) | 0 / 0 | 4 / 21 | 58 / 79 | 95 / 97 | 99 / 100 | 100 / 100 | 100 / 100 |

## The head alone

Share of the transmissions, in percent, of which a head or end frame was decoded (one copy of
the transmission): one of the three as today / that, or their soft bits added.

| no fading | 1 dB | 2 dB | 3 dB | 4 dB | 5 dB | 6 dB | 7 dB | 8 dB |
|---|---|---|---|---|---|---|---|---|
| head decoded | 0 / 10 | 4 / 48 | 47 / 74 | 90 / 92 | 99 / 99 | 100 / 100 | 100 / 100 | 100 / 100 |

| fading, 2 Hz | 3 dB | 6 dB | 9 dB | 12 dB | 15 dB | 18 dB | 21 dB |
|---|---|---|---|---|---|---|---|
| head decoded | 45 / 49 | 72 / 74 | 92 / 92 | 94 / 94 | 99 / 99 | 99 / 99 | 100 / 100 |

| fading, 20 Hz | 3 dB | 6 dB | 9 dB | 12 dB | 15 dB | 18 dB | 21 dB |
|---|---|---|---|---|---|---|---|
| head decoded | 8 / 15 | 44 / 56 | 79 / 84 | 92 / 93 | 97 / 97 | 98 / 98 | 100 / 100 |

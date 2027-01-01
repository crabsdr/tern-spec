<!-- SPDX-License-Identifier: CC-BY-4.0 -->
# Tern — Digital Voice and Text for Amateur Radio — Air Interface and Protocol Specification

Version 1.0-rc1, 2027-01-01. Status: release candidate 1 of version 1.0.
The four-level air format is that of 0.5 and 0.6 (`version` 3, §5.2); the
frames of eight levels and their profiles are new in 1.0. Both are on the
air between handheld radios and through repeaters.

Copyright © 2026 Dirk Reich (DO1XX). This document is licensed under the
Creative Commons Attribution 4.0 International License (CC BY 4.0,
https://creativecommons.org/licenses/by/4.0/); the text of the licence is
in `LICENSE-SPEC`.

The author holds no patents on Tern and will not assert any. The author
asks no fee and no permission for implementing this specification.

Tern is an open digital voice and text mode for amateur radio. Its signal
is FSK with four or eight levels. A radio built on an SDR produces and receives this signal
directly; the mode is designed so that it also runs on transceivers whose
radio chip offers only an FM modulator and an FM discriminator (no I/Q
access), such as the BK4819 in the Retevis C62. It is not encrypted and
contains no proprietary codecs. Its numbers come from the design scripts
in `tools/design/` and from the channel simulator (Annexes A to D).

## Revision history

| Version | Date | Author | Changes |
|---|---|---|---|
| 0.1 | 2026-11-09 | DO1XX | First draft. |
| 0.2 | 2026-11-09 | DO1XX | Head frame of 160 bits, two mother codes, simulated thresholds. |
| 0.3 | 2026-11-10 | DO1XX | Message delivery in six attempts, relaying with loop protection. |
| 0.4 | 2026-11-11 | DO1XX | New air format, `version` 2: CRC-8 and a side channel of 8 bits in voice frames, one VOICE sync word per profile, DATA fast, data link, repeaters, capability bits. |
| 0.5 | 2026-11-12 | DO1XX | `version` 3: L12 frames without checksum, M17 as companion mode, no automatic choice of the profile, station information, compatibility rules and assigned numbers. |
| 0.6 | 2026-11-13 to 2026-11-20 | DO1XX | Additions under `version` 3: DATA long, rooms, store and forward with taking over, presence at a repeater, repeater report, gateway with a link, via blocks, files. |
| 1.0-rc1 | 2026-12-04 to 2027-01-01 | DO1XX | Frames of eight levels and the profiles P12, Q12 and Q25; speech to everyone, roaming, networks with couplings; the profiles Voice (C12) and HD (O25) withdrawn. Requirement language, conformance, glossary, references, security and regulatory considerations, number assignment; reasons and simulations moved to annexes; no value is provisional. |

Every change is listed in Annex E.

## 1. Overview

### 1.1 What Tern is

- Modulation: FSK with root-raised-cosine shaping, four levels for heads,
  data and the robust speech, eight levels for the speech of higher
  quality (§2); two channel widths: **narrow** (12.5 kHz, 4800 baud) and
  **wide** (25 kHz, 9600 baud).
- Frame: 40 ms, one sync word plus one coded payload. The frame is
  conceptually two 20 ms slots so that a later time-division duplex mode
  can reuse the format (§11).
- Coding: convolutional code with soft-decision Viterbi decoding, QPP
  interleaving, PN9 whitening (§4).
- Voice **profiles** (§6) from L12 (Codec2 1600, code rate 0.23, for the
  weakest links) over P12 and Q12 (Opus, eight levels, 12.5 kHz) to Q25
  (Opus at 16 kbit/s, 25 kHz). The head of every
  transmission is always narrow and robust and names the profile that
  follows (§7); every voice frame names its profile again in its sync
  word. Opus frames carry a checksum, so that a broken one is concealed
  and not played.
- **M17** has the physical layer of the four-level frames and is the
  companion mode (§6.1): a Tern radio offers it in one list with its own
  profiles and hears all of them.
- Services: voice with text alongside, text to all, messages to one station
  with acknowledgement and selective repeat, groups and rooms, presence
  (query, answer, beacon), relaying, a data link that carries bytes between
  two computers, files, and roaming between repeaters (§8–9).
- Repeaters regenerate every frame and mark what they repeat (§10).
- Two physical layers under one protocol: the FSK layer of this document for
  every radio, and a linear layer for radios built on an SDR, which is
  reserved here and specified later (§7.5).
- The operator chooses what to send; a receiver decodes whatever arrives
  (§7.4). Stations still report how well they hear each other (§7.3).

### 1.2 Relation to M17

Tern builds on the physical layer of M17: every transmission starts with
the same 4FSK and the same callsign format, and the profiles with four
levels stay with it. On top of that Tern has its own channel coding, its
own frames and services, and profiles with eight levels (8FSK) in 12.5 and
25 kHz channels. M17 runs alongside as a companion mode (§6.1). The source
code of the reference implementation is newly written.

Shared with M17 [M17] are the narrow modulation with four levels of §2.1
(4FSK at 4800 baud, the deviation, the dibit mapping, the pulse shape,
frames of 40 ms with 192 symbols), the base-40 encoding of callsigns and
the broadcast address (§5.1). Everything above that is Tern's own: the
sync words, the channel coding, the contents of the frames, the
eight-level alphabet, the wide width, the services and the rules of a
repeater. An M17 receiver does not decode a Tern transmission, and a Tern
receiver decodes M17 only through the companion mode. No text
and no table of the M17 specification is part of this document.

### 1.3 Structure of this document

| Layer | Sections | Contents |
|---|---|---|
| Physical layer | §2 | symbols, deviation, pulse shaping, preamble and switch frame |
| Data link layer | §3–§8 | frames and sync words, channel coding, frame contents, voice profiles, the sequence of a transmission, kinds of transmission, channel access |
| Application layer | §9 | messages, texts, groups, presence, data link, rooms, gateway with a link, files, roaming |
| Repeaters | §10 | regeneration, marking, store and forward, report, networks |
| Registries and rules | §12, §13 | constants, compatibility, assigned numbers, number assignment, conformance |

The **air interface** is §2–§6: what a receiver has to know to turn a
signal into the information bits of a frame. A change there is a break in
the sense of §12.1.

**Normative** are §1.4, §2–§10, §12 and §13. **Informative** are the rest
of §1, §11, §14 and §15 except where they use the key words of §1.4, §16.2
and the annexes; inside the normative sections also everything marked
"Note" or "Example", every reason given for a rule, and every reference to
a tool or a result file of the reference implementation (`tools/…`,
`tests/…`).

### 1.4 Conventions

**Requirement levels.** The key words "MUST", "MUST NOT", "REQUIRED",
"SHALL", "SHALL NOT", "SHOULD", "SHOULD NOT", "RECOMMENDED", "NOT
RECOMMENDED", "MAY", and "OPTIONAL" in this document are to be interpreted
as described in BCP 14 [RFC2119] [RFC8174] when, and only when, they appear
in all capitals, as shown here.

A normative section also describes behaviour in plain sentences in the
present tense ("the receiver drops the block"). Where such a sentence says
what a sender puts on the air, or what a receiver, a repeater, a host or a
gateway does with what it receives, it is a requirement of the same force
as MUST for every implementation that takes the role and offers the
function (§13). What a station shows to its operator, how it stores things
and how it is operated are examples unless a key word says otherwise.

**Values.** A value is part of this specification unless it is marked
*recommended*. A value marked *recommended* is implementation-defined: an
implementation chooses it and says in its documentation what it chose, and
the value given here is the one the reference implementation uses. Such
values concern the station itself, its hardware, its site or its licence;
no other station relies on them. A time given as a range and called
random is drawn anew, evenly over the range, every time it is used.

**Notation.**

- Bit and byte order is most significant first, in every field and on the
  air. Integers of more than one byte are sent high byte first; `int8` and
  `int16` are two's complement. Bit 7 of a byte is its most significant
  bit.
- Fields, bits and bytes called reserved are sent as 0 and ignored on
  reception (§12.1).
- Numbers written `0x…` are hexadecimal; generator polynomials of the
  convolutional codes are octal, as is usual for them.
- Callsigns are base-40 (§5.1). Text is UTF-8 [RFC3629].
- Frequencies are in MHz, channel widths in kHz, deviations in Hz, symbol
  rates in baud, bit rates in bit/s. **Narrow** is the channel width of
  12.5 kHz with 4800 baud, **wide** that of 25 kHz with 9600 baud.
- C/N is the carrier-to-noise ratio in a noise bandwidth equal to the
  channel width.
- A name in square brackets, as in [RFC6716], points at §16.

### 1.5 Glossary

| Term | Meaning |
|---|---|
| ack | A transmission of kind 4 that confirms a message, a text for a room or a segment of the data link (§9.1). |
| addition, break | The two kinds of change to this specification (§12.1). |
| air interface | §2–§6: everything a receiver has to know to decode a frame. |
| amateur radio network | An IP network that radio amateurs build and run on links of the amateur service, as HAMNET (44.128.0.0/10); the only kind of network over which repeaters link (§10.11). |
| beacon | A transmission of kind 7, "I am here", with or without station information (§9.4). |
| block | (1) 18 consecutive bytes of the side channel (§5.3). (2) The payload of one DATA frame, numbered by its first byte (§5.4). |
| capabilities | Four bits in every head that say what the sender can receive (§5.2). |
| channel bits | The bits of the payload of a frame after coding: 352 (narrow) or 736 (wide) with four levels, 528 or 1104 with eight (§3.1, §4). |
| companion mode | M17 stream mode, offered and received beside the Tern profiles (§6.1). |
| conference | The repeaters joined by couplings, directly or through others: speech heard at one goes out at all (§10.11). |
| coupling | A join of two repeaters of a network over which speech goes, fixed by their operators or begun by a station for a while (§10.11). |
| DATA, DATA fast, DATA long | The three formats of data frames (§5.4). |
| data link | A pipe for bytes between two stations, in order and complete (§9.5). |
| END | The frame that ends a transmission and repeats its head (§5.5). |
| four levels, eight levels | The two alphabets of the FSK layer: two or three bits a symbol (§2.1). The sync word of a frame says which its payload has. |
| frame | 40 ms on the air: a sync word and a coded payload (§3). |
| FSK layer, linear layer | The two physical layers (§7.5). This document specifies the FSK layer: the signal of §2 with four or eight levels, whatever hardware makes it. |
| gateway | A station that is set up to host rooms and is not a repeater; with a link it works on two channels in turn (§9.6, §9.7). |
| group | A 16-bit number used as a destination (§9.3). |
| head, HEAD | The frame at the start of every transmission: who sends, to whom, what follows (§5.2). Sent twice. |
| held | A flag in an ack: a repeater or a gateway has taken the message over and delivers it (§10.8). |
| hop | One step through a relay; the head counts the hops left (§5.2). |
| host | A station that offers rooms (§9.6). |
| kind | What a transmission is: voice, text, message, ack, … (§8.1). |
| late entry | Locking on a transmission after its head has gone by (§7.2). |
| link | The second channel of a gateway (§9.7). Not the data link. |
| neighbour | A repeater that a repeater names in its beacon as one a station can change to (§9.4 format 6, §9.9). |
| network | Repeaters that exchange transmissions over an amateur radio network (§10.11). |
| number | The transmission number of a sender, 8 bits, one more with every transmission (§5.2). |
| operator | The person who is responsible for a station. |
| origin | The station that first sent a message or a text which another station relays, holds or carries over. |
| profile | A voice format: codec, channel width and code rate (§6). |
| radio | A station with an operator at it, such as a handheld or a mobile transceiver. |
| relay | A station that sends a message or a text again on the same channel for another station (§9.1.1, §9.2). What it sends is a relayed copy. |
| repeater | A station that receives on one frequency and transmits what it regenerates on another (§10). |
| roaming | The change of a moving radio to the repeater it reaches best (§9.9). |
| room | A conversation of many in text, numbered and handed out by a host (§9.6). |
| run | The random byte by which a host marks its current count of room texts (§9.6). |
| segment | One transmission of the data link (§9.5). |
| side channel | One byte in every voice frame; 18 of them form a block (§5.3). |
| soft bit | A receiver's estimate of a channel bit together with how sure it is. |
| station | Anything that transmits under a callsign: a radio, a repeater, a gateway. |
| station information | The DATA frames a beacon may carry (§9.4). |
| switch frame | The training frame before a wide payload (§2.2). |
| sync word | The 16 symbols that open every frame and name its type (§3.2). |
| transmission | Everything from a preamble to the END frame behind it (§7.1). |
| via block | A side channel block that names the repeater where a transmission entered a network (§5.3). |

## 2. Physical layer

This section defines the signal on the air, not the way it is made: a
carrier whose frequency follows the shaped symbols with the deviation of
§2.1. A transmitter MAY produce it with an FM modulator or directly in an
SDR; a receiver MAY take it from an FM discriminator or from I/Q samples.

### 2.1 Symbols and deviation

A frame has four or eight levels; its sync word says which (§3.2). The
preamble, the switch frame, HEAD, END and DATA frames always have four
levels. Eight levels carry the voice frames of the profiles P12, Q12 and
Q25 (§6).

**Four levels**, two bits a symbol:

| Dibit (b1 b0) | Symbol | Narrow deviation | Wide deviation |
|---|---|---|---|
| 0 1 | +3 | +2400 Hz | +4800 Hz |
| 0 0 | +1 | +800 Hz | +1600 Hz |
| 1 0 | −1 | −800 Hz | −1600 Hz |
| 1 1 | −3 | −2400 Hz | −4800 Hz |

The mapping is the M17 mapping; b1 is the sign bit, b0 marks an outer symbol.
Of two consecutive channel bits the first is b1 and the second b0: the bits
0 1 1 1 are the symbols +3 −3.

**Eight levels**, three bits a symbol:

| Tribit (b2 b1 b0) | Symbol | Narrow deviation | Wide deviation |
|---|---|---|---|
| 0 1 0 | +7 | +2730 Hz | +5460 Hz |
| 0 1 1 | +5 | +1950 Hz | +3900 Hz |
| 0 0 1 | +3 | +1170 Hz | +2340 Hz |
| 0 0 0 | +1 | +390 Hz | +780 Hz |
| 1 0 0 | −1 | −390 Hz | −780 Hz |
| 1 0 1 | −3 | −1170 Hz | −2340 Hz |
| 1 1 1 | −5 | −1950 Hz | −3900 Hz |
| 1 1 0 | −7 | −2730 Hz | −5460 Hz |

Of three consecutive channel bits the first is b2, then b1, then b0. b2 is
the sign bit, as b1 is with four levels; b1 b0 give the magnitude in Gray
order, so that neighbouring levels differ in one bit: the bits 0 1 0 1 1 0
are the symbols +7 −7. The symbols of the two alphabets are not the same
frequencies: a symbol unit is 800 Hz with four levels and 390 Hz with
eight (narrow). The RMS deviation of both is the same, 1.79 kHz narrow;
the outer symbols of eight levels lie 330 Hz (narrow) and 660 Hz (wide)
beyond those of four levels.

Positive symbol = higher frequency. A receiver MUST also accept the inverted
polarity (some radios invert the discriminator); it decides from the sync
word (§3.2).

| Parameter | Narrow | Wide |
|---|---|---|
| Symbol rate | 4800 baud | 9600 baud |
| Pulse shaping | RRC, α = 0.5, span 8 symbols (TX and RX each) | same |
| Symbols per frame | 192 | 384 |
| Gross bit rate, four levels | 9600 bit/s | 19 200 bit/s |
| Gross bit rate, eight levels | 14 400 bit/s | 28 800 bit/s |
| Symbol +1, four levels | 800 Hz | 1600 Hz |
| Symbol +1, eight levels | 390 Hz | 780 Hz |
| Occupied bandwidth (99 %), both alphabets | ≤ 11 kHz | ≤ 22 kHz |

A transmitter MUST keep 99 % of its power within the occupied bandwidth
of the table. Note: the ideal signal of this section has 99 % of its
power in about 9 kHz (narrow) and 18 kHz (wide), with four and with eight
levels (Annex B).

Sample rate inside the reference implementation: 48 kHz (10 and 5 samples
per symbol).

### 2.2 Preamble and switch frame

- **Preamble:** alternating +3, −3, +3, … of the four-level alphabet at
  the **narrow** rate for 80 ms (384 symbols). It trains the receiver's timing, level and DC estimates.
  A sender MAY make it longer in steps of 40 ms, without an upper limit;
  a receiver MUST take any length. A transmission without voice frames
  SHOULD have a longer preamble where the receivers it is meant for need
  one: 240 ms (*recommended*) for radios with an FM chip, whose receiver
  needs about 190 ms after a carrier comes up. A packet has no side
  channel that repeats the head.
- **Switch frame:** when the transmission continues wide (the profile
  Q25), a frame of 40 ms (384 symbols) alternating +3, −3, +3, … of the
  four-level alphabet at the **wide** rate, beginning with +3 and ending
  with −3, follows the second head frame (§7.1). It gives
  the receiver time to widen its IF filter and trains the
  wide demodulator. It is always one frame long.

## 3. Frame

### 3.1 Layout

```
sync (16 symbols) | payload: 176 symbols (narrow) or 368 symbols (wide)

payload bits      | narrow | wide
four levels       |   352  |  736
eight levels      |   528  | 1104
```

The sync word uses the outer symbols of the alphabet of its frame: bit 1 →
+3 and bit 0 → −3 in a frame of four levels, +7 and −7 in a frame of eight
levels; one symbol for each bit of the 16-bit word, its most significant
bit first. It is not coded, interleaved or whitened. The receiver takes
the frame timing, the symbol level (deviation) and the DC offset (carrier
offset) from it.

### 3.2 Sync words

Generated by `tools/design/sync_search.py`: balanced, pairwise Hamming
distance ≥ 6 including inversions, distance ≥ 6 to the preamble pattern,
cross-correlation ≤ 8 (aperiodic, at every shift). Eleven words are all
that keep these limits: nine of the table below and the two withdrawn
ones. The word of P12 keeps the distances and has a cross-correlation of
9.

| Frame type | Sync word | Bits |
|---|---|---|
| HEAD | `0x88F9` | 1000 1000 1111 1001 |
| VOICE, profile 0 (L12) | `0x894F` | 1000 1001 0100 1111 |
| DATA | `0x93D4` | 1001 0011 1101 0100 |
| END | `0xA19D` | 1010 0001 1001 1101 |
| VOICE, profile 2 (O12) | `0xC68B` | 1100 0110 1000 1011 |
| DATA fast | `0x87B2` | 1000 0111 1011 0010 |
| DATA long | `0xF8A1` | 1111 1000 1010 0001 |
| VOICE, profile 3 (Q12), eight levels | `0xCB70` | 1100 1011 0111 0000 |
| VOICE, profile 5 (Q25), eight levels, wide | `0xC725` | 1100 0111 0010 0101 |
| VOICE, profile 6 (P12), eight levels | `0xF12C` | 1111 0001 0010 1100 |

The words `0xDA8C` and `0xF4C8` were those of the profiles 4 (HD) and 1
(Voice) of earlier versions. They are withdrawn and not assigned again
(§12.2).

A VOICE sync word names the profile of its frame and with it the number
of levels of the payload, so a receiver that missed the head can decode
from the first frame it locks on (§7.2).

A receiver SHOULD arm its sync hunt when it sees the preamble (32
alternating symbols, normalised correlation ≥ 0.7) and then lock on a sync
word with at most 1 bit error whose amplitude is at least half the
preamble's; without a preamble (late entry) it needs an error-free sync word
with normalised correlation ≥ 0.75. These measures are taken on the output
of the receive filter (§2.1), one sample for each symbol, without removing
the mean. The normalised correlation is the magnitude of the sum of the
samples, each with the sign its symbol has in the pattern, divided by the
sum of their magnitudes. The amplitude of a sync word is the magnitude of
that sum divided by 16; the amplitude of the preamble is the mean magnitude
of its 32 samples at the sampling instant where it is largest. A bit of
the sync word is the sign of its sample against the mean of the 16
samples. The first frame after a lock MUST be delivered only after the
sync word behind it has been found, by the rule for a locked receiver
that follows, so that a false lock never produces a frame: a lock whose
first frame has no sync word behind it is dropped, whatever that frame
is. The frames after the first need none behind them: the second HEAD
frame before a switch frame, the END frame and the last frame before the
sync is lost are delivered all the same. The first sync decides the
polarity for the rest of the transmission. Once locked, a receiver SHOULD
take a sync word at its place in the frame grid when it has at most 2 bit
errors, a normalised correlation ≥ 0.45 and the polarity of the lock.
Where it finds none behind a VOICE frame, a frame is there all the same:
the receiver SHOULD decode it as a VOICE frame of the same profile, and
that frame counts as delivered (§4 step 5, §6). Behind a DATA frame of
any format it SHOULD do the same, with one exception. An END frame is
coded as a frame of the format DATA is and has its CRC-16 over the same
18 bytes (§5.2, §5.4): without its sync word it decodes as a DATA frame
with a good checksum. A frame of the format DATA that is decoded without
its sync word therefore MUST be taken as the END frame when its fields
are those of the head of the transmission, `quality` aside, and MUST NOT
be taken at all when the receiver has decoded no HEAD frame of the
transmission; with any other content it is a DATA frame. Behind a HEAD
frame nothing is decoded without a sync word. The END frame or three
frames in a row whose sync word is not found end the transmission (§5.5);
the third of them is not decoded. The END
word is used in both channel widths, the HEAD word in narrow frames only
(§5.2); the word of Q25 appears in wide frames only.

The clocks of two radios are not locked: a symbol centre lies anywhere
between two samples of the receiver. The reference receiver finds the
sampling instant of every frame to a fraction of a sample (the instant at
which the symbols lie farthest from their mean) and interpolates. On whole
samples of 48 kHz a wide frame loses up to half its margin at the
decision thresholds (`tools/tern_sim --delay 0.5`: noise variance 0.088
against 0.012 at C/N 20 dB; 0.015 with interpolation).

## 4. Channel coding

Applied per frame, in this order on the transmitter; the receiver undoes it
in reverse with soft bits (int8, positive = 1).

1. **Information bits** of the frame (§5), then **8 tail bits** = 0. The
   fields are packed in the order of their table, each most significant
   bit first, with nothing between them.
2. **Convolutional code**, constraint length 9, state starts at 0, one
   of two mother codes (Annex A gives the reasons for them):
   - **rate 1/3**, generators 0557, 0663, 0711 (octal), when
     9 · (information bits + 8) ≤ 4 · n, with n of step 3, that is up to a
     code rate of 4/9;
   - **rate 1/2**, generators 0561 and 0753 (octal), for every other frame.

   The table of §4.1 names the code of every frame type. The encoder is a
   register of 9 bits. Every input bit is shifted in at bit 0, so that bit
   k of the register holds the bit that came k steps earlier. With the input
   bit in the register, an output bit is the parity of the register masked
   with a generator. As
   polynomials in the delay D: 0561 is 1 + D⁴ + D⁵ + D⁶ + D⁸ and 0753 is
   1 + D + D³ + D⁵ + D⁶ + D⁷ + D⁸; 0557 is 1 + D + D² + D³ + D⁵ + D⁶ + D⁸,
   0663 is 1 + D + D⁴ + D⁵ + D⁷ + D⁸ and 0711 is 1 + D³ + D⁶ + D⁷ + D⁸.
   Per input bit the output bits follow in generator order, as listed here.
   Check: a single 1 followed by eight zeros gives 11 01 00 01 10 11 11 01
   11 at rate 1/2 and 111 110 100 101 010 110 101 011 111 at rate 1/3.
   Both codes share one 256-state Viterbi decoder; only the output table
   differs.
3. **Rate matching** to the n payload bits of the frame (§3.1): 352
   (narrow) or 736 (wide) with four levels, 528 or 1104 with eight. With N mother
   coded bits: if N > n, D = N − n bits are **punctured**; coded bit i
   (from 0) is dropped when ⌊(i+1)·D/N⌋ ≠ ⌊i·D/N⌋, so the dropped bits are
   spread evenly. If N < n, the first n − N coded bits are **repeated** at
   the end; the receiver adds their soft values. n − N > N does not occur.
4. **Interleaving**, quadratic permutation polynomial over n bits: the bit at
   position i goes to π(i) = (f1·i + f2·i²) mod n, that is
   out[π(i)] = in[i].
   n = 352: f1 = 139, f2 = 176 (minimum spread 28); π(1) = 315, π(2) = 278.
   n = 736: f1 = 65, f2 = 368 (minimum spread 48); π(1) = 433, π(2) = 130.
   n = 528: f1 = 59, f2 = 264 (minimum spread 36); π(1) = 323, π(2) = 118.
   n = 1104: f1 = 97, f2 = 552 (minimum spread 72); π(1) = 649, π(2) = 194.
   The minimum spread is the least |i − j| + |π(i) − π(j)| over the pairs
   with |i − j| ≤ 16 (`tools/design/qpp_search.py`).
5. **Spreading over frames**, voice frames of the profile L12 and
   DATA long frames (§5.4, for which read "DATA long frame" below) only: the
   bit at position i of voice frame k travels in VOICE frame k + (i mod 4)
   of the transmission, at the same position; k counts the VOICE (DATA
   long) frames of the transmission from 0, whatever their block numbers.
   Positions that no voice frame fills, in the first three frames and in
   the three frames after the last one, carry the bit 0 at this stage, and
   step 6 whitens them like every other position. The sender therefore ends
   an L12 transmission with three more VOICE frames: m voice frames
   are m + 3 frames on the air, and a transmission without a voice frame
   has none. The receiver gathers the soft bits of a voice
   frame from four consecutive VOICE frames and decodes it when the fourth
   has arrived; a VOICE frame it missed gives zeros. A voice frame (DATA
   long frame) whose fourth frame is not delivered is not decoded (§6).
   Speech is 120 ms late.
   The spreading turns one faded frame into a quarter of four code words,
   which the code of rate 0.23 repairs (Annex C).
6. **Whitening:** XOR with the PN9 sequence x⁹ + x⁵ + 1, register preset to
   0x1FF before the first channel bit of every frame; the sync word is not
   whitened and does not advance the register. For every bit the output is bit 0 of
   the register; then the register is shifted one place towards bit 0, and
   the new bit, bit 0 XOR bit 5 of the register before the shift, enters at
   bit 8. First 16 output bits:
   `1111111110000111`.

Soft bits at the receiver: the de-whitening flips the sign of a soft bit
where the PN9 bit is 1; punctured positions are filled with 0 (no
information); the soft values of repeated positions are added after
deinterleaving, before the decoder.

### 4.1 Stages of the coding chain

The steps above turn the information bits of a frame into symbols. The
stages between them have names, so that an implementation can be compared
with another one stage by stage; the test vectors (§13.6) use them.

| Stage | Name | Bits | What it is |
|---|---|---|---|
| 0 | info | K | the fields of the frame as §5 lists them, first field first, each most significant bit first, without the tail |
| 1 | info_tail | K + 8 | stage 0 followed by 8 zero bits (step 1) |
| 2 | coded | N = 2 · (K + 8) or 3 · (K + 8) | output of the mother code (step 2) |
| 3 | matched | n | after puncturing or repetition (step 3) |
| 4 | interleaved | n | after the permutation (step 4) |
| 5 | air | n | after the spreading over frames (step 5): the bits of one frame on the air before whitening; equal to stage 4 in every frame that is not spread |
| 6 | whitened | n | after the XOR with PN9 (step 6): the channel bits |
| 7 | symbols | n / 2 or n / 3 | the channel bits in pairs (four levels: b1, b0) or in threes (eight levels: b2, b1, b0), in this order (§2.1) |

n is the number of payload bits of the frame (§3.1). On the air the 16 symbols
of the sync word come first, its most significant bit first (§3.1), then
the symbols of stage 7 in their order.

What the steps 2 and 3 give for every frame type:

| Frame | Width, levels | n | K | K + 8 | Mother code | N | Rate matching | Spread |
|---|---|---|---|---|---|---|---|---|
| HEAD | narrow, 4 | 352 | 160 | 168 | 1/2 | 336 | the first 16 bits repeated | no |
| END | narrow, 4 | 352 | 160 | 168 | 1/2 | 336 | the first 16 bits repeated | no |
| END | wide, 4 | 736 | 160 | 168 | 1/3 | 504 | the first 232 bits repeated | no |
| VOICE, L12 | narrow, 4 | 352 | 72 | 80 | 1/3 | 240 | the first 112 bits repeated | 4 frames |
| VOICE, O12 | narrow, 4 | 352 | 296 | 304 | 1/2 | 608 | 256 bits punctured | no |
| VOICE, P12 | narrow, 8 | 528 | 336 | 344 | 1/2 | 688 | 160 bits punctured | no |
| VOICE, Q12 | narrow, 8 | 528 | 416 | 424 | 1/2 | 848 | 320 bits punctured | no |
| VOICE, Q25 | wide, 8 | 1104 | 656 | 664 | 1/2 | 1328 | 224 bits punctured | no |
| DATA | narrow, 4 | 352 | 160 | 168 | 1/2 | 336 | the first 16 bits repeated | no |
| DATA fast | narrow, 4 | 352 | 280 | 288 | 1/2 | 576 | 224 bits punctured | no |
| DATA long | narrow, 4 | 352 | 96 | 104 | 1/3 | 312 | the first 40 bits repeated | 4 frames |

Note: the tables of §5.3 and §6 count the 8 tail bits of a voice frame in
("information bits including side channel, CRC and tail"): they give K + 8.
The tables of §5.2 and §5.4 give K itself; the code rates named there are
(K + 8) / n.

### 4.2 CRC

**CRC-16** (head, data and side channel blocks): CRC-16/CCITT-FALSE,
polynomial 0x1021, initial value 0xFFFF, no reflection, no final XOR, over
the bytes named in each field table, sent high byte first. Note: over the
nine ASCII bytes `123456789` it gives 0x29B1 [CRC-CAT].

**CRC-8** (voice frames of every profile but L12, §5.3): polynomial x⁸ + x⁴ + x + 1 (0x13), initial value
0xFF, no reflection, no final XOR, over the side channel byte and the codec
payload. Chosen by `tools/design/crc8_search.py`: it sees every error burst
of up to 8 bits and every odd number of wrong bits in these profiles. Of
the frames a failing decoder delivers, one in 256 passes. Note: over the
nine ASCII bytes `123456789` it gives 0x34.

## 5. Frame contents

### 5.1 Callsigns and addresses (48 bits)

Base-40 as in M17: alphabet `" ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/."`
(index 0 = space), up to 9 characters, the first character is the least
significant digit: the value is the sum of index(cᵢ) · 40ⁱ, with i = 0 for
the first character, sent as 6 bytes, the most significant first. Example:
`QA1AAA` is `0x000006433939`. A sender uses the characters of the alphabet
only and sends small letters as capitals. Values above 40⁹ − 1 are
addresses:

| Value | Meaning |
|---|---|
| `0xFFFFFFFFFFFF` | everyone, called group 0 (§9.3) |
| `0xFFFF0000gggg` | group `gggg` (1 … 65534), §9.3 |
| `0xFFFF00000000`, `0xFFFF0000FFFF` | reserved |
| others ≥ 40⁹ | reserved |

### 5.2 Head frame (HEAD sync), 160 information bits

| Field | Bits | Content |
|---|---|---|
| src | 48 | sender callsign |
| dst | 48 | destination callsign or address |
| version | 4 | 3 |
| kind | 4 | §8.1 |
| profile | 4 | voice: profile of the frames that follow (§6); kinds with DATA frames: their format, 0 DATA, 1 DATA fast, 2 DATA long (§5.4); a beacon without frames addressed to a repeater: how often the radio reports (§9.4, presence at a repeater); otherwise 0 |
| flags | 8 | bit 7 relay wanted, bits 6–5 hops left (0–3), bit 4 relayed copy, bit 3 ack wanted, bit 2 repeated (set by a repeater, §10), bit 1 held (in an ack of a repeater that took a message over, §10.8), bit 0 reserved 0 |
| number | 8 | transmission number of the sender, +1 per transmission |
| count | 8 | number of blocks in the DATA frames that follow (0 for voice); the three extra frames of DATA long (§4 step 5) are not counted |
| quality | 8 | how the sender heard `dst` last (§7.3); 0xFF unknown |
| capabilities | 4 | what the sender can receive: bit 0 the linear layer (§7.5), bit 1 the wide width (25 kHz), bit 2 40 kHz, bit 3 frames of eight levels: those of the narrow width, and with bit 1 those of the wide width (§2.1) |
| CRC-16 | 16 | over the 18 bytes above |

Example: the head of a voice transmission in the profile L12 from
`QA1AAA` to everyone (§9.3), flags 0, number 7, count 0, quality 0xFF
(no station is addressed), capabilities 10 (the wide width and eight
levels), is the 20 bytes

```
00 00 06 43 39 39 FF FF FF FF FF FF 31 00 00 70 0F FA 4A 5A
```

`0x31` is version 3 and kind 1; the 4 bits of `profile` shift the fields
behind it by half a byte; `0x4A5A` is the CRC-16.

The head frame MUST always be sent in the **narrow** format and twice, bit
for bit the same (§7.1). A sender MUST NOT name a DATA format in `profile`
that the frames behind the head do not have. The receiver MAY add the soft
bits of both copies before decoding.
A receiver MUST ignore transmissions whose version it does not know and
treat the channel as busy for as long as it finds their sync words or their
carrier (§8.4).

### 5.3 Voice frame (VOICE sync of the profile)

| Field | Bits |
|---|---|
| side channel | 8 |
| codec payload | profile dependent (§6) |
| CRC-8 | 8, over the side channel byte and the codec payload (§4.2); not in the profile L12 |
| tail | 8 |

A frame whose checksum fails is handed to the codec as lost (§6) and its
side channel byte MUST be treated as missing. The checksum decides nothing
else: it MUST NOT mute the receiver or end a reception (§7.2).

L12 frames carry no checksum. Codec2 at 1600 bit/s degrades gently
with wrong bits, a checksum of eight bits would be a tenth of the 80 bits
of the frame (§6), and a frame that is
muted is heard as a gap where a frame with a wrong bit is heard as a rough
syllable. Every side channel byte of an L12
frame MUST be taken; the checksum of the block sorts out the wrong
ones.

**Side channel.** The side channel bytes of consecutive voice frames form a
byte stream, cut into **blocks** of 18 bytes: type (1), content (15),
CRC-16 over the 16 bytes before it. The first voice frame of a transmission
carries the first byte of a block, so block k travels in voice frames 18·k
to 18·k + 17 (720 ms). A block with a missing byte or a bad CRC MUST be
dropped, the voice goes on. A receiver that joined late does not know where
blocks begin: it MUST check the last 18 bytes after every frame and take the
first block whose CRC is good as the grid. It SHOULD do so as soon as it
has 18 bytes in a row and again with every further byte, and begin anew
behind a good block and behind a missing byte. In the profile L12
the grid counts voice frames (code words, §4 step 5), not frames on the
air.

| Block type | Content (15 bytes) |
|---|---|
| 0 head | src (6), dst (6), version·16 + kind (1), flags (1), number (1) |
| 1 text | text number·16 + segment (1), total length in bytes (1), 13 bytes of UTF-8 text, zero padded |
| 2 via | entry repeater (6), network name (8, ASCII, zero padded), hops (1) |
| 3–255 | reserved |

At least every third block MUST be a head block (late entry: the callsign
within 2.9 s; the profile needs no block, §3.2). Text segments MUST be sent
round robin between them; without text every block is a head block or, at
a repeater in a network, a via block (below). The first block of a
transmission MUST be a head block. While a text is set, a block MUST be a
head block when the two blocks before it were none, and a text block
otherwise: where no via block is sent, two text blocks follow every head
block. A text of no bytes is no text. The segments go out
in rising order, and behind the last one segment 0 again. A new text,
and a text set where none was set, begins with segment 0; a text that grows goes on with the segment behind
the one sent last, or with segment 0 where there is none. A text that is
set, changed or taken away inside a transmission counts from the next
block that begins. A new
text number replaces the previous text; a growing text (typing while
talking) keeps its number and sends the new segments with the new total
length. Segment s (from 0) carries the bytes 13·s to 13·s + 12 of the
text. A text has at most 208 bytes, 16 segments; a receiver MUST drop a
text block that names a longer one. Text moves at up to 12 bytes per
second: a text block carries 13 bytes in 720 ms, and at most two blocks in
three are text blocks.

**Via.** Repeaters MAY be joined into a network over an amateur radio
network (§10.11). A
repeater that sends a transmission it did not hear itself but got from the
network MUST put **via blocks** into the side channel, in the places this
paragraph names and where no text fills them: the callsign of the
repeater where the transmission entered the network, the name of the
network and how many repeaters it passed on the way (1 for a direct
neighbour). A via block takes the place of a head block where no text is
due: it MUST NOT be the first block, it follows a head block, and it is
sent in the blocks 1, 4, 7, … of the transmission at most, so that at least
every third block stays a head block. While text segments fill the blocks
between the head blocks, no via block is sent; without text every one of
the blocks 1, 4, 7, … that follows a head block is a via block. Only a
repeater sends via blocks; the entry repeater itself MUST NOT send any, and
radios MUST NOT either. A radio shows the station together with the entry
repeater ("DL1ABC via DB0XYZ"); a radio that does not know the block MUST
drop it like any unknown block (§12.1).

Versions up to 0.3 spent 32 bits of every voice frame on the side channel
and had no checksum. The 24 bits saved pay for the checksum and lower the
code rate of every profile (§6).

### 5.4 Data frames, narrow only

| | DATA (DATA sync) | DATA fast (DATA fast sync) | DATA long (DATA long sync) |
|---|---|---|---|
| block | 8 bits, 0 … count − 1 | 8 bits, 0 … count − 1 | 8 bits, 0 … count − 1 |
| payload | 17 bytes | 32 bytes | 9 bytes |
| CRC-16 | over the bytes above | over the bytes above | over the bytes above |
| Information bits | 160 | 280 | 96 |
| Code rate | 0.48 | 0.82 | 0.30 |
| Spread over frames (§4 step 5) | no | no | 4 |

The last block is zero padded. Packet-mode transmissions (text, messages,
answers, repeat requests, data link) MUST use narrow frames only, in all
channel settings. The head names the format of the frames that follow
(`profile`, §5.2); all DATA frames of a transmission MUST have the same
format.

**Text and messages MUST use DATA long**, always: it has the mother code
and the spreading of the L12 voice frame, and nine of ten texts
arrive at a mean C/N 5 to 7 dB lower in fading than with DATA
(`tools/text_sweep.py`, `tools/results/text_sweep.md`). Its sender MUST end
the frames with three more DATA long frames (§4 step 5); a transmission of
m blocks is m + 3 frames long. Answers, station information and repeat
requests MUST use DATA: one to three frames that spreading would only make
longer. The data link (§9.5) chooses. Every receiver MUST take all three.

A transmission carries at most 255 · 17 = 4335 bytes in DATA,
255 · 32 = 8160 bytes in DATA fast and 255 · 9 = 2295 bytes in DATA long;
implementations MUST accept messages of at least 1024 bytes.

### 5.5 End frame (END sync)

Same content as the head frame, sent once, `quality` updated to the
latest estimate. The END frame always has four levels. It is narrow in
every transmission that is not speech, with or without DATA frames, and
behind the profiles of the narrow width; behind Q25 it is wide, also when
no voice frame was sent. A wide END frame has 168 bits with the tail in
736 channel bits: by §4 step 2 it has the rate-1/3 mother code (§4.1),
while the narrow END frame is coded as the head is. After the END
frame the transmitter MUST drop the carrier within one frame. A receiver
that does not find the sync word of 3 frames in a row MUST treat the
transmission as ended (§3.2).

## 6. Voice profiles

| ID | Name | Width | Levels | Codec | Codec bits / 40 ms | Info bits incl. side, CRC, tail | Code rate | Spread (§4 step 5) |
|---|---|---|---|---|---|---|---|---|
| 0 | L12 | narrow | 4 | Codec2 1600 (1 frame of 40 ms) | 64 | 80 (no CRC) | 0.227 | 4 frames |
| 2 | O12 | narrow | 4 | Opus, hard CBR 7 kbit/s, 40 ms | 280 | 304 | 0.864 | no |
| 6 | P12 | narrow | 8 | Opus, hard CBR 8 kbit/s, 40 ms | 320 | 344 | 0.652 | no |
| 3 | Q12 | narrow | 8 | Opus, hard CBR 10 kbit/s, 40 ms | 400 | 424 | 0.803 | no |
| 5 | Q25 | wide | 8 | Opus, hard CBR 16 kbit/s, 40 ms | 640 | 664 | 0.601 | no |
| 1, 4 | withdrawn (were Voice, C12, and HD, O25); not assigned again | | | | | | | |
| 7 | reserved, FSK layer | | | | | | | |
| 8–15 | reserved, linear layer (§7.5) | | | | | | | |

A profile has no other name than its short one, which is what a radio
shows: a letter and the channel width in kHz, rounded down.

- **L**, long range: Codec2 at its lowest rate under the strongest code,
  spread over four frames. It reaches farthest and holds in fading.
- **P**: Opus under a strong code. The third bit of a symbol is spent on
  the code, not on the speech: speech to 8 kHz at less signal than O12
  needs, and it holds better in fading (Annexes B and C).
- **Q**, quality: Opus at the highest rate the width carries with eight
  levels. Q12 is for stations with a good path that stand still, as its
  code is weak in fading; Q25 has a code that holds.
- **O**: Opus with four levels, speech to 6 kHz. O12 is the Opus profile
  of hardware that cannot send or receive eight levels, such as an FM
  transceiver at its data connector. Its code is too weak for fading.

The name O40 is kept for Opus in a 40 kHz channel of the linear layer
(§7.5); it has no number yet. The profiles
Voice (C12) and HD (O25) of earlier versions are withdrawn: a station MUST
NOT send them, and a receiver treats a head that names one as a head with
a profile it does not know (§7.2).

Codec2 frames MUST be transmitted as `codec2_encode` delivers them. Opus
packets MUST be transmitted whole including the TOC byte, encoded with
`OPUS_SET_VBR(0)`, `OPUS_SET_BITRATE` as listed, frame size 40 ms and DTX
off; the reference encoder further uses `OPUS_APPLICATION_VOIP` and FEC
off. Encoder complexity is an implementation choice. The bandwidth of the
speech is the encoder's matter: it goes by the rate, which it counts from
the bytes of a packet, and by the sample rate it is fed. Note: the encoder
of [LIBOPUS] codes mediumband, speech to 6 kHz, at 7 kbit/s, and wideband,
speech to 8 kHz, from 8 kbit/s on in frames of 40 ms; this is why O12 and
P12 have their rates. At the 16 kbit/s of Q25 it codes speech to 8 kHz
from an audio path of 16 kHz and to 20 kHz from one of 48 kHz. These
limits are those of that encoder, not of the Opus format. The TOC byte of
every packet says which bandwidth it has; a decoder needs no setting and
MUST decode every bandwidth.

A frame the demodulator did not deliver SHOULD be concealed: Codec2 —
repeat the last frame once, then silence; Opus — call the decoder with a
NULL packet (built-in concealment). A frame whose checksum fails: a NULL
packet as well, and the decoder MUST NOT be given the broken packet, which
drives the decoder to full scale and spoils the good frames after it. L12
has no checksum: every frame is played. An L12 voice frame counts as not
delivered when the fourth VOICE frame, which completes it, is not
delivered; a frame missed among the first three gives zeros (§4 step 5),
and the voice frame is played as decoded.

### 6.1 M17 as companion mode

With four levels Tern's narrow physical layer is that of M17: 4FSK at
4800 baud with the same deviation, symbol mapping and pulse shape, in
frames of 40 ms (§2). A
Tern radio therefore SHOULD also speak **M17 stream mode** (voice, Codec2
3200) exactly as the M17 specification defines it, and offers it in one
list with its own profiles:

| Shown | Mode | For |
|---|---|---|
| L12 | Tern | the weakest links |
| P12 | Tern | everyday use: speech to 8 kHz under a strong code |
| Q12 | Tern | the best speech in 12.5 kHz, for a good path |
| M17 | M17 stream mode | every M17 radio and repeater |
| Q25 | Tern | the best speech, in 25 kHz |
| O12 | Tern | stations whose hardware has four levels only |

M17 is not a Tern profile: it has no profile number, no Tern head, no side
channel and none of the services of §8–9. Text beside speech, messages and
the data link need a Tern profile.

**Receiving both.** A receiver that has the companion mode MUST hunt the
sync words of both modes at the same time and decode what it finds. M17 sync
words (the LSF, STREAM, PACKET and BERT words of [M17]) are 8
symbols long, Tern's 16, and most Tern words contain a pattern within one
symbol of an M17 word; the VOICE word of L12 and the DATA word contain the
M17 BERT word exactly (`tools/design/m17_sync_check.py`; words that keep
a distance of 3 do not exist, of 2 only with worse autocorrelation).
Hence: where a Tern word fits, the frame MUST be treated as a Tern frame;
and a receiver locked to Tern MUST track only Tern words until the
transmission ends; one locked to M17 tracks M17 words and lets go where a
Tern word fits. Eight symbols alone match noise and payload far too
often, so an M17 word MUST open a reception only in company: an LSF word
right behind a preamble, or (late entry) a word with the words one and two
frames before it; every one of them whole, with symbols of like magnitude
(`tests/test_modem.c`: a minute of noise opens nothing). The M17 LSF and
STREAM words are each other's inverse, so the
polarity of an M17 transmission cannot be read from its sync word: the
receiver MUST start from the polarity that is set for its hardware
(whether its discriminator inverts, §2.1) and correct it on the first M17
transmission it hears from the start: the word behind a preamble is always
the LSF word. *Open:* whether M17 radios of
other makers open on Tern transmissions is not measured.

## 7. Transmission

### 7.1 Sequence

```
preamble (narrow, four levels, 80 ms)
HEAD (narrow, four levels)
HEAD (narrow, four levels)
[switch frame (wide, 40 ms)]      only when the profile is wide (Q25)
payload frames …                  VOICE in the width and with the levels
                                  of the profile, or DATA
[3 VOICE or DATA long frames]     only where the frames are spread (§4 step 5)
END                               four levels, wide behind Q25, else narrow
```

The voice frames of P12 and Q12 follow the second HEAD frame at once, in
the frame grid: symbol rate and filter stay, and no training field comes
before the eight levels.

Burst kinds (ack, query, beacon, repeat request) have no payload frames or
only DATA frames; the shortest transmission is preamble + 2 HEAD + END =
200 ms.

### 7.2 Receiver rules

- Idle receivers MUST listen **narrow**. Every transmission starts narrow,
  so no sensitivity is lost.
- **Eight levels.** A receiver that receives frames of eight levels
  (capability bit 3, §5.2) knows them by their sync word and demodulates
  the payload with the eight-level alphabet; timing, level and DC come
  from the sync word as with four levels. Note: the mean of 176 symbols of
  eight levels misses the DC by a third of a symbol unit; the reference
  receiver fits DC and level again through the samples and their
  decisions, which is worth 1.5 dB for Q12 (Annex B). A receiver without
  eight levels treats P12, Q12 and Q25 as profiles it does not know
  (below).
- After decoding a HEAD whose profile is wide, a receiver that receives
  the wide width with eight levels (capability bits 1 and 3, §5.2) MUST
  switch its IF filter to
  25 kHz during the second HEAD or the switch frame and demodulate at
  9600 baud until END, or until the hunt for a lost sync is over (below),
  then return to narrow. A receiver that finds no wide frame within 500 ms
  (*recommended*) after the head returns to narrow as well. This rule and
  those on a wide transmission below (late entry, sync lost) hold for
  such a receiver only.
- **Late entry.** A receiver that locks on a VOICE frame without a head
  knows the profile from the sync word. It MUST play the audio from the
  first frame the demodulator delivers (the first frame after a lock is
  delivered only when the sync word behind it has been found, §3.2) and
  SHOULD show the callsign
  when the first head block of the side channel arrives. In a profile
  that is spread (§4 step 5) it SHOULD decode from the fourth VOICE frame
  in a row on, one voice frame with every further frame. A receiver
  that listens narrow does not enter a wide transmission late; one that
  listens in both widths at once does (a repeater, §10.1).
- **The audio MUST stay open** from the first voice frame until END or until
  the demodulator loses sync (§3.2). A failed checksum conceals one frame
  (§6) and nothing more.
- **Sync lost in a wide transmission.** The receiver MUST stay wide and
  hunt for a wide sync word for as long as the carrier is there (RSSI above
  the busy threshold), at most 2 s (*recommended*); the VOICE word names
  the profile again, the side channel the callsign. Only then it returns
  to narrow. A receiver that went back to narrow at once would lose the
  rest of the transmission, since no head follows.
- A receiver that has the companion mode MUST hunt M17 sync words
  alongside (§6.1).
- Frames with an unknown sync word, kind, profile or version MUST be
  ignored; the transmission MUST still be treated as channel busy.
- **Speech in a profile the receiver does not know**, or cannot receive,
  or that is withdrawn (§6). The head tells who transmits, and the
  receiver shows it. The voice frames it cannot read: it
  loses the sync three frames behind the head and hunts on inside the
  transmission, where a piece of payload looks like a sync word now and
  then, and about once in two minutes of speech twice in a row, so that a
  frame is delivered (`tools/design/unknown_profile.c`,
  `tools/design/results/unknown_profile.txt`). Until that transmission is
  over the receiver therefore MUST NOT hand a VOICE frame to a codec. It
  is over when the receiver decodes a head or an END frame, or when the
  carrier is gone. A receiver that does not see the carrier (the reference
  receiver) takes VOICE frames again with the third in a row of one
  profile, each behind a sync word it found (*recommended*): a late entry
  into the next transmission then costs two frames.
- A station that hears a transmission with its own callsign as `src` and
  the `repeated` flag set hears itself through a repeater: it MUST NOT
  play or show anything (§10).

### 7.3 Quality byte

| Bits | Content |
|---|---|
| 7–6 | width heard: 0 narrow, 1 wide, 2–3 reserved |
| 5–0 | estimated carrier-to-noise ratio in dB in the receiver's IF bandwidth, 0–62 clipped; 63 unknown |

The estimate is derived from the soft-bit statistics and the Viterbi path
metric, calibrated in the channel simulator (`tools/tern_sim`) so that the
value matches the simulator's C/N within ±1 dB. The report refers to the
last transmission heard from `dst`.

### 7.4 Choice of the profile

The operator chooses what the radio sends: one of the profiles it has, or
M17 (§6.1). There is no automatic choice; version 0.4 had one, driven by
the quality reports, and it is gone. A receiver MUST decode every profile
it can, whatever its own setting.

The quality byte (§7.3) and the capability bits (§5.2) are still sent:
they tell the operator how the other station hears them, and whether it
receives eight levels and the wide width. Speech goes to everyone
(§9.3): a radio SHOULD warn its operator who sends a profile that a
station heard on the channel in the last 10 minutes does not receive by
its capabilities.

### 7.5 Two physical layers

Radios built on an SDR with a linear transmitter can do what an FM chip
cannot: coherent modulation, two transmit and two receive antennas, the
Alamouti space-time code. What an FM discriminator receives cannot carry
that. Tern therefore has two physical layers under the same frames, heads,
services and codecs:

| | FSK layer | Linear layer |
|---|---|---|
| Modulation | FSK with four or eight levels, constant envelope (§2) | PSK or QAM with pilots, always Alamouti coded |
| Receiver | discriminator | coherent |
| Widths | 12.5 and 25 kHz | 12.5, 25 and 40 kHz |
| Radios | FM chip and SDR | SDR only |
| Profile numbers | 0–7 | 8–15 |
| Status | this document | reserved; a chapter of its own after simulation |

Fixed in this version, so that both kinds of radio stay one network:

- **Every transmission MUST start the same way:** preamble and two HEAD
  frames of four levels in the narrow width (§7.1). The payload follows in
  the layer and width of its profile; where the width or the layer
  changes, a training field of the new format comes first, and the switch
  frame of Q25 is the first case of this rule. Every
  radio thus learns who transmits, to whom and in which profile, also when
  it cannot decode the payload, shows the transmission and keeps off the
  channel.
- **Capabilities** (§5.2) MUST travel in every head and be kept in the
  heard list.
- **Choice of the layer:** by the operator (§7.4). Speech goes to
  everyone (§9.3): a radio MUST offer a linear profile only when every
  station heard on the channel in the last 10 minutes receives the linear
  layer.
- A linear profile MUST carry the codec frames of its FSK counterpart
  wherever the bits allow, so that a repeater can pass a transmission from
  one layer to the other without decoding the speech.

An SDR radio MAY use its two branches in the FSK layer as well, with nothing
changed for the other station: two receive branches added in phase before
the discriminator, and two transmit antennas carrying the same signal with
a slowly turning phase between them (Annex C).

## 8. Link layer

### 8.1 Kinds of transmission

| Kind | Name | Payload | Direction |
|---|---|---|---|
| 0 | not used and not assigned (§12.2) | | |
| 1 | Voice | VOICE frames | to everyone (§9.3) |
| 2 | Text | DATA long frames (§5.4), UTF-8, ends at the first zero byte | to a group or everyone |
| 3 | Message | DATA long frames (§5.4), UTF-8, ends at the first zero byte | to one station, ack wanted |
| 4 | Ack | none | to the sender of a message, same number |
| 5 | Query | none | "who is there?", to everyone or one station |
| 6 | Answer | 1 DATA frame (§8.2) | to the asking station, same number |
| 7 | Beacon | none, or 1–3 DATA frames of station information (§9.4) | "I am here", to everyone; without frames also to a repeater (§9.4) |
| 8 | Repeat request | 1–2 DATA frames (§8.3) | to the sender of a message or data segment, same number |
| 9 | Data | DATA or DATA fast frames, bytes (§9.5) | to one station with ack wanted; without it also to a group or everyone |
| 10 | Room text | DATA long frames (§9.6) | to the host of a room, ack wanted |
| 11 | Room copy | DATA long frames (§9.6) | from the host to the group of the room |
| 12 | Room request | 1 DATA frame (§9.6) | to the host of a room |
| 13 | Repeater report | 1 DATA frame (§8.5) | from a repeater to the station it has just repeated |
| 14–15 | reserved | | |

### 8.2 Answer payload (17 bytes)

| Byte | Content |
|---|---|
| 0 | format, 1 |
| 1 | quality byte of the query as heard |
| 2 | RSSI of the query, int8 dBm |
| 3–4 | carrier offset of the query, int16 Hz |
| 5 | battery %, 255 unknown |
| 6 | implementation of the answering station (§12.3), 0 not told |
| 7 | hardware it runs on (§12.3), 0 not told |
| 8–9 | release of that implementation, uint16, high byte first; 0 not told or not a release |
| 10 | services: bit 0 the station takes files (§9.8); bits 1–7 reserved, 0 |
| 11–16 | reserved, 0 |

Bytes 6–9 say what is answering: which software, on which hardware, in
which release. The release is a number that grows with every release an
implementation hands out; a build that is not a release (a test, a
developer's build) sends 0. It is written `r47`, with implementation and
hardware by their names of §12.3, for example "OpenRTX r47, C62". The
version of this specification is not repeated here: it is in every head
(§5.2). A station shows what it learns with the entry of its heard list
(§9.4); nothing in the protocol depends on these bytes.

### 8.3 Repeat request payload

Byte 0: format 1. Bytes 1–16 are a bitmap of missing blocks: block k is
bit k mod 8 of byte 1 + ⌊k / 8⌋, bit 0 being the least significant bit of a
byte, and the bit is set when the block is missing. One frame names the
blocks 0–127. For a transmission of more than 128 blocks a second frame
follows: its byte 0 is the format again, and block k is bit k mod 8 of its
byte 1 + ⌊(k − 128) / 8⌋. Example: when only block 9 is missing, byte 2 is
0x02 and the other bytes of the bitmap are 0.

### 8.4 Channel access

Every transmission except voice keyed by hand MUST wait for a free
channel: 300 ms without Tern sync and RSSI below the busy threshold
(*recommended* −95 dBm), then a random back-off of 0–15 slots of 100 ms,
drawn again every time the channel becomes free. After 30 s without a free
channel the item MUST be dropped and SHOULD be reported as not sent. What
the paragraphs below exempt from the 300 ms or the back-off MUST be
dropped after 30 s of waiting all the same. Hand-keyed voice is exempt;
the radio only shows "busy". A station whose receiver gives no RSSI tests
for Tern sync alone.

**Sent by hand.** A message, a text, a text for a room or a query that the
operator has just sent MAY go out on its first attempt without the back-off: there is nothing
that would make two operators press at the same instant. It MUST still wait
for the 300 ms, because a station that has just transmitted or received is
turning round. On a channel that has been quiet it goes out at once. Its
repeats MUST take the full channel access, and so does the copy a host
hands out by itself (kind 11, §9.6).

**Acks and repeat requests** are exempt from the 300 ms and the back-off:
an ack (kind 4) and a repeat request (kind 8), also the ack by which a
relay tells the origin that its copy has arrived (§9.1.1 step 5), MUST be
sent *T_ack* after the end of the transmission they answer, as soon as the
channel is not busy. They are short and expected, and every other station
is still inside its 300 ms.

**Relays.** A relayed copy (§9.1.1 step 3, §9.2) and the ack a relay
passes on in place of its copy (§9.1.1 step 2) MUST wait T_relay and then
for a free channel of 300 ms, without the back-off: T_relay is their
random delay.

**The answer to a query** (kind 6) takes the full channel access, not
before the time §9.4 names.

### 8.5 Repeater report payload (17 bytes)

What a repeater tells a station about the transmission it has just repeated
(§10.10):

| Byte | Content |
|---|---|
| 0 | format, 1 |
| 1 | quality byte (§7.3) of the transmission as the repeater heard it, over its whole length |
| 2 | level at the repeater's input, int8 dBm; 127 unknown |
| 3–4 | carrier offset, int16 Hz |
| 5–6 | frames of the transmission, uint16, high byte first |
| 7–8 | of them with a wrong checksum |
| 9–10 | frames the repeater did not have and filled in |
| 11–12 | frames it had only through another receiver of its own; 0 where it has none |
| 13 | number of the transmission reported (§5.2) |
| 14 | its kind (bits 7–4) and profile (bits 3–0) |
| 15–16 | reserved, 0 |

The counters stop at 65535. A repeater report that is not appended to a
transmission MUST go out as soon as the channel is not busy, without the
300 ms and the back-off of §8.4.

## 9. Transport and services

### 9.1 Message with acknowledgement

1. The sender MUST transmit kind 3 with `ack wanted`, number n, `count` DATA
   long frames (§5.4). This is attempt 1.
2. A receiver with all blocks correct MUST answer kind 4 (number n) after
   *T_ack* (100–500 ms, random). With missing blocks it
   MUST answer kind 8 with the bitmap instead and keep the blocks it has.
3. On kind 8 the sender MUST repeat only the listed blocks (kind 3, same
   number, the head's `count` unchanged, the DATA long frames carry their
   original block numbers). The repeat is the next attempt and counts as
   one: step 5
   applies to it, and after it the sender waits as after every attempt
   (step 4).
4. Without an answer within *T_retry* (2–3 s, random, counted
   from the end of the transmission) the sender MUST repeat the whole
   message.
5. **Attempts 1–3 MUST be direct. Attempts 4–6 MUST set `relay wanted` with
   one hop left** and wait *T_retry_relay* (8–10 s, random)
   for the answer, because it can come through a relay (§9.1.1). After
   attempt 6 the sender MUST NOT send the message again; it is reported
   as "not delivered". A station MAY be
   configured not to ask for relays; it then stops after attempt 3.
6. The receiver MUST recognise a copy by origin and number (a relayed copy
   names its origin, §9.1.1), show the message once and acknowledge every
   copy.
7. Messages can overtake each other on the way: a repeater holds one (§10.8)
   and the next arrives directly. A receiver MAY therefore show
   messages of one origin that arrived shortly after each other in the
   order of their numbers. Numbers far apart tell nothing: the count is
   shared with all other transmissions and starts anywhere when a station
   is switched on.

A receiver that misses the head frames of a transmission MUST keep its DATA
frames and assign them when the END frame arrives, which repeats the
head. For a message to it with an ack wanted it MUST NOT: two
transmissions that overlapped, both heads lost, leave blocks of both that
might fill the one whose END comes. It MUST ask for all blocks (kind 8)
instead, and a relayed copy whose first block names no station MUST be
dropped. DATA frames that no head claims by the end of the transmission MUST
be dropped, and so are those the receiver kept for longer than 1 s after the
last of them without hearing the END frame: they are of a transmission
it lost, and MUST NOT be taken for the blocks of a later one of which it
hears only the END frame. A receiver that leaves the channel (§9.7) MUST
drop them at once. Blocks taken this way that do not complete the
transmission might be of another one that overlapped it: the receiver MUST
drop them and ask for all blocks (kind 8), never only for the rest.

### 9.1.1 Relaying a message

A station R with relaying enabled (off by default: an automatically
relaying station is an unattended station under most licences) that
received all blocks of a kind 3 message with `relay wanted` and hops left
> 0, addressed to another station D and not sent by itself, acts as relay:

1. R MUST wait *T_relay* (0.8–2.5 s, random; longer than
   T_ack so that D's own ack comes first) and then for a free channel
   (300 ms, no further back-off).
2. While it waits:
   - R hears **D's ack** to the sender for this number: D has the message,
     only its ack did not get through. R MUST NOT send a copy; after a new
     T_relay it MUST pass the ack on (step 5), unless it hears another
     relay doing so first.
   - R hears **another relay's copy** of the same origin and number: R
     MUST drop its own.
   - R hears D's repeat request or a new attempt of the sender for this
     number: R MUST start T_relay again.
3. R MUST send the **relayed copy**: kind 3, src = R, dst = D, its own
   number m, `relayed copy` and `ack wanted` set, hops left − 1. The payload
   starts with 7 bytes naming the origin — callsign (6 bytes, the 48-bit
   value of §5.1) and the origin's number n (1 byte) — followed by the
   message. R MUST make at most 2 attempts (T_retry) and serve repeat
   requests for its copy; after that it gives up silently.
4. D shows the message as coming from the origin "via R" and MUST answer R
   (kind 4 to R, number m).
5. R MUST tell the origin: kind 4, src = R, dst = origin, number n, `relayed
   copy` set, sent as an ack is (§8.4), T_ack after D's ack. The origin
   reports "delivered via R".

**Loop protection.** A relayed copy carries one hop less than the
transmission it copies; with the one hop of §9.1 it is never relayed
again. For future multi-hop use every station with relaying enabled MUST
keep the last 32 pairs (origin, number) it relayed, for 10 minutes, and
MUST NOT relay a relayed copy of a known pair. A station MUST NOT relay a
message it originated or one addressed to itself.

### 9.2 Text to all and relaying

Kind 2 to everyone or a group. With `relay wanted` and hops left > 0, a
station with relaying enabled (off by default: an automatically relaying
station is an unattended station under most licences) MUST re-send the text
with hops − 1, `relayed copy` set, src = its own callsign, and the original
src and number in the first 7 bytes of the payload (callsign 6, number 1),
after T_relay and a free channel as in §9.1.1; it MUST drop its copy when
it hears another relay's copy first. Texts MUST NOT be acknowledged. Instead
the sender MUST transmit every text **twice**, with the same number: the
second copy 1–2 s (random) after the first, with the full channel access.
A relay MUST pass a text on once, however many copies it hears, and
whatever group it is addressed to, joined by the relay or not. Receivers
MUST show a text once (origin and number). The loop
protection of §9.1.1 applies. A station that hears a relayed copy of its
own text MUST NOT show it as received; it MAY mark its text as passed on
by that relay.

### 9.3 Groups and speech

A group is a 16-bit number carried in `dst` (§5.1). Group 0 is everyone;
its address is `0xFFFFFFFFFFFF`, not `0xFFFF00000000`, which is reserved.
Every room is a group (§9.6). Radios keep a list of joined groups; text
and presence for other groups are shown dimmed or hidden (implementation
choice) but MUST always count as channel busy.

**Speech** (kind 1) MUST be addressed to everyone. A radio SHOULD play all
speech it receives on its channel, whatever its `dst`, as on FM, and show
who speaks and through which repeater (via blocks, §5.3). There is no
speech to a room or to a station: speech goes from one repeater to another
only over a coupling of the two (§10.11), and a station asks for one with a
command (§10.7). M17 (§6.1) has its own addresses.

**Text** goes where the operator chooses: to everyone (§9.2), to a room
(§9.6) or to a station (§9.1). A radio SHOULD offer as rooms those the
repeater it listens to names in its beacon (format 3, §9.4) and those its
operator has joined. Whether a room of a repeater goes into its network is
the repeater's setting (§10.11) and not on the air: a radio shows the
rooms of the beacon alike. The room named as the repeater itself is always
local.

### 9.4 Presence

- **Beacon** (kind 7) with the quality byte 0xFF: "this station is here".
  Off by default. A radio MAY be set to send one when it is switched on, or
  when it comes into range of a repeater: it hears the repeater's beacon
  after not having heard it for 15 minutes. It then MUST wait 2 to 10 s,
  drawn at random, and for a free channel, so that the radios that heard the
  same beacon do not answer it together; and it MUST NOT send more than one
  such beacon in 15 minutes. That limit is for this beacon alone: a beacon
  at a fixed interval remains possible, default off, and the beacon of a
  radio that format 2 names and the reports of presence (both below) keep
  their own times.
- **Presence at a repeater.** A radio MAY be set to tell a repeater
  regularly that it is in reach (default off). It MUST do so only where the
  repeater's beacon carries bit 3 of byte 13 of the station information:
  such a repeater does not repeat what follows. While the radio hears the
  beacons of that repeater on its channel, it MUST send a plain beacon
  (kind 7, no frames) addressed to the repeater's callsign about once a
  minute, or less often by rule 8. The rules keep these short transmissions
  out of the way of speech and of each other:
  1. *Not into speech.* The radio MUST wait until 10 s have passed without
     a voice transmission on the channel, its own included, and until it
     has heard a beacon of the repeater after that.
  2. *A slot behind the beacon.* It then MUST wait a time drawn at random
     from 0.5 to 8 s after the end of that beacon and take the channel by
     §8.4.
  3. *About a minute.* The next one is due 60 s after the last, shifted by
     up to 10 s either way, drawn anew every time, and MUST go out behind
     the first beacon of the repeater heard from then on, by rules 1 and 2.
     Radios that started together drift apart.
  4. *New on the channel.* A radio that has come to the channel, or was
     switched on, MUST answer the first beacon it hears there that does
     not come within 10 s of speech on the channel (rule 1), by rule 2
     with 2 to 10 s.
  5. *Who speaks is there.* Every transmission of the radio on the channel
     counts as its presence: the minute MUST begin again with it.
  6. *Out of reach.* After 3 minutes without a beacon of the repeater the
     radio MUST stop, and begin by rule 4 when it hears one again.
  7. *No more power than it takes.* The reports MUST go out with the lowest
     power that reaches the repeater, found as this rule says, and MUST NOT
     go out with more than the operator has set. A step is one of the power
     settings the radio has. The radio MUST begin with its lowest power and
     read the list of stations in reach in the repeater's beacon (format 4,
     below), which says how the repeater hears each of them. When the
     radio's callsign has not been named within one full turn of the list
     after a report (the stations in all, two to a beacon that carries the
     list, and at least 30 s), the report did not arrive and the next one
     MUST go out one step higher. Named with less than 10 dB, the next MUST
     go out one step higher; named with 20 dB or more three times in a row,
     one step lower (both thresholds *recommended*). Named without a value
     (C/N 63, §7.3), the report arrived: the power stays, and the three in
     a row begin anew. Speech and everything else the operator sends MUST
     keep the power the operator has set.
  8. *Less often.* A radio MAY report less often, to save its battery. It
     MUST say how often in the `profile` field of the head of its report: 0
     about every minute, 1 every 2, 2 every 5, 3 every 10, 4 every 15
     minutes; any other value counts as 0. The times of rule 3 grow with it:
     the interval, shifted by up to a sixth of it either way. The times of
     the other rules stay as they are.

  The repeater MUST count a station as present for three intervals of its
  reports after it heard one, and for 3 minutes after any other
  transmission of the station or where the report names no interval.
- **Station information.** A beacon MAY carry one DATA frame (`count` 1):

  | Byte | Content |
  |---|---|
  | 0 | format, 1 |
  | 1–4 | time, seconds since 1970-01-01 00:00 UTC; 0 unknown |
  | 5–10 | Maidenhead locator, 6 characters, spaces when unknown |
  | 11 | what a repeater repeats: bit 0 L12, bit 1 M17, bit 2 O12, bit 4 Q12, bit 5 Q25, bit 6 P12; bit 3 is withdrawn (it was O25), sent as 0 and not read; bit 7 reserved, 0 |
  | 12 | stations heard in the last 10 minutes; 255 means 255 or more |
  | 13 | bit 0: the sender holds messages for stations (§10.8) · bit 1: the sender hosts rooms (§9.6) · bit 2: the sender is a repeater that listens with the repeater shift of its band (§10.7) · bit 3: the sender is a repeater that counts who is in reach (presence at a repeater, below) · bit 4: the sender is a host that takes a text written for another station (§9.6 format 2, §9.7) · bit 5: the sender is a gateway with a link, on this channel part of the time only (§9.7) |
  | 14 | local time of the sender: 0 unknown, else bit 7 set and bits 0–6 = quarter hours ahead of UTC plus 48 (UTC−12:00 is 0, UTC is 48, UTC+1:00 is 52, UTC+14:00 is 104) |
  | 15 | the period of the beacons of a schedule (§9.9), in units of 10 s, 1–255; 0: the sender keeps none |
  | 16 | their offset: a beacon of the schedule begins when the time since 1970-01-01 00:00 UTC, taken modulo the period, is this many units of 100 ms, 0–99; 255: no schedule |

  A repeater that holds messages (§10.8) MAY add a second DATA frame
  (`count` 2) that names for whom:

  | Byte | Content |
  |---|---|
  | 0 | format, 2 |
  | 1–6 | callsign of a station with messages waiting |
  | 7–12 | a second one; all zero: none |
  | 13 | stations with messages waiting in all; with more than two the repeater names them in turn |
  | 14–16 | reserved, 0 |

  A repeater that counts who is in reach (bit 3 of byte 13) MUST add, in
  turn with the other frames and while a station is in reach, a frame
  that names them and says how it hears them:

  | Byte | Content |
  |---|---|
  | 0 | format, 4 |
  | 1–6 | callsign of a station in reach |
  | 7 | how the repeater heard it last (§7.3); C/N 63 where it has no value yet |
  | 8–13 | a second one; all zero: none |
  | 14 | how the repeater heard the second; 0xFF and not read where there is none |
  | 15 | stations in reach in all; 255 means 255 or more |
  | 16 | reserved, 0 |

  With more than two it MUST name them in turn from beacon to beacon, the
  one it has not named for the longest time first. A radio shows them as
  the stations in reach of that repeater and finds in its own entry how it
  is heard there, without asking; rule 7 of the presence at a repeater
  works with it. The radio SHOULD drop a station the repeater has not
  named for three turns of its list (*recommended*). A repeater with more
  frames than a beacon holds MUST send those behind the first in turn.

  A repeater MAY add a short notice for the radios in reach, such as
  "Serial DO1XX" while a station uses its data link (§9.5), or a word of
  its operator:

  | Byte | Content |
  |---|---|
  | 0 | format, 5 |
  | 1 | how long the notice holds, in units of 10 s, 1–255; 0: the notice is withdrawn |
  | 2–16 | text, UTF-8, at most 15 bytes, filled up with zeros |

  1. *Holds from when it is heard.* A radio MUST keep the notice for the
     time of byte 1 from the beacon that carried it, and drop it then, or
     at once on a notice with byte 1 = 0. A newer notice of the same
     repeater takes the place of the older. The radio keeps the notice of
     the repeater it listens to; it SHOULD show it as a line of its own,
     never in the place of what its operator chose to see there, unless
     the operator chose to see the repeater's notices there.
  2. *Text.* The sender MUST cut the text only between whole characters
     and MUST NOT send control characters (0x00–0x1F, 0x7F) in it. The
     text ends at the first zero byte. A receiver SHOULD show a control
     character as a space and drop a character cut off at the end; a
     character it cannot draw it MAY show as a box or a question mark.
  3. *In turn.* The notice takes its turn with the other frames behind the
     first (formats 2, 3, 4). While it holds, the repeater MUST send it in
     at least every second beacon, before the other frames where their
     turn would leave it out twice in a row, and make it hold beyond the
     next beacon that will carry it. A repeater that withdraws a notice
     MUST send it with byte 1 = 0 in the next two beacons that carry a
     notice; a radio that
     misses them drops it when its time is over.

  A repeater MAY name its **neighbours**, the repeaters a station in its
  reach can change to (§9.9), one in a frame of format 6, up to eight in
  turn with the other frames:

  | Byte | Content |
  |---|---|
  | 0 | format, 6 |
  | 1 | bit 7: the neighbour belongs to the network of the sender (§10.11) · bit 6: reserved, 0 · bits 5–3: place of this neighbour in the list, 0–7 · bits 2–0: neighbours in the list, less one |
  | 2–7 | callsign of the neighbour (§5.1) |
  | 8–10 | its output frequency in units of 100 Hz, uint24 (438.400 MHz is 4 384 000) |
  | 11 | its shift: its input lies this many units of 100 kHz from its output, int8 (−76 for 7.6 MHz below); 0 simplex; −128 unknown |
  | 12 | the offset of its beacons, as byte 16 of format 1; 255 none or unknown. A neighbour has an offset here only where its period is that of the sender (byte 15 of format 1); for another period the sender names 255 |
  | 13 | what it repeats, as byte 11 of format 1 |
  | 14 | its balance: how much better, in dB, stations hear it than it hears them, int8; 127 unknown. The neighbour measures it on heads addressed to it whose quality byte is known (§5.2: how the station heard it, as reports of presence carry it): the mean of that C/N less the C/N the neighbour measured on the same transmission, over the last 16 such heads (*recommended*) |
  | 15–16 | its locator, four characters as ((L1 · 18 + L2) · 10 + D1) · 10 + D2, with L the letter from A = 0 to R = 17 and D the digit, uint16 (JO43 is 17 643); 0xFFFF unknown |

  The repeater names only repeaters whose callsign and frequencies it has
  from its operator or from the repeaters themselves over its network, and
  SHOULD name those its stations change to most, at most eight.

  A station MAY name the rooms it follows in a frame of format 7 of its
  beacon, alone or behind the frame of format 1; a repeater in a network
  uses it (§10.11):

  | Byte | Content |
  |---|---|
  | 0 | format, 7 |
  | 1–16 | up to eight group numbers of rooms (§9.6), uint16 each, high byte first; 0: none |

  A beacon with a frame of format 7 addressed to a repeater is a report of
  presence as well (presence at a repeater, above), one that names no
  interval: its `profile` field is the format of its DATA frames (§5.2).

  A radio that reads its own callsign in the list of format 2 says so and
  MAY send a beacon (kind 7), after a random 1 to 5 s and at most once in
  2 minutes: the repeater hears it and delivers at once. The frames stand on
  their own: a radio uses the first without the second and the other way
  round. A host of rooms MUST add a frame of format 3 that names one of its
  rooms (§9.6); a station that offers no room at the moment is no host: it
  leaves bit 1 of byte 13 clear and adds no such frame. A repeater MAY add
  a notice, format 5. The frames behind the first MAY come in any order
  and are told apart by their format byte; a beacon carries at most three
  frames, the first among them. The list names callsigns, never places in
  one repeater's store, so that it can speak for a network of repeaters
  later.

  A repeater MUST send it with its beacon (§10.7). A repeater that keeps a
  schedule of beacons (bytes 15–16) SHOULD send its beacon at those times
  while its output is free; where it is not, the beacon of that time is
  left out. A radio MAY set its
  clock by it and shows the rest. Where byte 14 tells the local time, a
  radio shows the time of day with it: the repeater knows the time zone of
  the place and its summer time, a radio without a calendar does not.
- **Query / Answer** as in §8.1–8.2; every station MUST answer a query to
  everyone or to itself unless answering is disabled, not before 500 ms after
  the end of the query, then via channel access (§8.4).
- **Heard list:** every decoded head updates an entry (callsign, age, RSSI,
  quality we measured, quality they reported for us, capabilities, last
  kind); an answer adds what answered (implementation, hardware, release,
  §8.2).
- A station that hears its own callsign as `src` SHOULD report "duplicate
  callsign" to the user.

### 9.5 Data link

A pipe for bytes between two stations: what a computer sends into the data
port of one radio comes out of the data port of the other, in order,
complete and once, or the link reports that it is broken. The bytes mean
nothing to Tern. How a radio offers the port (serial line over USB, a
network socket) is its own matter.

**Segment.** The sender cuts the stream into segments. A segment is one
transmission of kind 9 with `ack wanted` to one station, of DATA or DATA
fast frames (§5.4). Its payload starts with three bytes:

| Byte | Content |
|---|---|
| 0 | bits 7–4 port: 0 the radio's data port, 1 files (§9.8), 2–15 for applications; bits 3–1 reserved 0; bit 0 `first`: the sender has just opened the link or given up a segment |
| 1 | sequence number of the segment, +1 per new segment, modulo 256, counted per destination and port |
| 2 | padding: bytes at the end of the last frame that are not data |

**Sender.** A segment MUST be sent when *S_max* frames are full or the
computer has paused for *T_fill*. The sender MUST NOT have more than one
segment under way at a time. It MUST be delivered as a message is (§9.1
steps 1–4 and 6): ack (kind 4) when all blocks arrived, repeat request
(kind 8) for missing blocks, a repeat of the whole segment after T_retry
without an answer; the copies MUST keep `number` and the sequence number.
After 6 attempts the link is broken: the segment MUST be dropped, the
computer is told, and the next segment MUST set `first`. The data link
MUST NOT be relayed (§9.1.1) in this version; through a repeater (§10) it
works as every transmission does.

**Receiver.** A complete segment MUST be acknowledged and delivered to the
port. A copy of the segment delivered last from that station on that port
(same `number` and sequence number: the ack was lost) MUST be acknowledged
again and MUST NOT be delivered. The sequence number tells the receiver
whether segments are missing in between, which happens only after the
sender gave one up; it then MUST deliver what comes and MAY tell its
computer. A segment with `first` set begins the count anew: the receiver
does not compare its sequence number with the one it expected, and MAY
tell its computer that the link was opened anew. A station that does not
serve the port answers nothing, and neither does one whose port is tied to
another station: the sender MUST NOT be told "delivered" for bytes that go
nowhere. The sender's link breaks after its attempts, as with a station
out of reach.

**Turnaround.** The next segment of a running link follows the ack as an
ack does (§8.4), T_ack after it and without the 300 ms and the back-off,
for at most *N_run* segments in a row; then
the sender MUST take the full channel access once, so that other stations
get the channel. The other direction is a link of its own with its own
numbers; a station with data to send MUST take the channel access after the
ack it has just sent.

**Frame format.** The sender SHOULD use DATA fast when the last quality
report from the other station is at least T_fast + 1 dB, otherwise DATA,
and DATA while it has no report yet (T_fast is 9.0 dB, *recommended*;
Annex B): lost frames are repeated one by one, so the fast frames pay
from just above their threshold. From the third attempt of a segment on:
DATA. A sender that had to repeat more than a quarter of the frames of a
segment SHOULD send its next 8 segments in DATA (*recommended*); in fast
fading the robust frames carry more even at a mean C/N of 25 dB.

**Datagrams.** Kind 9 without `ack wanted`, to one station, a group or
everyone, carries bytes without a promise: a complete segment MUST be
delivered once (origin and number, kept for 10 minutes as the pairs of
§9.1.1), the sender sends it once and the receiver asks for no repeat,
the order is that of arrival. The three payload bytes are the same; the
sequence number counts on, in one count for all datagrams of the station,
and `first` has no meaning.

A radio SHOULD hold off its computer (hardware or software flow control)
while a segment waits. Annex D gives the throughput of the data link.

### 9.6 Rooms

A room is a conversation of many, as a channel is in IRC. Rooms exist where
a **host** offers them: a repeater, or a gateway, which is any station that
is set up to host (a handheld radio put on a hill does). A text for a room
goes to the host and is acknowledged like a message; the host numbers it
and hands it out to the room. So a writer always learns whether the text is
in the room, every radio in reach of the host sees the same room, and a
radio that missed a text sees it from the numbers and asks for it. Without
a host in reach there are no rooms: stations then write to each other
(§9.1).

**Names and groups.** A room has a name of 1 to 12 characters out of `a`–`z`,
`0`–`9` and `-`; capital letters are written small. A room is a group
(§9.3): its number is the CRC-16 of §4.2 over the name, with 0 replaced by
1 and 0xFFFF by 0xFFFE (`de` 59106, `hamburg` 1631, `ccchh` 35098). The
operator of a host chooses the names. Two hosts that offer the same name
offer the same room: they pass its texts to each other over a link of
their own, over an amateur radio network or another channel of the
amateur service (§10.11); the link itself is not part of this
specification. Two names with the same number cannot be told apart; a
host MUST NOT offer both.

**What a host offers.** A host MUST set bit 1 in byte 13 of its station
information (§9.4) and add to its beacon a DATA frame that names a room,
or two of them where the beacon has room (it carries at most three frames,
the station information among them), the rooms in turn from beacon to
beacon:

| Byte | Content |
|---|---|
| 0 | format, 3 |
| 1 | bits 7–4: place of this room in the host's list, 0–15 · bits 3–0: rooms in the list, less one |
| 2–3 | number of the last text in the room, 0: none yet |
| 4 | the run of the numbers |
| 5–16 | name, zero bytes behind it |

A host that is not a repeater MUST send such a beacon regularly: every 2
minutes (*recommended*), and not less often than every 5 minutes. A
repeater that hosts rooms MUST send a beacon with such a frame not less
often than every 5 minutes as well. A radio
learns from it which rooms there are, and by the
number of the last text whether it has missed one.

**The run of the numbers.** A host that loses its texts when it is started
again begins to count at 1 once more. So that no radio takes the new texts
for old ones, a host MUST draw a byte at random at each such start, the run,
and send it with every number: in the beacon, in every copy and, by the
radio, in every request. A radio that reads another run than the one it
knows MUST drop what it knew of the numbers of that host. A host that keeps
its texts over a restart MUST keep its run as well. Note: the run is one
byte. A host that starts anew draws the run it had before once in 256
times; radios then take its new texts for old ones until the numbers have
passed what they knew.

**Writing.** Kind 10, to the callsign of the host, `ack wanted`, DATA long
frames:

| Byte | Content |
|---|---|
| 0 | format, 1 |
| 1–2 | group number of the room |
| 3– | the text, UTF-8, at most 160 bytes, ends at the first zero byte |

The rules of a message apply (§9.1: ack of kind 4 with the same number,
repeat request, 3 attempts), except that it MUST NOT be relayed. The host
MUST answer every copy with an ack and take the text into the room once (the
pair of callsign and number tells it, §9.1.1). **The ack says that the
text is in the room.** A host that does not offer the room MUST NOT
answer; the writer is told after the last attempt.

A gateway with a link (§9.7) writes for a station on its other channel.
To a host whose beacon sets bit 4 of byte 13 of the station information
(§9.4) it MUST do so with format 2:

| Byte | Content |
|---|---|
| 0 | format, 2 |
| 1–2 | group number of the room |
| 3–8 | callsign of the writer (§5.1) |
| 9 | the number of the writer's transmission |
| 10– | the text |

The host MUST take the named station for the writer: bytes 4–10 of its
copies name that station and that number. A text it keeps already under the
same writer, number and wording it MUST NOT take again, and acknowledges
all the same. The wording is compared as well because a writer's number
comes round again while the host still keeps the text. The ack goes to the
gateway.

**Handing out.** The host MUST give the text the next number of the room (1,
2, … 65535, then 1 again) and send it once as kind 11 to the group of the
room, after the ack, without `ack wanted`, DATA long frames:

| Byte | Content |
|---|---|
| 0 | format, 1 |
| 1 | the run of the numbers |
| 2–3 | number of the text in the room |
| 4–9 | callsign of the writer (§5.1) |
| 10 | the number of the writer's transmission (kind 10), or of the host's own |
| 11–14 | time the host took it, seconds since 1970-01-01 00:00 UTC; 0 unknown |
| 15– | the text |

`src` is the host. Bytes 4–10 name the text wherever it travels: a radio
that hears two hosts of a room SHOULD show a text once. The writer hears its
own text come back and SHOULD NOT show it twice. A text of the host's own
operator, or one that reached the host over the link to another host, MUST
be handed out the same way.

**Asking for what is missing.** A radio keeps for each host and room the
number up to which it has every text. Numbers are compared by their
distance modulo 65536: a number is ahead of another by 1 to 32767. The
number 0 does not occur among the texts and MUST NOT be counted as
missing. It sees a gap from the number in a
copy or in the beacon and then asks the host with kind 12, one DATA frame:

| Byte | Content |
|---|---|
| 0 | format, 1 |
| 1–2 | group number of the room |
| 3–4 | number of the first text wanted |
| 5–6 | number of the last text wanted |
| 7 | the run of the numbers the radio knows |
| 8–16 | reserved, 0 |

The host MUST send the texts it still has as kind 11 again, to the group, so
that every radio with the same gap is served by one request. The rules
that keep this small when many radios listen:

1. A radio MUST ask only for rooms its operator reads.
2. It MUST wait before it asks: 1 to 8 s after a beacon showed the gap, 4 to
   8 s after the last copy while copies arrive. The copy that fills the
   gap cancels the request.
3. A radio that hears another one ask the same host for the same room
   MUST wait a further 10 to 15 s.
4. A radio that hears a room for the first time SHOULD ask for the last 5
   texts, not for the past.
5. The same gap MUST be asked for again after 20 to 28 s, 3 times in all;
   then the radio takes the texts as lost and goes on from the last number.
6. A host MUST keep at least the last 32 texts of each room. It MUST NOT
   answer a second request for a text within 5 s of sending it for the
   first one.
7. A host MUST NOT answer a request that names another run than its own,
   except the request for the numbers 0 to 0 ("who is here?", below).

A radio that has not heard a host for 10 minutes SHOULD take it as out of
reach and no longer offer its rooms for writing.

**Notices of the host, and who is in a room.** A copy (kind 11) with the
number 0 is a notice of the host: a text the host itself made, shown in the
room but not kept and not counted; bytes 4–10 name the host. A request
(kind 12) for the numbers 0 to 0 asks "who is here?"; the run in it does not
matter. The host MUST answer with a notice that names the stations which
wrote in the room or asked it for something within the last 30 minutes
(*recommended*), the asking one among them, as callsigns with blanks
between. A station that only listens is not known to the host and not
named.

**Many stations.** Every text costs the writer's transmission, an ack and
the host's copy. The channel access of §8.4 orders the writers. Slots
given out by the host (DAMA) are not part of this version; the head flags and kinds
that are free leave room for them.

### 9.7 A gateway with a link

A gateway (§9.6) MAY work on a second channel, its **link**: the pair of
frequencies of a repeater, or any other channel, also in another band. It
then carries over what is meant for the other channel, both ways: messages
(§9.1), texts to all and to groups (§9.2), the texts of the rooms (§9.6),
and "who is there?" (§9.4). So a radio inside a building reaches a repeater
it does not hear, and two bands share their rooms. Speech MUST NOT be
carried over, nor the data link (§9.5) in this version.

Every transmission of the gateway MUST carry its own callsign as `src`, as
with any relay. A gateway with a link sends by itself what others wrote:
it is an unattended station under most licences, and off by default.

**One receiver.** A handheld radio as a gateway has one receiver and is on
each channel in turn, about half of the time. What makes that work is
that everything that wants an acknowledgement is sent again:

1. Where nothing happens the receiver SHOULD stay 0.8 s (*recommended*)
   and change over.
2. It SHOULD stay while a transmission of its own is on its way or awaits
   its answer, for which it listens 1.2 s (*recommended*), and while a
   message is about to be taken over. It SHOULD stay as well while a
   transmission that is not speech comes in, and for the next attempt of a
   message or a carrier it came too late for: 4.5 s where nothing waits on
   the other channel, 3.5 s whatever waits there (*recommended*). The
   same holds for a text for a room or a message of which it heard the
   head but not all the blocks. What others send SHOULD NOT keep it longer
   than 5 s on one channel (*recommended*): on a busy channel it would
   never get away. It SHOULD still read to its end a transmission of data
   it is reading when that time is up, up to 2 s longer (*recommended*).
   For no reason SHOULD it stay longer than 12 s on one channel
   (*recommended*).
3. Beyond that, after 2.5 s (*recommended*) on a channel it SHOULD begin
   nothing new there and go to the other channel as soon as what is on its
   way is done; what waits is done on the next visit. So neither channel
   goes unheard for long, however busy the other one is.
4. When it waits for an attempt on both channels, it SHOULD stay 1.5 s
   (*recommended*) on each in turn: long enough to read one that begins
   while it is there. A carrier that lasts longer than 1.5 s without a
   frame is speech in another mode and SHOULD NOT keep it anywhere.

A transmission that is sent once, a beacon or the copy of a room, the
gateway reads about every second time; the numbers of a room close the
gaps as for any radio (§9.6). A text takes seconds to cross, a message up
to the sender's next attempt longer.

**Rooms.** A room that a host offers on one channel the gateway MUST offer
on the other as its own: its beacon there names it, with numbers and a run
of the gateway's own. The gateway MUST read the room at its host as any
radio does and ask for what it missed.

1. A copy the host hands out MUST go into the gateway's room on the other
   channel and be handed out there, writer, number and time as they came
   (bytes 4–14 of kind 11).
2. A text written at the gateway for such a room MUST be acknowledged and
   handed out by the gateway, and written at the room's host for its
   writer: kind 10 format 2 (§9.6), by the rules of writing. Without an
   ack it MUST be written again after 20 s, three times in all
   (*recommended*); while the host is out of reach it waits for up to 10
   minutes (*recommended*). To a host that does not set bit 4 of byte 13
   it MUST go as format 1 with the callsign of the writer, a colon and a
   blank in front of the text.
3. Where hosts on both channels offer a room of the same name, the
   gateway MUST NOT offer one itself and MUST write every text of the one
   at the other. Rooms of its own it MUST offer on both channels and carry
   likewise.
4. A text MUST NOT be carried twice: the gateway MUST remember what it
   carried by writer, number and wording (at least the last 32), whichever
   way a text comes back to it.
5. A room named as its host, in small letters, with or without what
   follows the hyphen of the callsign (`db0abc` at DB0ABC), is that host's
   room for the stations in its reach: a gateway MUST NOT offer it
   elsewhere or carry its texts.

**Messages: taken over and delivered.** The radios on both channels
listen all the time; only the gateway goes back and forth. So what the
gateway sends always arrives, and what it misses is sent again by its
sender for as long as nobody acknowledges it. A gateway therefore takes a
message over as a repeater does (§10.8):

1. A message (kind 3) the gateway reads to its end, not sent by itself,
   not addressed to it and not a relayed copy of its own, it MUST take over
   unless its destination acknowledges it first: it waits 0.7 s, on a
   channel where it hears a repeater 1.6 s (the ack comes
   through the repeater, and a repeater that keeps messages takes over
   after 1.2 s), and then sends the ack with `held` to the origin for its
   number. The origin's attempts MUST end. A destination the gateway heard
   last on the same channel MUST be left to answer for itself, unless the
   sender asks for a relay or sends the message again: then the
   destination does not hear it, and the gateway takes it over. A relayed
   copy it MUST take over only from a repeater (from its store, §10.8),
   never from another gateway or relay: that one went over already, and
   carried back it would go round; and from a repeater's store only for a
   destination it heard on the other channel: one that is nowhere the
   repeater keeps and tries again itself. Taken over, it would be tried
   twice, and its origin told at every attempt of the repeater that it was
   not delivered.
2. When the message is sent again after that, the ack with `held` MUST go
   again.
3. The gateway MUST deliver it as a relayed copy (§9.1.1 step 3, no hop
   left), with acknowledgement and two attempts, on the channel where it
   heard the destination last, else on the other one. That is one try.
   Without an ack it MUST try again after 20 s (*recommended*), on the
   other channel where it does not know the destination, 8 tries in all
   and for 15 minutes at most. The oldest MUST go first; to one station
   in the order they came, unless an older one has failed in three tries
   already.
4. Acknowledged, it MUST report to the origin on the origin's channel with
   the ack a relay passes on (§9.1.1 step 5): the same report a repeater
   sends (§10.8), at the gateway's own times. It is not acknowledged, so
   it MUST go three times: at once, 15 s later, and
   when the gateway next hears the origin (*recommended*); and at once
   whenever the origin sends the message again, which it does only when it
   heard neither the ack with `held` nor a report. A repeater that hears
   this report MUST drop a message it holds for the same origin and
   number. A radio MUST take the report also for a message whose attempts
   had ended without an ack: the gateway might have taken it over from the
   last one.
5. When a repeater on the destination's channel takes the copy over (an
   ack with `held` for the gateway's number), the gateway MUST wait for
   that repeater's report and pass it on to the origin.
6. A gateway with a link MUST NOT relay on the channel it heard the
   message on in any other way.
7. A radio that has heard the beacon of a gateway with a link (bit 5 of
   byte 13 of the station information, §9.4) within 15 minutes MUST make 9
   attempts with `relay wanted` in place of 3 (§9.1 item 5): the gateway is
   on its channel part of the time only, and needs more chances to hear the
   message. Such a gateway MUST send its beacon regularly on each channel:
   every minute (*recommended*), and not less often than every 5 minutes. A
   text to all (§9.2) such a radio MUST send 4 times in place
   of 2, 3 to 5 s apart, so that the copies fall into more
   of the gateway's visits. A text for a room whose host is that gateway
   (kind 10) it MUST try 12 times in place of 3. A query (kind 5) it MUST
   send again with the same number, 3 to 5 s apart, until the gateway
   answers it, 10 times at most; a station MUST answer a
   query of one origin and number once, however often it comes, for as
   long as it remembers the pair, as for a relayed copy (§9.1.1).
8. When the gateway gives a message up (8 tries, or 15 minutes), it MUST
   tell the origin with a message of its own, as a repeater does (§10.8),
   in its words: `Not delivered to DL1ABC: <the text>`; once for one
   message, and it MUST NOT do so for a copy from a repeater's store.

**Texts to all and to groups.** A text (kind 2) to all or to a group that
is no room, read to its end and not sent by the gateway, MUST go once to
the other channel as a relayed copy. The gateway MUST remember what it
carried (at least the last 32, by origin, number and wording) and MUST NOT
carry anything twice, nor a relayed copy. A text that is sent without
acknowledgement the gateway reads only when its receiver is on the
channel: of the two copies a sender makes (§9.2) it reads at least one
most of the time, not always. When it has read a text's head but not all
of it, it SHOULD wait up to 8 s (*recommended*) on that channel for the
second copy.

**Who is there?** A query (kind 5) to all on one channel the gateway MUST
ask on the other channel itself, once in 30 s (*recommended*), gather the
answers for 6 s (*recommended*) and send them to the asker as a message
(kind 3, with acknowledgement): the frequency of the other channel and the
callsign of each station that answered, with how the gateway heard it, as
in `On 438.400: DB0ABC (21 dB), DL1ABC (9 dB)`; what does not fit into
the message is counted, `+3 more`. When fewer answer than the gateway has
heard on that channel in the last 30 minutes, two answers might have
fallen on each other, and it MUST ask again, three times at most. The
stations of the asker's channel answer as ever, once (item 7 of the
messages above). Who asks on the same channel while a question is under
way MUST get the same text; who asks within the 30 s after it gets the
last text again, without the other channel being asked once more; a
question the other way round is asked next. The answers are gathered from
the moment the question is on the air, and while they come the gateway
MUST NOT send anything of its own on that channel.

**Rooms asked for.** The copies a host hands out (kind 11) go once, and the
gateway reads about every second one. It MUST ask the host of each room it
reads, once a minute (*recommended*), for the texts behind the last one it
has (kind 12, up to 32 numbers), and SHOULD wait 3 s for them. A gateway
SHOULD keep the rooms it learnt from beacons over switching off, with the
channel of each host, and offer them at once when it starts.

### 9.8 Files

A file goes from one station to another over the data link (§9.5), port 1.
The station that sends it offers it first; the other side takes it or turns
it down, and a file broken off goes on where it stopped when it is offered
again. Tern carries the file as it is given: it is not encrypted, and
nothing in the protocol hides what it holds. Where a station keeps a file
it is sent or takes is its own matter; on a handheld radio it is usually
the computer on its data cable.

**Records.** Both directions of port 1 carry records, one after the other
in the byte stream of the link:

| Byte | Content |
|---|---|
| 0 | type of the record |
| 1–2 | length of what follows, uint16, high byte first |
| 3 … | the record |

| Type | Name | Content |
|---|---|---|
| 1 | offer | file (8 bytes) · length of the name (1 byte, 1–100) · the name, UTF-8 |
| 2 | take | file (8) · bytes the receiver already has from the start of it (uint32) |
| 3 | refuse | file (8) · reason (1 byte): 1 turned down by the operator, 2 nowhere to keep it, 3 too large, 4 busy with another file |
| 4 | piece | where it begins in the file (uint32) · 1 to 512 bytes of it |
| 5 | done | file (8) · result (1 byte): 0 whole and the checksum right, 1 checksum wrong |
| 6 | stop | file (8): the transfer ends here |
| 7–255 | reserved | ignored |

*File* names a file by its content: its CRC-32 (4 bytes, the polynomial
0x04C11DB7 of IEEE 802.3 as zlib computes it, reflected, start and final
XOR 0xFFFFFFFF; over the nine ASCII bytes `123456789` it gives 0xCBF43926
[CRC-CAT]), then its length in bytes (uint32). Two files with the same
eight bytes are the same file. A record of an unknown type MUST be skipped
by its length (§12.1 rule 1).

**Sending.**

1. The sender MUST send an offer to the receiver: one segment of the data
   link, which arrives or breaks the link (§9.5). With 112 bytes at most
   an offer always fits one segment.
2. The receiver SHOULD show it to its operator: who offers what, how
   large, and how long it takes at the speed of the link. It MUST answer
   on its own link to the sender, port 1: take or refuse. A station that
   has nowhere to keep a file now, but where its operator can make a place
   (a radio whose computer is not on the cable), shows the offer and says
   so; when the place is there within *T_offer*, it hands the offer on,
   else it MUST refuse (reason 2) early enough for the refusal to arrive
   before *T_offer* is up (*recommended* 5 s before). One that cannot
   keep a file at all MUST refuse at once. An offer MUST NOT be left
   unanswered.
3. Without an answer within *T_offer* (60 s) and a margin for the way back
   (*recommended* 20 s) the sender reports "not answered" and MUST NOT send anything more.
4. On take the sender MUST send the file in pieces, in order, from the byte
   the receiver named. A piece SHOULD fill a segment (§9.5): the data link
   carries them in order and complete, so a piece needs no checksum of its
   own.
5. When it has the last byte the receiver MUST check the CRC-32 and send
   done. With the checksum wrong it MUST drop the file; the sender reports
   it and MAY offer it again.
6. A receiver that gets a piece beginning after the bytes it has (one was
   lost between its radio and where it keeps the file) MUST send take
   again with the number of bytes it has; the sender MUST go on from
   there.
7. Either side MAY send stop at any time. The sender then MUST NOT send
   any more pieces; the receiver keeps what it has for going on.

**Going on.** When the data link breaks (§9.5), the transfer ends on both
sides. The receiver MUST keep the bytes it has from the start of the file,
with its eight bytes, at least until it is switched off. An offer of a
file of which the receiver has part is answered as any other (step 2) and
MAY be refused; a receiver that takes it MUST take it with the number of
bytes it has, and the sender goes on from there. A segment that sets
`first` (§9.5) ends a record cut off by the break: the receiver MUST drop
it.

**Rules.**

- One file is under way at a time in each direction between two stations.
  An offer while one is under way MUST be refused with reason 4, unless it
  is the same file: that is the same offer again and gets no second
  answer.
- The receiver MUST NOT use the name as a path: it keeps only the last part
  after `/` or `\`, and drops control characters and leading dots. A name
  is a suggestion; what the file is called where it is kept is the
  receiver's matter.
- A station that takes files MUST say so in the answer to a query (§8.2
  byte 10 bit 0); a sender MAY look there before it offers. A station that
  does not serve port 1, whatever other ports it serves, does not answer
  a segment for port 1 at all (§9.5), and the offer fails as a broken
  link.
- A file is as long as the operators are patient: at the speeds of §9.5 ten
  kilobytes take about a minute. The receiver says how long before it is
  taken, and MAY refuse what is too large for it (reason 3).
- The data link MUST NOT be relayed or carried over by a gateway (§9.1.1,
  §9.7); neither are files. Through a repeater (§10) they go as every
  transmission does.

### 9.9 Roaming

A radio that moves can change to the repeater it reaches best, in both
directions. Roaming is a function of the radio: repeaters help with their
beacons (formats 1, 4 and 6, §9.4), and a network of repeaters lets
messages and rooms follow the station (§10.11). No
repeater hands a station over; nothing changes during a transmission.

**Modes.** A radio that roams has three modes: off, suggest and auto. In
suggest it measures and shows the operator a better repeater ("DB0XYZ,
↑ 9 dB"); the operator changes with one action. Only in auto does it
change, and transmit on the new repeater, by itself. A radio MUST NOT
change or transmit by itself unless its operator has chosen auto, and
SHOULD start in suggest.

**What counts.** The **reserve** of a direction is the C/N of that
direction (§7.3) less the C/N the radio's profile needs. The C/N is that
of the narrow beacons and transmissions, in 12.5 kHz; the C/N a profile
needs is therefore taken in that bandwidth as well, from Annex B for 1 %
lost frames and rounded up to half a dB (*recommended*):

| Profile | L12 | M17 | P12 | O12 | Q12 | Q25 |
|---|---|---|---|---|---|---|
| C/N needed, 12.5 kHz | 4.0 dB | 7.0 dB | 8.5 dB | 9.5 dB | 10.0 dB | 11.0 dB |

The value of Q25 is its threshold in 25 kHz plus the 3 dB more noise of
the wide channel; that of M17 is from the comparison of modes in Annex B.
Downwards, from the repeater to the radio, the radio
measures it on the repeater's beacons and transmissions. Upwards it reads
it from the repeater's list of stations in reach (format 4) or its report
(§8.5); for a repeater it has not transmitted to it takes the downward
C/N less the balance of format 6. Where neither is known (balance 127 and
nothing heard from the repeater about the radio), the radio takes the
downward reserve alone; the check after a change (below) covers that. The
**value** of a repeater is the smaller of the two reserves: the weaker
direction decides, and above 15 dB (*recommended*) a repeater is good
enough and its value no higher. A measurement is the median over the
frames of one beacon or transmission; one older than 3 minutes
(*recommended*) counts as none.

**Measuring.** A radio measures the neighbours that the beacon of its
repeater names (format 6) only while its own channel is free and nothing
of its own is due, and where a neighbour keeps a schedule it listens at
the time of the neighbour's beacon. It SHOULD measure seldom while its
own value is high and more often the lower it falls: every 2 minutes
above 12 dB, every 60 s from 6 to 12 dB and every 30 s below 6 dB
(*recommended*). A transmission it missed while it measured it
learns from the side channel and the heard list as on late entry.

**Changing.** A radio SHOULD change, or suggest a change, when a
neighbour's value is 6 dB higher than its own (*recommended*; 3 dB where
its own value is below 3 dB) in three measurements of that neighbour in a
row, the first and the last at least 20 s apart, and

- never during a transmission it sends or receives, while a data link
  (§9.5) or a file (§9.8) is open or an ack is awaited, and not within
  60 s (*recommended*) of the last speech it took part in;
- not within 60 s (*recommended*) of its last change, and back to the
  repeater it left within the last 5 minutes only with twice the margin;
- in favour of a neighbour of its own network (format 6 byte 1 bit 7):
  only there do messages and rooms follow it. A
  neighbour of another network it MAY suggest, marked as such.

Its own repeater is **gone** when three beacons of its schedule have not
come, or, for a repeater without a schedule, when the radio has heard
neither a beacon nor a transmission of it for 3 minutes (*recommended*,
as rule 6 of the presence at a repeater). The radio MAY then change at
once to the neighbour with the best value heard within the last minute,
or suggest it. A gateway (§9.7) does not roam.

**Safety.** A beacon can be forged (§14). A radio MUST NOT transmit on a
neighbour before it has heard that callsign on that output itself, MUST
NOT transmit outside the bands it is set up for, and MUST apply the shift
of format 6 only where the input it gives lies in the same band as the
output.

**After a change.** In auto the radio sends one beacon addressed to the
new repeater (kind 7), with a frame of format 7 where it follows rooms,
so that the repeater and its network learn where it is. Where the new
repeater counts who is in reach (format 4) and does not name the radio
within one full turn of its list (as in rule 7 of the presence at a
repeater: the stations in all, two to a beacon that carries the list, and
at least 30 s), the radio SHOULD go back to the repeater it came from and leave that neighbour aside for 5 minutes (*recommended*).
In suggest the operator's next transmission on the new repeater does the
same.

## 10. Repeaters

A repeater receives on one frequency and transmits on another at the same
time. It MUST NOT pass the received signal on; it **regenerates** every
frame, so that a listener gets a clean signal with the bits the repeater
heard.

### 10.1 Opening

The repeater MUST key its transmitter when it decodes a head,
or two consecutive VOICE frames (late entry) that pass their checksum
or, in the profile L12, differ from their own re-encoding in less
than a quarter of the symbols (*recommended*), or a DATA frame with a
good checksum. Noise MUST NOT open it, and nothing opens it in the quiet
time after its time limit (§10.5). It MUST send its own
preamble, then the frames, delayed by a fixed number of frames
(*recommended* 4, 160 ms), which also covers the time its transmitter
needs. An L12 transmission is delayed by three frames more: a frame
that is spread (§4 step 5) can be built again only when the four voice
frames it carries a part of are decoded. Late entry into a wide
transmission needs the head as well, because the repeater has to send
it narrow before the switch frame, or no receiver behind it goes wide:
a repeater that receives the wide width listens in it all the time and
MUST open when consecutive wide
VOICE frames pass their checksum and their side channel has given the
head (§5.3). It MUST NOT open on a head that carries the `repeated`
flag (§10.3), whether it came as a frame or from the side channel, nor
on the VOICE and DATA frames of such a transmission. Where it has opened
on narrow VOICE frames and their side channel then gives a head with
the flag, it MUST end its transmission. It MUST NOT open either on a
head that names a voice profile it
does not know: it could not regenerate a frame of it, and a head sent on
alone tells every receiver behind it of speech that does not come. The
same holds for a head that names a profile whose width or whose eight
levels the repeater does not receive. It MUST count its input as busy for that
transmission, as a receiver does (§7.2).

### 10.2 Frames

HEAD, END, DATA and VOICE frames with a good checksum MUST be
decoded and encoded again. A frame with a bad checksum MUST go out with
the symbols as they were decided, so that a receiver sees it fail too and
conceals it; a repeater MUST NOT dress a wrong frame as a good one. L12
frames have no checksum: every one MUST be decoded and encoded
again, and every position of an outgoing frame comes from the voice frame
it belongs to (§4 step 5). DATA long frames MUST be treated alike: each is
decoded when its four frames are in and encoded again, three frames
later than a DATA frame. The
codec payload MUST NOT be touched: there is no loss from coding speech
twice. A missing head MUST NOT be invented: the listener learns the
callsign from the side channel, as the repeater did. The head a repeater
sends in front of a wide transmission it entered late (§10.1) is not
invented: it repeats what the side channel gave, with the profile the
sync word names.

### 10.3 Marking

In every head and END frame it regenerates and in every
head block of the side channel the repeater MUST set the `repeated` flag.
Nothing else changes but `quality` (§10.4): `src`, `dst`, `number` and the
hop fields MUST stay.
A transmission that already carries the flag MUST NOT be repeated again.

### 10.4 Quality

In a head or END frame addressed to a station the repeater
has heard in the last 10 minutes, it MUST replace `quality` by the smaller
of the reported value and its own measurement of that station, so
that the report covers the weaker of the two hops.

### 10.5 End

After the END frame, or 3 frame lengths without sync, the
repeater MUST end with an END frame of its own if none was heard, and drop
its carrier. An END frame repeats the head (§5.5): a repeater that knows
no head of the transmission has none to send and only drops its carrier.
In a profile whose codec conceals a lost frame (the Opus
profiles, §6) it MUST first bridge the gap for up to 30 frames
(*recommended*, 1.2 s), counted from the end of those 3: it stays in the
channel width and sends, in
step, VOICE frames with the sync word of the profile and a checksum
that fails, which a receiver conceals without losing sync. When the
transmission comes back within that time it simply goes on. In the
profile L12 a repeater MUST NOT make up a frame, since its
receivers play every frame they get. A repeater has a time limit
(*recommended* 180 s): a transmission longer than that MUST be ended in
the same way; the input MUST then be quiet for 1 s
before it opens again.

### 10.6 Stations through a repeater

A station listens on the repeater's
output, so "free channel" (§8.4) and all timers count what the output
carries; an answer is due T_ack after the end of the repeated
transmission. A station MUST ignore its own repeated transmissions (§7.2),
and "duplicate callsign" (§9.4) MUST NOT be raised for a repeated copy.

### 10.7 The repeater as a station

A repeater has a callsign. Transmissions
addressed to it MUST NOT be repeated: it MUST answer queries and
acknowledge messages, and MAY take commands (below). It
MUST identify with a beacon (kind 7) appended to a repeated transmission,
at the interval its licence asks for. A repeater that repeats M17
(§10.9) MUST identify in M17 as well, behind the beacon and at the same
interval: preamble, an LSF with its callsign as the source and the
broadcast address as the destination, EOT. Without stream frames an M17
receiver shows the callsign and opens no audio. It MAY also send the
beacon on its
own when its transmitter has been silent for a while (*recommended*
60 s): a radio that hears it shows that the repeater is in range. The
beacon of a repeater MUST carry the `repeated` flag, which tells it from a
station's beacon, and the station information of §9.4. A beacon
addressed to the repeater is the presence of a station (§9.4): the
repeater MUST NOT repeat it. A repeater that counts who is in reach
(optional, §13.2; it need not keep messages for that, §10.8) counts the
station as in reach and says in its own beacon (bit 3 of byte 13) that it
does so. A repeater whose
input lies apart from its output by the shift usual on its band MUST say so
with bit 2 of byte 13. Which shift is usual follows from the band plan of
the region, not from this specification, and a radio applies the shift of
the band plan it is set up for. Example, IARU Region 1 (the values in use
in Germany): 600 kHz below the output on 2 m (144–146 MHz), 7.6 MHz below
on 70 cm (430–440 MHz), and 9.4 MHz below for outputs from 439.800 MHz up.
A repeater with any other shift, or on a band without a usual shift,
MUST leave the bit clear. A radio that reads the bit on the channel it
listens on, whose operator has set no shift, and whose transmit
frequency with that shift lies inside the band, SHOULD transmit with the
shift. The shift belongs to the pair of frequencies of the repeater, not
to how well its beacons arrive: the radio keeps it until it leaves the
channel or a beacon of that repeater comes without the bit. A query
(§8.1) addressed to the repeater MUST NOT be repeated: the repeater
answers it (§8.2) with how it heard the query, so that a station can test
its way to the repeater without talking.

**Commands.** A station gives a repeater a command with a message (kind 3,
§9.1) addressed to the repeater, whose text is the command. The repeater
acknowledges it as any message and answers with a message of its own to
the sender, in its own wording. Words are told apart by spaces, and
letters in either case are the same. A callsign is no proof of identity
(§14): a repeater takes from every station only commands its operator
would take from a stranger, and others only from stations its operator
names. The commands of couplings (§10.11) are these; a repeater that
couples MUST take them:

| Command | What it does |
|---|---|
| `link` *callsign* | begins a temporary coupling with the repeater of that callsign in the network |
| `link off`, `unlink` | ends the temporary coupling begun at this repeater and sets its fixed couplings aside for a while |
| `link` | answers with the couplings of this repeater, fixed and temporary, and who began the temporary one |

A repeater MAY take the same commands in the language of its operator as
well (`link aus`). It answers a command it does not know, or one it does
not take from the sender, with a message that says so.

### 10.8 Store and forward

A repeater MAY keep a message (kind 3) that
nobody acknowledged and deliver it when it next hears the destination,
as a relayed copy (§9.1.1) with a few attempts per occasion
(*recommended* 6) and growing pauses between occasions, until it is
acknowledged or too old (*recommended* 48 h). It MUST tell the origin of
a delivery: with the report below, or, where the origin does not know
`held`, with a message of its own. When a message has become too old it
MAY tell the origin as well. The wording of its messages is its own
matter. A station can be listening without ever
sending, so the repeater MUST also try without having heard it, at growing
intervals (*recommended* 1, 2, 5, 10 minutes after the attempt before,
then every 15 minutes); hearing the station starts that sequence anew,
and so does its report of presence (§9.4): a station that comes into
reach gets its messages without having to send anything by hand.
That a message arrives counts for more here than a quiet channel; a busy
repeater MAY stretch the intervals.

Messages for the same destination MUST go out in the order the repeater
took them: a later one waits until the one before it is acknowledged or
too old. Copies of different messages taking turns would let a later one
arrive first, and a receiver that keeps the blocks of one message at a
time would lose those it has with every turn. A message that was not
acknowledged on three occasions MUST NOT hold the later ones back any
longer between its occasions, so that one the destination never takes
cannot block the rest.

**Taking over.** A repeater that keeps messages does not leave the
sender guessing. When it has repeated a message with all its blocks and
hears neither the destination's ack nor its repeat request within
*T_hold* (1.2 s after the end of the transmission), it
MUST answer the origin itself: kind 4, src = repeater, dst = origin, the
origin's number, with the `held` flag. The message is the repeater's
from then on. The origin MUST end its attempts, and shows the message as
held by that repeater; a `held` ack MUST NOT be taken for the
destination's. A repeat request MUST restart T_hold; an attempt of the
origin that comes after the `held` ack MUST be answered with it again; a
repeater sends the `held` ack for one message twice at most
(*recommended*).

When the destination has acknowledged the repeater's copy, the repeater
MUST **report** it to the origin: kind 4, src = repeater, dst = origin,
the origin's number, with `relayed copy` set, as a relay does (§9.1.1 step
5). An ack is not acknowledged, so the report MUST be sent at once and
again on the next occasions the repeater hears the origin (*recommended*
three times in all, not sooner than 30 s after the one before). The origin
then shows the message as delivered. An
origin that goes on with its attempts after the `held` ack does not
know the flag; the repeater MUST tell it with a message of its own
instead, as above.

### 10.9 M17

A repeater MAY repeat M17 stream transmissions as well, the
way M17 repeaters do: it decodes the LSF, the LICH and the payload of
every frame and encodes them again. It MUST open on an LSF with a good CRC
or, late, when the LICH has completed an LSF with a good CRC. M17 has no
`repeated` flag; §10.3, §10.4, §10.6 and §10.8 do not apply to it, and of
§10.7 only the identification.

### 10.10 Repeater report

A repeater MAY tell a station how it arrived, so that the
operator knows without asking. Behind a voice transmission it has
repeated and that lasted at least 2 s (*recommended*) it sends a report
(kind 13, §8.5) addressed to the station that spoke: src = repeater,
`repeated` set, one DATA frame. It MUST be appended to the repeated
transmission without the carrier dropping, before a beacon that is due:
a preamble (§2.2), two HEAD frames, the DATA frame and END, 240 ms in
all. In the preamble the receivers lock anew behind the END frame of
the transmission, and a repeater that has repeated a wide profile
returns to the narrow width. A report MUST NOT be answered, and a
repeater MUST NOT repeat one. The radio it is addressed to shows it for a
moment, for example "27 dB, 0 % lost"; others MAY show it with the
callsign. The numbers are those of the repeater's own log: the frames it
counted, those whose checksum was wrong although every receiver it has
was asked, and those it had to fill in. A repeater MUST NOT send a report
behind a transmission it did not repeat, behind one whose head it never
read (it does not know whom to tell), behind one it cut off at its time
limit (the station is still transmitting and would not hear it), and
where its operator has turned reports off.

### 10.11 Networks

Repeaters MAY exchange transmissions over an amateur radio network and
send each other's on their outputs; each stays a repeater of its own with
its callsign, identification and store. The link between repeaters is not
part of this specification; where it runs and what goes over it is:

- **Only over amateur radio.** An **amateur radio network** is an IP
  network that radio amateurs build and run on links of the amateur
  service, as HAMNET with its addresses in 44.128.0.0/10. The link
  between repeaters MUST run over such a network or over a channel of the
  amateur service, and MUST NOT run over the internet, a mobile network
  or a tunnel through either. The same holds for receivers at other
  sites that pass what they hear to a repeater. A repeater MUST NOT link with a repeater
  whose address lies outside the amateur radio network it is set up for
  (44.128.0.0/10 by default), and MUST drop what comes from such an
  address. The path behind an address is the operator's responsibility:
  an address shows where a repeater is, not how its datagrams travel. So
  speech and texts that a Tern station hears have gone over amateur radio
  from end to end. What only shows the state of a repeater and is sent on
  by no one (its stations in reach, its couplings, its beacon) MAY be
  shown elsewhere, on a web page for example.
- **Local stays local.** A transmission to everyone SHOULD NOT go into the
  network: it belongs to the repeater where it was heard. Speech goes
  further only over a coupling.
- **Couplings.** Speech (kind 1, §9.3) goes into the network only over
  couplings. A coupling joins two repeaters of a network, and repeaters
  joined by couplings, directly or through others, form a **conference**:
  speech heard at one of them MUST go out at every other one of the
  conference, at each once (DB0AAA coupled with DB0BBB and DB0BBB with
  DB0CCC: speech at DB0AAA goes out at DB0BBB and at DB0CCC). The
  repeaters MUST keep a transmission from going round in a loop; how is a
  matter of their link. A coupling is **fixed**, set by the operators of
  both repeaters (none by default), or **temporary**, begun by a station
  with the command `link` (§10.7):
  - Every station MAY begin one; the operator of a repeater MAY turn
    temporary couplings off at it or keep them to a list of callsigns.
    The other repeater accepts the coupling unless its operator has
    refused temporary couplings from other repeaters, or from that one;
    by default it accepts them.
  - A repeater holds at most one temporary coupling begun at it. A `link`
    while one runs, or for a repeater that is already in its conference,
    it refuses, and its answer names the coupling there is. Couplings
    begun at other repeaters do not count.
  - A temporary coupling ends with `link off` at the repeater where it was
    begun, from any station that may begin one there; when no speech has
    gone over it for 15 minutes (*recommended*); or when the operator of
    either repeater ends it. At the other repeater a station cannot end
    it: there the operator refuses couplings.
  - Commands only ever act for a while; what lasts is the operator's. A
    `link off` also sets aside the fixed couplings of the repeater it is
    given to. They come back by themselves when no speech has been heard
    at that repeater for 15 minutes (*recommended*), or when its operator
    says so.
  - When a coupling begins and when it ends or is set aside by a command
    or by time, both of its repeaters MUST tell the stations in their
    reach with a text to everyone (kind 2, §9.2), in their own wording,
    which names the other repeater.
  - A coupling carries speech in the Tern profiles. M17 (§10.9) stays at
    the repeater in this version.
- **Rooms.** The operator of a repeater sets each room it knows to one of
  three: **always** in the network, **when used**, or **only here**. A
  room set to only here MUST NOT go into the network, used or not: the
  repeater hosts it for the stations in its reach alone (§9.6). The room
  named as the repeater itself (`db0xyz` at DB0XYZ, as in §9.7 item 5)
  MUST be only here; a room the operator has not set SHOULD be when used.
  A repeater **carries** a room set to always, and a room set to when
  used while a station in its reach has written to it or named it in a
  frame of format 7 (§9.4) within the last 15 minutes (*recommended*).
  Written to it means a text for the room (kind 10, §9.6) and a text to
  the group of the room (kind 2, §9.2). Texts of both kinds for a room it
  carries go into the network; of what comes from the network it SHOULD
  send on its output what is for a room it carries, and nothing for other
  rooms. A text to the group (kind 2) stays what it is, unnumbered (§9.2).
- **Names.** A room is known by its name (§9.6); a group number alone, as
  format 7 gives it, is not enough. A repeater carries only rooms whose
  name it knows: from its operator, or because another repeater of its
  network hosts the room. A group number in format 7 that names no such
  room it ignores, and so it does a number of a room it has set to only
  here. A repeater that carries a room is its host for the stations in
  its reach: it numbers the room's texts as §9.6 says, with
  its own numbers and run, names the room in its beacon (format 3) and
  sets bit 1 of byte 13. So a station that changes repeater (§9.9) takes
  its rooms along.
- **Stations.** Messages to a callsign go to the repeater that heard a
  head of the station last, within the last 30 minutes (*recommended*),
  with a quality byte of at least the C/N L12 needs (4 dB, §9.9); where
  that is the repeater the message came in at, or no repeater heard the
  station so, nothing goes into the network. A message that goes there is
  taken over and delivered by the repeater that heard the station
  (§10.8), and its report reaches the origin through the repeater the
  origin used. The data link (§9.5), files (§9.8), queries, acks of their
  own and everything else stay at the repeater where they were heard.
- **One at a time.** A repeater sends one transmission at a time; a
  station heard locally MUST take precedence over one from the network. A
  transmission from the network that cannot begin within 2 s
  (*recommended*) because the output is busy MUST NOT be sent later: the
  speech would be late, and the numbers of a room let the radios ask for
  a text they missed (§9.6). In a conference or a room the transmission
  begun first runs at all its repeaters; one begun meanwhile at another
  of them is repeated there and not passed on. Where two began at nearly
  the same time, all repeaters concerned MUST come to the same choice;
  how is a matter of their link (for example the earlier beginning by
  their clocks, and the smaller callsign of the entry repeater where they
  are equal). Transmissions in different conferences or rooms MAY run at
  the same time at different repeaters.

A transmission from the network MUST go out with the frames as the entry
repeater sent them, the `repeated` flag set, its own identification after
it, and via blocks in the side channel (§5.3). Repeaters of one network
SHOULD name each other as neighbours (format 6) with bit 7 set, and
SHOULD keep schedules of beacons with one period (format 1 byte 15), so
that format 6 can name every neighbour's offset (§9.4).

### 10.12 Layers and widths

A repeater for the FSK layer needs no linear amplifier. It repeats a
transmission in the profile it came in. The profiles of this version each
carry their own Opus rate, so no repeater can pass a transmission from
one of them to another without coding the speech anew. A repeater built
on an SDR MAY translate into the linear layer where a profile there
carries the same codec frames (§7.5).

## 11. Slots and duplex (reserved)

A frame is two 20 ms slots. This version transmits continuously and uses
both slots as one frame. A future duplex mode (two stations alternating
slots, or a single-frequency time-slot repeater) will keep sync and coding
and define guard times from the measured transmit/receive turnaround of the
radio. Nothing in this version depends on it.

## 12. Constants (summary)

fixed: part of this specification. recommended: implementation-defined,
the value of the reference implementation (§1.4).

| Name | Value | Status |
|---|---|---|
| Frame length | 40 ms | fixed |
| Preamble | at least 80 ms narrow, longer in steps of 40 ms (§2.2) | fixed |
| Switch frame | 40 ms wide | fixed |
| End-of-transmission timeout | 3 frames without sync | fixed |
| Busy RSSI | −95 dBm | recommended |
| Free channel | 300 ms | fixed |
| Back-off | 0–15 × 100 ms | fixed |
| T_ack | 100–500 ms | fixed |
| T_retry | 2–3 s | fixed |
| T_retry_relay | 8–10 s | fixed |
| T_relay | 0.8–2.5 s | fixed |
| T_hold (repeater takes a message over) | 1.2 s after the end of the transmission | fixed |
| Attempts | 3 direct + 3 with relay wanted | fixed |
| Relay attempts | 2 | fixed |
| Copies of a text to all | 2, the second after 1–2 s | fixed |
| Relayed pairs remembered | 32, for 10 minutes | fixed |
| Head block interval | every ≤ 3rd block | fixed |
| S_max (data link segment) | 32 frames | fixed |
| T_fill (data link) | 60 ms | recommended |
| N_run (data link) | 8 segments | fixed |
| T_fast (data link: DATA fast from T_fast + 1 dB on) | 9.0 dB | recommended |
| Data link attempts | 6 | fixed |
| Files: offer answered within (T_offer) | 60 s | fixed |
| Files: an offer held for the operator is refused | 5 s before T_offer is up | recommended |
| Files: the sender waits beyond T_offer | 20 s | recommended |
| Files: piece | at most 512 bytes | fixed |
| Files: name | 1–100 bytes, UTF-8 | fixed |
| Files: a receiver keeps part of a file | at least until it is switched off | fixed |
| Repeater delay | 4 frames, 7 in the profile L12 | recommended |
| Repeater time limit | 180 s | recommended |
| Late entry plays from | the first voice frame delivered | fixed |
| Wide hunt after lost sync | while the carrier is there, at most 2 s | recommended |
| Wide payload that does not begin: back to narrow after | 500 ms | recommended |
| Report of a repeater: after voice of at least | 2 s | recommended |
| Report of a repeater: length | 240 ms, 80 ms of it preamble | fixed |
| Stations in reach: a radio drops one not named for | three turns of the list | recommended |
| Presence at a repeater: interval | 60 s ± 10 s | fixed |
| Presence at a repeater: quiet before it | 10 s without speech, then a beacon | fixed |
| Presence at a repeater: slot behind the beacon | 0.5–8 s; 2–10 s when new on the channel | fixed |
| Presence at a repeater: stop without a beacon | 3 minutes | fixed |
| A repeater counts a station as present | three intervals of its reports; 3 minutes after any other transmission | fixed |
| Presence at a repeater: intervals a radio may name | about 1, 2, 5, 10, 15 minutes | fixed |
| Presence at a repeater: power one step up | not named within a turn of the list, or named with less than 10 dB | recommended |
| Presence at a repeater: power one step down | named with 20 dB or more three times in a row | recommended |
| Shift told by the beacon | kept until the radio leaves the channel or a beacon comes without the bit | fixed |
| VOICE frames in a row that end an unknown profile's transmission (§7.2) | 3 | recommended |
| Room: text length | 160 bytes | fixed |
| Room: texts a host keeps | ≥ 32 for each room | fixed |
| Room: texts a newcomer asks for | 5 | recommended |
| Room: wait before a request | 1–8 s after a beacon, 4–8 s after a copy | fixed |
| Room: wait after another's request | 10–15 s | fixed |
| Room: request again | after 20–28 s, 3 requests in all | fixed |
| Room: host out of reach | 10 minutes without a sign | recommended |
| Room: beacon of a gateway | every 2 minutes | recommended |
| Room: a station counts as in it | 30 minutes after it wrote or asked | recommended |
| Network: rooms of a repeater | always, when used, or only here; its own room only here | fixed |
| Network: a repeater carries a room when used | 15 minutes after a station in reach wrote to it or named it | recommended |
| Network: messages to a station go where it was heard | within 30 minutes, at 4 dB or more | recommended |
| Network: couplings | fixed: none by default; temporary: at most one begun at a repeater, accepted by the other by default | fixed |
| Network: a temporary coupling ends | after 15 minutes without speech over it | recommended |
| Network: fixed couplings set aside by `link off` come back | after 15 minutes without speech at the repeater | recommended |
| Network: a transmission from the network that cannot begin | dropped after 2 s | recommended |
| Balance of a repeater (format 6) | mean over the last 16 heads addressed to it | recommended |
| Roaming: a repeater is good enough | value 15 dB | recommended |
| Roaming: measuring | every 2 minutes above 12 dB, 60 s from 6 to 12 dB, 30 s below | recommended |
| Roaming: margin for a change | 6 dB; 3 dB below a value of 3 dB; three measurements in a row, 20 s from first to last | recommended |
| Roaming: no change after speech | 60 s | recommended |
| Roaming: no change after a change | 60 s; back within 5 minutes only with twice the margin | recommended |
| Roaming: check at the new repeater | named within one full turn of its list, else back and that neighbour aside for 5 minutes | recommended |
| Roaming: C/N a profile needs, 12.5 kHz | L12 4.0, M17 7.0, P12 8.5, O12 9.5, Q12 10.0, Q25 11.0 dB | recommended |
| Roaming: a measurement counts for | 3 minutes | recommended |
| Roaming: own repeater gone | three beacons of its schedule missing; without a schedule 3 minutes without a sign | recommended |
| Link of a gateway: stay where nothing happens | 0.8 s | recommended |
| Link of a gateway: stay after a transmission of its own | 1.2 s | recommended |
| Link of a gateway: stay for the next attempt | 4.5 s; 3.5 s whatever waits on the other channel | recommended |
| Link of a gateway: stay on each channel while an attempt is awaited on both | 1.5 s | recommended |
| Link of a gateway: a transmission of data is read to its end | up to 2 s longer | recommended |
| Link of a gateway: longest stay on one channel | 12 s | recommended |
| Link of a gateway: a station counts as heard on a channel | 30 minutes | recommended |
| Link of a gateway: relayed copy | 2 attempts | fixed |
| Link of a gateway: wait before taking a message over | 0.7 s; 1.6 s where a repeater is | fixed |
| Link of a gateway: report that a message arrived | 3 times: at once, after 15 s, when the origin is heard | recommended |
| Link of a gateway: beacon | every minute on each channel | recommended |
| A radio that heard a gateway with a link | 9 attempts with `relay wanted`, a text to all 4 times 3–5 s apart, a text for a room it hosts 12 attempts, a query again 3–5 s apart until it answers (10 times at most), for 15 minutes after its beacon | fixed |
| Link of a gateway: begin nothing new after | 2.5 s on a channel | recommended |
| Link of a gateway: what others send keeps it | 5 s at most | recommended |
| Link of a gateway: wait for the second copy of a text | 8 s | recommended |
| Link of a gateway: a message taken over | tried again after 20 s, 8 tries, 15 minutes | recommended |
| Link of a gateway: "who is there?" passed on | once in 30 s, answers gathered 6 s | recommended |
| Link of a gateway: hosts asked for texts | once a minute, waited for 3 s | recommended |
| Link of a gateway: a text waits for the room's host | 10 minutes, written 3 times 20 s apart | recommended |

### 12.1 Compatibility

Tern is meant to grow without cutting radios off from each other. Two kinds
of change are told apart:

- **A break** changes something a receiver has to know to decode: the
  layout or the coding of a frame, a sync word, the meaning of a field that
  is assigned. It takes a new `version` in the head (§5.2). Radios of
  different versions do not talk to each other; they see each other's
  transmissions as a busy channel. A break is rare, and everything that
  needs one is collected for it.
- **An addition** takes one of the free numbers of §12.2 and needs no new
  `version`: a kind, a profile, a payload format, a block type of the side
  channel, a flag or capability bit, a reserved byte.

The rules that make additions safe:

1. A receiver MUST **ignore what it does not know**: the payload of an unknown
   kind or profile (the channel still counts as busy), a payload whose
   format byte it does not know, a side channel block of an unknown type,
   and every bit and byte that is reserved.
2. A sender MUST send **reserved bits and bytes as 0**.
3. Every DATA payload of a service MUST **begin with a format byte**. A new
   layout takes a new format number; the old one stays valid. Exempt are
   the payloads that are older than this rule: the text of the kinds 2
   and 3 (§8.1; behind the origin in a relayed copy, §9.1.1 and §9.2) and
   the segments of the data link (§9.5).
4. A station MUST NOT assume what the other side can do: it reads the
   capability bits of the head (§5.2) or the station information (§9.4).
5. An addition gets a line in the change log and its number in §12.2
   **before** it is built.

### 12.2 Assigned numbers

| What | Assigned | Free |
|---|---|---|
| `version` (§5.2) | 1: 0.1 to 0.3 · 2: 0.4 · 3: 0.5, 0.6 and 1.0 · 0 not used and not assigned | 4–15 |
| Sync words (§3.2) | HEAD, DATA, DATA fast, DATA long, END, VOICE of the profiles 0, 2, 3, 5, 6 · withdrawn and not assigned again: `0xF4C8`, `0xDA8C` | new words from `tools/design/sync_search.py` |
| Profiles (§6) | 0 L12 · 2 O12 · 3 Q12 · 5 Q25 · 6 P12 · withdrawn and not assigned again: 1, 4 | 7 (FSK layer) · 8–15 (linear layer, §7.5) |
| Kinds (§8.1) | 1 voice · 2 text · 3 message · 4 ack · 5 query · 6 answer · 7 beacon · 8 repeat request · 9 data · 10 room text · 11 room copy · 12 room request · 13 repeater report · 0 not used and not assigned | 14–15 |
| Head flags (§5.2) | bit 7 relay wanted · bits 6–5 hops left · bit 4 relayed copy · bit 3 ack wanted · bit 2 repeated · bit 1 held | bit 0 |
| Capabilities (§5.2) | bit 0 linear layer · bit 1 wide width · bit 2 40 kHz · bit 3 eight levels | none |
| Side channel blocks (§5.3) | 0 head · 1 text · 2 via | 3–255 |
| Answer payload (§8.2) | format 1, bytes 0–10 (byte 10 bit 0 files) | byte 10 bits 1–7 · bytes 11–16 · formats 2–255 |
| Data link ports (§9.5) | 0 the radio's data port · 1 files (§9.8) | 2–15 |
| File records (§9.8) | types 1–6 · refuse reasons 1–4 · done results 0–1 | types 7–255 · reasons 5–255 · results 2–255 |
| Implementations, hardware (§8.2) | see §12.3 | see §12.3 |
| Repeat request payload (§8.3) | format 1 | formats 2–255 |
| Station information (§9.4) | format 1, bytes 0–16 · modes bits 0–2 and 4–6 (bit 3 withdrawn and not assigned again) · flags bits 0–5 | modes bit 7 · flags bits 6–7 |
| Station information, further frames (§9.4, §9.6) | format 2 (messages waiting), bytes 0–13 · format 3 (a room) · format 4 (stations in reach), bytes 0–15 · format 5 (a notice), bytes 0–16 · format 6 (a neighbour), bytes 0–16 · format 7 (rooms of a station), bytes 0–16 | format 2 bytes 14–16 · format 4 byte 16 · format 6 byte 1 bit 6 · formats 8–255 |
| Repeater report payload (§8.5) | format 1, bytes 0–14 | bytes 15–16 · formats 2–255 |
| Interval of presence in `profile` (§9.4) | 0–4 | 5–15 |
| Room payloads (§9.6) | kind 10: formats 1 and 2 · kinds 11, 12: format 1 | kind 10: formats 3–255 · kinds 11, 12: formats 2–255 · kind 12 bytes 8–16 |
| DATA frame formats (§5.4) | 0 DATA · 1 DATA fast · 2 DATA long | 3–15 |

M17 (§6.1) has its own numbers; none of them are assigned here. How a
number is asked for, and which numbers are for experiments: §12.4.

### 12.3 Implementations and hardware

What an answer tells about the station that sends it (§8.2 bytes 6–9).
The numbers name things, they do not rank them, and a station MUST NOT
behave differently because of them.

**Implementation:** the software that speaks Tern.

| Number | Name | What it is | Maintainer |
|---|---|---|---|
| 0 | – | not told | |
| 1 | OpenRTX | OpenRTX with the Tern mode, firmware for handheld radios | DO1XX |
| 2 | crabRepeater | repeater and network node | DO1XX |
| 3 | Tern tools | the host tools of this repository (`tools/tern_link`) | DO1XX |
| 4 | crabOS | firmware for handheld radios, written from scratch | DO1XX |
| 5–239 | | free | |
| 240–255 | | experiments, used without asking | |

**Hardware:** what the implementation runs on.

| Number | Name | What it is |
|---|---|---|
| 0 | – | not told |
| 1 | C62 | Retevis C62 |
| 2 | Pluto | SDR of the ADALM-Pluto kind (AD936x with its own processor) |
| 3 | Sound card | a computer with a sound card at an FM transceiver |
| 4 | SX1255 | SDR board with the Semtech SX1255 at a small computer (the SXceiver on a Raspberry Pi) |
| 5–239 | | free |
| 240–255 | | experiments, used without asking |

**Release:** a number per implementation that grows with every release
handed out and never goes back; 0 for a build that is no release. Each
implementation keeps its own count (one more per release, or the count of
its changes) and says in its own notes what a release contains.

A new implementation or a new hardware gets its number on request and
before it goes on the air with it (§12.1 rule 5, §12.4). Until then it uses
a number of 240–255.

### 12.4 Number assignment

The numbers of §12.2 and §12.3 are assigned by the maintainer of this
specification, free of charge.

1. **Asking.** A number is asked for with an issue in the public
   repository of Tern, https://github.com/crabsdr/tern-digital-voice.
   The issue says which table, who asks (a callsign or a name that can be
   reached), and what the number is for.
2. **Implementations and hardware (§12.3).** Everyone who asks gets a
   number, in the order of asking. The implementation is not examined for
   it; a number says nothing about conformance (§13).
3. **Everything else (§12.2):** kinds, profiles, sync words, side channel
   block types, payload formats, ports of the data link, record types,
   flag and capability bits, reserved bytes. The issue describes the
   addition completely: layout, who sends it when, and what a station does
   that does not know it. A number is assigned when the addition follows
   the rules of §12.1, and it is entered in §12.2 with the next revision of
   this document. An addition MUST NOT be sent on the air under a number
   that is not assigned to it, except under a number for experiments.
4. **Experiments.** In every table whose numbers fill a whole byte
   (implementations, hardware, side channel block types, payload formats,
   record types of §9.8), the numbers 240–255 are for experiments. They are
   never assigned and MAY be used without asking. Two experiments can
   collide; a station MUST NOT rely on what such a number means at another
   station it has not agreed with, and software handed out to others
   SHOULD NOT send them. The small tables (kinds, profiles, ports, DATA
   frame formats, bits) have no numbers for experiments.
5. **For good.** A number that was assigned is not given to something else
   later, also when its use has ended.

## 13. Conformance

### 13.1 Roles

An implementation conforms to this specification in one or more **roles**.
One device may take several: a handheld radio set up as a gateway is a
Radio, a Host and a Gateway. A device is a Radio or a Four-level radio,
not both.

| Role | What it is |
|---|---|
| Radio | a station with an operator that sends and receives speech, texts and messages, with four and with eight levels |
| Four-level radio | a radio whose hardware has four levels only, such as an FM transceiver at its data connector |
| Repeater | a station that regenerates on one frequency what it receives on another (§10) |
| Host | a station that offers rooms (§9.6) |
| Gateway | a host with a link: it carries messages, texts, rooms and queries between two channels (§9.7) |

An implementation conforms in a role when it

1. meets every requirement of the sections that the table of §13.2 marks
   M for that role,
2. meets every requirement of each optional function (O) it offers, and
   does not send what belongs to a function it does not offer,
3. follows the compatibility rules of §12.1, and
4. reproduces the test vectors (§13.6).

SHOULD and RECOMMENDED leave room for a reason not to follow; an
implementation that does not follow says so in its documentation.

### 13.2 Functions by role

M: mandatory. O: optional. –: not part of the role.

| Function | Section | Radio | Repeater | Host | Gateway |
|---|---|---|---|---|---|
| Narrow width with four levels: modulation, preamble, both polarities on reception | §2 | M | M | M | M |
| Frames of eight levels in the narrow width, sent and received; capability bit 3 is set exactly when they are received | §2, §3, §7.2 | M | O | – | – |
| Frames, sync words, channel coding | §3, §4 | M | M | M | M |
| HEAD, END, DATA, DATA fast and DATA long frames, sent and received | §5, §7.1 | M | M | M | M |
| Receiver rules: unknown version, kind, profile or sync word counts as a busy channel | §5.2, §7.2, §12.1 | M | M | M | M |
| Channel access | §8.4 | M | M | M | M |
| Quality byte and capability bits in every head | §5.2, §7.3 | M | M | M | M |
| Voice in the profiles L12 and O12, sent and received, with the side channel and late entry | §5.3, §6, §7.2 | M | – | – | – |
| Voice in the profiles P12 and Q12, sent and received | §6, §7.2 | M | – | – | – |
| Wide width and the profile Q25; it needs the eight levels of the narrow width as well (§5.2); capability bit 1 is set exactly when it is received | §2, §6, §7.2 | O | O | – | – |
| Text to everyone and to groups, received and shown once | §9.2, §9.3 | M | – | – | M |
| Message to the station: all blocks, ack, repeat request, shown once; at least 1024 bytes | §5.4, §9.1 | M | M | – | M |
| Message, text and query as sender | §8.4, §9.1, §9.2 | M | O | – | M |
| Query answered, unless the operator has turned answering off | §8.2, §9.4 | M | M | M | M |
| Relaying of messages and texts; off unless the operator turns it on | §9.1.1, §9.2 | O | – | – | – |
| Beacon and station information | §9.4 | O | M | M | M |
| Presence at a repeater | §9.4 | O | O | – | – |
| Data link, port 0 | §9.5 | O | – | – | – |
| Files | §9.8 | O | – | – | – |
| Rooms as reader and writer | §9.6 | O | – | – | M |
| Roaming, with the modes off, suggest and auto | §9.9 | O | – | – | – |
| Neighbours (format 6) and a schedule of beacons | §9.4 | – | O | – | – |
| Rooms as host | §9.6 | – | O | M | M |
| A link: messages, texts, rooms and queries carried between two channels | §9.7 | – | – | – | M |
| Regeneration of every frame, marking, quality, end of a transmission, the repeater as a station | §10.1–§10.7 | – | M | – | – |
| Regeneration of voice: every profile the station information names (§9.4 byte 11), at least one of them | §10.1, §10.2 | – | M | – | – |
| Store and forward with taking over | §10.8 | – | O | – | – |
| Repeater report | §8.5, §10.10 | – | O | – | – |
| Network of repeaters: couplings and their commands, rooms carried, via blocks | §5.3, §10.11 | – | O | – | – |
| M17 stream mode as companion mode | §6.1, §10.9 | O | O | – | – |
| Linear layer | §7.5 | – | – | – | – |

The linear layer is reserved: an implementation of this version MUST NOT
set capability bit 0 or bit 2 and MUST NOT send a profile number of 8–15.
The profile numbers 1 and 4 are withdrawn and MUST NOT be sent (§6).
For a radio the M17 companion mode is RECOMMENDED.

A **Four-level radio** meets everything the column Radio marks M, except
the two rows on eight levels: it sends and receives L12 and O12, leaves
capability bit 3 clear, MUST NOT send P12, Q12 or Q25, and treats them as
profiles it does not know (§7.2).

### 13.3 What a claim says

A claim of conformance names the version of this specification, the role
and the optional functions, for example "Tern 1.0 Radio with wide width,
data link and files". The numbers of §12.3 say what an implementation is,
not whether it conforms.

### 13.4 Limits an implementation may set

An implementation MAY limit what it keeps: the stations in its heard list,
the rooms it follows, the messages a repeater or a gateway holds, the size
of a file it takes. Where this specification names a least number (a
message of 1024 bytes, §5.4; 32 relayed pairs, §9.1.1; 32 texts of a room,
§9.6), a conforming implementation keeps at least that. What is beyond a
limit is refused or dropped in the way the section of the function says,
never accepted in part and reported as complete.

### 13.5 The reference implementation

The library `lib/tern` and the tools of this repository implement this
specification and are tested against it, but they are not the
specification. Where the library and this text disagree, the text counts,
and the difference is an error to be reported (§12.4 item 1).

### 13.6 Test vectors

The repository holds test vectors in `tests/vectors/`. They are text
files; the head of each file describes the format. A vector gives the
fields of a frame and the stages of §4.1 under the names of that table
(`info`, `info_tail`, `coded`, `matched`, `interleaved`, `air` where
frames are spread, `whitened`, `symbols`). The stages 0 to 6 are given
as bits in the order of transmission, packed most significant bit first.
`symbols` is the whole frame as it is on the air: the 16 symbols of the sync word, then those of
stage 7. Where frames are spread, the stages 0 to 4 are given for every
voice frame (DATA long frame) and `air`, `whitened` and `symbols` for
every frame on the air. A transmission is given segment by segment as
symbols, with its head, its payloads and its side channel bytes; the
preamble has 80 ms and the END frame repeats the head unchanged.

| File | What it holds | Sections |
|---|---|---|
| `crc.txt` | CRC-16, CRC-8 and CRC-32 of given bytes | §4.2, §9.8 |
| `pn9.txt` | the whitening sequence | §4 step 6 |
| `sync.txt` | the ten sync words, the preamble and the switch frame as symbols | §2.2, §3.2 |
| `callsign.txt` | callsigns and addresses with their 48-bit values | §5.1 |
| `head.txt` | HEAD, narrow END and wide END frames and the head of a message: fields and every stage | §4, §5.2, §5.5 |
| `voice.txt` | VOICE frames of every profile, L12 with the spreading over frames: every stage | §4, §5.3, §6 |
| `data.txt` | DATA, DATA fast and DATA long frames (with the spreading): every stage | §4, §5.4 |
| `side.txt` | side channel blocks: head, text and via, and their order in a transmission without and with text, at a station and at a repeater in a network | §5.3 |
| `transmission.txt` | whole transmissions from the preamble to the END frame, frame by frame as symbols: voice with four and with eight levels, narrow and wide, a message, data in DATA and DATA fast, a beacon | §7.1 |

An implementation that conforms (§13.1) MUST reproduce the vectors: its
encoder produces every stage and the symbols of every vector bit for bit,
and its decoder returns the information bits of every vector from its
symbols. The codec payloads of the vectors are fixed patterns, not speech;
no codec is needed for them.

The vectors are generated from the reference implementation by
`tools/tern_vectors`, and `ctest` generates them again and compares. They
do not replace this text: where a vector and the text disagree, the text
counts, and the difference is an error to be reported (§12.4 item 1).
`tools/second/` holds a second implementation of the frame level that was
written from this text alone and is compared with the vectors and with the
reference implementation in both directions.

## 14. Security considerations

**Nothing is secret.** This specification defines no encryption, and in
the amateur service a transmission MUST NOT be encrypted to hide its
meaning (§15); the whitening of §4 is a fixed, published sequence. Speech, texts, messages to
one station, the texts of a room, files, the bytes of the data link,
beacons and reports of presence can be read and kept by everyone in range.
An implementation MUST NOT present a message to one station as private.

**Nothing is authenticated.** A callsign is what the sender puts into
`src`; a receiver cannot tell a forged head from a real one. What follows
from that:

- A forged ack (kind 4), also one with `held` or `relayed copy`, makes a
  sender take a message for delivered or held. A forged repeat request
  makes it send again.
- A forged beacon with station information can tell a radio a wrong time,
  rooms that do not exist, messages that do not wait, the shift bit, or
  the bit that makes radios report their presence once a minute. A forged
  neighbour (format 6) can try to lure radios to another frequency; a
  radio transmits there only after it has heard that callsign there itself
  and only inside its bands (§9.9).
- A forged frame of format 7 makes a repeater in a network carry rooms
  nobody listens to, for 15 minutes.
- A forged command `link` couples a repeater with another, or ends a
  coupling; the operator can keep temporary couplings to a list of
  callsigns, and an unused one ends after 15 minutes (§10.11).
- A forged copy of a room text, or a beacon with another run, shows a text
  nobody wrote or makes radios drop what they knew of a room.
- A recorded transmission can be sent again later: the number of a
  transmission has 8 bits and no time. A receiver shows a copy once only
  for as long as it remembers the pair of origin and number.

An implementation therefore MUST NOT do anything on the strength of a
callsign alone that its operator would not accept from a stranger. A
repeater takes only harmless commands over the air (§10.7). A clock set
from a beacon SHOULD be used for showing the time and for nothing that
matters. A file is taken only when the operator says so (§9.8).

**What comes from the air is not trusted.** Every count, length, number and
offset in a frame is chosen by the sender: `count` and the block numbers
(§5.4), the bitmap of a repeat request (§8.3), the total length and the
segment of a text block (§5.3), the length of a record and the offset of a
piece (§9.8), the place of a room in a list (§9.6). An implementation MUST
check each of them against its buffers before it uses it, and MUST go on
working after any sequence of frames a transmitter can send. Text is
checked as text: invalid UTF-8, control characters and names of files are
handled as §9.4 (format 5) and §9.8 say, and a name is never used as a
path. The checksums of §4.2 guard against noise, not against intent: one
random frame in 65 536 passes the CRC-16, one voice frame in 256 the CRC-8,
and the CRC-32 of a file tells nothing about who made it.

**The data port.** The bytes a data link delivers come from a stranger. The
program on the computer has to treat them so; a radio MUST NOT interpret
them, and MUST NOT open or run a file it has taken.

**Keeping the channel.** Everyone who transmits can keep a channel busy,
with or without Tern. Inside the protocol the automatic senders matter:
relays, gateways, hosts, beacons, reports of presence and the answers to a
query. One forged query to everyone makes every station answer; the channel
access of §8.4 spreads the answers but does not prevent them. The rules
that bound this are part of the protocol and MUST be kept: the loop
protection (§9.1.1), "shown once" and "carried once" (§9.2, §9.7), the
limits on attempts and on the age of what is held (§9.1, §10.8). Every
store is finite (§13.4): an implementation MUST bound the messages it
holds, the texts it keeps and the stations it remembers, so that no sender
can fill its memory.

**Where a station is.** Beacons, reports of presence, the list of stations
in reach, the locator of the station information and every head tell when
and where a callsign is active, to everyone. The functions that send
without the operator keying are off unless the operator turns them on
(§9.4), and an implementation SHOULD tell the operator what it sends by
itself.

**Outside this specification.** The link between repeaters of a network
(§10.11) and the link between hosts of a room (§9.6) are not part of this
document. Who builds one SHOULD make sure that only the stations meant can
feed it. For M17 the considerations of [M17] apply.

## 15. Regulatory considerations

This section is informative and no legal advice. What a station may do is
decided by the licence of its operator and by the rules of the
administration where it stands.

**Service and bands.** Tern is made for the amateur service. A narrow
transmission fits a channel of 12.5 kHz and a wide one a channel of 25 kHz
(§2.1); which segments of a band are open to digital voice and data of
these widths follows from the band plan of the region. Not every band plan
has channels of 25 kHz.

**Identification.** Every transmission carries the callsign of its sender
in the clear, in `src` of the HEAD and the END frame and, in speech, again
in the side channel (§5.3), in an encoding that is published here (§5.1). A
relay and a gateway send what they pass on under their own callsign and
name the origin in the payload (§9.1.1, §9.7). A repeater regenerates the
frames of the station it repeats, marks them (§10.3) and identifies itself
with its beacon at the interval its licence asks for (§10.7). Where the
rules ask for identification in speech or in Morse code, the station has to
add it; this specification defines none.

**No encryption.** Nothing in Tern hides the meaning of what is sent, and
the codecs it uses are published [CODEC2] [RFC6716]. The data link (§9.5)
and files (§9.8) carry bytes as they are given: that these bytes are not
encrypted where the rules forbid it is the responsibility of the operator
who sends them.

**Stations that transmit by themselves.** Relays (§9.1.1, §9.2), gateways
with a link (§9.7), hosts of rooms (§9.6), repeaters (§10), beacons and
reports of presence (§9.4) transmit without an operator keying. Many
administrations treat such a station as automatic or unattended and ask
for a licence of its own, a notification, or limits on power and
frequency. This is why these functions are off unless the operator turns
them on. The answer to a query (§9.4) is sent by itself as well and can be
turned off.

**Messages of others.** A repeater that keeps messages (§10.8), a host and
a gateway pass on what other stations wrote. The rules of the amateur
service on content apply to it, and in some countries the operator of the
passing station answers for it.

**Only amateur radio.** Some administrations allow repeaters to be linked
over the internet; Tern links them only over amateur radio networks and
channels of the amateur service (§10.11), so that what a Tern station
hears was carried by the amateur service from end to end.

**Shifts.** The repeater shifts of §10.7 are an example for IARU Region 1
[IARU-R1]; other regions and countries use other values.

**Length of a transmission.** A repeater ends a transmission at its time
limit (§10.5). Rules that limit the length of a transmission or ask for
pauses are met by setting that limit.

## 16. References

### 16.1 Normative references

| | |
|---|---|
| [RFC2119] | Bradner, S., "Key words for use in RFCs to Indicate Requirement Levels", BCP 14, RFC 2119, March 1997. |
| [RFC8174] | Leiba, B., "Ambiguity of Uppercase vs Lowercase in RFC 2119 Key Words", BCP 14, RFC 8174, May 2017. |
| [RFC3629] | Yergeau, F., "UTF-8, a transformation format of ISO 10646", STD 63, RFC 3629, November 2003. |
| [RFC6716] | Valin, JM., Vos, K. and T. Terriberry, "Definition of the Opus Audio Codec", RFC 6716, September 2012, with the updates of RFC 8251, October 2017. A packet is carried whole, with its TOC byte (§6). |
| [CODEC2] | Rowe, D., "Codec 2", https://github.com/drowe67/codec2, modes 3200 and 1600 as the library implements them in version 1.0. A codec frame is 64 bits in 8 bytes, as `codec2_encode` writes them in its default packing, the first byte first; mode 3200 has a frame every 20 ms, mode 1600 every 40 ms (§6). |
| [M17] | M17 Project, "M17 Protocol Specification", version 2.1.x (2.1.1 of 2026-11-19 when this was written), https://spec.m17project.org. Normative for the companion mode only (§6.1, §10.9). |
| [MAIDENHEAD] | The locator system of the IARU ("Maidenhead locator"), as described in the VHF Managers Handbook of IARU Region 1; six characters (§9.4). |

### 16.2 Informative references

| | |
|---|---|
| [CRC-CAT] | Cook, G., "Catalogue of parametrised CRC algorithms", https://reveng.sourceforge.io/crc-catalogue/. The CRC-16 of §4.2 is listed there as CRC-16/IBM-3740 (also called CRC-16/CCITT-FALSE), the CRC-32 of §9.8 as CRC-32/ISO-HDLC. The CRC-8 of §4.2 is not in the catalogue. |
| [IEEE802.3] | IEEE Std 802.3, "IEEE Standard for Ethernet", frame check sequence: the polynomial of the CRC-32 of §9.8. |
| [O.150] | ITU-T Recommendation O.150, "General requirements for instrumentation for performance measurements on digital transmission equipment": the pseudo-random sequence of 511 bits with x⁹ + x⁵ + 1 (PN9, §4 step 6). |
| [LARSEN] | Larsen, K. J., "Short convolutional codes with maximal free distance for rates 1/2, 1/3, and 1/4", IEEE Transactions on Information Theory, vol. 19, no. 3, May 1973: the generators of §4 step 2. |
| [QPP] | Sun, J. and O. Y. Takeshita, "Interleavers for turbo codes using permutation polynomials over integer rings", IEEE Transactions on Information Theory, vol. 51, no. 1, January 2005 (§4 step 4). |
| [ALAMOUTI] | Alamouti, S. M., "A simple transmit diversity technique for wireless communications", IEEE Journal on Selected Areas in Communications, vol. 16, no. 8, October 1998 (§7.5). |
| [DMR] | ETSI TS 102 361-1, "Digital Mobile Radio (DMR) Systems; Part 1: DMR Air Interface (AI) protocol" (Annex B). |
| [IARU-R1] | IARU Region 1, VHF Managers Handbook: band plans for 145 MHz and 435 MHz (§10.7). |
| [LIBOPUS] | Xiph.Org Foundation, libopus 1.5.2, https://opus-codec.org: the encoder whose choice of the audio bandwidth §6 describes. |

## Annex A (informative): Choice of the channel code

`tools/design/fec_compare.py` (BPSK/AWGN, int8 soft bits, n = 352) compared
the convolutional code of M17 (K = 5, rate 1/2, generators 0x19 and 0x17,
which the first draft of Tern used as well) with K = 7, K = 9 at rates 1/2
and 1/3, and a PEG LDPC code of the same size
(`tools/design/results/fec_compare.md`). All candidates carry the same
information bits in the same 352 channel bits, so the M17 code stands here
for comparison only, without the puncturing M17 itself applies.
Es/N0 for 1 % frame errors:

| Frame | M17 code (K = 5) | K = 9 rate 1/2 | K = 9 rate 1/3 | LDPC |
|---|---|---|---|---|
| 168 info bits (Voice frame of version 0.3) | 0.84 dB | **−0.56 dB** | −0.29 dB | −0.59 dB |
| 96 info bits (Range frame of version 0.3) | −0.32 dB | −1.60 dB | **−2.91 dB** | −2.85 dB |

K = 9 rate 1/2 gains 1.4 dB over the K = 5 code on the Voice frame; the rate-1/3 code
with 40 repeated bits gains 2.6 dB on the frame of 96 bits. The LDPC code is
equal within noise at 1 % and worse at 10 %, and would need a second decoder
type, so it was not adopted. Uniformly puncturing the rate-1/3 code to
rate 1/2 drops exactly one generator and costs 0.27 dB, hence two mother
codes. The int8 quantisation of the soft bits costs 0.02 dB.

Between the two the border lies at a code rate of 4/9. The Voice frame of
version 0.4 (152 bits with tail, rate 0.43) loses 4.7 % of its frames at
C/N 5.0 dB with the rate-1/2 code and 48 repeated bits, and 2.2 % with the
rate-1/3 code punctured by 104 bits (`tools/tern_sim --profile 1`, 4800
frames each). Head and data frames (rate 0.48) stay with rate 1/2.

The curves measured in the channel simulator (`tools/tern_sim`, C/N in the
channel bandwidth, FM discriminator) are in Annex B.

## Annex B (informative): Simulated thresholds

`tools/sim_sweep.py` runs `tools/tern_sim` (FSK through an IF filter of
the channel width, AWGN, limiter-discriminator, audio low-pass, reference
receiver of `lib/tern`) over C/N. C/N is measured in a noise bandwidth
equal to the channel width (12.5 kHz narrow, 25 kHz wide). 250
transmissions of 24 voice frames per point, a random sampling offset per
transmission; `tools/results/sim_sweep.csv`, 2026-12-05:

| Profile | Width | Levels | Opus | Code rate | C/N at 1 % lost frames | C/N at 10 % |
|---|---|---|---|---|---|---|
| L12 | 12.5 kHz | 4 | – (Codec2 1600) | 0.23 | 3.8 dB | 2.7 dB |
| P12 | 12.5 kHz | 8 | 8 kbit/s | 0.65 | 8.3 dB | 7.2 dB |
| O12 | 12.5 kHz | 4 | 7 kbit/s | 0.86 | 9.1 dB | 7.7 dB |
| Q12 | 12.5 kHz | 8 | 10 kbit/s | 0.80 | 9.9 dB | 8.8 dB |
| Q25 | 25 kHz | 8 | 16 kbit/s | 0.60 | 7.6 dB | 6.7 dB |

For the same transmitter power a wide channel has 3 dB more noise, so in
narrow-equivalent terms Q25 needs 10.6 dB. P12 carries speech to 8 kHz at
0.8 dB less than O12 needs for speech to 6 kHz; Q12 needs 0.8 dB more than
O12 for 3 kbit/s more speech. The eight-level receiver fits DC and level
through its decisions (§7.2); without that fit Q12 needed 11.4 dB. A single head
frame (rate 0.48) decodes in six of ten cases at 4.0 dB and in nine of ten
at 5.0 dB, so L12 speech reaches farther than its head: the receiver then
opens on the VOICE sync word and learns the callsign from the side channel
(§7.2). Below 4 dB the limit is synchronisation and the discriminator, not
the code; adding the soft bits of both head frames and acquiring over a
longer window are open items of the receiver, not of the air format.
T_fast of §9.5, 9.0 dB, is read from this table for a frame of the size of
DATA fast; it holds until measurements on radios replace it. L12 frames carry no checksum:
"lost" means a frame with at least one wrong bit, and such a frame is
still played (§6).

**Eight levels** (`tools/eight_sweep.py`, `tools/results/eight_sweep.md`,
2026-12-05, the same channel model). The deviation of §2.1 was chosen
from this sweep of Q12:

| Symbol +1 | Outer symbol | Occupied bandwidth (99 %) | C/N at 1 % lost frames |
|---|---|---|---|
| 343 Hz | 2400 Hz | 8.4 kHz | 10.9 dB |
| 370 Hz | 2590 Hz | 8.8 kHz | 10.3 dB |
| 390 Hz | 2730 Hz | 9.1 kHz | 9.9 dB |
| 410 Hz | 2870 Hz | 9.5 kHz | 9.6 dB |
| 429 Hz | 3000 Hz | 9.7 kHz | 9.5 dB |

The four-level signal, measured the same way, occupies 8.9 kHz. 390 Hz
keeps the occupied bandwidth of eight levels within that of four
levels plus 0.2 kHz and the RMS deviation equal to theirs.

What an imperfect station costs (C/N at 1 % lost frames; a run of its own,
in which Q25 came out 0.1 dB above the first table):

| Case | Q12 | Q25 |
|---|---|---|
| none | 9.9 dB | 7.7 dB |
| carrier offset 500 to 900 Hz, sample clock 30 ppm off | 9.9 to 10.0 dB | 7.7 dB |
| discriminator inverted | 9.9 dB | – |
| transmitter cuts the deviation off at 3150 Hz (6300 Hz wide) | 10.2 dB | 7.7 dB |
| transmitter's eight-level deviation 10 % low | 10.7 dB | 8.1 dB |
| transmitter's eight-level deviation 10 % high | 9.5 dB | 7.5 dB |

The deviation of an FM chip weighs about twice as much with eight levels
as with four: neighbouring levels lie 780 Hz apart in place of 1600 Hz
(narrow). These numbers are those of the simulator; measurements on
radios are to follow.

For comparison, analogue FM in the same channel model (1 kHz tone, 1.5 kHz
deviation, de-emphasis, 300–3000 Hz): 12 dB SINAD at C/N 7.0 dB, 20 dB
SINAD at 13 dB.

Tern beside M17 and DMR (2026-11-17; the comparison program uses decoder
tables of other projects and is not part of this repository): the same FM
channel, each mode
with its own air format (M17 stream frames as the M17 specification 2.0.10 [M17],
DMR voice bursts with AMBE+2 3600x2450 FEC from mbelib-neo, ±648/±1944 Hz,
RRC α 0.2 [DMR]), an ideal receiver in time for all of them, a frame lost when
one information bit is wrong:

| Mode | C/N at 1 % lost frames | C/N at 10 % |
|---|---|---|
| Tern L12 | 3.1 dB | 2.1 dB |
| M17 stream (Codec2 3200) | 6.8 dB | 5.7 dB |
| DMR (AMBE+2, all 49 bits) | 10.3 dB | 8.2 dB |
| DMR (only the 24 bits under Golay) | 6.2 dB | 4.5 dB |
| Tern O12 | 9.2 dB | 7.7 dB |

The ideal timing makes L12 0.6 to 0.7 dB better than in the table above; O12
comes out the same. DMR leaves 25 of its 49 bits unprotected:
counted on every bit it needs more than O12, counted on the protected
bits alone it lies between L12 and M17. Soft Golay decoding (mbelib-neo,
reliabilities from the soft bits as they are) did not improve on hard
decisions and is left out.

## Annex C (informative): Fading and diversity

`tools/fade_sweep.py --final`: Rayleigh fading (Jakes), mean C/N at which
5 % / 1 % of the voice frames are lost; `tools/results/fade_final.md`. A
Doppler shift of 2 Hz is walking pace on 70 cm, 20 Hz is 50 km/h on 70 cm
or 150 km/h on 2 m.

| Profile | 2 Hz | 20 Hz | 40 Hz | 20 Hz, two receive branches |
|---|---|---|---|---|
| L12 | 12.3 / 18.2 dB | 9.4 / 13.2 dB | 9.0 / 12.3 dB | 3.7 / 5.8 dB |
| P12 | 20.4 / 28.9 dB | 23.4 / 28.8 dB | 22.3 / 27.2 dB | 12.2 / 15.6 dB |
| O12 | 21.9 / > 30 dB | 28.2 / > 30 dB | 28.7 / > 30 dB | 14.1 / 18.8 dB |
| Q12 | 22.0 / 29.9 dB | 29.2 / > 30 dB | > 30 / > 30 dB | 14.9 / 20.7 dB |
| Q25 | 20.7 / 29.7 dB | 22.4 / 27.7 dB | 21.9 / 26.4 dB | 11.8 / 15.2 dB |

2026-12-05, 300 transmissions of 24 voice frames per point.

- A moving station needs a real code. L12 is the profile for it; of the
  Opus profiles P12 and Q25 hold, O12 and Q12 do not: at 20 Hz they ask
  for more than 28 dB at 5 % lost frames. O12 and Q12 are for stations
  that stand still. *Open:* M17 frames are not measured in this
  simulator yet.
- Spreading the L12 frame over four frames (§4 step 5) gained 2.1 to
  2.6 dB at 5 % and 3.3 to 4.3 dB at 1 % (`tools/results/fade_sweep.md`,
  the candidates before version 0.4). For the weaker codes it helps only
  in fast fading and costs up to 2 dB in slow fading, so only L12 is
  spread. Eight frames would gain another 0.5 to 1.6 dB for 160 ms more
  delay.
- The side channel of 8 bits instead of 32 gained 0.7 to 1.1 dB for L12
  in fading, through the lower code rate.
- **Two receive branches**, added in phase before the discriminator, gain
  5 to 15 dB in every profile. This is the largest step by far and needs
  nothing from the other station.
- Two transmit antennas with a phase turning at 25 Hz gained 2.6 dB for L12
  in slow fading, nothing in fast fading, and cost the weak code of O12
  7 dB. A station MAY use them with L12.

## Annex D (informative): Throughput of the data link

Measured through the channel model with the whole stack (`tools/tern_link`,
`tools/link_sweep.py`, `tools/results/link_sweep.md`; 10 000 bytes, the
240 ms preamble of §2.2), net bytes per second:

| C/N | DATA | DATA fast |
|---|---|---|
| 5 dB | 101 | 74, not in every run |
| 6 dB | 152 | 94 |
| 8 dB | 193 | 202 |
| 9 dB | 193 | 315 |
| ≥ 10 dB | 193 | 359 |
| fading 20 Hz, mean 20 dB | 141 | 107 |
| fading 2 Hz, mean 20 dB | 124 | 160 |

With the 80 ms preamble of an SDR radio: 218 and 406.

## Annex E (informative): Change log

Section numbers and the names of the profiles are those of the version
that made the entry: Long range is L12, HD narrow is O12, HD was O25 and
Voice was C12. Section numbers are given as they were, except that
the old §4.1, §4.3 and §4.4 are called Annex A, B and C and an item n of §10
is called §10.n.

- 1.0-rc1 (2027-01-01): the candidate text is release candidate 1 of
  version 1.0. The entries marked "1.0 (candidate, …)" below are the steps
  that led to it. Wordings only: the example head of §5.2 has the
  capabilities of a radio with Q25, §13.2 says that Q25 needs the eight
  levels of the narrow width, the part of a file a receiver keeps is
  marked fixed in §12, as §9.8 has it. Nothing on the air changes.
- 1.0 (candidate, 2026-12-17): four places the second implementation
  found open are written down as the reference implementation does it:
  order of the side channel blocks beside a text (§5.3), which frames wait
  for the sync word behind them and how one is found once locked (§3.2),
  a DATA long frame whose fourth frame is missing (§4 step 5).
- 1.0 (candidate, 2026-12-18): an END frame whose sync word is not found
  behind DATA frames decodes as a DATA frame with a good CRC-16; a receiver
  takes such a frame as the END frame when the frame holds the head of the
  transmission, and drops it when the receiver has no head (§3.2). The
  reference implementation took it as block 0.
- 1.0 (candidate, 2026-12-17): contradictions found by the second
  implementation settled, no change of the air format: the example of
  §5.2 is speech to everyone (§7.4, §7.5, §9.3), texts and messages name
  DATA long (§8.1, §9.1), §13.6 says what a vector holds; wordings.
- 1.0 (candidate, 2026-12-04): structure for 1.0, no change of the air
  format: requirement language and glossary (§1.4, §1.5), names for the
  stages of the coding chain (§4.1), number assignment (§12.4), conformance
  (§13), security and regulatory considerations (§14, §15), references
  (§16). Reasons and simulations are Annexes A to D.
- 1.0 (candidate, 2026-12-05): speech has no targets: it goes to
  everyone, and a radio plays all speech on its channel (§9.3). Between
  repeaters speech goes only over couplings, fixed by the operators or
  begun by a station with `link`, one at a time per repeater, ended at
  the repeater that began it or after 15 minutes without speech; `link
  off` sets fixed couplings aside for 15 minutes without speech; coupled
  repeaters form a conference (§10.7, §10.11).
- 1.0 (candidate, 2026-12-05): repeaters link only over amateur radio
  networks (HAMNET, 44.128.0.0/10) or channels of the amateur service,
  never over the internet, and drop what comes from other addresses;
  receivers at other sites that feed a repeater as well (§9.6, §10.11,
  §15).
- 1.0 (candidate, 2026-12-05): the rooms of a repeater are always in the
  network, when used, or only here; the room named as the repeater is only
  here (§10.11). Radios are not told which room is only here
  (§9.3).
- 1.0 (candidate, 2026-12-05): networks made exact where the first
  repeater had to choose: a carried room is known by name and hosted by
  each repeater; texts of kind 2 to its group count; speech and messages
  to a station, within 30 minutes and at 4 dB; what cannot begin within
  2 s is dropped; one choice where two began together; one period of
  beacons in a network; how the balance is measured (§9.4, §10.11).
- 1.0 (candidate, 2026-12-05): roaming made exact where the first
  implementation had to choose: the C/N each profile needs in 12.5 kHz,
  M17 and Q25 included; a neighbour's offset only for the sender's period;
  an unknown upward reserve; a repeater that is gone; three measurements
  in a row; the check after a change by one turn of the list (§9.3,
  §9.4, §9.9).
- 1.0 (candidate, 2026-12-05): §1.2 says that every transmission starts
  with the physical layer of M17 and that the profiles with eight levels
  are Tern's own.
- 1.0 (candidate, 2026-12-05): text to everyone, a room or a station
  (§9.3); roaming of a radio between repeaters with the modes
  off, suggest and auto (§9.9); neighbours of a repeater (format 6) and
  rooms of a station (format 7) in the beacon, and a schedule of beacons
  (format 1 bytes 15–16, §9.4); in a network local stays local and rooms
  follow the station (§10.11). Additions by §12.1.
- 1.0 (candidate, 2026-12-05): frames of eight levels (§2.1, §3, §4) and
  the profiles P12, Q12 and Q25 with their sync words (§3.2, §6);
  capability bit 3 (§5.2); bits 4 to 6 of what a repeater repeats (§9.4).
  An addition by §12.1.
- 1.0 (candidate, 2026-12-05): the profiles Voice (C12, number 1) and HD
  (O25, number 4) are withdrawn with their sync words and with bit 3 of
  what a repeater repeats; none of them is assigned again. Profiles have
  short names only. The 4FSK layer is called the FSK layer. Conformance:
  a Radio has L12, O12, P12 and Q12; a Four-level radio L12 and O12 (§13).
- 1.0 (candidate, 2026-12-04): where the text and the software disagreed,
  the text follows the software on the air: the answer to a query comes
  not before 500 ms after its end (§9.4), a gateway waits 3 s for the
  texts of a host (§9.7), a repeater opens on Long range frames that
  differ from their re-encoding in less than a quarter of the symbols
  (§10.1), margins around T_offer (§9.8), the `held` ack twice at most
  (§10.8), back to narrow when no wide frame follows a head (§7.2). Gone:
  late entry into wide by alternating widths, the repeater as a link in a
  chain, the narrow channel setting. New: numbers of a room are compared
  in a ring without the 0 (§9.6); a repeater that hosts rooms sends its
  beacon every 5 minutes at least; the copy a host hands out takes the
  back-off (§8.4).
- 1.0 (candidate, 2026-12-04): the places a reader found unclear, checked
  against the reference implementations and said plainly: the bitmap of a
  repeat request (§8.3), measures of the sync hunt (§3.2), width of the
  END frame (§5.5), wide rules for receivers of the wide width only
  (§7.2), `first` and datagrams on the data link (§9.5), tries of a
  gateway (§9.7), files (§9.8), opening and end of a repeater (§10.1,
  §10.5). Nothing on the air changes.
- 1.0 (candidate, 2026-12-04): no value is provisional any more: a value is
  fixed, or it is marked recommended and implementation-defined (§1.4,
  §12). The switch frame is one frame, the occupied bandwidth is a limit
  for the transmitter (§2). A radio keeps the shift a repeater's beacon
  told until it leaves the channel (§10.7).
- 1.0 (candidate, 2026-12-04): settled where the text contradicted itself
  or the reference implementation: blocks kept without a head (§9.1), a
  repeat counts as an attempt (§9.1), channel access of relays and of the
  answer to a query (§8.4), via blocks (§5.3), the list of stations in
  reach (§9.4), the report of a delivery (§9.7, §10.8). The FM layer is
  called the FSK layer.
- 1.0 (candidate, 2026-12-04): said what an implementation written from
  the text alone had to guess: bit order of the generators with a check
  sequence (§4 step 2), one table of all frame types (§4.1), check values
  and examples in §2 to §5; test vectors named in §13.6. Nothing on the air
  changes.
- 1.0 (candidate, 2026-12-04): the items of §10 are subsections; §9.7 and
  the table of §12 name the same times of a gateway; text beside speech
  moves at up to 12 bytes per second, not 18 (§5.3); the repeater shifts of
  §10.7 are an example for IARU Region 1; specification under CC BY 4.0.
- 0.6 (2026-11-20): station information format 5, a notice of a repeater
  with the time it holds, for a line of its own on the radios in reach
  (§9.4). An addition by §12.1.
- 0.6 (2026-11-19): a receiver that misses bytes of a file sends take again
  with what it has, and the sender goes on from there (§9.8 step 6).
- 0.6 (2026-11-19): a radio without its computer holds an offer up to
  T_offer for its operator to connect one (§9.8 step 2).
- 0.6 (2026-11-19): files over the data link, port 1: offer, take or
  refuse, going on after a break (§9.8); §8.2 byte 10 bit 0 says a station
  takes files. An addition by §12.1.
- 0.6 (2026-11-18): hardware 4, SX1255 (§12.3), for repeaters with the
  SXceiver on a Raspberry Pi.
- 0.6 (2026-11-18): via blocks in the side channel (block type 2, §5.3) and
  networks of repeaters (§10.11): a radio can show which repeater a
  transmission from the network entered at. An addition by the rules of
  §12.1.

- 0.6 (2026-11-18): a message to a station with an ack wanted is never made
  of DATA frames kept before its head; the receiver asks for all blocks
  (§9.1). Two transmissions that overlapped, both heads lost, gave a message
  of the blocks of both, which was acknowledged.
- 0.6 (2026-11-18): a gateway with a link takes a copy from a repeater's
  store over only for a destination heard on its other channel, and tells
  an origin once that a message was not delivered, never for such a copy;
  it answers "who is there?" to all who ask while one is under way or just
  answered, gathers the answers from the moment its question is on the air
  without sending over them, and reads a transmission of data to its end
  (§9.7). At the bench the gateway took a message from the store of the
  repeater over at every attempt of the repeater and told its origin each
  time that it was not delivered.
- 0.6 (2026-11-18): a radio that heard a gateway with a link tries a text
  for a room the gateway hosts 12 times, and sends "who is there?" again
  until the gateway answers it; a station answers a query once (§9.7 item
  7). A gateway that gives a message up tells its origin (§9.7 item 8).
  At the bench, a text for the room and a question were lost now and then
  while the gateway was on its other channel.
- 0.6 (2026-11-18): blocks kept without a head that leave a transmission
  incomplete are dropped, and all blocks are asked for (§9.1): with two
  transmissions overlapping, a receiver made a message of another one's
  block and acknowledged it.
- 0.6 (2026-11-18): DATA frames kept without a head are dropped after 1 s
  without the END frame (§9.1): a receiver that lost a transmission took
  its blocks for those of a later one and showed a wrong text.
- 0.6 (2026-11-18): proposal: a gateway with a link takes messages over and
  delivers them (ack with `held`, report when they arrived; a radio that
  heard such a gateway makes more attempts), carries texts
  to all, passes "who is there?" on as a message, and asks hosts for the
  texts of their rooms.
- 0.6 (2026-11-17): proposal, built and tested between simulated stations,
  not on the air yet: a gateway may work on a second channel, its link
  (§9.7), and carries rooms and messages over. For it a text for a room
  may be written for another station (kind 10 format 2, §9.6), and a host
  says in bit 4 of byte 13 of its station information that it takes such
  a text.
- 0.6 (2026-11-16): as built: the repeater report has a preamble of its own
  and takes 240 ms, and none follows a transmission cut off at the time
  limit (§10.10). In the list of stations in reach an entry without a
  value carries C/N 63 and leaves the power of the reports as it is (§9.4,
  rule 7); a radio drops a station not named for three turns of the list.
- 0.6 (2026-11-15): a repeater may tell a station how it arrived: behind a
  voice transmission it has repeated it sends a repeater report (kind 13,
  §8.5, §10.10) with quality, level, the frames and how many of them were
  wrong
  or missing. An addition by the rules of §12.1: a radio that does not know
  the kind takes it for a busy channel of a fraction of a second.
- 0.6 (2026-11-15): a repeater that counts who is in reach may name the
  stations and how it hears them in its beacon (station information of
  format 4, §9.4). A radio sends its reports of presence with the lowest
  power that reaches the repeater (rule 7) and may report less often,
  saying so in the `profile` field of the report (rule 8); the repeater
  counts it as present for three of its intervals. A report of presence
  starts the delivery of messages kept for the station (§10.8).
  Additions by the rules of §12.1.
- 0.6 (2026-11-15): a repeater's beacon tells that it listens with the
  repeater shift of its band (bit 2 of byte 13 of the station information,
  §9.4, §10.7), and a radio may then transmit with that shift without
  being told by its operator. An addition by the rules of §12.1: a radio
  that does not know the bit goes on as before.
- 0.6 (2026-11-15): presence at a repeater (§9.4): a radio may tell a
  repeater about once a minute that it is in reach, with a beacon addressed
  to the repeater; the repeater does not repeat it and says with bit 3 of
  byte 13 that it counts. An addition by the rules of §12.1: without the
  bit no radio sends them, so an older repeater never has to repeat them.
- 0.6 (2026-11-14): corrected: HD narrow (O12) is mediumband speech,
  to 6 kHz, and was called wideband. Opus codes wideband from 8 kbit/s on
  (§6, §6.1). Nothing on the air changes.
- 0.6 (2026-11-14): a repeater does not open on a head that names a
  voice profile it does not know (§10.1). No change of the air format.
- 0.6 (2026-11-14): a receiver that has decoded a head naming a voice
  profile it does not know hands no VOICE frame to a codec until that
  transmission is over (§7.2, §12). No change of the air format: it keeps
  pieces of a transmission that the receiver cannot read from being played.
- 0.6 (2026-11-13): a repeater that keeps messages takes them over: it
  answers the origin with an ack carrying the new `held` flag (bit 1 of
  the head flags) when the destination does not answer, and reports the
  delivery later with an ack as a relay does (§5.2, §10.8, §12). An
  addition by the rules of §12.1: a station that does not know the flag
  goes on as before and gets the repeater's message instead.
- 0.6 (2026-11-13): crabOS is implementation 4 (§12.3).
- 0.6 (2026-11-13): a beacon may name two rooms; a copy with the number 0
  is a notice of the host, and a request for the number 0 asks who is in the
  room (§9.6).
- 0.6 (2026-11-13): rooms (§9.6): a host (repeater or gateway) offers
  rooms by name, takes texts for them with an ack and hands them out
  numbered; radios ask for what they missed. Kinds 10, 11, 12, a third
  frame of the station information and bit 1 of its flags (§8.1, §9.4,
  §12, §12.2). An addition by the rules of §12.1.
- 0.6 (2026-11-13): DATA long, a third DATA frame format with 9 bytes in a
  frame, the mother code of rate 1/3 and the spreading of the Long range
  voice frame; texts and messages use it always (§3.2, §4 step 5, §5.2,
  §5.4, §7.1, §10). An addition by the rules of §12.1 where radios of 0.5
  are concerned, but they do not read texts in it: there are none in use.
- 0.5 (2026-11-12): an answer tells what is answering: implementation,
  hardware and release (§8.2 bytes 6–9, were reserved; numbers in §12.3).
- 0.5 (2026-11-12): the beacon of a repeater may name the stations it holds
  messages for; a radio that reads its callsign reports in and gets them at
  once (§9.4).
- 0.5 (2026-11-12): a repeater also tries to deliver a stored message
  without having heard its destination, at growing intervals (§10.8).
- 0.5 (2026-11-12): the station information tells the local time of the
  sender (§9.4 byte 14, was reserved): radios show the time of day of the
  place without a time zone setting of their own.
- 0.5 (2026-11-12): a repeater bridges gaps in the Opus profiles with
  frames marked lost, enters a wide transmission late once the side channel
  has given the head, and identifies in M17 too (§10.1, §10.5, §10.7).
- 0.5 (2026-11-12): compatibility rules and the table of assigned numbers
  (§12.1, §12.2). No change of the air format.
- 0.5 (2026-11-12): beacons may carry station information (time, locator,
  modes, stations heard); a radio may announce itself when switched on or
  when a repeater comes into range (§9.4); a repeater answers queries
  addressed to it (§10).
- 0.5 (2026-11-12): a repeater may send its beacon on its own after a time
  of silence, so that radios can show that it is in range (§10).
- 0.5 (2026-11-12): a radio offers L12, M17, O12 and O25 (§6.1): M17
  stream mode as companion mode, Voice (C12) is received only, Range is
  now Long range (L12).
- 0.5 (2026-11-12): Long range voice frames carry no checksum (80
  information bits, code rate 0.227), `version` 3. A failed checksum
  conceals one Opus frame and never mutes or ends a reception (§5.3, §6,
  §7.2).
- 0.5 (2026-11-12): no automatic profile choice (§7.4). A receiver that
  loses sync in a wide transmission stays wide and hunts on (§7.2).
- 0.4 (2026-11-11): short names of the profiles (§6): R12, C12, O12, O25.
- 0.4 (2026-11-11): new air format, `version` 2. Voice frames carry a
  CRC-8 and a side channel of 8 bits instead of 32; one VOICE sync word per
  profile; profile table reduced (§6); capability bits in the head; DATA
  fast frames and the data link (§9.5); repeaters (§10) with the `repeated`
  flag; the two physical layers (§7.5); the receiver samples between its
  samples (§3.2).
- 0.3.2 (2026-11-10): texts to all are sent twice (§9.2); DATA frames
  before a head are kept until the END frame names them (§9.1); a hand-sent
  first attempt waits for the 300 ms again (§8.4), after a chat line was
  lost on the air.
- 0.3.1 (2026-11-10): the first attempt of a message, text or query sent by
  hand goes out as soon as the channel is not busy (§8.4).
- 0.3 (2026-11-10): message delivery in six attempts, three direct and
  three asking for a relay (§9.1); relaying of messages with the ack
  passed back, loop protection (§9.1.1); answers exempt from the back-off
  (§8.4); relayed texts follow the same delay rule (§9.2); profile note for
  user interfaces (§7.4). No change of the frame formats.
- 0.2 (2026-11-09): head frame 160 bits; two mother codes (rate 1/2 for all
  frames, rate 1/3 for Range) after the FEC comparison; simulated profile
  thresholds in Annex B; demodulator rules (preamble arms the sync hunt, frame
  delivered after the following sync, END ends the lock) reflected in §3.2.
- 0.1 (2026-11-09): first draft from the planning pages.

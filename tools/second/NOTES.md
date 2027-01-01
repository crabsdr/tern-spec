# NOTES: what SPEC.md 1.0 still leaves open, as found while implementing

Second implementation `tern2.py`, on the text of `SPEC.md` 1.0 (candidate)
of **2026-12-18** (new against the text of the third round: sentences in
§3.2 and §5.3 and the first entry of Annex E), with the text as the only
source. Line numbers refer to that file (3363 lines). The reference
library, its tests, its vectors and `compare.py` were not seen; nothing
below claims agreement with them.

**Since then** (1.0-rc1, 2027-01-01): A1, A2, C17, C18, C21 and C22 are
settled in the text, so nothing of part A is open any more; C15 is said in
§13.6; C23 stays as it is. The example of §5.2 now has capabilities 10 and
the CRC `0x4A5A`. The parts below are the record as it was written.

Result in short: the bits of every frame type follow from the text without
a guess, and `tern2.OPTIONS` is empty. The two points A1 and A2 of the
third round are decided by the new sentences (part B1). The new rule on
an END frame without its sync word names two cases of three (A1).

Parts: A still open · B settled · C contradictions and wrong numbers ·
D receiver behaviour chosen · E knowledge from outside · F record of
readings and check values for the comparison.

---

## A. Still open

No item changes the bits of a frame for given fields.

### A1. The END frame without its sync word: two cases the rule does not name

- **Section:** §3.2, lines 375–380.
- **Sentence:** "A frame of the format DATA that is decoded without its sync
  word therefore MUST be taken as the END frame when it holds the head of
  the transmission, `quality` aside, and MUST NOT be taken at all when the
  receiver has no head of the transmission."
- **Open:**
  1. **The head known, a good CRC-16, and the frame does not hold the
     head.** The sentence names two cases of three. Readings: (a) a DATA
     frame like any other, by "it SHOULD do the same"; (b) not taken,
     since a frame that is neither a block the receiver expects nor the
     END frame is suspect. Chosen: (a).
  2. **What counts as having "the head of the transmission".** Chosen: a
     head decoded with a good CRC from a HEAD frame since the lock; one of
     the two HEAD frames is enough. Not counted: a head decoded before the
     sync was lost for three frames (the entry after that is a late
     entry). A reader could keep that head and compare with it.
- **Read as decided:** "`quality` aside" is a comparison of fields, not of
  bytes (`quality` is the low half of byte 16 and the high half of byte
  17, §5.2): src, dst, version, kind, profile, flags, number, count and
  capabilities are equal. The frame taken as the END frame has its own
  `quality` and ends the transmission at once, by the next sentence ("The
  END frame […] end the transmission").
- **Effect:** what a receiver delivers when a sync word behind DATA frames
  is lost. No bits on the air.
- **Proposed wording:** "… MUST be taken as the END frame when its fields
  are those of a head that the receiver decoded from a HEAD frame of this
  transmission, `quality` excepted; as a DATA frame when they are not; and
  MUST NOT be taken at all when the receiver decoded no HEAD frame of this
  transmission."

### A2. A text set again under the number of one that was taken away

- **Section:** §5.3, lines 627–629.
- **Open:** "A new text begins with segment 0; a text that grows goes on
  with the segment behind the one sent last". A text taken away and set
  again with the same number and more bytes: new or grown? Other bytes on
  the air only for a text of two or more segments; every receiver takes
  both.
- **Chosen:** new, segment 0.

---

## B. Settled

### B1. Open points of the notes on the text of 2026-12-05

| Old item | Decided by | What `tern2.py` does now |
|---|---|---|
| A1 order of the side channel blocks beside a text | §5.3: "The first block of a transmission MUST be a head block. While a text is set, a block MUST be a head block when the two blocks before it were none, and a text block otherwise […]. The segments go out in rising order, and behind the last one segment 0 again." | `side_channel_bytes()` builds head, text, text, repeating. |
| A2 frames with no sync word behind them | §3.2: "The first frame after a lock MUST be delivered only after the sync word behind it has been found […]. The frames after the first need none behind them: the second HEAD frame before a switch frame, the END frame and the last frame before the sync is lost are delivered all the same." | `Receiver` holds the first frame after a lock until the next segment and drops the lock when that has no sync word. |
| A3 a DATA long frame whose fourth frame is missed | §4 step 5: "A voice frame (DATA long frame) whose fourth frame is not delivered is not decoded (§6)." | the reading chosen before; `decode_spread()` takes `None` for a frame not delivered. |
| A4 sync words inside a transmission | §3.2: "Once locked, a receiver SHOULD take a sync word at its place in the frame grid when it has at most 2 bit errors, a normalised correlation ≥ 0.45 and the polarity of the lock." and "three frames in a row whose sync word is not found end the transmission (§5.5); the third of them is not decoded." | `Receiver` had 1 wrong bit; now 2, the correlation and the polarity. |
| C10 form of the vectors | §13.6: "`symbols` is the whole frame as it is on the air […]. Where frames are spread, the stages 0 to 4 are given for every voice frame (DATA long frame) and `air`, `whitened` and `symbols` for every frame on the air. […] the preamble has 80 ms and the END frame repeats the head unchanged." | unchanged: `frame_stages()["frame"]` is the `symbols` of a vector, `["symbols"]` is stage 7 of §4.1 (C15). |

Points A1 to A4 of the second round of these notes (text of 2026-12-17
before the rewording):

| Point | Decided by | What `tern2.py` does now |
|---|---|---|
| A1 a text set, changed or taken away inside a transmission | §5.3, lines 623–631: "While a text is set, a block MUST be a head block when the two blocks before it were none, and a text block otherwise", "a text that grows goes on with the segment behind the one sent last, or with segment 0 where there is none", "A text that is set, changed or taken away inside a transmission counts from the next block that begins." | `side_channel_bytes()` follows the rule. Of the seven readings of the second round one was wrong: behind a via block (H V, then a text) the next block is a text block, not a head block. Five are as the text now says; the seventh, the text of no bytes, is decided since 2026-12-18 (below). |
| A2 a frame decoded without its sync word: delivered or missed | §3.2, lines 372–373: "and that frame counts as delivered (§4 step 5, §6)" | as chosen. |
| A3 a first frame that is an END frame or a second HEAD before a switch frame | §3.2, lines 363–365: "a lock whose first frame has no sync word behind it is dropped, whatever that frame is" | as chosen |
| A4 limit for the sync word behind the first frame | §3.2, lines 361–363: "has been found, by the rule for a locked receiver that follows" | as chosen |
| "behind a VOICE or DATA frame" (was in C6) | §3.2, line 371: the rule is for a frame behind a VOICE frame | superseded on 2026-12-18 (below) |

Points A1 and A2 of the third round:

| Point | Decided by | What `tern2.py` does now |
|---|---|---|
| A1 a frame without a sync word behind a DATA or HEAD frame | §3.2, lines 373–381: "Behind a DATA frame of any format it SHOULD do the same, with one exception. […]" and "Behind a HEAD frame nothing is decoded without a sync word." | behind a DATA frame the choice of the third round (not decoded) was the other way: `Receiver` now decodes it as a frame of the format before it, a delivered frame. Behind a HEAD frame as chosen. The exception for the END frame: A1. |
| A2 a text of no bytes | §5.3, lines 625–626: "A text of no bytes is no text." | as chosen. Left over: A2. |

### B2. `OPTIONS` of the 0.6 implementation

| Key | Decided by | Reading of 1.0 |
|---|---|---|
| `conv_taps` | §4 step 2: "Every input bit is shifted in at bit 0, so that bit k of the register holds the bit that came k steps earlier. […] an output bit is the parity of the register masked with a generator", the polynomials in D, and "Check: a single 1 followed by eight zeros gives 11 01 00 01 10 11 11 01 11 […]" | bit 0 of the generator taps the newest bit. The 0.6 default (`msb_newest`) was the wrong one. |
| `whiten_offset` | §4 step 6: "preset to 0x1FF before the first channel bit of every frame; the sync word is not whitened and does not advance the register" | 0 |
| `wide_end_rate` | §5.5: "by §4 step 2 it has the rate-1/3 mother code"; §4.1 table, row "END, wide"; §4 step 3: "n − N > N does not occur" | rate 1/3, 232 bits repeated; `rate_match` refuses n − N > N |
| `spread_fill` | §4 step 5: "carry the bit 0 at this stage, and step 6 whitens them like every other position" | 0 before whitening |
| `switch_first` | §2.2: "(384 symbols) […] beginning with +3 and ending with −3" | +3 |
| `dibit_first` | §2.1: "Of two consecutive channel bits the first is b1 and the second b0: the bits 0 1 1 1 are the symbols +3 −3" | b1 first |
| `interleave` | §4 step 4: "that is out[π(i)] = in[i]", with π(1) and π(2) | scatter |

### B3. Items of the 0.6 notes

| Item | Status in 1.0 |
|---|---|
| 1 generator taps | settled, §4 step 2 (above) |
| 2 PN9 preset | settled, §4 step 6 |
| 3 wide END code, n − N > N | settled, §5.5, §4.1, §4 step 3 |
| 4 "carry 0" | settled, §4 step 5 |
| 5 switch frame | settled, §2.2 |
| 6 dibit order | settled, §2.1 |
| 7 interleaver direction | settled, §4 step 4 |
| 8 spreading: which frames count, none without a voice frame, content of the extra frames | settled, §4 step 5: "k counts the VOICE (DATA long) frames of the transmission from 0, whatever their block numbers", "a transmission without a voice frame has none" |
| 9 HEAD in the wide width | settled, §3.2: "the HEAD word in narrow frames only" |
| 10 width and content of END | settled, §5.5: narrow "in every transmission that is not speech", wide behind Q25 "also when no voice frame was sent"; §7.1: switch frame "only when the profile is wide". `quality` of the END frame is an argument (`end_quality`). |
| 11 `count` of DATA long | settled, §5.2: "the three extra frames of DATA long […] are not counted" |
| 12 callsigns | settled for the sender, §5.1: formula, "sent as 6 bytes, the most significant first", example, "sends small letters as capitals". Still unsaid: whether the value 0 is a callsign (D13). The text form of addresses stays this module's own. |
| 13 side channel: grid in L12, segments, search | settled, §5.3: "the grid counts voice frames (code words)", "Segment s (from 0) carries the bytes 13·s to 13·s + 12", "begin anew behind a good block and behind a missing byte". A receiver that has the grid from the head: D8. |
| 14 block numbers of DATA fast and long | settled, §5.4 table |
| 15 "frame bits" in the rate rule | settled, §4 step 2: "≤ 4 · n, with n of step 3" |
| 16 information bits with and without tail | settled, §4.1 table and Note |
| 17 "added before deinterleaving" | settled, §4: "added after deinterleaving, before the decoder" |
| 18 CRC check values, byte order | settled, §4.2: 0x29B1, 0x34, "sent high byte first" |
| 19 head fields not byte aligned | settled, §5.2 example and §4 step 1 |
| 20 sync word of "32 bits" | settled, §3.1: "one symbol for each bit of the 16-bit word" |
| 21 sync table without profile numbers | settled, §3.2 table |
| 22 the two HEAD frames | settled, §5.2: "twice, bit for bit the same" |
| 23 preamble | settled, §2.2; the sentence on "kinds 2–8" is gone |
| 24 minimum spread | settled, §4 step 4 gives the measure; 28, 48, 36 and 72 recomputed |
| 25 "rate-1/4 code" | settled, §4 step 5: "the code of rate 0.23" |
| 26 18 characters per second | settled, §5.3: "up to 12 bytes per second" |
| 27 list of rate-1/3 frames | settled, §4 step 2 gives the rule, §4.1 the table |
| 28 wording of old §4.1 | settled, Annex A names the versions of the frames |
| 29 "everyone (group 0)" | settled, §5.1 and §9.3 (C8) |
| 30 sync word claims | settled, §3.2: "(aperiodic, at every shift)", "nine of the table below and the two withdrawn ones"; recomputed |
| 31 M17 sync words not listed | unchanged, §6.1 points at [M17]; outside the frame level, not used and not checked |
| 32 outside the frame level | all four settled: §9.7 and §12 name the same times; §12.2 station information "flags bits 0–5"; §12.2 "kind 10: formats 1 and 2"; §12.2 `version` "3: 0.5, 0.6 and 1.0" |
| 33 late entry into spread frames | settled, §7.2: "SHOULD decode from the fourth VOICE frame in a row on"; §4 step 5 for a fourth frame that is not delivered. Rest: D7. |
| 34 two HEAD events, sync tolerance, polarity | settled, §3.2: 1 wrong bit behind a preamble, none at late entry, 2 once locked, "the polarity of the lock". Two events: D4. |
| 35 knowledge from outside | part E |

---

## C. Contradictions, wrong numbers, wrong references

The 14 items of the notes on the text of 2026-12-05:

1. "the nine sync words" (§13.6): **corrected**, line 2724: "the ten sync
   words".
2. "channel bits" with 352 and 736 only (§1.5): **corrected**, line 170
   names all four.
3. Example head of §5.2 as speech to one station: **corrected**, lines
   559–568 (to everyone); §7.4, lines 915–918, and §7.5,
   lines 949–952, now say "Speech goes to everyone". Of the two flaws the
   new example had, C16 is corrected and C17 stays.
4. "one or two frames" of station information (§5.4): **corrected**, line
   684: "one to three frames".
5. "Long range" in §5.3 and §10.2: **corrected**, lines 595 and 2047
   ("an L12 frame", "L12 frames").
6. "DATA frames" for the kinds 2 and 3: **corrected**, §8.1 lines 970–971
   and §9.1 lines 1080–1081 and 1086 ("DATA long frames"). "DATA frame"
   still stands for a frame of any of the three formats elsewhere (§2.1
   line 221, §5.2 line 551, §9.1 line 1110).
7. "Preamble | 80 ms narrow | fixed" (§12): **corrected**, line 2382: "at
   least 80 ms narrow, longer in steps of 40 ms".
8. "everyone (group 0)": **corrected**, §5.1 line 538 ("called group 0")
   and §9.3 lines 1183–1184 ("its address is `0xFFFFFFFFFFFF`, not
   `0xFFFF00000000`, which is reserved").
9. Kind 0, `version` 0 and 1 in no table: **corrected**, §8.1 line 968
   and §12.2 lines 2509 and 2512.
10. §13.6, all stages "as bits": **corrected**, lines 2707–2718 say what a
    vector holds. A new point follows from it: C15.
11. "K" with three meanings in §4: **corrected** ("constraint length 9",
    line 403; "m voice frames", line 446). Of the same kind and still
    there: "a transmission of n blocks is n + 3 frames long" (§5.4, lines
    682–683), where n is the number of payload bits everywhere in §3 and
    §4.
12. "O40 is kept": **corrected**, lines 732–733: "The name O40 […] has no
    number yet".
13. "eight bits are a tenth of its frame": **corrected**, lines 591–593:
    "a tenth of the 80 bits of the frame (§6)".
14. §12.1 rule 3 against the payloads of the kinds 2, 3 and 9; end of the
    text of kind 3: **corrected**, §12.1 lines 2496–2499 ("Exempt are
    the payloads that are older than this rule") and §8.1 line 971.

New, in or beside the corrections:

15. **`symbols` has two contents.** §13.6, lines 2709–2714: a vector
    gives the stages "under the names of that table" and "`symbols` is the
    whole frame as it is on the air: the 16 symbols of the sync word, then
    those of stage 7". In that table (§4.1, line 483) stage 7, `symbols`,
    has "n / 2 or n / 3" symbols, without the sync word. One name stands
    for 176 (368) and for 192 (384) symbols.
16. §5.2 example, quality 0x11 in a head to everyone: **corrected**,
    lines 560–561: "quality 0xFF (no station is addressed)", CRC `0xCB52`.
17. **Capability bits 1 and 3: §13.2 against §5.2 and §7.2; the example
    of §5.2, line 561, has "capabilities 2".** §5.2, line 556: bit 3 is
    "frames of eight levels: those of the narrow width, and with bit 1
    those of the wide width"; §7.2, line 845: a receiver of Q25 has
    "capability bits 1 and 3". By that, 2 (bit 1 without bit 3) is the
    wide width with four levels, for which 1.0 has no profile. §13.2 ties
    the bits to two rows: bit 3 "is set exactly when they [frames of eight
    levels in the narrow width] are received" (line 2637), bit 1 "exactly
    when it [the wide width and the profile Q25] is received" (line 2645).
    Both rows are O for a Repeater, so a repeater with Q25 and without
    P12 and Q12 would send 2 by §13.2 and 10 by §7.2. A Radio never sends
    2 (bit 3 is M; a Four-level radio has no Q25). The example head is
    from a radio by its callsign. (Already so in the text of 2026-12-05;
    not seen then.)
18. **§5.3, line 643 against lines 649–650:** a repeater "MUST put **via
    blocks** into the side channel" and "While text segments fill the
    blocks between the head blocks, no via block is sent". A transmission
    with a text from its first block on carries no via block at all.
19. §3.2 against §4 step 5 and §6 (a frame decoded without its sync
    word): **corrected**, lines 372–373: "that frame counts as delivered".
20. An END frame without its sync word, decoded as a DATA frame, has a
    good CRC: **corrected**, §3.2 lines 375–380: such a frame "MUST be
    taken as the END frame when it holds the head of the transmission,
    `quality` aside, and MUST NOT be taken at all when the receiver has no
    head of the transmission". `Receiver` follows it
    (`test_end_frame_without_sync_word_behind_data_frames`). Words of the
    rule is exact for two cases of three: A1.
21. "two text blocks follow every head block" (§5.3): **corrected**, line
    625: "at a station two text blocks follow every head block". By the
    glossary a repeater is a station too (§1.5, "Anything that transmits
    under a callsign: a radio, a repeater, a gateway"); meant is a sender
    of no via blocks.
22. **Annex E, lines 3100–3104, against §3.2:** "a receiver takes it as
    the END frame when it holds the head of the transmission and drops it
    when it has no head". Here "it holds" reads as the receiver having a
    head; in §3.2 it is the frame that holds the head. By the wording of
    the annex every frame of the format DATA without a sync word would be
    the END frame once a head is known.
23. **What the new rule of §3.2 leaves lost (decided, for the author to
    judge).** An END frame without its sync word is recovered only behind
    frames of the format DATA. Behind DATA fast and DATA long frames it is
    decoded as a frame of that format and fails the CRC-16; in a
    transmission without payload frames (HEAD, HEAD, END: ack, query,
    beacon) it is "Behind a HEAD frame" and not decoded. In both the
    reception ends with the third frame length without a sync word and
    the `quality` of the END frame is lost; a receiver that waits for the
    END frame to assign DATA fast or DATA long frames kept without a head
    (§9.1) drops them. And in DATA long a frame length of noise now counts
    as delivered: with hard decisions a quarter of wrong bits in four
    blocks, where a missed frame gives zeros.

Recomputed and found right (as before, and the new values): every row of
the table of §4.1; the code rates of §5.4 and §6; π(1), π(2) and the
minimum spread of all four interleavers; both check sequences of §4 step 2
and the five polynomials; the PN9 bits; the three CRC check values and the
room numbers of §9.6; the callsign example and the new head example with
its CRC `0xCB52`; the sync words (balanced, distance ≥ 6 to each other, to
the inversions and to the preamble pattern, largest aperiodic
cross-correlation 8 among the eleven words that §3.2 now names and 9 for
the word of P12); that a word with 2 wrong bits is 4 or more bits from
every other word, so the limit of a locked receiver names one word; the
deviations, the RMS deviation 1.79 kHz of both alphabets and the 330 Hz;
200 ms, 720 ms, 2.9 s and 12 bytes per second; 8 of 80 bits.

---

## D. Receiver behaviour the text leaves open (chosen for `Receiver`)

`Receiver.feed()` takes whole segments (a preamble, a switch frame, a frame
with its sync word) as lists of symbol values and takes them for the
output of the receive filter, one sample for each symbol (§3.2). Carrier
and RSSI do not exist at this level.

1. **First frame after a lock (§3.2).** The frame is kept and
   decoded when the next segment has a sync word by the rule for a locked
   receiver; its events then come first in the result of that `feed()`.
   Without one the lock is dropped: no event, and the receiver is idle,
   not armed, whatever the way it had locked. The segment that had no
   sync word is then looked at once more as a new entry (it could hold a
   word in the other polarity).
2. **Sync words (§3.2).** A bit is the sign of its sample against the
   mean of the 16. Lock behind a preamble: at most 1 wrong bit and an
   amplitude of at least half the preamble's. Late entry: no wrong bit and
   a normalised correlation ≥ 0.75. Once locked: at most 2 wrong bits,
   ≥ 0.45, the polarity of the lock. Chosen where the level of segments
   needs it: the amplitude of the preamble is the mean magnitude of its
   segment; amplitudes of the two alphabets are compared in Hz of the
   narrow width (800 and 390 for a symbol unit, §2.1), whatever the width
   of the frame.
3. **Preamble and switch frame.** A segment of 32 or more symbols with a
   normalised correlation ≥ 0.7 to the alternating pattern is a preamble
   or a switch frame; the rate is not seen at this level. A preamble arms
   the hunt for three frame lengths without a sync word (§3.2 gives no
   time). A segment of 384 such symbols behind a HEAD frame, when the
   head decoded in this lock has a wide profile, is the switch frame: it
   counts as one frame length without a sync word. Any other such segment
   while locked ends the lock and arms the hunt.
4. **The two HEAD frames.** Each one with a good CRC gives its own event.
   The soft bits of the two are not added (§5.2: "MAY").
5. **Widths.** The width of a frame is the length of its segment. So the
   receiver in effect listens in both widths at once, like the repeater of
   §7.2, and enters a wide transmission late by the Q25 word; a radio that
   listens narrow would not. One consequence: when the lock on a second
   HEAD is dropped at the switch frame, the switch frame arms the
   hunt and the wide VOICE frames are taken as a late entry.
   With `wide=False` a wide segment counts as a frame length without
   sync. `Receiver(eight_levels=False, wide=True)` takes the wide END
   frame and no wide voice (C17).
6. **A segment without a sync word (§3.2; A1).** Behind a VOICE frame it
   is decoded as a VOICE frame of the same profile, behind a DATA frame as
   a DATA frame of the same format, also behind a frame that was itself
   decoded in this way; it gives all that a frame gives (event, side
   channel byte, in L12 and DATA long a quarter of four code words). A
   frame of the format DATA decoded in this way with a good CRC-16 is the
   END frame when its fields are those of the head decoded in this lock,
   `quality` aside (also behind an unknown kind or version, where DATA
   frames are ignored); with no head decoded in this lock it is dropped;
   else it is a DATA frame. The third segment in a row ends the reception
   and is not decoded. Not decoded either: a segment behind a HEAD frame,
   a segment whose length is not that of the type, and VOICE frames while
   item 9 blocks them. A frame decoded without its sync word does not
   count for "the third in a row of one profile, each behind a sync word
   it found" (§7.2).
7. **Spread frames (L12, DATA long).** A run begins with the first frame
   decoded; decoding begins with the fourth frame length of the run
   (§7.2). "a VOICE frame it missed gives zeros" (§4 step 5) is built for
   one case: a segment without a sync word right behind a HEAD frame,
   when the head decoded in this lock leads to L12 or to DATA long with
   `count` > 0: that is frame 0 of the spread frames (by the rule on the
   first frame, a HEAD that was delivered and has no sync word behind it
   is the second one). A code word whose fourth frame is not delivered is
   not decoded; with item 6 that happens in `Receiver` only at the third
   segment in a row without a sync word. `decode_spread()` has both rules
   for frames given as `None`.
8. **Side channel.** One procedure whether the head was heard or not, the
   one §5.3 gives for a late receiver: check the last 18 bytes with every
   byte once there are 18 in a row, begin anew behind a good block and
   behind a missing byte. A byte is missing when the CRC-8 fails, and
   when an L12 voice frame is not delivered (which item 6 leaves to the
   end of a reception). Blocks of every type are given as
   events; `side_parse()` drops unknown types and text blocks that name
   more than 208 bytes.
9. **Unknown version, kind, profile (§5.2, §7.2, §12.1).** A head with
   another `version` gives `{"type": "ignored", "reason": "version"}` and
   no head event; an unknown kind (0, 14, 15) or, for kind 1, a profile
   the receiver does not have (withdrawn, reserved, or eight levels or
   wide without the capability) gives the head event and an `ignored`
   event. VOICE frames are then not decoded until a HEAD or END frame
   with a good CRC, or until the third VOICE frame in a row of one
   profile, each with its sync word found, which is itself taken. The
   text gives this rule for an unknown profile; it is applied to an
   unknown version and kind as well. DATA frames behind an unknown
   version or kind are ignored until the transmission ends for the frame
   level.
10. **Frames that do not fit the head.** A VOICE frame is decoded by the
    profile of its sync word, a DATA frame by the format of its sync word,
    whatever the head named. `profile` of a head of another kind is used
    only for item 7.
11. **END frame.** The END word ends the reception also when the CRC of
    the frame fails; then there is no event, and a blocking by item 9
    stays. An END frame whose sync word is not found: behind VOICE frames
    it is decoded as a VOICE frame, and so is the frame length after it
    (in L12 two more voice frames, one of 64 zero bits and one of noise;
    in the Opus profiles two frames that fail their checksum). Behind
    frames of the format DATA it is the END frame when the head is known
    and dropped when not (item 6). Behind DATA fast and DATA long frames
    it fails the CRC-16 of that format and is lost (C23).
12. **Not built:** the rule on the own callsign with the `repeated` flag
    (§7.2; the receiver has no callsign), the companion mode, the quality
    estimate, the times of §7.2 for the wide width, everything that needs
    the carrier.
13. **Callsigns.** `call_decode(0)` gives an empty text; the text does not
    say whether 0 is a valid `src`. Addresses come back as `@ALL`, `@G<n>`
    and `@#<hex>`, a notation of this module.

Sender side, for `side_channel_bytes()`: the function sets no flag. A
repeater passes the head with `repeated` set (§10.3) and gets it in every
head block. `via` is the caller's statement that the transmission came
from the network (§5.3: the entry repeater and radios send none).

---

## E. Knowledge used that is not in SPEC.md

- The Viterbi algorithm, and that a register of 9 bits has 256 states. The
  encoder itself is described completely in §4 step 2.
- How a CRC with "polynomial, initial value, no reflection, no final XOR"
  is computed bit by bit. The test of the CRC-32 also compares with
  `zlib.crc32` of the Python standard library.
- That x + 1 divides x⁸ + x⁴ + x + 1, used only in a test of the sentence
  "every odd number of wrong bits" (§4.2).
- Nothing of M17, of Codec2 or of Opus: codec payloads are bytes here.
- Nothing else.

---

## F. Record for the comparison

Result of the first comparison, as the coordinator reported it (not seen
here): no difference between `tern2.py` on the text of 2026-12-05 and the
reference implementation, in the vectors and in both directions, clean
and with symbol errors; none of the readings R1 to R12 was wrong.

Readings, so that a difference can be traced to its sentence. R1 to R12
are of the text of 2026-12-05 and unchanged; R13 to R23 are of the
sentences of 2026-12-17 and 2026-12-18. Changed in the third round:
R13, R16, R18. Of 2026-12-18: R21 (turned round), R22, R23.

| # | Section | Reading in `tern2.py` |
|---|---|---|
| R1 | §2.1 | eight levels: tribit (b2 b1 b0) 010 → +7, 011 → +5, 001 → +3, 000 → +1, 100 → −1, 101 → −3, 111 → −5, 110 → −7; first channel bit is b2 |
| R2 | §3.1 | sync word of a frame of eight levels: +7 for bit 1, −7 for bit 0; payload n = 528 (narrow), 1104 (wide) |
| R3 | §3.2, §6 | P12 = profile 6, `0xF12C`; Q12 = 3, `0xCB70`; Q25 = 5, `0xC725`, wide; codec bytes 40, 50, 80; K = 336, 416, 656 |
| R4 | §4 step 2 | register `reg = (reg << 1 \| bit) & 0x1FF`, output = parity(reg & generator), generators in the order listed |
| R5 | §4 step 4 | n = 528: f1 59, f2 264; n = 1104: f1 97, f2 552; out[π(i)] = in[i] |
| R6 | §4 step 6 | PN9 runs on over all n bits of a frame (528 and 1104 are longer than its period of 511) |
| R7 | §4.1 | stage 5 `air` equals stage 4 in a frame that is not spread; stage 7 has no sync word |
| R8 | §5.3 | field order side, codec, CRC-8; CRC-8 over side and codec; none in L12 |
| R9 | §5.5, §7.1 | END wide exactly when kind 1 and profile 5; switch frame then also without a voice frame; END repeats the head, CRC computed again when `quality` changes |
| R10 | §7.1 | P12 and Q12 frames follow the second HEAD with nothing between |
| R11 | §2.2 | a longer preamble has 192 symbols more for each step and still begins with +3 |
| R12 | §4 step 5 | extra frames of a spread type carry the sync word of the type; DATA long is spread exactly as L12 |
| R13 | §5.3 | station without text: every block a head block. While a text is set: block 0 head; a block is a head block when neither of the two before it was one, else a text block; segments 0, 1, …, last, 0, … running on across the head blocks. A change counts from the first block whose first voice frame is at or after it; another number begins with segment 0, the same number goes on behind the segment sent last, or with 0 |
| R14 | §5.3 | repeater with `via`, no text: via in the blocks 1, 4, 7, …, head in all others; with a text no via block |
| R15 | §5.3 | the last block of a transmission is cut off where the voice frames end; in L12 a byte belongs to a voice frame, not to a frame on the air |
| R16 | §3.2 | first frame after a lock: decoded only when the next segment has a sync word by the rule for a locked receiver (2 wrong bits, 0.45, polarity of the lock); else the lock is dropped, whatever the frame is |
| R17 | §3.2 | once locked: at most 2 wrong bits, normalised correlation ≥ 0.45, the polarity of the lock; entry as before (1 behind a preamble, 0 and ≥ 0.75 at late entry) |
| R18 | §3.2 | no sync word behind a VOICE frame (found or decoded in this way): decoded as a VOICE frame of the same profile, a delivered frame; nothing decoded behind a HEAD |
| R19 | §3.2 | the third frame in a row without a sync word ends the reception and is not decoded; the switch frame counts as one |
| R20 | §4 step 5 | a frame not delivered gives zeros to three code words, and the code word it would complete is not decoded |
| R21 | §3.2 | no sync word behind a DATA frame of any format: decoded as a frame of that format, a delivered frame (in the third round, without a rule in the text: not decoded) |
| R22 | §3.2 | a frame of the format DATA decoded without its sync word, CRC-16 good: all fields of §5.2 but `quality` equal to the head decoded from a HEAD frame in this lock → the END frame, with its own `quality`, and the reception ends; no such head → dropped; else a DATA frame (A1) |
| R23 | §3.2 | behind a HEAD frame nothing is decoded without a sync word; in L12 and DATA long that frame is a missed one and gives zeros |

Values of this implementation that could serve as check values (head
example: that of §5.2 as it is now, quality 0xFF, CRC `0xCB52`):

| What | Value |
|---|---|
| rate 1/2, information bits 1 0 1 1, first 24 coded bits | `110111111110000011101011` |
| rate 1/3, information bits 1 0 1 1, first 24 coded bits | `111110011100000111010111` |
| π(3) for n = 352, 736, 528, 1104 | 241, 563, 441, 843 |
| head example as HEAD frame: `interleaved`, first 32 bits | `00010011111100100100011101111010` |
| the same: `whitened`, first 32 bits | `11101100011101011111111100100011` |
| the same: first 16 payload symbols | −3 −1 −3 +1 +3 −3 +3 +3 −3 −3 −3 −3 +1 −1 +1 −3 |
| head example as wide END frame: first 16 payload symbols | −3 −3 +1 −1 +3 −1 −1 −1 +3 −1 −1 −1 +3 +1 −1 +3 |
| any frame of four levels with all information bits 0: first 12 payload symbols | −3 −3 −3 −3 −1 +1 +3 −3 −1 −3 −1 +1 |
| any frame of eight levels with all information bits 0: first 12 payload symbols | −5 −5 −5 +1 +5 −7 −5 +1 +7 −7 +5 +5 |
| P12, side 0x5C, codec bytes 00 … 27 (hex): CRC-8 | 0xC5 |
| the same: first 12 payload symbols | −3 +5 +5 −1 −3 −1 +1 +7 −5 +1 +3 −5 |
| L12, one voice frame, side 0x5C, codec 00 … 07: frame 0 on the air, first 12 payload symbols | −3 −3 −3 −3 −1 +1 +3 −3 −1 −3 +1 +1 |
| the same: frame 3 on the air | −3 −3 −3 −1 −1 +3 +3 −3 −1 −3 −1 +3 |
| head block of the head example | `00 00 00 06 43 39 39 FF FF FF FF FF FF 31 00 07 4A 69` |
| the same with the `repeated` flag (flags 0x04) | `00 00 00 06 43 39 39 FF FF FF FF FF FF 31 04 07 86 AD` |
| text `TERN TEST 0123456789` (20 bytes), number 1: text block of segment 0 | `01 10 14 54 45 52 4E 20 54 45 53 54 20 30 31 32 E0 CB` |
| the same: segment 1 | `01 11 14 33 34 35 36 37 38 39 00 00 00 00 00 00 7E D4` |
| via block: entry `QR0RPT`, network `NORD`, 1 hop | `02 00 00 7C 95 3F A1 4E 4F 52 44 00 00 00 00 01 E5 98` |
| repeater, `via` as above, text `abc` number 1 set at voice frame 20, 108 voice frames | head, via, text 1.0, head, text 1.0, text 1.0 |
| `side_channel_bytes(head example, 72, text above, 1)` | head block, segment 0, segment 1, head block |

---

## G. After the comparison (2026-12-17 and 2026-12-18, written with sight of `lib/tern`)

The parts A to F are the record of the author of `tern2.py`, who saw
`SPEC.md` and `tools/second/` only, in four rounds: on the text of
2026-12-05, on that of 2026-12-17 with the four open points of the first
round written down, on three passages reworded after the second round,
and on the rule for the END frame of 2026-12-18.
The log of that work (104 tool calls) shows no file of `lib/tern`, no test
and no vector read. In the second round he wrote a script of his own into
the directory above his workspace, removed it again and listed that
directory once; it held nothing of the project then. This part was added
by the maintainer of `compare.py` afterwards.

- **Result.** `compare.py` ran after the first, the third and the fourth round,
  against the vectors and against `lib/tern` in both directions, clean and
  with symbol errors: no check failed (675 and 692 with the 20 random
  transmissions of `ctest`, about 1250 with 60, three seeds), and
  `tern2.py` is as it was written. The third run includes the order of the
  side channel blocks, which `tern2.py` builds from §5.3 alone and
  `lib/tern` sends: without and with text, at a repeater in a network, and
  with a text that is set late, grows, is replaced and taken away
  (`side.txt`, `[order…]`, and the random transmissions).
- **It did not run on the second round**, and there one reading was not
  that of `lib/tern`: a text set behind a via block went out behind the
  next head block (H V H T T), where `lib/tern` sends H V T H. The
  sentence of that round ("two text blocks MUST follow every head block")
  did not decide the case; §5.3 was reworded before the comparison, and
  the third round reads it as `lib/tern` does.
- **First round.** The 14 contradictions of its part C and the four open
  points of its part A were worked into `SPEC.md` of 2026-12-17, the open
  points as `lib/tern` does them.
- **Second round.** It found the new sentences open at four places and
  one defect. The passages were reworded: the sync word behind the first
  frame is judged by the rule for a locked receiver; the first frame waits
  for it "whatever that frame is"; a frame decoded without its sync word
  counts as delivered; the order of the blocks is one rule that covers a
  text changed inside a transmission; the example of §5.2 has the quality
  0xFF.
- **C20 was a defect of `lib/tern`, not only of a sentence**, corrected on
  2026-12-18. Its demodulator delivers a frame whose sync word it did not
  find, behind a VOICE or DATA frame, as a frame of the type before it. An
  END frame behind DATA frames (format 0) decoded as a DATA frame with a
  good CRC-16: block 0, the payload the bytes 1 to 17 of the head, copied
  by `service.c` over the block it had. Now §3.2 has the rule and
  `tern_rx_frame` follows it (`tests/test_end.c`, through modulator and
  demodulator).
- **Fourth round.** The author of `tern2.py` read that rule and the two
  sentences added to §5.3 after the third round, and built the rule into
  his receiver. He found the rule silent on a frame with other content and
  on what "no head" means, the entry of Annex E readable two ways (C22)
  and "at a station" too wide (a repeater is a station). All four are
  reworded as he had read them; these last wordings, and "a text set where
  none was set, begins with segment 0" (his A2), he has not read.
- **What `lib/tern` does where part A and D name a choice:**
  - Behind a DATA frame of any format it decodes a frame without a sync
    word as one of that format, but for the END frame (see C20); behind a
    HEAD frame it decodes nothing. Both are in §3.2 now. "No head" is, in
    `lib/tern`, no HEAD or END frame decoded since the transmission
    opened.
  - A missed first HEAD of a Q25 transmission: the second HEAD is the
    first frame after the lock and has the switch frame behind it, so it is
    not delivered, and a receiver that listens narrow does not get the
    transmission. `tern2.py` reads the text the same way.
  - Not covered by the comparison: transmissions with missed frames and
    sync words with wrong bits. Every sync word of the vectors and of the
    random transmissions is whole.
  - C23, for the author of the specification to judge: an END frame
    without its sync word is found again behind frames of the format DATA
    only. Behind DATA fast and DATA long it fails the CRC-16 of those
    formats, and behind the second HEAD frame (ack, query, a beacon
    without frames) nothing is decoded without a sync word: such a
    transmission ends with the loss of the sync. `lib/tern` does the same.
- **Left as it is:** C15 (`symbols` is stage 7 in §4.1 and the whole frame
  in a vector; §13.6 says so).

# A second implementation, written from SPEC.md alone

`tern2.py` is an encoder and decoder for the frame level of Tern (bits to
symbols and back, no modem, no codecs) in Python. It was written with
`SPEC.md` as the only source: the author had no access to `lib/tern`, to the
tools, to the tests or to the test vectors. Its purpose is to show that the
specification is enough to build a station that talks to `lib/tern`, and to
find the places where it is not.

| File | Content |
|---|---|
| `tern2.py` | the implementation; `OPTIONS` holds the readings chosen where the text left a choice |
| `test_tern2.py` | its own tests (round trips, the check values the specification gives) |
| `NOTES.md` | every place where its author had to guess, as written down while implementing |
| `compare.py` | the comparison with `lib/tern`, written afterwards and with sight of both |

`compare.py` checks three things: every item of `tests/vectors/` computed
again with `tern2.py`; transmissions of `lib/tern` through the receiver of
`tern2.py`; transmissions of `tern2.py` through the receiver of `lib/tern`
(`tern_vectors --rx`), the last two clean and with symbol errors.

    python3 tools/second/compare.py --vectors tests/vectors --tool build/tern_vectors

`ctest` runs it as the test `second` where Python 3 is installed.

## Result (2026-12-18, SPEC.md 1.0 candidate)

`tern2.py` was brought from the 0.6 text to 1.0 the same way: with
`SPEC.md` as the only source, before the vectors of 1.0 existed. As it was
written, it gives the bits of every step of every vector, decodes what
`lib/tern` sends and is decoded by `lib/tern`, clean and with symbol
errors, in the five voice profiles (L12, O12, P12, Q12, Q25) and the three
DATA formats, and it builds the side channel of a voice transmission in
the order `lib/tern` sends it. Nothing in `tern2.py` was set right by the
comparison: `OPTIONS` in `tern2.py` and `CORRECTIONS` in `compare.py` are
empty. Where a round read a new sentence in another way than `lib/tern`
does (once: a text set behind a via block), the sentence was reworded and
the next round read it anew.

It was written in four rounds, and `SPEC.md` followed its notes after
each: 14 contradictions and four open points after the first, three
reworded passages after the second, wordings after the third and fourth
(`NOTES.md` part G). The second round also found a defect of `lib/tern`
(an END frame taken for a DATA frame, C20), corrected since with a rule
in section 3.2. What part A lists changes no bit of a frame, and the last
wordings of the text answer it; they are the only sentences of the frame
level that the author of `tern2.py` has not read.

With 0.6 (2026-12-04) one reading had to be set right, and half of the
checks failed without it: section 4 step 2 named the generators of the
convolutional code in octal and did not say which end of the number taps
the newest bit. The text of 1.0 says it ("shifted in at bit 0") and gives
check sequences.

`tern2.py` is not the reference and not a library to build on: it is slow,
and where it and `SPEC.md` disagree, `SPEC.md` is right.

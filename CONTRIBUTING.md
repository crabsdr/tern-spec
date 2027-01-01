# Contributing

## Comments on the specification

Open an issue. Say which section it is about and what a reader or an
implementation gets wrong or cannot decide from the text. A place where two
implementations written from the text would differ on the air is the most
useful kind of report.

## Numbers

Numbers of profiles, kinds, formats, implementations and bits are assigned
as §12.4 of the specification says: an issue that names the table, who asks,
and what the number is for. The numbers 240 to 255 are for experiments and
need no asking.

## Changes to the library, the tools and the tests

The library is offered under GPL-2.0-or-later and, by its author, under a
commercial licence. A contribution can be taken only if that stays possible:
with the pull request the contributor grants Dirk Reich (DO1XX) the
non-exclusive, irrevocable right to use, change and distribute the
contribution under GPL-2.0-or-later and under other licence terms, and
states that the contribution is their own work and that they may grant
this. A pull request says so in its description:

    I grant the rights described in CONTRIBUTING.md for this contribution.

Before a pull request:

- `ctest` passes (`cmake -B build && cmake --build build && ctest --test-dir build`).
- A change of what is sent on the air changes `SPEC.md` first and
  regenerates the test vectors (`build/tern_vectors tests/vectors`).
- Library code is C99 without OS calls and without heap in the data path;
  every public function is documented in its header.
- New source files carry the SPDX line `GPL-2.0-or-later` first.

# Tern — Digital Voice and Text for Amateur Radio

An open digital voice and text mode for amateur radio. Its signal is FSK
with four or eight levels in a 12.5 kHz or a 25 kHz channel: a radio built
on an SDR produces and receives it directly, and it also runs on
transceivers whose radio chip offers only an FM modulator and an FM
discriminator. Named after the Arctic tern, the animal with the longest
migration on Earth.

- `SPEC.md` — the air interface and protocol specification (the truth)
- `lib/tern/` — portable C99 library: modem, FEC, framing, link and services
- `tools/` — host tools: encoder, decoder, channel simulator, design scripts,
  and `tools/second/`, a second implementation written from `SPEC.md` alone
- `tests/` — unit tests and test vectors (`ctest`)

## Status

Specification 1.0-rc1 (release candidate 1 of version 1.0). Tern is on the
air between handheld radios and through repeaters, with its voice profiles
of four and of eight levels and with its services. Two programs speak it:
crabOS, the firmware for the Retevis C62, and crabRepeater, the repeater;
both are described on https://crabsdr.de.

Open before 1.0: the narrow profiles through the 9k6 data port of FM
transceivers of other makers have not been measured yet.

Comments on the release candidate, questions, and requests for numbers
(§12.4 of the specification) are issues in this repository.

## Build (host)

    cmake -B build && cmake --build build && ctest --test-dir build

It needs a C99 compiler and CMake 3.16 or newer; with Python 3.9 or newer
`ctest` also runs the second implementation against the library.

## Specification as HTML and PDF

    tools/render-spec.sh [output directory]

writes `tern-spec.html` (one file) and `tern-spec.pdf` with a title page.
It needs Python 3 and, for the PDF, a Chrome or Chromium.

## License

Copyright (c) 2026 Dirk Reich (DO1XX).

- **The specification** `SPEC.md` and what is rendered from it: Creative
  Commons Attribution 4.0 International (CC BY 4.0), see `LICENSE-SPEC`.
  Everyone may implement Tern from it, in open or closed programs, without
  a fee and without asking. The author holds no patents on Tern and will
  not assert any.
- **The library, the tools and the tests:** GNU General Public License,
  version 2 or (at your option) any later version (GPL-2.0-or-later), see
  `LICENSE`. Every source file names it in its first line. Programs that
  cannot take GPL code get the library under a commercial licence from the
  author; closed programs of radio amateurs that are not commercial get it
  free on request.
- **Contributions** are taken only with a grant of rights that lets the
  author go on offering the library under both licences, see
  `CONTRIBUTING.md`.

Contact: info@crabsdr.de

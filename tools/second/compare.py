#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Reich (DO1XX)
"""Compare the second implementation (tern2.py) with lib/tern.

tern2.py was written from SPEC.md alone, without sight of lib/tern, its tools,
its tests or the test vectors (see README.md in this directory). This script
is the comparison, in three parts:

  vectors   every item of tests/vectors/*.txt is computed again with tern2
            and compared: checksums, PN9, sync words, callsigns, fields, and
            every step of the coding chain of SPEC.md section 4.
  decode    transmissions of lib/tern (tests/vectors/transmission.txt and
            pseudo random ones from `tern_vectors --random`) go through the
            receiver of tern2, clean and with symbol errors.
  encode    transmissions built by tern2 go through the receiver of lib/tern
            (`tern_vectors --rx`), clean and with symbol errors.

Usage: compare.py --vectors DIR --tool PATH/tern_vectors [--as-written]
                  [--impl DIR] [--seed N] [--count N] [--option KEY=VALUE ...] [--verbose]

Exit code 0 when everything agrees, 1 otherwise.
"""
import argparse
import importlib
import os
import random
import subprocess
import sys
import tempfile

HEAD_KEYS = ("src", "dst", "version", "kind", "profile", "flags", "number", "count",
             "quality", "capabilities")
# SPEC.md section 6: the profiles 1 and 4 are withdrawn
PROFILE_TYPE = {0: "VOICE_L12", 2: "VOICE_O12", 3: "VOICE_Q12", 5: "VOICE_Q25", 6: "VOICE_P12"}
PROFILE_WIDTH = {0: "narrow", 2: "narrow", 3: "narrow", 5: "wide", 6: "narrow"}
PROFILE_UNIT = {0: 8, 2: 35, 3: 50, 5: 80, 6: 40}
PROFILES = (0, 2, 6, 3, 5)
FORMAT_TYPE = {0: "DATA", 1: "DATA_FAST", 2: "DATA_LONG"}
FORMAT_UNIT = {0: 17, 1: 32, 2: 9}
KIND_VOICE = 1
# Frame types whose payload has eight levels (SPEC.md section 3.2); every
# other frame has four.
EIGHT = ("VOICE_P12", "VOICE_Q12", "VOICE_Q25")
# Payload bits of a frame (SPEC.md section 3.1) by width and levels
PAYLOAD_BITS = {("narrow", 4): 352, ("wide", 4): 736, ("narrow", 8): 528, ("wide", 8): 1104}
# Symbol errors a frame of this type is given in the tests with errors: one
# wrong symbol is one wrong bit (the neighbouring level, with four and with
# eight levels). The numbers are far inside what the code of each frame
# corrects; lib/tern gets the same.
ERRORS = {"HEAD": 4, "END": 4, "VOICE_L12": 6, "VOICE_O12": 1, "VOICE_P12": 3,
          "VOICE_Q12": 1, "VOICE_Q25": 4, "DATA": 4, "DATA_FAST": 1, "DATA_LONG": 6}


# Readings of tern2.OPTIONS that the comparison showed to differ from lib/tern.
# tern2.py stays as its author wrote it from SPEC.md; what had to be set
# right afterwards stands here, one line per gap of the specification that
# changes the bits on the air. --as-written runs without them.
# Empty with SPEC.md 1.0: tern2 has no reading left to choose (its OPTIONS
# are empty). With 0.6 one stood here, the taps of the convolutional code,
# which section 4 step 2 now defines ("shifted in at bit 0").
CORRECTIONS = {}


# ---- the vector file format (see the head of every file) ----

class Vector(dict):
    """Items of one [name]: key -> text of the value. bits[key] holds the n of key[n]."""

    def __init__(self, name):
        super().__init__()
        self.name = name
        self.size = {}

    def num(self, key):
        return int(self[key], 16)

    def dec(self, key):
        return int(self[key], 10)

    def data(self, key):
        return bytes.fromhex(self[key].replace(" ", ""))

    def bits(self, key):
        raw = self.data(key)
        out = []
        for byte in raw:
            for i in range(7, -1, -1):
                out.append((byte >> i) & 1)
        return out[:self.size[key]]

    def symbols(self, key):
        out = [int(t) for t in self[key].split()]
        assert len(out) == self.size[key], (self.name, key)
        return out

    def head(self):
        return {k: self.num(k) for k in HEAD_KEYS}


def read_vectors(path):
    vectors = []
    cur = None
    last = None
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.rstrip("\n")
            if "#" in line:
                line = line[:line.index("#")]
            if not line.strip():
                continue
            if line[0] in " \t":
                cur[last] = (cur[last] + " " + line.strip()).strip()
                continue
            line = line.strip()
            if line.startswith("["):
                cur = Vector(line[1:line.index("]")])
                vectors.append(cur)
                continue
            key, value = line.split("=", 1)
            key = key.strip()
            if "[" in key:
                key, n = key[:-1].split("[")
                cur.size[key] = int(n)
            cur[key] = value.strip()
            last = key
    return vectors


def bits_of(data):
    return [(byte >> i) & 1 for byte in data for i in range(7, -1, -1)]


# ---- bookkeeping ----

class Report:
    def __init__(self, verbose):
        self.verbose = verbose
        self.passed = 0
        self.failed = []

    def check(self, what, got, want):
        if got == want:
            self.passed += 1
            if self.verbose:
                print("  ok    " + what)
            return True
        self.failed.append(what)
        print("  FAIL  " + what)
        if self.verbose or len(self.failed) <= 40:
            print("        got  " + shorten(got))
            print("        want " + shorten(want))
        return False

    def call(self, what, fn, want):
        """Check fn() == want; an exception is a failure, not the end."""
        try:
            got = fn()
        except Exception as e:  # noqa: BLE001 - the implementation under test
            got = "exception %s: %s" % (type(e).__name__, e)
        return self.check(what, got, want)


def shorten(v):
    if isinstance(v, (bytes, bytearray)):
        s = v.hex().upper()
    elif isinstance(v, list) and v and all(x in (0, 1) for x in v):
        s = "".join(str(x) for x in v)
    else:
        s = repr(v)
    return s if len(s) <= 150 else s[:150] + " ... (%d)" % len(s)


# ---- part 1: the vectors ----

def steps(t, info_bits, n):
    """The chain of SPEC.md section 4 from the single functions of tern2, steps 1 to 4,
    for a frame of n payload bits."""
    rate = t.mother_rate(len(info_bits), n)
    coded = t.conv_encode(list(info_bits), rate)
    matched = t.rate_match(coded, n)
    inter = t.interleave(matched)
    return {"rate": rate, "coded": coded, "matched": matched, "interleaved": inter}


def air(t, frame_type, bits):
    """Step 6 and the frame as the vector files give it: sync word, then stage 7."""
    white = t.whiten(list(bits))
    levels = 8 if frame_type in EIGHT else 4
    return white, list(t.sync_symbols(frame_type)) + list(t.bits_to_symbols(white, levels))


def check_frame(r, t, v, where, info_key="info", suffix=""):
    """One frame that is not spread: every step, both ways."""
    frame_type, width, levels = v["type"], v["width"], v.dec("levels")
    info = v.bits(info_key + suffix)
    r.call(where + " levels", lambda: t.FRAME_LEVELS[frame_type], levels)
    r.call(where + " payload bits", lambda: t.payload_bits(frame_type, width),
           PAYLOAD_BITS[(width, levels)])
    r.call(where + " step 1 tail", lambda: list(info) + [0] * 8, v.bits("info_tail" + suffix))
    try:
        s = steps(t, info, PAYLOAD_BITS[(width, levels)])
    except Exception as e:  # noqa: BLE001
        r.check(where + " steps 2 to 4", "exception %s: %s" % (type(e).__name__, e), "no exception")
        return
    want_rate = 3 if len(v.bits("coded" + suffix)) == 3 * (len(info) + 8) else 2
    r.check(where + " step 2 mother rate", s["rate"], want_rate)
    r.check(where + " step 2 coded", s["coded"], v.bits("coded" + suffix))
    r.check(where + " step 3 matched", s["matched"], v.bits("matched" + suffix))
    r.check(where + " step 4 interleaved", s["interleaved"], v.bits("interleaved" + suffix))
    if suffix:
        return      # a spread frame: whitening and symbols belong to the frames on the air
    r.call(where + " step 6 whitened", lambda: air(t, frame_type, v.bits("interleaved" + suffix))[0],
           v.bits("whitened" + suffix))
    r.call(where + " symbols", lambda: air(t, frame_type, v.bits("interleaved" + suffix))[1],
           v.symbols("symbols" + suffix))

    # frame_stages of tern2 names the stages as SPEC.md section 4.1 does: "symbols" is
    # stage 7 without the sync word, "frame" the sync word followed by it. The vector
    # files give the whole frame under "symbols".
    def whole():
        st = t.frame_stages(frame_type, list(info), width)
        return [list(st[k]) for k in ("info_tail", "coded", "matched", "interleaved", "air",
                                      "whitened", "frame")] + [list(st["symbols"])]
    r.call(where + " frame_stages", whole,
           [v.bits("info_tail"), v.bits("coded"), v.bits("matched"), v.bits("interleaved"),
            v.bits("interleaved"), v.bits("whitened"), v.symbols("symbols"),
            v.symbols("symbols")[16:]])
    r.call(where + " decode_payload",
           lambda: list(t.decode_payload(v.symbols("symbols")[16:], frame_type, width)), info)


def check_spread(r, t, v, where):
    frames = v.dec("frames")
    inter = []
    for k in range(frames):
        check_frame(r, t, v, "%s frame %d" % (where, k), suffix=".%d" % k)
        inter.append(v.bits("interleaved.%d" % k))
    n_air = v.dec("air_frames")

    def spread():
        return [list(x) for x in t.spread([list(x) for x in inter])]
    want = [v.bits("air.%d" % f) for f in range(n_air)]
    r.call(where + " step 5 spread", spread, want)
    for f in range(n_air):
        r.call("%s air frame %d whitened" % (where, f),
               lambda f=f: air(t, v["type"], want[f])[0], v.bits("whitened.%d" % f))
        r.call("%s air frame %d symbols" % (where, f),
               lambda f=f: air(t, v["type"], want[f])[1], v.symbols("symbols.%d" % f))
    infos = [v.bits("info.%d" % k) for k in range(frames)]
    frames_on_air = [v.symbols("symbols.%d" % f) for f in range(n_air)]

    def whole():
        st = t.spread_stages(v["type"], [list(x) for x in infos])
        return ([list(x) for x in st["air"]], [list(x) for x in st["whitened"]],
                [list(x) for x in st["frame"]])
    r.call(where + " spread_stages", whole,
           (want, [v.bits("whitened.%d" % f) for f in range(n_air)], frames_on_air))
    r.call(where + " decode_spread",
           lambda: [list(x) for x in t.decode_spread(v["type"], [x[16:] for x in frames_on_air])],
           infos)


def part_vectors(r, t, d):
    print("vectors: tests/vectors recomputed with tern2")
    for v in read_vectors(os.path.join(d, "crc.txt")):
        fn = getattr(t, v.name)
        k = 0
        while "data.%d" % k in v:
            data = v.data("data.%d" % k)
            r.call("crc.txt %s case %d" % (v.name, k), lambda: fn(data), v.num("crc.%d" % k))
            k += 1

    for v in read_vectors(os.path.join(d, "pn9.txt")):
        r.call("pn9.txt %d bits" % v.size["bits"], lambda: list(t.pn9(v.size["bits"])),
               v.bits("bits"))

    for v in read_vectors(os.path.join(d, "sync.txt")):
        if v.name == "preamble":
            r.call("sync.txt preamble", lambda: list(t.preamble()), v.symbols("symbols"))
        elif v.name == "switch":
            r.call("sync.txt switch frame", lambda: list(t.switch_frame()), v.symbols("symbols"))
        else:
            r.call("sync.txt %s word" % v.name, lambda: t.SYNC_WORDS[v.name], v.num("word"))
            r.call("sync.txt %s levels" % v.name, lambda: t.FRAME_LEVELS[v.name], v.dec("levels"))
            r.call("sync.txt %s symbols" % v.name, lambda: list(t.sync_symbols(v.name)),
                   v.symbols("symbols"))

    for v in read_vectors(os.path.join(d, "callsign.txt")):
        k = 0
        while "call.%d" % k in v:
            call, value = v["call.%d" % k], v.num("value.%d" % k)
            r.call("callsign.txt encode %s" % call, lambda: t.call_encode(call), value)
            r.call("callsign.txt decode %s" % call, lambda: t.call_decode(value), call)
            k += 1

    for v in read_vectors(os.path.join(d, "head.txt")):
        where = "head.txt " + v.name
        info = v.data("info")
        r.call(where + " head_pack", lambda: bytes(t.head_pack(v.head())), info)
        r.call(where + " head_unpack", lambda: t.head_unpack(info), v.head())
        check_frame(r, t, v, where)

    for v in read_vectors(os.path.join(d, "voice.txt")):
        where = "voice.txt " + v.name
        profile = v.num("profile")
        if "frames" in v:
            for k in range(v.dec("frames")):
                side, codec = v.num("side.%d" % k), v.data("codec.%d" % k)
                r.call("%s frame %d voice_pack" % (where, k),
                       lambda: bytes(t.voice_pack(profile, side, codec)), v.data("info.%d" % k))
            check_spread(r, t, v, where)
        else:
            side, codec, info = v.num("side"), v.data("codec"), v.data("info")
            r.call(where + " voice_pack", lambda: bytes(t.voice_pack(profile, side, codec)), info)
            r.call(where + " voice_unpack",
                   lambda: tuple(t.voice_unpack(profile, info)), (side, codec, True))
            check_frame(r, t, v, where)

    for v in read_vectors(os.path.join(d, "data.txt")):
        where = "data.txt " + v.name
        fmt = v.num("format")
        if "frames" in v:
            for k in range(v.dec("frames")):
                block, payload = v.num("block.%d" % k), v.data("payload.%d" % k)
                r.call("%s frame %d data_pack" % (where, k),
                       lambda: bytes(t.data_pack(fmt, block, payload)), v.data("info.%d" % k))
            check_spread(r, t, v, where)
        else:
            block, payload, info = v.num("block"), v.data("payload"), v.data("info")
            r.call(where + " data_pack", lambda: bytes(t.data_pack(fmt, block, payload)), info)
            r.call(where + " data_unpack", lambda: tuple(t.data_unpack(fmt, info)), (block, payload))
            check_frame(r, t, v, where)

    for v in read_vectors(os.path.join(d, "side.txt")):
        where = "side.txt " + v.name
        kind = v.num("type") if "type" in v else None
        if v.name == "side-head":
            head = {k: v.num(k) for k in ("src", "dst", "version", "kind", "flags", "number")}
            head.update(profile=0, count=0, quality=0xFF, capabilities=0)
            r.call(where + " content", lambda: bytes(t.side_head_content(head)), v.data("content"))
            r.call(where + " block", lambda: bytes(t.side_block(kind, v.data("content"))),
                   v.data("block"))
            r.call(where + " block ok", lambda: bool(t.side_block_ok(v.data("block"))), True)
        elif v.name == "side-text":
            text = v.data("text")
            k = 0
            while "content.%d" % k in v:
                seg = v.num("text_segment.%d" % k)
                chunk = text[13 * seg:13 * seg + 13]
                r.call("%s segment %d content" % (where, k),
                       lambda: bytes(t.side_text_content(v.num("text_number"), seg,
                                                         v.num("total_length"), chunk)),
                       v.data("content.%d" % k))
                r.call("%s segment %d block" % (where, k),
                       lambda: bytes(t.side_block(kind, v.data("content.%d" % k))),
                       v.data("block.%d" % k))
                k += 1
        elif v.name == "side-via":
            r.call(where + " content",
                   lambda: bytes(t.side_via_content(v.num("entry"), v["network"], v.num("hops"))),
                   v.data("content"))
            r.call(where + " block", lambda: bytes(t.side_block(kind, v.data("content"))),
                   v.data("block"))
        elif v.name.startswith("order"):
            # the order of the blocks (SPEC.md section 5.3), built by tern2 from the text alone
            head = {k: v.num(k) for k in ("src", "dst", "version", "kind", "flags", "number")}
            head.update(profile=2, count=0, quality=0xFF, capabilities=0)
            blocks = v.dec("blocks")
            changes = []
            k = 0
            while "change_block.%d" % k in v:
                # in the middle of the block the change is named with
                frame = 18 * v.num("change_block.%d" % k) + 9
                if "change_text.%d" % k in v:
                    changes.append((frame, v.data("change_text.%d" % k),
                                    v.num("change_number.%d" % k)))
                else:
                    changes.append((frame, None, 0))
                k += 1
            r.call(where + " blocks",
                   lambda: bytes(t.side_channel_bytes(head, 18 * blocks, **side_arguments(v),
                                                      changes=tuple(changes))),
                   b"".join(v.data("block.%d" % b) for b in range(blocks)))


def side_arguments(v):
    """Text and via block of a vector as arguments of tern2.side_channel_bytes()."""
    out = {}
    if "text" in v:
        out["text"] = v.data("text")
        out["text_number"] = v.num("text_number")
    if "entry" in v:
        out["via"] = (v.num("entry"), v["network"], v.num("hops"))
    return out


# ---- transmissions ----

def frame_type_of(head, end=False):
    if end:
        return "END"
    if head["kind"] == KIND_VOICE:
        return PROFILE_TYPE[head["profile"]]
    return FORMAT_TYPE.get(head["profile"], "DATA")


def segment_types(head, frames, segments):
    """Frame type of every segment of a transmission, None for preamble and switch frame."""
    wide = head["kind"] == KIND_VOICE and PROFILE_WIDTH[head["profile"]] == "wide"
    out = [None, "HEAD", "HEAD"]
    if wide:
        # with or without voice frames (SPEC.md sections 2.2 and 5.5)
        out.append(None)
    while len(out) < len(segments) - 1:
        out.append(frame_type_of(head))
    out.append("END")
    assert len(out) == len(segments)
    return out


def with_errors(rng, segments, types, scale):
    """Wrong symbols in the payload of every frame: the neighbouring level, one wrong bit each."""
    out = []
    for seg, ft in zip(segments, types):
        seg = list(seg)
        if ft is not None:
            count = ERRORS[ft] * scale
            if ft == "END" and len(seg) == 384:
                count *= 2
            outer = 7 if ft in EIGHT else 3
            for pos in rng.sample(range(16, len(seg)), count):
                s = seg[pos]
                seg[pos] = (s + 2 if s == -outer else s - 2 if s == outer
                            else s + rng.choice((-2, 2)))
        out.append(seg)
    return out


def expected_blocks(side):
    """Side channel blocks a receiver reports that hears a transmission from its start."""
    out = []
    for i in range(0, len(side) - 17, 18):
        out.append((side[i], bytes(side[i + 1:i + 16])))
    return out


def run_receiver(t, segments):
    rx = t.Receiver()
    events = []
    for seg in segments:
        events.extend(rx.feed(list(seg)))
    return events


def check_decoded(r, t, where, head, payloads, side, segments):
    """Feed the receiver of tern2 and compare what it reports with what was sent."""
    try:
        events = run_receiver(t, segments)
    except Exception as e:  # noqa: BLE001
        r.check(where, "exception %s: %s" % (type(e).__name__, e), "no exception")
        return
    voice = head["kind"] == KIND_VOICE
    heads = [e["head"] for e in events if e["type"] == "head"]
    ends = [e["head"] for e in events if e["type"] == "end"]
    r.check(where + " heads", heads, [head, head])
    r.check(where + " end", ends, [head])
    if voice:
        got = [(e["profile"], e["side"], bytes(e["codec"]), bool(e["ok"]))
               for e in events if e["type"] == "voice"]
        want = [(head["profile"], side[k], payloads[k], True) for k in range(len(payloads))]
        r.check(where + " voice frames", got, want)
        got = [(e["block_type"], bytes(e["content"])) for e in events if e["type"] == "side_block"]
        r.check(where + " side channel blocks", got, expected_blocks(side))
    else:
        got = [(e["format"], e["block"], bytes(e["payload"])) for e in events if e["type"] == "data"]
        fmt = head["profile"] if head["profile"] in FORMAT_TYPE else 0
        want = [(fmt, k, payloads[k]) for k in range(len(payloads))]
        r.check(where + " data frames", got, want)


def part_decode(r, t, vectors, rng, title):
    print("decode: %s through the receiver of tern2" % title)
    for v in vectors:
        head = v.head()
        frames = v.dec("frames")
        payloads = [v.data("payload.%d" % k) for k in range(frames)]
        side = v.data("side") if "side" in v else b""
        segments = [v.symbols("segment.%d" % i) for i in range(v.dec("segments"))]
        where = v.name
        r.call(where + " head field", lambda: bytes(t.head_pack(head)), v.data("head"))

        def build():
            if head["kind"] == KIND_VOICE:
                return [list(s) for s in t.voice_transmission(head, payloads, side)]
            return [list(s) for s in t.data_transmission(head, payloads)]
        r.call(where + " built by tern2, same symbols", build, segments)
        if head["kind"] == KIND_VOICE:
            r.call(where + " side channel bytes built by tern2",
                   lambda: bytes(t.side_channel_bytes(head, frames, **side_arguments(v))), side)
        types = segment_types(head, frames, segments)
        check_decoded(r, t, where + " clean", head, payloads, side, segments)
        check_decoded(r, t, where + " with errors", head, payloads, side,
                      with_errors(rng, segments, types, 1))
        if head["kind"] == KIND_VOICE and frames >= 36:
            # late entry (SPEC.md 5.3): from the sixth voice frame on, the receiver finds the
            # block grid by the checksum; block 1 is the first whole block it hears
            late = segments[3 + (1 if types[3] is None else 0) + 5:]
            try:
                ev = run_receiver(t, late)
                got = [(e["block_type"], bytes(e["content"])) for e in ev if e["type"] == "side_block"]
            except Exception as e:  # noqa: BLE001
                got = "exception %s: %s" % (type(e).__name__, e)
            r.check(where + " late entry, side channel blocks", got, expected_blocks(side)[1:])


# ---- part 3: tern2 transmits, lib/tern receives ----

CALLS = ("QA1AAA", "QB2BBB", "QR0RPT", "QC3CCC/P", "QD4DDD-9")


def random_transmission(t, rng, index):
    """A transmission with random content built by tern2. Returns its description and segments."""
    what = rng.randrange(len(PROFILES) + 4)   # the voice profiles, 3 DATA formats, no frames
    head = {
        "src": t.call_encode(rng.choice(CALLS)),
        "dst": rng.choice((0xFFFFFFFFFFFF, 0xFFFF00000000 | rng.randrange(1, 65535),
                           t.call_encode(rng.choice(CALLS)))),
        "version": 3, "kind": 0, "profile": 0, "flags": rng.randrange(256) & 0xFE,
        "number": rng.randrange(256), "count": 0, "quality": rng.randrange(256),
        "capabilities": rng.randrange(16),
    }
    x = {"name": "tern2-%d" % index, "head": head, "payloads": [], "side": b"", "text": None,
         "via": None}
    if what < len(PROFILES):
        head["kind"] = KIND_VOICE
        head["profile"] = PROFILES[what]
        frames = rng.randrange(1, 61)
        x["payloads"] = [bytes(rng.randrange(256) for _ in range(PROFILE_UNIT[head["profile"]]))
                         for _ in range(frames)]
        # side channel: head block, then text blocks and a via block between head blocks
        blocks = [t.side_block(0, t.side_head_content(head))]
        text = bytes(rng.randrange(0x20, 0x7F) for _ in range(rng.randrange(1, 27)))
        number = rng.randrange(1, 16)
        segs = [t.side_block(1, t.side_text_content(number, s, len(text), text[13 * s:13 * s + 13]))
                for s in range((len(text) + 12) // 13)]
        via = (t.call_encode("QR0RPT"), "QNET%d" % rng.randrange(10), rng.randrange(1, 4))
        blocks.append(t.side_block(2, t.side_via_content(*via)))
        for s in segs:
            blocks.append(t.side_block(0, t.side_head_content(head)))
            blocks.append(s)
        side = b"".join(bytes(b) for b in blocks)
        while len(side) < frames:
            side += bytes(t.side_block(0, t.side_head_content(head)))
        x["side"] = side[:frames]
        if frames >= 18 * len(blocks):
            x["text"] = text
        if frames >= 36:
            x["via"] = via
        x["segments"] = t.voice_transmission(head, x["payloads"], x["side"])
    else:
        data = what < len(PROFILES) + 3
        fmt = what - len(PROFILES) if data else 0
        frames = rng.randrange(1, 13) if data else 0
        head["kind"] = 9 if data else 7
        head["profile"] = fmt
        head["count"] = frames
        x["payloads"] = [bytes(rng.randrange(256) for _ in range(FORMAT_UNIT[fmt]))
                         for _ in range(frames)]
        x["segments"] = t.data_transmission(head, x["payloads"])
    x["segments"] = [list(s) for s in x["segments"]]
    return x


def write_segments(f, name, segments):
    f.write("[%s]\n" % name)
    for i, seg in enumerate(segments):
        f.write("segment.%d[%d] =\n" % (i, len(seg)))
        for j in range(0, len(seg), 16):
            f.write("    " + " ".join("%+d" % s for s in seg[j:j + 16]) + "\n")


def lib_receive(tool, sets):
    """sets: list of (name, segments). Returns name -> lines the receiver of lib/tern printed."""
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as f:
        for name, segments in sets:
            write_segments(f, name, segments)
        path = f.name
    try:
        text = subprocess.run([tool, "--rx", path], check=True, capture_output=True,
                              text=True).stdout
    finally:
        os.unlink(path)
    out, cur = {}, None
    for line in text.splitlines():
        if line.startswith("["):
            cur = out.setdefault(line[1:-1], [])
        else:
            cur.append(line)
    return out


def expected_lines(t, x):
    """What `tern_vectors --rx` prints for a transmission it receives whole."""
    head = x["head"]
    line = "head " + bytes(t.head_pack(head)).hex().upper()
    out = [line, line]
    if head["kind"] == KIND_VOICE:
        for p in x["payloads"]:
            out.append("voice profile=%d ok=1 codec=%s" % (head["profile"], p.hex().upper()))
    else:
        for k, p in enumerate(x["payloads"]):
            out.append("data block=%d payload=%s" % (k, p.hex().upper()))
    out += [line, "end"]
    return out


def part_encode(r, t, tool, rng, count):
    print("encode: transmissions of tern2 through the receiver of lib/tern")
    xs = []
    for i in range(count):
        try:
            xs.append(random_transmission(t, rng, i))
        except Exception as e:  # noqa: BLE001
            r.check("tern2-%d built" % i, "exception %s: %s" % (type(e).__name__, e), "no exception")
    for label, scale in (("clean", 0), ("with errors", 1)):
        sets = []
        for x in xs:
            types = segment_types(x["head"], len(x["payloads"]), x["segments"])
            sets.append((x["name"], with_errors(rng, x["segments"], types, scale)))
        got = lib_receive(tool, sets)
        for x in xs:
            lines = got.get(x["name"], [])
            side = [ln for ln in lines if ln.startswith(("text ", "via "))]
            rest = [ln for ln in lines if not ln.startswith(("text ", "via "))]
            where = "%s %s (kind %d, profile %d, %d frames)" % (
                x["name"], label, x["head"]["kind"], x["head"]["profile"], len(x["payloads"]))
            r.check(where, rest, expected_lines(t, x))
            want = []
            if x["via"]:
                want.append("via entry=%012X network=%s hops=%d" % x["via"])
            if x["text"]:
                want.append("text " + x["text"].hex().upper())
            if x["head"]["kind"] == KIND_VOICE:
                r.check(where + " side channel", side, want)


def lib_control(r, tool, vectors, rng):
    """The same wrong symbols through lib/tern's own receiver: the error counts of this
    script lie inside what the codes correct, so a failure of tern2 is one of its decoder."""
    sets, want = [], {}
    for v in vectors:
        head, frames = v.head(), v.dec("frames")
        segments = [v.symbols("segment.%d" % i) for i in range(v.dec("segments"))]
        sets.append((v.name, with_errors(rng, segments, segment_types(head, frames, segments), 1)))
        if head["kind"] == KIND_VOICE:
            want[v.name] = ["voice profile=%d ok=1 codec=%s" % (head["profile"],
                            v.data("payload.%d" % k).hex().upper()) for k in range(frames)]
        else:
            want[v.name] = ["data block=%d payload=%s" % (k, v.data("payload.%d" % k).hex().upper())
                            for k in range(frames)]
    got = lib_receive(tool, sets)
    for name, lines in want.items():
        payload = [ln for ln in got.get(name, []) if ln.startswith(("voice ", "data "))]
        heads = [ln for ln in got.get(name, []) if ln.startswith("head ")]
        r.check("control: lib/tern decodes its own %s with the same errors" % name,
                (payload, len(heads) >= 3), (lines, True))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    ap.add_argument("--vectors", required=True, help="tests/vectors")
    ap.add_argument("--tool", required=True, help="the built tern_vectors")
    ap.add_argument("--impl", default=os.path.dirname(os.path.abspath(__file__)),
                    help="directory of tern2.py (default: beside this script)")
    ap.add_argument("--seed", type=int, default=20261204)
    ap.add_argument("--count", type=int, default=40, help="random transmissions per direction")
    ap.add_argument("--option", action="append", default=[], metavar="KEY=VALUE",
                    help="set tern2.OPTIONS[KEY] (a reading of the specification) before the run")
    ap.add_argument("--as-written", action="store_true",
                    help="run tern2 with its own readings, without CORRECTIONS (none with 1.0)")
    ap.add_argument("--verbose", action="store_true")
    args = ap.parse_args()

    sys.path.insert(0, args.impl)
    t = importlib.import_module("tern2")
    options = [] if args.as_written else ["%s=%s" % kv for kv in CORRECTIONS.items()]
    for opt in options + args.option:
        k, val = opt.split("=", 1)
        old = t.OPTIONS[k]
        t.OPTIONS[k] = int(val) if isinstance(old, int) and val.lstrip("-").isdigit() else val
        print("reading %s = %r (as written: %r)" % (k, t.OPTIONS[k], old))

    r = Report(args.verbose)
    rng = random.Random(args.seed)
    part_vectors(r, t, args.vectors)
    fixed = read_vectors(os.path.join(args.vectors, "transmission.txt"))
    part_decode(r, t, fixed, rng, "tests/vectors/transmission.txt")
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as f:
        f.write(subprocess.run([args.tool, "--random", str(args.seed), str(args.count)],
                               check=True, capture_output=True, text=True).stdout)
        path = f.name
    try:
        rand = read_vectors(path)
    finally:
        os.unlink(path)
    part_decode(r, t, rand, rng, "%d random transmissions of lib/tern" % len(rand))
    lib_control(r, args.tool, fixed + rand, rng)
    part_encode(r, t, args.tool, rng, args.count)

    print("%d checks passed, %d failed" % (r.passed, len(r.failed)))
    return 1 if r.failed else 0


if __name__ == "__main__":
    sys.exit(main())

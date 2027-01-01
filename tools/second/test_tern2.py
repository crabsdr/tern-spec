# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Reich (DO1XX)
"""Self-tests of tern2.py against SPEC.md 1.0: the check values
SPEC.md itself gives, round trips for every frame type and for whole
transmissions, and decoding with injected symbol errors.

Run: python3 test_tern2.py   (exit code 0 when all tests pass)
     from the workspace root: python3 tools/second/test_tern2.py

Expected values are written out as literals copied from SPEC.md; they are
not derived from the constants of tern2. These tests show that the module
agrees with itself and with the numbers written in SPEC.md. Agreement
with the reference library is not tested here."""

import random
import sys
import zlib

sys.dont_write_bytecode = True

import tern2 as t   # noqa: E402

ALPHABET = {4: (-3, -1, 1, 3), 8: (-7, -5, -3, -1, 1, 3, 5, 7)}

# Symbol errors per frame that the hard-decision decoder has to repair.
# Each error moves the symbol to a neighbouring level, which is one wrong
# bit in both alphabets (§2.1). The codes of O12, Q12 and DATA fast are
# punctured to rates above 0.8 and repair little.
ERRORS = {"HEAD": 8, "END": 8, "VOICE_L12": 24, "VOICE_O12": 1,
          "VOICE_P12": 4, "VOICE_Q12": 1, "VOICE_Q25": 8, "DATA": 8,
          "DATA_FAST": 1, "DATA_LONG": 20}

ALL_TYPES = ("HEAD", "END", "VOICE_L12", "VOICE_O12", "VOICE_P12",
             "VOICE_Q12", "VOICE_Q25", "DATA", "DATA_FAST", "DATA_LONG")
PROFILES = (0, 2, 3, 5, 6)


def bitstring(bits):
    return "".join(str(b) for b in bits)


def make_head(**changes):
    head = {
        "src": t.call_encode("QA1AAA"),
        "dst": t.ADDR_EVERYONE,
        "version": 3,
        "kind": 1,
        "profile": 0,
        "flags": 0,
        "number": 7,
        "count": 0,
        "quality": 0xFF,
        "capabilities": 0xA,
    }
    head.update(changes)
    return head


def random_bits(rng, count):
    return [rng.randrange(2) for _ in range(count)]


def random_bytes(rng, count):
    return bytes(rng.randrange(256) for _ in range(count))


def corrupt(symbols, count, rng, levels=4, first=t.SYNC_SYMBOLS):
    """Moves `count` payload symbols to a neighbouring level each."""
    out = list(symbols)
    for pos in rng.sample(range(first, len(out)), count):
        out[pos] = rng.choice([lv for lv in (out[pos] - 2, out[pos] + 2)
                               if lv in ALPHABET[levels]])
    return out


def frame_type_of(segment):
    """Frame type of a clean segment by its sync word, or None."""
    for name in t.SYNC_WORDS:
        if segment[:16] == t.sync_symbols(name):
            return name
    return None


def noisy(segments, rng):
    """Symbol errors in every frame, as many as half of what its code is
    has to repair by ERRORS (at least one); preamble and switch frame
    stay as they are."""
    out = []
    for segment in segments:
        name = frame_type_of(segment)
        if name is None:
            out.append(segment)
        else:
            out.append(corrupt(segment, ERRORS[name] // 2 or 1, rng,
                               t.FRAME_LEVELS[name]))
    return out


def without_sync(segment):
    """The frame with three wrong sync symbols: its sync word is found by
    no rule of §3.2 (three wrong bits; every other word is three or more
    bits away), its payload is whole."""
    return [-x for x in segment[:3]] + list(segment[3:])


def run_receiver(segments, receiver=None):
    receiver = receiver or t.Receiver()
    events = []
    for segment in segments:
        events.extend(receiver.feed(segment))
    return events


def of_type(events, kind):
    return [e for e in events if e["type"] == kind]


def blocks_of(events):
    return [(e["block_type"], e["content"]) for e in of_type(events, "side_block")]


def expect_error(func, *args, **kwargs):
    try:
        func(*args, **kwargs)
    except ValueError:
        return
    raise AssertionError("%s%r raised no ValueError" % (func.__name__, args))


# ---------------------------------------------------------------------------
# Check values written in SPEC.md
# ---------------------------------------------------------------------------

def test_options_are_settled():
    # Every reading of the 0.6 text is decided by the 1.0 text.
    assert t.OPTIONS == {}


def test_pn9_check_value():
    # §4 step 6: "First 16 output bits: 1111111110000111"
    assert bitstring(t.pn9(16)) == "1111111110000111"
    seq = t.pn9(511 * 2)
    assert seq[:511] == seq[511:]                 # period 2^9 - 1
    assert sum(seq[:511]) == 256                  # m-sequence: 256 ones


def test_crc16_check_values():
    # §4.2 Note: over the nine ASCII bytes 123456789 it gives 0x29B1.
    assert t.crc16(b"123456789") == 0x29B1
    assert t.crc16(b"") == 0xFFFF
    # §9.6: room numbers are the CRC-16 of §4.2 over the name.
    assert t.crc16(b"de") == 59106
    assert t.crc16(b"hamburg") == 1631
    assert t.crc16(b"ccchh") == 35098


def test_crc8_check_value_and_properties():
    # §4.2 Note: over the nine ASCII bytes 123456789 it gives 0x34.
    assert t.crc8(b"123456789") == 0x34
    assert t.crc8(b"") == 0xFF
    rng = random.Random(8)
    for _ in range(50):
        data = random_bytes(rng, rng.randrange(1, 82))
        crc = t.crc8(data)
        assert 0 <= crc <= 255
        assert t.crc8(data + bytes([crc])) == 0   # no final XOR: residue 0
        # §4.2: every error burst of up to 8 bits is seen.
        bits = t.bytes_to_bits(data + bytes([crc]))
        length = rng.randrange(1, 9)
        start = rng.randrange(0, len(bits) - length + 1)
        bits[start] ^= 1
        bits[start + length - 1] ^= 1 if length > 1 else 0
        for i in range(start + 1, start + length - 1):
            bits[i] ^= rng.randrange(2)
        assert t.crc8(t.bits_to_bytes(bits)) != 0
        # §4.2: every odd number of wrong bits is seen (x + 1 divides the
        # polynomial).
        bits = t.bytes_to_bits(data + bytes([crc]))
        for pos in rng.sample(range(len(bits)), rng.choice((1, 3, 5, 7))):
            bits[pos] ^= 1
        assert t.crc8(t.bits_to_bytes(bits)) != 0


def test_crc32_check_value():
    # §9.8: over the nine ASCII bytes 123456789 it gives 0xCBF43926.
    assert t.crc32(b"123456789") == 0xCBF43926
    rng = random.Random(32)
    for _ in range(20):
        data = random_bytes(rng, rng.randrange(0, 80))
        assert t.crc32(data) == zlib.crc32(data)


SYNC_TABLE = {                                    # §3.2, columns 2 and 3
    "HEAD": (0x88F9, "1000 1000 1111 1001"),
    "VOICE_L12": (0x894F, "1000 1001 0100 1111"),
    "DATA": (0x93D4, "1001 0011 1101 0100"),
    "END": (0xA19D, "1010 0001 1001 1101"),
    "VOICE_O12": (0xC68B, "1100 0110 1000 1011"),
    "DATA_FAST": (0x87B2, "1000 0111 1011 0010"),
    "DATA_LONG": (0xF8A1, "1111 1000 1010 0001"),
    "VOICE_Q12": (0xCB70, "1100 1011 0111 0000"),
    "VOICE_Q25": (0xC725, "1100 0111 0010 0101"),
    "VOICE_P12": (0xF12C, "1111 0001 0010 1100"),
}


def test_sync_words_table():
    assert set(SYNC_TABLE) == set(t.SYNC_WORDS)
    assert len(t.SYNC_WORDS) == 10                # ten rows in §3.2 and §12.2
    for name, (word, text) in SYNC_TABLE.items():
        assert t.SYNC_WORDS[name] == word
        assert int(text.replace(" ", ""), 2) == word
    # §3.2: the withdrawn words are not assigned again.
    assert set(t.WITHDRAWN_SYNC_WORDS) == {0xDA8C, 0xF4C8}
    assert not set(t.WITHDRAWN_SYNC_WORDS) & set(t.SYNC_WORDS.values())


def test_sync_symbols():
    # §3.1: bit 1 -> +3 and bit 0 -> -3 with four levels, +7 and -7 with
    # eight; one symbol per bit, most significant bit first.
    eight = {"VOICE_P12", "VOICE_Q12", "VOICE_Q25"}
    for name, (word, text) in SYNC_TABLE.items():
        outer = 7 if name in eight else 3
        symbols = t.sync_symbols(name)
        assert len(symbols) == 16
        assert symbols == [outer if c == "1" else -outer
                           for c in text.replace(" ", "")]
    # 0x88F9 written out.
    assert t.sync_symbols("HEAD") == [3, -3, -3, -3, 3, -3, -3, -3,
                                      3, 3, 3, 3, 3, -3, -3, 3]


def test_sync_words_properties():
    # §3.2, recomputed: balanced, pairwise Hamming distance >= 6 including
    # inversions, distance >= 6 to the preamble pattern, cross-correlation
    # <= 8 (aperiodic, at every shift) for eleven words, 9 for the word of
    # P12. The twelve words are the ten of the table and the two withdrawn.
    words = dict(t.SYNC_WORDS)
    words["withdrawn_4"] = 0xDA8C
    words["withdrawn_1"] = 0xF4C8
    assert len(words) == 12

    def ones(x):
        return bin(x).count("1")

    def signs(word):
        return [1 if (word >> s) & 1 else -1 for s in range(15, -1, -1)]

    def cross(a, b):
        sa, sb = signs(a), signs(b)
        return max(abs(sum(sa[i] * sb[i + d] for i in range(16) if 0 <= i + d < 16))
                   for d in range(-15, 16))

    worst = {}
    for a in words:
        assert ones(words[a]) == 8
        assert ones(words[a] ^ 0xAAAA) >= 6 and ones(words[a] ^ 0x5555) >= 6
        for b in words:
            if a != b:
                diff = words[a] ^ words[b]
                assert ones(diff) >= 6 and ones(diff ^ 0xFFFF) >= 6
    # "Eleven words are all that keep these limits: nine of the table
    # below and the two withdrawn ones."
    eleven = [name for name in words if name != "VOICE_P12"]
    assert len(eleven) == 11 and len([n for n in eleven if n in t.SYNC_WORDS]) == 9
    for a in eleven:
        worst[a] = max(cross(words[a], words[b]) for b in eleven if b != a)
        assert worst[a] <= 8
    assert max(cross(words["VOICE_P12"], words[b]) for b in eleven) == 9


def test_preamble_and_switch_frame():
    # §2.2: 80 ms = 384 symbols +3, -3, ... at the narrow rate.
    pre = t.preamble()
    assert len(pre) == 384 and pre[:3] == [3, -3, 3] and pre[-1] == -3
    assert all(pre[i] == -pre[i + 1] for i in range(383))
    assert len(pre) / 4800.0 == 0.08
    # Longer in steps of 40 ms; 240 ms is the recommended long form.
    long = t.preamble(6)
    assert len(long) == 1152 and len(long) / 4800.0 == 0.24
    assert long[0] == 3 and long[-1] == -3
    assert all(long[i] == -long[i + 1] for i in range(1151))
    assert len(t.preamble(3)) == 576
    expect_error(t.preamble, 1)
    expect_error(t.preamble, 2.5)
    # Switch frame: 40 ms = 384 symbols at the wide rate, "beginning with
    # +3 and ending with -3".
    sw = t.switch_frame()
    assert len(sw) == 384 and sw[0] == 3 and sw[-1] == -3
    assert all(sw[i] == -sw[i + 1] for i in range(383))
    assert len(sw) / 9600.0 == 0.04


def test_symbol_mapping_four_levels():
    # §2.1 table, dibit (b1 b0), b1 first.
    table = {(0, 1): 3, (0, 0): 1, (1, 0): -1, (1, 1): -3}
    for bits, symbol in table.items():
        assert t.bits_to_symbols(list(bits)) == [symbol]
        assert t.symbols_to_bits([symbol]) == list(bits)
    # "the bits 0 1 1 1 are the symbols +3 -3"
    assert t.bits_to_symbols([0, 1, 1, 1]) == [3, -3]
    # b1 is the sign bit, b0 marks an outer symbol.
    for (b1, b0), symbol in table.items():
        assert (symbol < 0) == bool(b1) and (abs(symbol) == 3) == bool(b0)
    expect_error(t.bits_to_symbols, [0, 1, 1])


def test_symbol_mapping_eight_levels():
    # §2.1 table, tribit (b2 b1 b0), b2 first.
    table = {(0, 1, 0): 7, (0, 1, 1): 5, (0, 0, 1): 3, (0, 0, 0): 1,
             (1, 0, 0): -1, (1, 0, 1): -3, (1, 1, 1): -5, (1, 1, 0): -7}
    for bits, symbol in table.items():
        assert t.bits_to_symbols(list(bits), 8) == [symbol]
        assert t.symbols_to_bits([symbol], 8) == list(bits)
    # "the bits 0 1 0 1 1 0 are the symbols +7 -7"
    assert t.bits_to_symbols([0, 1, 0, 1, 1, 0], 8) == [7, -7]
    # b2 is the sign bit; neighbouring levels differ in one bit.
    by_symbol = {v: k for k, v in table.items()}
    for symbol in range(-7, 7, 2):
        a, b = by_symbol[symbol], by_symbol[symbol + 2]
        assert sum(x != y for x, y in zip(a, b)) == 1
    for bits, symbol in table.items():
        assert (symbol < 0) == bool(bits[0])
    expect_error(t.bits_to_symbols, [0, 1], 8)
    expect_error(t.bits_to_symbols, [0, 1], 16)
    # §2.1 numbers: deviations, RMS deviation 1.79 kHz for both alphabets,
    # outer symbols 330 Hz apart, gross bit rates.
    assert [7 * 390, 5 * 390, 3 * 390] == [2730, 1950, 1170]
    assert 7 * 390 - 3 * 800 == 330 and 7 * 780 - 3 * 1600 == 660
    rms4 = 800 * ((1 + 9 + 9 + 1) / 4.0) ** 0.5
    rms8 = 390 * (2 * (1 + 9 + 25 + 49) / 8.0) ** 0.5
    assert "%.2f" % (rms4 / 1000) == "1.79" and "%.2f" % (rms8 / 1000) == "1.79"
    assert (4800 * 2, 9600 * 2, 4800 * 3, 9600 * 3) == (9600, 19200, 14400, 28800)


def test_frame_layout():
    # §3.1: sync 16 symbols; payload 176 or 368 symbols; payload bits.
    assert t.SYNC_SYMBOLS == 16
    assert t.FRAME_SYMBOLS == {"narrow": 192, "wide": 384}
    assert t.PAYLOAD_SYMBOLS == {"narrow": 176, "wide": 368}
    assert t.PAYLOAD_BITS == {("narrow", 4): 352, ("wide", 4): 736,
                              ("narrow", 8): 528, ("wide", 8): 1104}
    for (width, levels), n in t.PAYLOAD_BITS.items():
        assert n == t.PAYLOAD_SYMBOLS[width] * t.BITS_PER_SYMBOL[levels]
        assert t.FRAME_SYMBOLS[width] == 16 + t.PAYLOAD_SYMBOLS[width]
    # 40 ms in both widths.
    assert 192 / 4800.0 == 0.04 and 384 / 9600.0 == 0.04


def test_bits_bytes():
    assert t.bytes_to_bits(b"\x80\x01") == [1] + [0] * 14 + [1]
    assert t.bits_to_bytes([1, 0, 1, 0, 0, 1, 0, 1]) == b"\xA5"
    data = bytes(range(256))
    assert t.bits_to_bytes(t.bytes_to_bits(data)) == data


# ---------------------------------------------------------------------------
# Fields
# ---------------------------------------------------------------------------

def test_callsign_example():
    # §5.1: "QA1AAA is 0x000006433939", sent as 6 bytes, most significant
    # first.
    assert t.call_encode("QA1AAA") == 0x000006433939
    assert t.call_encode("QA1AAA").to_bytes(6, "big") == bytes.fromhex("000006433939")
    # Q=17, A=1, "1"=28; first character least significant.
    assert t.call_encode("QA1AAA") == 17 + 40 * (1 + 40 * (28 + 40 * (1 + 40 * (1 + 40 * 1))))
    assert len(t.CALL_ALPHABET) == 40 and t.CALL_ALPHABET[0] == " "


def test_callsigns():
    for call in ("QA1AAA", "QB2BBB", "QR0RPT", "QA1AAA/P", "QB2BBB-9", "Q", ""):
        value = t.call_encode(call)
        assert 0 <= value < 40 ** 9
        assert t.call_decode(value) == call
    # §5.1: small letters are sent as capitals.
    assert t.call_encode("qa1aaa") == t.call_encode("QA1AAA")
    assert t.call_encode("QA1AAA   ") == t.call_encode("QA1AAA")
    assert t.call_encode(".........") == 40 ** 9 - 1
    assert t.call_decode(40 ** 9 - 1) == "........."
    for bad in ("QA1AAA1234", "QA1_AAA"):
        expect_error(t.call_encode, bad)
    # Addresses (§5.1); their text form is this module's own.
    assert t.ADDR_EVERYONE == 0xFFFFFFFFFFFF
    assert t.call_decode(0xFFFFFFFFFFFF) == "@ALL"
    assert t.call_decode(0xFFFF00000123) == "@G291"
    for value in (0xFFFFFFFFFFFF, 0xFFFF00000001, 0xFFFF0000FFFE, 40 ** 9,
                  0xFFFF00000000, 0xFFFF0000FFFF):
        assert t.call_encode(t.call_decode(value)) == value


def test_head_example():
    # §5.2: head of a voice transmission in the profile L12 from QA1AAA to
    # everyone, flags 0, number 7, count 0, quality 0xFF (no station is
    # addressed), capabilities 10.
    head = {"src": t.call_encode("QA1AAA"), "dst": t.ADDR_EVERYONE,
            "version": 3, "kind": 1, "profile": 0, "flags": 0, "number": 7,
            "count": 0, "quality": 0xFF, "capabilities": 10}
    want = bytes.fromhex("00 00 06 43 39 39 FF FF FF FF FF FF 31 00 00 70 0F FA 4A 5A")
    packed = t.head_pack(head)
    assert packed == want
    assert packed[12] == 0x31                     # version 3 and kind 1
    assert t.crc16(packed[:18]) == 0x4A5A
    assert t.head_unpack(want) == head


def test_head_layout():
    # §5.2: 48 + 48 + 4 + 4 + 4 + 8 + 8 + 8 + 8 + 4 = 144 bits, CRC-16:
    # 160 information bits.
    assert [bits for _, bits in t.HEAD_FIELDS] == [48, 48, 4, 4, 4, 8, 8, 8, 8, 4]
    assert [name for name, _ in t.HEAD_FIELDS] == [
        "src", "dst", "version", "kind", "profile", "flags", "number",
        "count", "quality", "capabilities"]
    head = {"src": 1, "dst": 2, "version": 3, "kind": 1, "profile": 2,
            "flags": 0xA5, "number": 0x5A, "count": 0, "quality": 0xFF,
            "capabilities": 0x2}
    packed = t.head_pack(head)
    assert len(packed) == 20 and len(packed) * 8 == 160
    body = bytes.fromhex("000000000001" "000000000002" "31" "2A" "55" "A0" "0F" "F2")
    assert packed[:18] == body
    assert packed[18:] == t.crc16(body).to_bytes(2, "big")
    assert t.head_unpack(packed) == head
    expect_error(t.head_pack, dict(head, profile=16))


def test_head_round_trip_and_crc():
    rng = random.Random(52)
    for _ in range(50):
        head = {name: rng.randrange(1 << bits) for name, bits in t.HEAD_FIELDS}
        packed = t.head_pack(head)
        assert t.head_unpack(packed) == head
        broken = bytearray(packed)
        broken[rng.randrange(20)] ^= 1 << rng.randrange(8)
        assert t.head_unpack(bytes(broken)) is None
    assert t.head_unpack(b"\x00" * 19) is None


# §6: ID, name, width, levels, codec bits per 40 ms, info bits including
# side, CRC and tail, code rate, spread.
PROFILE_TABLE = (
    (0, "L12", "narrow", 4, 64, 80, "0.227", True),
    (2, "O12", "narrow", 4, 280, 304, "0.864", False),
    (6, "P12", "narrow", 8, 320, 344, "0.652", False),
    (3, "Q12", "narrow", 8, 400, 424, "0.803", False),
    (5, "Q25", "wide", 8, 640, 664, "0.601", False),
)


def test_profile_table():
    assert sorted(t.VOICE_TYPE) == [0, 2, 3, 5, 6]
    assert sorted(t.WITHDRAWN_PROFILES) == [1, 4]
    for number, name, width, levels, codec_bits, with_tail, rate, spread in PROFILE_TABLE:
        ftype = t.VOICE_TYPE[number]
        assert ftype == "VOICE_" + name and t.VOICE_NAME[number] == name
        assert t.VOICE_PROFILE[ftype] == number
        assert t.VOICE_WIDTH[number] == width and t.VOICE_LEVELS[number] == levels
        assert t.FRAME_WIDTHS[ftype] == (width,) and t.FRAME_LEVELS[ftype] == levels
        assert t.VOICE_CODEC_BYTES[number] * 8 == codec_bits
        # side (8) + codec + CRC-8 (8, not in L12) + tail (8)
        crc = 0 if number == 0 else 8
        assert 8 + codec_bits + crc + 8 == with_tail
        assert t.FRAME_INFO_BITS[ftype] + 8 == with_tail      # §4.1 Note
        n = {("narrow", 4): 352, ("narrow", 8): 528, ("wide", 8): 1104}[(width, levels)]
        assert t.payload_bits(ftype) == n
        assert "%.3f" % (with_tail / float(n)) == rate
        assert (ftype in t.SPREAD_TYPES) == spread
    # Opus rates of §6: 7, 8, 10 and 16 kbit/s in frames of 40 ms.
    assert [int(rate * 0.04) for rate in (7000, 8000, 10000, 16000)] == [280, 320, 400, 640]
    # Codec2 1600: 64 bits in 40 ms.
    assert int(1600 * 0.04) == 64
    # §5.3: "a checksum of eight bits would be a tenth of the 80 bits of
    # the frame".
    assert 8 * 10 == 80 == 8 + 64 + 8


def test_voice_fields():
    rng = random.Random(53)
    for profile in PROFILES:
        size = t.VOICE_CODEC_BYTES[profile]
        codec = random_bytes(rng, size)
        field = t.voice_pack(profile, 0x5C, codec)
        ftype = t.VOICE_TYPE[profile]
        assert len(field) * 8 == t.FRAME_INFO_BITS[ftype]
        if profile == 0:
            assert field == b"\x5C" + codec
        else:
            assert field == b"\x5C" + codec + bytes([t.crc8(b"\x5C" + codec)])
        assert t.voice_unpack(profile, field) == (0x5C, codec, True)
        broken = bytearray(field)
        broken[3] ^= 0x10
        side, got, ok = t.voice_unpack(profile, bytes(broken))
        assert ok == (profile == 0)               # L12 has no checksum
        expect_error(t.voice_pack, profile, 0, codec + b"\x00")
    # §6: the profiles 1 and 4 are withdrawn, 7 to 15 reserved.
    for profile in (1, 4, 7, 8, 15):
        expect_error(t.voice_pack, profile, 0, bytes(16))
        expect_error(t.voice_unpack, profile, bytes(18))


def test_data_fields():
    rng = random.Random(54)
    # §5.4: payload bytes, information bits, code rate; bytes of one
    # transmission.
    table = ((0, "DATA", 17, 160, "0.48", 4335),
             (1, "DATA_FAST", 32, 280, "0.82", 8160),
             (2, "DATA_LONG", 9, 96, "0.30", 2295))
    for fmt, ftype, size, info, rate, most in table:
        assert t.DATA_TYPE[fmt] == ftype and t.DATA_FORMAT[ftype] == fmt
        assert t.DATA_PAYLOAD_BYTES[fmt] == size
        assert 8 + 8 * size + 16 == info == t.FRAME_INFO_BITS[ftype]
        assert "%.2f" % ((info + 8) / 352.0) == rate          # §4.1 Note
        assert 255 * size == most
        payload = random_bytes(rng, size)
        field = t.data_pack(fmt, 200, payload)
        assert len(field) * 8 == info
        assert field[0] == 200 and field[1:-2] == payload
        assert field[-2:] == t.crc16(field[:-2]).to_bytes(2, "big")
        assert t.data_unpack(fmt, field) == (200, payload)
        broken = bytearray(field)
        broken[1] ^= 0x01
        assert t.data_unpack(fmt, bytes(broken)) is None
        # "The last block is zero padded."
        data = random_bytes(rng, 2 * size + 3)
        parts = t.data_split(fmt, data)
        assert len(parts) == 3 and all(len(p) == size for p in parts)
        assert b"".join(parts) == data + bytes(size - 3)
        assert t.data_split(fmt, b"") == []
        assert len(t.data_split(fmt, bytes(most))) == 255
        expect_error(t.data_split, fmt, bytes(most + 1))
    assert (t.SPREAD_TYPES == ("VOICE_L12", "DATA_LONG"))
    expect_error(t.data_pack, 3, 0, bytes(17))


def test_side_blocks():
    head = make_head(flags=0x0C, kind=1, number=0x42)
    content = t.side_head_content(head)
    assert len(content) == 15
    assert content[:6] == head["src"].to_bytes(6, "big")
    assert content[6:12] == head["dst"].to_bytes(6, "big")
    assert content[12:] == bytes([0x31, 0x0C, 0x42])
    block = t.side_block(0, content)
    assert len(block) == 18 and block[0] == 0 and block[1:16] == content
    assert block[16:] == t.crc16(block[:16]).to_bytes(2, "big")
    assert t.side_block_ok(block)
    assert not t.side_block_ok(block[:17] + bytes([block[17] ^ 1]))
    assert not t.side_block_ok(block[:17])
    parsed = t.side_parse(0, content)
    assert parsed == {"block": "head", "src": head["src"], "dst": head["dst"],
                      "version": 3, "kind": 1, "flags": 0x0C, "number": 0x42}

    text = t.side_text_content(5, 2, 30, b"hello")
    assert text == bytes([0x52, 30]) + b"hello" + bytes(8)
    assert t.side_parse(1, text)["segment"] == 2
    via = t.side_via_content(t.call_encode("QR0RPT"), "NET", 2)
    assert via == t.call_encode("QR0RPT").to_bytes(6, "big") + b"NET" + bytes(5) + b"\x02"
    assert len(text) == 15 and len(via) == 15
    assert t.side_parse(2, via) == {"block": "via", "entry": t.call_encode("QR0RPT"),
                                    "network": "NET", "hops": 2}
    # §5.3: block types 3 to 255 are reserved and dropped.
    assert t.side_parse(3, bytes(15)) is None

    # §5.3: segment s carries the bytes 13*s to 13*s + 12; at most 208
    # bytes, 16 segments; a text block with a longer total is dropped.
    message = bytes(range(65, 65 + 30))
    blocks = t.side_text_blocks(9, message)
    assert len(blocks) == 3 and all(t.side_block_ok(b) for b in blocks)
    for s, blk in enumerate(blocks):
        assert blk[0] == 1 and blk[1] == (9 << 4) | s and blk[2] == 30
        assert blk[3:16] == (message[13 * s:13 * s + 13] + bytes(13))[:13]
    assert len(t.side_text_blocks(0, bytes(208))) == 16 and 16 * 13 == 208
    expect_error(t.side_text_blocks, 0, bytes(209))
    expect_error(t.side_text_content, 0, 0, 209, b"")
    assert t.side_parse(1, bytes([0x00, 209]) + bytes(13)) is None
    assert t.side_parse(1, bytes([0x00, 208]) + bytes(13)) is not None
    # §5.3 numbers: a block is 18 frames = 720 ms; with a head block every
    # third block the callsign comes within 2.9 s; text at 12 bytes/s.
    assert 18 * 40 == 720
    assert "%.1f" % (4 * 0.72) == "2.9"
    assert int(13 / 0.72 * 2 / 3) == 12


def side_sequence(stream):
    """The whole blocks of a side channel as a list of short texts: "H"
    for a head block, "V" for a via block, "T<number>.<segment>/<total>"
    for a text block. Every block must have a good CRC."""
    out = []
    for i in range(0, len(stream) - len(stream) % 18, 18):
        block = stream[i:i + 18]
        assert t.side_block_ok(block)
        parsed = t.side_parse(block[0], block[1:16])
        if parsed["block"] == "text":
            out.append("T%d.%d/%d" % (parsed["text_number"], parsed["segment"],
                                      parsed["total_length"]))
        else:
            out.append({"head": "H", "via": "V"}[parsed["block"]])
    return out


def test_side_channel_of_a_station():
    head = make_head(flags=0x00, number=0x21)
    head_block = t.side_block(0, t.side_head_content(head))
    # §5.3: "without text every block is a head block".
    stream = t.side_channel_bytes(head, 100)
    assert len(stream) == 100
    assert stream == (head_block * 6)[:100]       # the last block is cut off
    assert t.side_channel_bytes(head, 0) == b""
    assert t.side_channel_bytes(head, 7) == head_block[:7]
    # "The first block of a transmission MUST be a head block. While a
    # text is set, a block MUST be a head block when the two blocks
    # before it were none, and a text block otherwise […]. The segments
    # go out in rising order, and behind the last one segment 0 again."
    text = bytes(range(0x41, 0x41 + 30))          # 30 bytes, three segments
    stream = t.side_channel_bytes(head, 18 * 12, text=text, text_number=5)
    assert side_sequence(stream) == [
        "H", "T5.0/30", "T5.1/30", "H", "T5.2/30", "T5.0/30",
        "H", "T5.1/30", "T5.2/30", "H", "T5.0/30", "T5.1/30"]
    assert stream[:18] == head_block and stream[54:72] == head_block
    # "Segment s (from 0) carries the bytes 13·s to 13·s + 12 of the text."
    assert stream[18:36] == t.side_block(1, t.side_text_content(5, 0, 30, text[0:13]))
    assert stream[36:54] == t.side_block(1, t.side_text_content(5, 1, 30, text[13:26]))
    assert stream[72:90] == t.side_block(1, t.side_text_content(5, 2, 30, text[26:30]))
    # A text of one segment.
    stream = t.side_channel_bytes(head, 18 * 6, text="hello", text_number=1)
    assert side_sequence(stream) == ["H", "T1.0/5", "T1.0/5", "H", "T1.0/5", "T1.0/5"]
    # 16 segments: "At least every third block MUST be a head block".
    stream = t.side_channel_bytes(head, 18 * 30, text=bytes(208), text_number=15)
    sequence = side_sequence(stream)
    assert [x for x in sequence if x != "H"] == ["T15.%d/208" % (i % 16) for i in range(20)]
    assert all("H" in sequence[i:i + 3] for i in range(28))
    # A text as str is sent as UTF-8; the cut is by bytes.
    stream = t.side_channel_bytes(head, 54, text="ä" * 7)
    assert stream[18:36] == t.side_block(1, t.side_text_content(0, 0, 14, ("ä" * 7).encode()[:13]))
    # §5.3: "A text of no bytes is no text."
    assert t.side_channel_bytes(head, 90, text=b"") == t.side_channel_bytes(head, 90)
    expect_error(t.side_channel_bytes, head, 18, bytes(209))
    expect_error(t.side_channel_bytes, head, 18, b"x", 16)
    expect_error(t.side_channel_bytes, head, -1)
    # A radio sends no via block; the receiver puts the blocks together.
    codec = [bytes(35)] * 60
    segs = t.voice_transmission(make_head(profile=2), codec, t.side_channel_bytes(
        make_head(profile=2), 60, text=text, text_number=5))
    got = [side_sequence(t.side_block(e["block_type"], e["content"]))[0]
           for e in of_type(run_receiver(segs), "side_block")]
    assert got == ["H", "T5.0/30", "T5.1/30"]
    # voice_transmission() without side bytes: a station without text.
    assert t.voice_transmission(head, [bytes(8)] * 20) == t.voice_transmission(
        head, [bytes(8)] * 20, (head_block * 2)[:20])


def test_side_channel_of_a_repeater_in_a_network():
    # §10.3: the repeater sets the `repeated` flag in every head block;
    # side_channel_bytes() takes it from the head.
    head = make_head(flags=0x04, number=0x21)
    via = (t.call_encode("QR0RPT"), "NORD", 1)
    via_block = t.side_block(2, t.side_via_content(t.call_encode("QR0RPT"), "NORD", 1))
    # §5.3: "without text every one of the blocks 1, 4, 7, … that follows
    # a head block is a via block".
    stream = t.side_channel_bytes(head, 18 * 9, via=via)
    assert side_sequence(stream) == ["H", "V", "H", "H", "V", "H", "H", "V", "H"]
    assert stream[18:36] == via_block and stream[72:90] == via_block
    assert stream[14] == 0x04 and stream[36 + 14] == 0x04    # flags of the head blocks
    assert t.side_channel_bytes(head, 18 * 9, via=("QR0RPT", "NORD", 1)) == stream
    # "it MUST NOT be the first block".
    assert side_sequence(t.side_channel_bytes(head, 18, via=via)) == ["H"]
    # "While text segments fill the blocks between the head blocks, no
    # via block is sent".
    stream = t.side_channel_bytes(head, 18 * 6, text=b"abc", text_number=2, via=via)
    assert side_sequence(stream) == ["H", "T2.0/3", "T2.0/3", "H", "T2.0/3", "T2.0/3"]
    assert via_block not in stream


def test_side_channel_with_a_text_that_changes():
    # §5.3: "A text that is set, changed or taken away inside a
    # transmission counts from the next block that begins."
    head = make_head(number=3)
    via = (t.call_encode("QR0RPT"), "NORD", 2)
    # A text set in block 2 (voice frame 40) while only head blocks went
    # out: block 3 has a head block before it and is a text block, block 4
    # too, block 5 has two text blocks before it and is a head block.
    stream = t.side_channel_bytes(head, 18 * 9, changes=[(40, b"abc", 7)])
    assert side_sequence(stream) == ["H", "H", "H", "T7.0/3", "T7.0/3", "H",
                                     "T7.0/3", "T7.0/3", "H"]
    # Set exactly at the first voice frame of a block: from that block on.
    stream = t.side_channel_bytes(head, 18 * 4, changes=[(18, b"abc", 7)])
    assert side_sequence(stream) == ["H", "T7.0/3", "T7.0/3", "H"]
    assert t.side_channel_bytes(head, 72, changes=[(0, b"abc", 7)]) == \
        t.side_channel_bytes(head, 72, text=b"abc", text_number=7)
    # At a repeater: a text set while the via block 1 is sent. Block 2
    # has the head block 0 among the two before it and is a text block;
    # block 3 has none (via, text) and is a head block. A text taken away
    # (from block 6 on) lets via blocks come again in the blocks 1, 4,
    # 7, … behind a head block.
    stream = t.side_channel_bytes(head, 18 * 12, via=via,
                                  changes=[(20, b"abc", 1), (100, None, 0)])
    assert side_sequence(stream) == ["H", "V", "T1.0/3", "H", "T1.0/3", "T1.0/3",
                                     "H", "V", "H", "H", "V", "H"]
    # Taken away right behind a text block that is block 3: block 4 is
    # one of 1, 4, 7, … but does not follow a head block.
    stream = t.side_channel_bytes(head, 18 * 9, via=via,
                                  changes=[(40, b"abc", 1), (60, None, 0)])
    assert side_sequence(stream) == ["H", "V", "H", "T1.0/3", "H", "H", "H", "V", "H"]
    # Taken away behind the head block 3: block 4 is a via block.
    stream = t.side_channel_bytes(head, 18 * 9, via=via,
                                  changes=[(20, b"abc", 1), (60, None, 0)])
    assert side_sequence(stream) == ["H", "V", "T1.0/3", "H", "V", "H", "H", "V", "H"]
    stream = t.side_channel_bytes(head, 18 * 9, via=via, text=b"abc", text_number=1,
                                  changes=[(60, None, 0)])
    assert side_sequence(stream) == ["H", "T1.0/3", "T1.0/3", "H", "V", "H", "H", "V", "H"]
    # "A new text begins with segment 0": another number between the two
    # text blocks of a pair.
    long_text = bytes(range(0x61, 0x61 + 26)) + bytes(range(0x41, 0x41 + 14))
    stream = t.side_channel_bytes(head, 18 * 7, text=long_text, text_number=1,
                                  changes=[(30, b"new", 2)])
    assert side_sequence(stream) == ["H", "T1.0/40", "T2.0/3", "H", "T2.0/3",
                                     "T2.0/3", "H"]
    # "a text that grows goes on with the segment behind the one sent
    # last, or with segment 0 where there is none": the same number, more
    # bytes; segment 1 follows segment 0 that was sent.
    stream = t.side_channel_bytes(head, 18 * 7, text=b"abc", text_number=4,
                                  changes=[(30, b"abc" + bytes(17), 4)])
    assert side_sequence(stream) == ["H", "T4.0/3", "T4.1/20", "H", "T4.0/20",
                                     "T4.1/20", "H"]
    # The same number and no segment behind the one sent last.
    stream = t.side_channel_bytes(head, 18 * 4, text=bytes(30), text_number=4,
                                  changes=[(40, b"abc", 4)])
    assert side_sequence(stream) == ["H", "T4.0/30", "T4.1/30", "H"]
    stream = t.side_channel_bytes(head, 18 * 6, text=bytes(30), text_number=4,
                                  changes=[(50, b"abc", 4)])
    assert side_sequence(stream) == ["H", "T4.0/30", "T4.1/30", "H", "T4.0/3", "T4.0/3"]
    # At least every third block is a head block in every case above; one
    # more with changes at every block.
    changes = [(18 * i, b"x" * (i % 5) if i % 4 else None, i % 3) for i in range(40)]
    sequence = side_sequence(t.side_channel_bytes(head, 18 * 40, via=via, changes=changes))
    assert sequence[0] == "H" and all("H" in sequence[i:i + 3] for i in range(38))
    # A text taken away between the two text blocks of a pair.
    stream = t.side_channel_bytes(head, 18 * 5, text=b"abc", changes=[(30, None, 0)])
    assert side_sequence(stream) == ["H", "T0.0/3", "H", "H", "H"]
    # A change behind the last voice frame does nothing.
    assert t.side_channel_bytes(head, 54, changes=[(54, b"abc", 1)]) == \
        t.side_channel_bytes(head, 54)


def test_repeat_request_example():
    # §8.3 (link layer, no code in tern2): block k is bit k mod 8 of byte
    # 1 + k // 8. "when only block 9 is missing, byte 2 is 0x02 and the
    # other bytes of the bitmap are 0"; one frame covers the blocks 0-127.
    payload = bytearray(17)
    payload[0] = 1
    payload[1 + 9 // 8] |= 1 << (9 % 8)
    assert payload[2] == 0x02 and sum(payload[1:]) == 0x02
    assert 1 + 127 // 8 == 16 and len(payload) == t.DATA_PAYLOAD_BYTES[0]


# ---------------------------------------------------------------------------
# Coding chain
# ---------------------------------------------------------------------------

def test_conv_check_sequences():
    # §4 step 2, "Check: a single 1 followed by eight zeros gives
    # 11 01 00 01 10 11 11 01 11 at rate 1/2 and
    # 111 110 100 101 010 110 101 011 111 at rate 1/3."
    half = t.conv_encode([1], 2)
    third = t.conv_encode([1], 3)
    assert len(half) == 18 and len(third) == 27
    assert bitstring(half) == "11 01 00 01 10 11 11 01 11".replace(" ", "")
    assert bitstring(third) == "111 110 100 101 010 110 101 011 111".replace(" ", "")
    assert t.GENERATORS == {2: (0o561, 0o753), 3: (0o557, 0o663, 0o711)}
    # The polynomials in the delay D as §4 step 2 writes them: bit k of
    # the generator taps the bit that came k steps earlier.
    powers = {0o561: (0, 4, 5, 6, 8), 0o753: (0, 1, 3, 5, 6, 7, 8),
              0o557: (0, 1, 2, 3, 5, 6, 8), 0o663: (0, 1, 4, 5, 7, 8),
              0o711: (0, 3, 6, 7, 8)}
    for gen, taps in powers.items():
        assert gen == sum(1 << k for k in taps)
    for rate, gens in t.GENERATORS.items():
        coded = t.conv_encode([1], rate)
        for j, gen in enumerate(gens):
            response = coded[j::rate]             # output at delay 0 ... 8
            assert [k for k in range(9) if response[k]] == list(powers[gen])


def test_conv_encode_properties():
    # Linear, and the tail brings the register back to zero.
    rng = random.Random(42)
    for rate in (2, 3):
        a = random_bits(rng, 72)
        b = random_bits(rng, 72)
        ca, cb = t.conv_encode(a, rate), t.conv_encode(b, rate)
        cx = t.conv_encode([x ^ y for x, y in zip(a, b)], rate)
        assert len(ca) == rate * 80
        assert cx == [x ^ y for x, y in zip(ca, cb)]
        assert t.conv_encode([0] * 72, rate) == [0] * (rate * 80)
        # State starts at 0: a leading zero shifts the output by one step.
        assert t.conv_encode([0] + a, rate)[rate:] == ca


# §4.1, "What the steps 2 and 3 give for every frame type": frame, width,
# levels, n, K, K + 8, mother code, N, punctured (+) or repeated (-) bits,
# spread.
CODING_TABLE = (
    ("HEAD", "narrow", 4, 352, 160, 168, 2, 336, -16, False),
    ("END", "narrow", 4, 352, 160, 168, 2, 336, -16, False),
    ("END", "wide", 4, 736, 160, 168, 3, 504, -232, False),
    ("VOICE_L12", "narrow", 4, 352, 72, 80, 3, 240, -112, True),
    ("VOICE_O12", "narrow", 4, 352, 296, 304, 2, 608, 256, False),
    ("VOICE_P12", "narrow", 8, 528, 336, 344, 2, 688, 160, False),
    ("VOICE_Q12", "narrow", 8, 528, 416, 424, 2, 848, 320, False),
    ("VOICE_Q25", "wide", 8, 1104, 656, 664, 2, 1328, 224, False),
    ("DATA", "narrow", 4, 352, 160, 168, 2, 336, -16, False),
    ("DATA_FAST", "narrow", 4, 352, 280, 288, 2, 576, 224, False),
    ("DATA_LONG", "narrow", 4, 352, 96, 104, 3, 312, -40, True),
)


def test_coding_table():
    rng = random.Random(41)
    rows = set()
    for ftype, width, levels, n, k, k_tail, mother, big_n, change, spread in CODING_TABLE:
        rows.add((ftype, width))
        assert t.FRAME_LEVELS[ftype] == levels
        assert t.payload_bits(ftype, width) == n
        assert t.FRAME_INFO_BITS[ftype] == k and k + 8 == k_tail
        assert t.mother_rate(k, n) == mother
        # §4 step 2: rate 1/3 exactly when 9 * (K + 8) <= 4 * n.
        assert (9 * k_tail <= 4 * n) == (mother == 3)
        assert mother * k_tail == big_n
        assert big_n - n == change
        assert (ftype in t.SPREAD_TYPES) == spread
        # The stages have these sizes, and step 3 gives the row of the table.
        bits = random_bits(rng, k)
        st = t.frame_stages(ftype, bits, width)
        assert len(st["info"]) == k and len(st["info_tail"]) == k_tail
        assert len(st["coded"]) == big_n and len(st["matched"]) == n
        assert len(st["interleaved"]) == n
        if change > 0:
            dropped = [i for i in range(big_n)
                       if ((i + 1) * change) // big_n != (i * change) // big_n]
            assert len(dropped) == change
            kept = [bit for i, bit in enumerate(st["coded"]) if i not in set(dropped)]
            assert st["matched"] == kept
        else:
            assert st["matched"][:big_n] == st["coded"]
            assert st["matched"][big_n:] == st["coded"][:-change]
            assert -change <= big_n                # "n - N > N does not occur"
    # Every frame type and width of tern2 has its row.
    assert rows == {(ftype, width) for ftype in t.FRAME_INFO_BITS
                    for width in t.FRAME_WIDTHS[ftype]}
    assert set(t.FRAME_INFO_BITS) == set(ALL_TYPES) == set(t.SYNC_WORDS)


def test_rate_rule_border():
    # §4 step 2: "that is up to a code rate of 4/9".
    assert t.mother_rate(148, 352) == 3           # 9 * 156 = 1404 <= 1408
    assert t.mother_rate(149, 352) == 2           # 9 * 157 = 1413 >  1408
    for n in (352, 736, 528, 1104):
        for k in range(8, n):
            assert (t.mother_rate(k, n) == 3) == ((k + 8) * 9 <= 4 * n)


def test_rate_match():
    # Puncturing rule of §4 step 3.
    for total, n in ((608, 352), (576, 352), (688, 528), (848, 528), (1328, 1104)):
        coded = list(range(total))
        kept = t.rate_match(coded, n)
        assert len(kept) == n
        dropped = total - n
        want = [i for i in range(total)
                if ((i + 1) * dropped) // total == (i * dropped) // total]
        assert kept == want
    # Annex A: puncturing rate 1/3 to rate 1/2 "drops exactly one
    # generator".
    kept = t.rate_match(list(range(300)), 200)
    assert all(i % 3 != 2 for i in kept) and len(kept) == 200
    # Repetition: the first n - N bits again at the end.
    for total, n, again in ((336, 352, 16), (240, 352, 112), (312, 352, 40),
                            (504, 736, 232)):
        coded = list(range(total))
        assert n - total == again
        assert t.rate_match(coded, n) == coded + coded[:again]
    assert t.rate_match(list(range(352)), 352) == list(range(352))
    # "n - N > N does not occur."
    expect_error(t.rate_match, list(range(100)), 352)
    # Soft inverse: repeated positions are added, punctured ones are 0.
    soft = t._rate_dematch([1] * 352, 240)
    assert soft == [2] * 112 + [1] * 128
    soft = t._rate_dematch([1] * 352, 608)
    assert soft.count(0) == 256 and soft.count(1) == 352


def test_interleaver_check_values():
    # §4 step 4: n, f1, f2, minimum spread, pi(1), pi(2).
    table = ((352, 139, 176, 28, 315, 278),
             (736, 65, 368, 48, 433, 130),
             (528, 59, 264, 36, 323, 118),
             (1104, 97, 552, 72, 649, 194))
    assert set(t.QPP) == {352, 736, 528, 1104}
    for n, f1, f2, spread, pi1, pi2 in table:
        assert t.QPP[n] == (f1, f2)
        perm = t.qpp(n)
        assert perm[0] == 0 and perm[1] == pi1 and perm[2] == pi2
        assert sorted(perm) == list(range(n))     # a permutation
        # "the least |i - j| + |pi(i) - pi(j)| over the pairs with
        # |i - j| <= 16"
        least = min(abs(i - j) + abs(perm[i] - perm[j])
                    for i in range(n) for j in range(i + 1, min(n, i + 17)))
        assert least == spread
        data = list(range(n))
        out = t.interleave(data)
        assert all(out[perm[i]] == i for i in range(n))       # out[pi(i)] = in[i]
        assert t.deinterleave(out) == data
    expect_error(t.interleave, [0] * 100)


def test_whiten():
    for n in (352, 736, 528, 1104):
        assert t.whiten([0] * n) == t.pn9(n)
        assert bitstring(t.whiten([0] * n)[:16]) == "1111111110000111"
    rng = random.Random(6)
    bits = random_bits(rng, 1104)
    assert t.whiten(t.whiten(bits)) == bits


def test_frame_stages():
    # §4.1: the eight stages by name, and what each is.
    rng = random.Random(11)
    for ftype in ALL_TYPES:
        info = t.FRAME_INFO_BITS[ftype]
        for width in t.FRAME_WIDTHS[ftype]:
            bits = random_bits(rng, info)
            st = t.frame_stages(ftype, bits, width)
            n = t.payload_bits(ftype, width)
            levels = t.FRAME_LEVELS[ftype]
            rate = t.mother_rate(info, n)
            assert st["info"] == bits
            assert st["info_tail"] == bits + [0] * 8
            assert st["coded"] == t.conv_encode(bits, rate)
            assert len(st["coded"]) in (2 * (info + 8), 3 * (info + 8))
            assert st["matched"] == t.rate_match(st["coded"], n)
            assert st["interleaved"] == t.interleave(st["matched"])
            if ftype in t.SPREAD_TYPES:
                assert sorted(st) == ["coded", "info", "info_tail",
                                      "interleaved", "matched"]
                continue
            assert sorted(st) == ["air", "coded", "frame", "info", "info_tail",
                                  "interleaved", "matched", "symbols", "whitened"]
            assert st["air"] == st["interleaved"]             # not spread
            assert st["whitened"] == t.whiten(st["air"])
            assert st["symbols"] == t.bits_to_symbols(st["whitened"], levels)
            assert len(st["symbols"]) == n // (2 if levels == 4 else 3)
            assert len(st["symbols"]) == t.PAYLOAD_SYMBOLS[width]
            # §13.6: `symbols` of a vector is "the whole frame as it is on
            # the air: the 16 symbols of the sync word, then those of
            # stage 7"; that is "frame" here.
            assert st["frame"] == t.sync_symbols(ftype) + st["symbols"]
            assert len(st["frame"]) == t.FRAME_SYMBOLS[width]
            assert set(st["frame"]) <= set(ALPHABET[levels])
            if width == t.FRAME_WIDTHS[ftype][0]:
                assert t.frame_stages(ftype, bits) == st
    for ftype, width in (("VOICE_Q25", "narrow"), ("DATA", "wide"),
                         ("VOICE_L12", "wide"), ("HEAD", "wide"),
                         ("VOICE_P12", "wide")):
        expect_error(t.frame_stages, ftype, [0] * t.FRAME_INFO_BITS[ftype], width)
    expect_error(t.frame_stages, "VOICE_O25", [0] * 416)
    expect_error(t.frame_stages, "HEAD", [0] * 159)


def test_spread():
    rng = random.Random(5)
    for count in (1, 2, 3, 4, 7):
        frames = [random_bits(rng, 352) for _ in range(count)]
        air = t.spread(frames)
        assert len(air) == count + 3              # "K voice frames are K + 3 frames"
        filled = 0
        for m, frame in enumerate(air):
            assert len(frame) == 352
            for i in range(352):
                k = m - i % 4
                if 0 <= k < count:
                    assert frame[i] == frames[k][i]
                    filled += 1
                else:
                    assert frame[i] == 0          # "carry the bit 0 at this stage"
        assert filled == count * 352
    # "a transmission without a voice frame has none"
    assert t.spread([]) == []


def test_spread_stages():
    rng = random.Random(15)
    for ftype in ("VOICE_L12", "DATA_LONG"):
        info = t.FRAME_INFO_BITS[ftype]
        infos = [random_bits(rng, info) for _ in range(5)]
        st = t.spread_stages(ftype, infos)
        assert [f["info"] for f in st["frames"]] == infos
        assert st["frames"] == [t.frame_stages(ftype, bits) for bits in infos]
        assert st["air"] == t.spread([f["interleaved"] for f in st["frames"]])
        assert len(st["air"]) == len(st["whitened"]) == len(st["symbols"]) == 8
        for air, whitened, symbols, frame in zip(st["air"], st["whitened"],
                                                 st["symbols"], st["frame"]):
            assert whitened == t.whiten(air)
            assert symbols == t.bits_to_symbols(whitened) and len(symbols) == 176
            assert frame == t.sync_symbols(ftype) + symbols
        # Positions that no frame fills carry the PN9 bit after step 6.
        pn = t.pn9(352)
        assert all(st["whitened"][0][i] == pn[i] for i in range(352) if i % 4)
        assert all(st["whitened"][7][i] == pn[i] for i in range(352) if i % 4 != 3)
        empty = t.spread_stages(ftype, [])
        assert empty["frames"] == [] and empty["frame"] == []
    expect_error(t.spread_stages, "DATA", [])


# ---------------------------------------------------------------------------
# Decoder
# ---------------------------------------------------------------------------

def test_decode_payload_clean_and_with_errors():
    rng = random.Random(2026)
    for ftype in ALL_TYPES:
        if ftype in t.SPREAD_TYPES:
            continue
        info = t.FRAME_INFO_BITS[ftype]
        levels = t.FRAME_LEVELS[ftype]
        for width in t.FRAME_WIDTHS[ftype]:
            for trial in range(3):
                bits = random_bits(rng, info)
                st = t.frame_stages(ftype, bits, width)
                assert t.decode_payload(st["symbols"], ftype, width) == bits
                bad = corrupt(st["symbols"], ERRORS[ftype], rng, levels, first=0)
                assert bad != st["symbols"]
                assert t.decode_payload(bad, ftype, width) == bits, \
                    "%s %s with %d symbol errors" % (ftype, width, ERRORS[ftype])
    expect_error(t.decode_payload, [1] * 176, "VOICE_L12")
    expect_error(t.decode_payload, [1] * 175, "DATA")
    expect_error(t.decode_payload, [1] * 176, "END", "wide")


def test_decode_spread_clean_and_with_errors():
    rng = random.Random(2027)
    for ftype in t.SPREAD_TYPES:
        info = t.FRAME_INFO_BITS[ftype]
        infos = [random_bits(rng, info) for _ in range(6)]
        symbols = t.spread_stages(ftype, infos)["symbols"]
        assert len(symbols) == 9
        assert t.decode_spread(ftype, symbols) == infos
        bad = [corrupt(frame, ERRORS[ftype] // 2, rng, 4, first=0) for frame in symbols]
        assert t.decode_spread(ftype, bad) == infos
        assert t.decode_spread(ftype, []) == []
    expect_error(t.decode_spread, "DATA", [])


def test_decoder_is_not_a_shortcut():
    # A burst of wrong symbols that a decoder without a trellis could not
    # mend, and a frame so broken that the result must differ.
    rng = random.Random(99)
    bits = random_bits(rng, 160)
    symbols = t.frame_stages("DATA", bits)["symbols"]
    burst = list(symbols)
    for pos in range(60, 72):
        burst[pos] = -burst[pos]
    assert t.decode_payload(burst, "DATA") == bits
    noise = [rng.choice(ALPHABET[4]) for _ in range(176)]
    assert len(t.decode_payload(noise, "DATA")) == 160
    # Symbols between the levels and beyond them are sliced to the nearest.
    soft = [s + rng.uniform(-0.9, 0.9) for s in symbols]
    assert t.decode_payload(soft, "DATA") == bits
    bits = random_bits(rng, 336)
    symbols = t.frame_stages("VOICE_P12", bits)["symbols"]
    soft = [s + rng.uniform(-0.9, 0.9) for s in symbols]
    assert t.decode_payload(soft, "VOICE_P12") == bits


# ---------------------------------------------------------------------------
# Transmissions (§7.1)
# ---------------------------------------------------------------------------

def voice_material(profile, count, rng):
    head = make_head(profile=profile, kind=1)
    codec = [random_bytes(rng, t.VOICE_CODEC_BYTES[profile]) for _ in range(count)]
    blocks = [t.side_block(0, t.side_head_content(head)),
              t.side_block(1, t.side_text_content(1, 0, 11, b"hello world")),
              t.side_block(2, t.side_via_content(t.call_encode("QR0RPT"), "TESTNET", 1))]
    stream = b"".join(blocks)
    side = bytes(stream[i % len(stream)] for i in range(count))
    return head, codec, side, blocks


def test_voice_transmission_structure():
    rng = random.Random(71)
    for profile in PROFILES:
        head, codec, side, _ = voice_material(profile, 5, rng)
        segs = t.voice_transmission(head, codec, side)
        wide = profile == 5                       # only Q25 is wide
        eight = profile in (3, 5, 6)
        extra = 3 if profile == 0 else 0          # only L12 is spread
        ftype = t.VOICE_TYPE[profile]
        assert len(segs) == 1 + 2 + (1 if wide else 0) + 5 + extra + 1
        assert segs[0] == t.preamble()
        # HEAD twice, bit for bit the same, narrow, four levels.
        assert segs[1] == segs[2] and len(segs[1]) == 192
        assert segs[1] == t.frame_stages("HEAD", t.bytes_to_bits(t.head_pack(head)))["frame"]
        assert set(segs[1]) <= set(ALPHABET[4])
        first = 3
        if wide:
            assert segs[3] == t.switch_frame()
            first = 4
        size = 384 if wide else 192
        for seg in segs[first:-1]:
            assert len(seg) == size
            assert seg[:16] == t.sync_symbols(ftype)
            assert set(seg) <= set(ALPHABET[8 if eight else 4])
            assert set(seg[:16]) == ({7, -7} if eight else {3, -3})
        # END: four levels, wide behind Q25, else narrow.
        assert len(segs[-1]) == size and segs[-1][:16] == t.sync_symbols("END")
        assert set(segs[-1]) <= set(ALPHABET[4])
        assert segs[-1] == t.frame_stages(
            "END", t.bytes_to_bits(t.head_pack(head)), "wide" if wide else "narrow")["frame"]
        fields = [t.bytes_to_bits(t.voice_pack(profile, side[i], codec[i])) for i in range(5)]
        if profile == 0:
            assert segs[first:-1] == t.spread_stages(ftype, fields)["frame"]
        else:
            assert segs[first:-1] == [t.frame_stages(ftype, f)["frame"] for f in fields]
        # Every segment but the preamble is 40 ms long.
        rate = 9600.0 if wide else 4800.0
        assert all(len(seg) / 4800.0 == 0.04 for seg in segs[1:3])
        assert all(len(seg) / rate == 0.04 for seg in segs[3:])


def test_voice_transmission_arguments():
    rng = random.Random(70)
    head, codec, side, _ = voice_material(2, 3, rng)
    # §5.5: `quality` of the END frame is the latest estimate.
    segs = t.voice_transmission(head, codec, side, end_quality=0x15)
    assert segs[:-1] == t.voice_transmission(head, codec, side)[:-1]
    end = of_type(run_receiver(segs), "end")[0]["head"]
    assert end == dict(head, quality=0x15)
    # §2.2: a longer preamble.
    segs = t.voice_transmission(head, codec, side, preamble_frames=6)
    assert segs[0] == t.preamble(6) and len(segs[0]) == 1152
    assert segs[1:] == t.voice_transmission(head, codec, side)[1:]
    # §6: withdrawn and reserved profiles are not sent; kind 1 only.
    for profile in (1, 4, 7, 8):
        expect_error(t.voice_transmission, dict(head, profile=profile), [], b"")
    expect_error(t.voice_transmission, dict(head, kind=2), codec, side)
    expect_error(t.voice_transmission, head, codec, side[:2])


def test_wide_transmission_without_voice_frames():
    # §2.2, §5.5: behind Q25 the switch frame is sent and the END frame is
    # wide, "also when no voice frame was sent".
    head = make_head(profile=5)
    segs = t.voice_transmission(head, [], b"")
    assert [len(s) for s in segs] == [384, 192, 192, 384, 384]
    assert segs[3] == t.switch_frame()
    assert segs[4][:16] == t.sync_symbols("END")
    assert [e["type"] for e in run_receiver(segs)] == ["head", "head", "end"]
    # The profiles of the narrow width end narrow; L12 without a voice
    # frame has no extra frames.
    for profile in (0, 2, 3, 6):
        segs = t.voice_transmission(make_head(profile=profile), [], b"")
        assert [len(s) for s in segs] == [384, 192, 192, 192]


def test_shortest_transmission():
    # §7.1: preamble + 2 HEAD + END = 200 ms.
    segs = t.data_transmission(make_head(kind=4, profile=0), [])
    assert [len(s) for s in segs] == [384, 192, 192, 192]
    assert sum(len(s) for s in segs) / 4800.0 == 0.2
    events = run_receiver(segs)
    assert [e["type"] for e in events] == ["head", "head", "end"]
    # A beacon to a repeater has an interval in `profile` and no
    # frames (§5.2).
    segs = t.data_transmission(make_head(kind=7, profile=4), [])
    assert [len(s) for s in segs] == [384, 192, 192, 192]
    expect_error(t.data_transmission, make_head(kind=1), [])
    expect_error(t.data_transmission, make_head(kind=9, profile=3), [bytes(17)])


def test_data_transmission_structure():
    rng = random.Random(69)
    for fmt in (0, 1, 2):
        size = t.DATA_PAYLOAD_BYTES[fmt]
        ftype = t.DATA_TYPE[fmt]
        payloads = [random_bytes(rng, size) for _ in range(4)]
        head = make_head(kind=9 if fmt < 2 else 3, profile=fmt, count=4, flags=0x08,
                         dst=t.call_encode("QB2BBB"))
        segs = t.data_transmission(head, payloads)
        # "a transmission of n blocks is n + 3 frames long" (DATA long)
        assert len(segs) == 3 + 4 + (3 if fmt == 2 else 0) + 1
        assert all(len(s) == 192 for s in segs[1:])
        assert all(set(s) <= set(ALPHABET[4]) for s in segs)
        for seg in segs[3:-1]:
            assert seg[:16] == t.sync_symbols(ftype)
        fields = [t.bytes_to_bits(t.data_pack(fmt, i, p)) for i, p in enumerate(payloads)]
        if fmt == 2:
            assert segs[3:-1] == t.spread_stages(ftype, fields)["frame"]
        else:
            assert segs[3:-1] == [t.frame_stages(ftype, f)["frame"] for f in fields]
        assert segs[-1] == t.frame_stages("END", t.bytes_to_bits(t.head_pack(head)))["frame"]
        # §9.1 step 3: a repeat carries the original block numbers and the
        # head's count unchanged; §4 step 5: the spreading counts the frames
        # of the transmission, whatever their block numbers.
        again = t.data_transmission(head, [payloads[1], payloads[3]], blocks=[1, 3])
        assert len(again) == 3 + 2 + (3 if fmt == 2 else 0) + 1
        data = of_type(run_receiver(again), "data")
        assert [(e["block"], e["payload"]) for e in data] == [(1, payloads[1]), (3, payloads[3])]
        expect_error(t.data_transmission, head, payloads, [0, 1])


# ---------------------------------------------------------------------------
# Receiver
# ---------------------------------------------------------------------------

def test_voice_round_trip_all_profiles():
    rng = random.Random(72)
    for profile in PROFILES:
        head, codec, side, blocks = voice_material(profile, 40, rng)
        segs = t.voice_transmission(head, codec, side)
        for feed in (segs, noisy(segs, rng)):
            events = run_receiver(feed)
            assert [e["head"] for e in of_type(events, "head")] == [head, head]
            assert [e["head"] for e in of_type(events, "end")] == [head]
            voice = of_type(events, "voice")
            assert len(voice) == 40
            for i, event in enumerate(voice):
                assert event["profile"] == profile
                assert event["codec"] == codec[i] and event["side"] == side[i]
                assert event["ok"] is True
            assert blocks_of(events) == [(b[0], b[1:16]) for b in blocks[:2]]
            assert events[-1]["type"] == "end"
            assert not of_type(events, "ignored")


def test_data_round_trip_all_formats():
    rng = random.Random(77)
    for fmt in (0, 1, 2):
        size = t.DATA_PAYLOAD_BYTES[fmt]
        payloads = [random_bytes(rng, size) for _ in range(6)]
        head = make_head(kind=9 if fmt < 2 else 3, profile=fmt, count=6, flags=0x08,
                         dst=t.call_encode("QB2BBB"))
        segs = t.data_transmission(head, payloads)
        for feed in (segs, noisy(segs, rng)):
            events = run_receiver(feed)
            data = of_type(events, "data")
            assert [(e["format"], e["block"], e["payload"]) for e in data] == \
                [(fmt, i, p) for i, p in enumerate(payloads)]
            assert [e["type"] for e in events[:2]] == ["head", "head"]
            assert events[-1] == {"type": "end", "head": head}


def test_message_round_trip():
    # A message of 1024 bytes (§5.4: "at least 1024 bytes") in DATA long.
    rng = random.Random(81)
    text = random_bytes(rng, 1024)
    payloads = t.data_split(2, text)
    assert len(payloads) == 114                   # ceil(1024 / 9)
    head = make_head(kind=3, profile=2, count=len(payloads), flags=0x08,
                     dst=t.call_encode("QB2BBB"))
    segs = t.data_transmission(head, payloads)
    assert len(segs) == 3 + 114 + 3 + 1
    data = of_type(run_receiver(segs), "data")
    assert [e["block"] for e in data] == list(range(114))
    assert b"".join(e["payload"] for e in data)[:1024] == text


def test_first_frame_after_a_lock():
    # §3.2: "The first frame after a lock MUST be delivered only after the
    # sync word behind it has been found […]: a lock whose first frame has
    # no sync word behind it is dropped, whatever that frame is. The
    # frames after the first need none behind them".
    rng = random.Random(90)
    head, codec, side, _ = voice_material(6, 6, rng)
    segs = t.voice_transmission(head, codec, side)
    noise = [rng.choice(ALPHABET[4]) for _ in range(192)]
    receiver = t.Receiver()
    counts = [len(receiver.feed(seg)) for seg in segs]
    # preamble, HEAD (held), HEAD (both heads), six VOICE frames, END.
    assert counts == [0, 0, 2, 1, 1, 1, 1, 1, 1, 1]
    # The END frame has nothing behind it and is delivered all the same.
    assert run_receiver(segs)[-1] == {"type": "end", "head": head}
    # A lock on one frame with no sync word behind it gives nothing.
    for first in (segs[1], segs[4], segs[-1]):
        receiver = t.Receiver()
        assert receiver.feed(first) == []
        assert receiver.feed(noise) == []
        assert receiver._state == "idle"
        assert receiver.feed(noise) == []
    # An END frame alone (late entry at the end of a transmission).
    receiver = t.Receiver()
    assert run_receiver([segs[-1], noise, noise, noise], receiver) == []
    # The lock on the first HEAD is dropped when the second is not found;
    # the rest is taken as a late entry: no head, speech from the first
    # VOICE frame, the END frame.
    events = run_receiver(segs[:2] + [noise] + segs[3:])
    assert not of_type(events, "head")
    assert [e["codec"] for e in of_type(events, "voice")] == codec
    assert events[-1] == {"type": "end", "head": head}
    # The first HEAD missed, lock on the second: delivered with the sync
    # word of the first VOICE frame.
    events = run_receiver([segs[0], noise] + segs[2:])
    assert [e["head"] for e in of_type(events, "head")] == [head]
    assert [e["codec"] for e in of_type(events, "voice")] == codec


def test_second_head_before_the_switch_frame():
    # §3.2: the second HEAD frame before a switch frame is delivered
    # although no sync word is behind it, when it is not the first frame
    # after the lock.
    rng = random.Random(91)
    head, codec, side, _ = voice_material(5, 6, rng)
    segs = t.voice_transmission(head, codec, side)
    assert segs[3] == t.switch_frame()
    receiver = t.Receiver()
    counts = [len(receiver.feed(seg)) for seg in segs[:4]]
    assert counts == [0, 0, 2, 0]
    # When it is the first frame after the lock, the lock is dropped: no
    # head. This receiver takes the switch frame for a preamble and the
    # wide frames as a late entry (NOTES.md part D).
    noise = [rng.choice(ALPHABET[4]) for _ in range(192)]
    events = run_receiver([segs[0], noise] + segs[2:])
    assert not of_type(events, "head")
    assert [e["codec"] for e in of_type(events, "voice")] == codec
    assert events[-1] == {"type": "end", "head": head}
    # A receiver without the wide width gets nothing of it.
    assert run_receiver([segs[0], noise] + segs[2:], t.Receiver(wide=False)) == []
    # The switch frame is one frame length without a sync word: two more
    # end the reception.
    wide_noise = [rng.choice(ALPHABET[8]) for _ in range(384)]
    receiver = t.Receiver()
    run_receiver(segs[:4] + [wide_noise], receiver)
    assert receiver._state == "locked"
    receiver.feed(wide_noise)
    assert receiver._state == "idle"


def test_sync_words_at_entry_and_once_locked():
    rng = random.Random(76)
    head, codec, side, _ = voice_material(6, 6, rng)
    segs = t.voice_transmission(head, codec, side)
    clean = run_receiver(segs)
    assert len(of_type(clean, "voice")) == 6

    def wrong(segment, count):
        # `count` wrong sync bits, at places that differ from frame to frame
        out = list(segment)
        for pos in (5, 11)[:count]:
            out[pos] = -out[pos]
        return out

    # §3.2: behind a preamble a lock needs a sync word "with at most 1 bit
    # error"; once locked "at most 2 bit errors".
    one = [segs[0]] + [wrong(s, 1) for s in segs[1:]]
    assert run_receiver(one) == clean
    two = [segs[0]] + [wrong(s, 2) for s in segs[1:]]
    assert run_receiver(two) == []
    assert run_receiver([segs[0], wrong(segs[1], 1)] + two[2:]) == clean
    # "without a preamble (late entry) it needs an error-free sync word".
    assert run_receiver(one[1:]) == []
    assert run_receiver(segs[1:]) == clean
    assert run_receiver([segs[1]] + two[2:]) == clean
    # Either polarity (§2.1); "The first sync decides the polarity for the
    # rest of the transmission".
    inverted = [[-x for x in s] for s in segs]
    assert run_receiver(inverted) == clean
    assert run_receiver(inverted[3:]) == run_receiver(segs[3:])
    # A frame in the other polarity inside a transmission has no sync
    # word "of the polarity of the lock": it is decoded as a VOICE frame
    # (below) and fails its checksum.
    mixed = segs[:5] + [inverted[5]] + segs[6:]
    voice = of_type(run_receiver(mixed), "voice")
    assert [e["ok"] for e in voice] == [True, True, False, True, True, True]
    # reset() and a second transmission on the same receiver.
    receiver = t.Receiver()
    assert run_receiver(segs, receiver) == clean
    assert run_receiver(inverted, receiver) == clean
    receiver.feed(segs[1])
    receiver.reset()
    assert run_receiver(segs, receiver) == clean


def test_sync_word_measures():
    # §3.2: a bit is the sign of its sample against the mean of the 16
    # samples; normalised correlation 0.75 at late entry and 0.45 once
    # locked; behind a preamble an amplitude of at least half the
    # preamble's.
    frame = t.frame_stages("DATA", [0] * 160)["frame"]

    def shifted(offset):
        return [x + offset for x in frame]

    def scaled(factor):
        return [x * factor for x in frame]

    receiver = t.Receiver()
    # Late entry. An offset up to the symbol level leaves the correlation
    # at 1; 5 gives 48 / 80 = 0.6, 8 gives 48 / 128 = 0.375.
    assert receiver._find_sync(shifted(3), "narrow") == ("DATA", 1)
    assert receiver._find_sync(shifted(5), "narrow") == (None, 0)
    assert receiver._find_sync(shifted(-5), "narrow") == (None, 0)
    # Once locked.
    receiver._state = "locked"
    receiver._polarity = 1
    assert receiver._find_sync(shifted(5), "narrow") == ("DATA", 1)
    assert receiver._find_sync(shifted(8), "narrow") == (None, 0)
    assert receiver._find_sync([-x for x in frame], "narrow") == (None, 0)
    # Two wrong bits of equal magnitude are a correlation of 12 / 16.
    two = [-frame[0], -frame[1]] + frame[2:]
    assert receiver._find_sync(two, "narrow") == ("DATA", 1)
    assert (14 - 2) / 16.0 == 0.75
    three = [-x for x in frame[:3]] + frame[3:]
    assert receiver._find_sync(three, "narrow") == (None, 0)
    assert receiver._find_sync(without_sync(frame), "narrow") == (None, 0)
    # Behind a preamble.
    receiver = t.Receiver()
    receiver.feed(t.preamble())
    assert receiver._state == "armed"
    assert receiver._find_sync(scaled(0.6), "narrow") == ("DATA", 1)
    assert receiver._find_sync(scaled(0.4), "narrow") == (None, 0)
    # A word of eight levels has 7 * 390 Hz against the 3 * 800 Hz of the
    # preamble (§2.1).
    eight = t.frame_stages("VOICE_P12", [0] * 336)["frame"]
    assert receiver._find_sync(eight, "narrow") == ("VOICE_P12", 1)
    # The preamble itself: 32 alternating symbols and more, in any length.
    for pattern in (t.preamble(), t.preamble(6), t.switch_frame(), t.preamble()[:32],
                    [-x for x in t.preamble()]):
        assert t.Receiver()._alternating(pattern) == 3.0
    assert t.Receiver()._alternating(frame) is None
    assert t.Receiver()._alternating(t.preamble()[:30]) is None


def every_payload_type(rng, count):
    """(segments, index of the first payload frame, frame type) for a
    transmission of `count` payload frames of every profile and format."""
    out = []
    for profile in PROFILES:
        head, codec, side, _ = voice_material(profile, count, rng)
        segs = t.voice_transmission(head, codec, side)
        out.append((segs, 4 if profile == 5 else 3, t.VOICE_TYPE[profile]))
    for fmt in (0, 1, 2):
        payloads = [random_bytes(rng, t.DATA_PAYLOAD_BYTES[fmt]) for _ in range(count)]
        head = make_head(kind=9 if fmt < 2 else 3, profile=fmt, count=count,
                         dst=t.call_encode("QB2BBB"))
        out.append((t.data_transmission(head, payloads), 3, t.DATA_TYPE[fmt]))
    return out


def test_frame_without_sync_word_behind_a_voice_or_data_frame():
    # §3.2: "Where it finds none behind a VOICE frame, a frame is there
    # all the same: the receiver SHOULD decode it as a VOICE frame of the
    # same profile, and that frame counts as delivered (§4 step 5, §6).
    # Behind a DATA frame of any format it SHOULD do the same".
    rng = random.Random(92)
    for segs, first, ftype in every_payload_type(rng, 24):
        clean = run_receiver(segs)
        for lost in ((first + 6,), (first + 6, first + 7), (first + 1, first + 9),
                     (len(segs) - 2,)):
            broken = [without_sync(seg) if i in lost else seg
                      for i, seg in enumerate(segs)]
            assert run_receiver(broken) == clean, (ftype, lost)


def test_data_frames_without_sync_word_and_no_head():
    # §3.2: "A frame of the format DATA that is decoded without its sync
    # word […] MUST NOT be taken at all when the receiver has no head of
    # the transmission." DATA fast and DATA long frames cannot be an END
    # frame and are taken.
    rng = random.Random(97)
    for fmt in (0, 1, 2):
        payloads = [random_bytes(rng, t.DATA_PAYLOAD_BYTES[fmt]) for _ in range(12)]
        head = make_head(kind=9 if fmt < 2 else 3, profile=fmt, count=12,
                         dst=t.call_encode("QB2BBB"))
        segs = t.data_transmission(head, payloads)
        late = segs[3:]                           # entry behind the heads
        clean = run_receiver(late)
        assert [e["block"] for e in of_type(clean, "data")] == list(range(12))
        assert clean[-1] == {"type": "end", "head": head}
        broken = late[:5] + [without_sync(late[5])] + late[6:]
        events = run_receiver(broken)
        if fmt == 0:
            assert events == [e for e in clean if e.get("block") != 5]
        else:
            assert events == clean, fmt
        # With the head the frame is a DATA frame in every format.
        broken = segs[:8] + [without_sync(segs[8])] + segs[9:]
        assert run_receiver(broken) == run_receiver(segs), fmt


def test_three_frames_without_sync_word_end_the_transmission():
    # §3.2: "three frames in a row whose sync word is not found end the
    # transmission (§5.5); the third of them is not decoded."
    rng = random.Random(93)
    count, j = 24, 8
    for segs, first, ftype in every_payload_type(rng, count):
        clean = run_receiver(segs)
        broken = [without_sync(seg) if first + j <= i <= first + j + 2 else seg
                  for i, seg in enumerate(segs)]
        events = run_receiver(broken)
        kind = "voice" if ftype in t.VOICE_PROFILE else "data"
        key = "codec" if kind == "voice" else "payload"
        want = [e[key] for e in of_type(clean, kind)]
        got = [e[key] for e in of_type(events, kind)]
        if ftype == "VOICE_L12":
            # Frame j + 2 on the air is not decoded: the code word j - 1,
            # which it completes, is lost (§4 step 5). The receiver
            # enters again at frame j + 3 and decodes from the fourth
            # frame in a row on (§7.2): code word j + 3.
            assert got == want[:j - 1] + want[j + 3:], ftype
        elif ftype == "DATA_LONG":
            assert got == want[:j - 1] + want[j + 3:], ftype
        else:
            # The first two are decoded as frames of the type before
            # them, the third is not.
            assert got == want[:j + 2] + want[j + 3:], ftype
        assert events[-1]["type"] == "end"
        assert len(of_type(events, "head")) == 2
    # After the third the receiver is idle: a sync word needs no wrong
    # bit again.
    segs, first, _ = every_payload_type(rng, 12)[1]
    receiver = t.Receiver()
    run_receiver(segs[:first + 2], receiver)
    for seg in segs[first + 2:first + 5]:
        receiver.feed(without_sync(seg))
    assert receiver._state == "idle"
    one = segs[first + 5][:5] + [-segs[first + 5][5]] + segs[first + 5][6:]
    assert receiver.feed(one) == [] and receiver._state == "idle"
    assert receiver.feed(segs[first + 6]) == [] and receiver._state == "locked"
    assert len(of_type(receiver.feed(segs[first + 7]), "voice")) == 2


def test_end_frame_without_sync_word():
    # What follows from §3.2: an END frame whose sync word is not found
    # behind VOICE frames is decoded as a VOICE frame, and so is the
    # frame length behind it; the third ends the reception. In L12, which
    # has no checksum, that is two more voice frames; in a profile with a
    # checksum two frames that fail it.
    rng = random.Random(96)
    for profile in PROFILES:
        head, codec, side, _ = voice_material(profile, 10, rng)
        segs = t.voice_transmission(head, codec, side)
        size = len(segs[-1])
        levels = t.VOICE_LEVELS[profile]
        segs[-1] = without_sync(segs[-1])
        segs += [[rng.choice(ALPHABET[levels]) for _ in range(size)] for _ in range(3)]
        receiver = t.Receiver()
        events = run_receiver(segs, receiver)
        assert not of_type(events, "end")
        assert receiver._state == "idle"
        voice = of_type(events, "voice")
        assert len(voice) == 12
        assert [e["codec"] for e in voice[:10]] == codec
        if profile == 0:
            assert [e["ok"] for e in voice[10:]] == [True, True]
            # The END frame fills the last quarter of a code word whose
            # other three quarters are the zeros of §4 step 5.
            assert voice[10]["codec"] == bytes(8) and voice[10]["side"] == 0
        else:
            assert [e["ok"] for e in voice[10:]] == [False, False]


def test_end_frame_without_sync_word_behind_data_frames():
    # §3.2: "An END frame is coded as a frame of the format DATA is and
    # has its CRC-16 over the same 18 bytes (§5.2, §5.4): without its sync
    # word it decodes as a DATA frame with a good checksum. A frame of the
    # format DATA that is decoded without its sync word therefore MUST be
    # taken as the END frame when it holds the head of the transmission,
    # `quality` aside, and MUST NOT be taken at all when the receiver has
    # no head of the transmission."
    rng = random.Random(98)
    payloads = [random_bytes(rng, 17) for _ in range(3)]
    head = make_head(kind=9, profile=0, count=3, quality=0x11,
                     dst=t.call_encode("QB2BBB"))
    packed = t.head_pack(head)
    assert t.data_unpack(0, packed) == (packed[0], packed[1:18])
    noise = [rng.choice(ALPHABET[4]) for _ in range(192)]
    for quality in (None, 0x15, 0xFF):
        segs = t.data_transmission(head, payloads, end_quality=quality)
        clean = run_receiver(segs)
        end_head = dict(head, quality=head["quality"] if quality is None else quality)
        assert clean[-1] == {"type": "end", "head": end_head}
        segs[-1] = without_sync(segs[-1])
        # The head known: the END frame, with its own `quality`; the
        # reception is over with it.
        receiver = t.Receiver()
        events = run_receiver(segs, receiver)
        assert events == clean
        assert [e["type"] for e in events] == ["head", "head", "data", "data", "data", "end"]
        assert receiver._state == "idle"
        assert run_receiver([noise, noise], receiver) == []
        # No head known (entry behind the heads): not taken at all, as a
        # block or as the END frame; three frame lengths without a sync
        # word end the reception.
        receiver = t.Receiver()
        events = run_receiver(segs[3:], receiver)
        assert [(e["type"], e["block"]) for e in events] == [("data", 0), ("data", 1), ("data", 2)]
        assert receiver._state == "locked"
        assert run_receiver([noise, noise], receiver) == []
        assert receiver._state == "idle"
    # One HEAD frame of the two decoded is a head of the transmission.
    segs = t.data_transmission(head, payloads)
    segs[-1] = without_sync(segs[-1])
    events = run_receiver([segs[0], noise] + segs[2:])
    assert [e["type"] for e in events] == ["head", "data", "data", "data", "end"]
    # A frame with a good CRC-16 that does not hold the head (here: the
    # END frame of a transmission with another number) is a DATA frame
    # like any other: block = its first byte.
    other = t.data_transmission(dict(head, number=8), payloads)
    segs = t.data_transmission(head, payloads)
    segs[-1] = without_sync(other[-1])
    events = run_receiver(segs)
    assert [e["type"] for e in events] == ["head", "head", "data", "data", "data", "data"]
    other_packed = t.head_pack(dict(head, number=8))
    assert (events[-1]["block"], events[-1]["payload"]) == (other_packed[0], other_packed[1:18])
    # Behind an unknown kind DATA frames are ignored; the END frame
    # without its sync word is the END frame all the same.
    strange = dict(head, kind=14)
    segs = t.data_transmission(strange, payloads)
    segs[-1] = without_sync(segs[-1])
    events = run_receiver(segs)
    assert [e["type"] for e in events] == ["head", "ignored", "head", "ignored", "end"]
    # DATA fast and DATA long: the END frame without its sync word is
    # decoded as a frame of that format, fails the CRC-16 and is lost;
    # the reception ends with the third frame length without a sync word.
    for fmt in (1, 2):
        payloads = [random_bytes(rng, t.DATA_PAYLOAD_BYTES[fmt]) for _ in range(3)]
        fhead = make_head(kind=9 if fmt == 1 else 3, profile=fmt, count=3,
                          dst=t.call_encode("QB2BBB"))
        segs = t.data_transmission(fhead, payloads)
        segs[-1] = without_sync(segs[-1])
        for feed in (segs, segs[3:]):
            receiver = t.Receiver()
            events = run_receiver(feed, receiver)
            assert [e["payload"] for e in of_type(events, "data")] == payloads
            assert not of_type(events, "end")
            assert len(events) == 3 + len(of_type(events, "head"))
            assert receiver._state == "locked"
            assert run_receiver([noise, noise], receiver) == []
            assert receiver._state == "idle"


def test_no_sync_word_behind_a_head():
    # The rule of §3.2 is for a frame behind a VOICE frame: behind a HEAD
    # frame a frame without a sync word is not decoded.
    rng = random.Random(94)
    for segs, first, ftype in every_payload_type(rng, 40):
        clean = run_receiver(segs)
        broken = segs[:first] + [without_sync(segs[first])] + segs[first + 1:]
        events = run_receiver(broken)
        kind = "voice" if ftype in t.VOICE_PROFILE else "data"
        key = "codec" if kind == "voice" else "payload"
        want = [e[key] for e in of_type(clean, kind)]
        got = [e[key] for e in of_type(events, kind)]
        if ftype in t.SPREAD_TYPES:
            # §4 step 5: "a VOICE frame it missed gives zeros": frame 0
            # of the transmission is a quarter of the first three code
            # words, which are decoded from the rest.
            assert events == clean, ftype
        else:
            assert got == want[1:], ftype
            if kind == "voice":
                # Byte 0 of the side channel never came: block 0 is lost,
                # block 1 is found.
                assert blocks_of(events) == blocks_of(clean)[1:]
    # Two missed frames behind the heads of an L12 transmission: the
    # first code word is decoded from two quarters.
    head, codec, side, _ = voice_material(0, 12, rng)
    segs = t.voice_transmission(head, codec, side)
    broken = segs[:3] + [without_sync(segs[3]), without_sync(segs[4])] + segs[5:]
    assert run_receiver(broken) == run_receiver(segs)


def test_decode_spread_with_frames_not_delivered():
    # §4 step 5: "a VOICE frame it missed gives zeros. A voice frame (DATA
    # long frame) whose fourth frame is not delivered is not decoded".
    rng = random.Random(95)
    for ftype in t.SPREAD_TYPES:
        infos = [random_bits(rng, t.FRAME_INFO_BITS[ftype]) for _ in range(8)]
        symbols = t.spread_stages(ftype, infos)["symbols"]
        assert len(symbols) == 11
        for lost in (0, 1, 2, 3, 6, 10):
            frames = [None if i == lost else frame for i, frame in enumerate(symbols)]
            got = t.decode_spread(ftype, frames)
            want = [None if k + 3 == lost else info for k, info in enumerate(infos)]
            assert got == want, (ftype, lost)
        # One frame in four missed all through: a quarter of every code
        # word is zeros.
        frames = [None if i % 4 == 1 else frame for i, frame in enumerate(symbols)]
        got = t.decode_spread(ftype, frames)
        assert got == [None if (k + 3) % 4 == 1 else info for k, info in enumerate(infos)]


def test_noise_in_place_of_a_spread_frame():
    # A frame length of noise behind an L12 frame is decoded as an L12
    # frame and counts as delivered (§3.2). With hard decisions its quarter is wrong bits, not
    # zeros, in four code words; L12 has no checksum, so every one of
    # them gives a voice frame. Only the count and the frames that the
    # noise is no part of are certain.
    rng = random.Random(73)
    head, codec, side, blocks = voice_material(0, 40, rng)
    segs = t.voice_transmission(head, codec, side)
    lost = 3 + 6                                  # the seventh VOICE frame
    segs[lost] = [rng.choice(ALPHABET[4]) for _ in range(192)]
    assert frame_type_of(segs[lost]) is None
    events = run_receiver(segs)
    voice = of_type(events, "voice")
    assert len(voice) == 40
    assert [e["codec"] for e in voice[:3]] == codec[:3]
    assert [e["codec"] for e in voice[7:]] == codec[7:]
    assert events[-1]["type"] == "end"
    # DATA long has its CRC-16: the noise is a quarter of the blocks 3 to
    # 6, and each of them is right or gives no event.
    payloads = [random_bytes(rng, 9) for _ in range(10)]
    head = make_head(kind=3, profile=2, count=10, flags=0x08, dst=t.call_encode("QB2BBB"))
    segs = t.data_transmission(head, payloads)
    segs[3 + 6] = [rng.choice(ALPHABET[4]) for _ in range(192)]
    data = of_type(run_receiver(segs), "data")
    got = dict((e["block"], e["payload"]) for e in data)
    assert all(payloads[block] == payload for block, payload in got.items())
    assert all(block in got for block in (0, 1, 2, 7, 8, 9))


def test_late_entry_every_profile():
    # §7.2: at a lock on a VOICE frame without a head the profile is that
    # of the sync word and the first frame delivered is taken; in a
    # profile that is spread decoding begins with the fourth VOICE frame
    # in a row.
    rng = random.Random(74)
    for profile in PROFILES:
        head, codec, side, blocks = voice_material(profile, 60, rng)
        segs = t.voice_transmission(head, codec, side)
        first = 4 if profile == 5 else 3
        events = run_receiver(segs[first + 5:])
        assert not of_type(events, "head")
        voice = of_type(events, "voice")
        assert [e["profile"] for e in voice] == [profile] * 55
        assert [e["codec"] for e in voice] == codec[5:]
        # §5.3: the grid of the side channel is the first good block.
        assert blocks_of(events) == [(blocks[1][0], blocks[1][1:16]),
                                     (blocks[2][0], blocks[2][1:16])]
        assert [e["head"] for e in of_type(events, "end")] == [head]
    # L12: the first three frames in a row give no voice frame.
    head, codec, side, _ = voice_material(0, 10, rng)
    segs = t.voice_transmission(head, codec, side)
    receiver = t.Receiver()
    counts = [len(of_type(receiver.feed(seg), "voice")) for seg in segs[3 + 2:3 + 8]]
    assert counts == [0, 0, 0, 1, 1, 1]


def test_late_entry_data_frames():
    rng = random.Random(84)
    for fmt in (0, 1, 2):
        payloads = [random_bytes(rng, t.DATA_PAYLOAD_BYTES[fmt]) for _ in range(8)]
        head = make_head(kind=9 if fmt < 2 else 3, profile=fmt, count=8,
                         dst=t.call_encode("QB2BBB"))
        segs = t.data_transmission(head, payloads)
        events = run_receiver(segs[3 + 2:])
        data = of_type(events, "data")
        assert [(e["block"], e["payload"]) for e in data] == list(enumerate(payloads))[2:]
        assert events[-1] == {"type": "end", "head": head}


def test_failed_checksum_drops_side_block():
    rng = random.Random(75)
    for profile in (2, 3, 5, 6):
        head, codec, side, blocks = voice_material(profile, 36, rng)
        segs = t.voice_transmission(head, codec, side)
        first = 4 if profile == 5 else 3
        levels = t.VOICE_LEVELS[profile]
        # Break voice frame 4 beyond repair: payload replaced, sync kept.
        frame = segs[first + 4]
        segs[first + 4] = frame[:16] + [rng.choice(ALPHABET[levels])
                                        for _ in range(len(frame) - 16)]
        events = run_receiver(segs)
        voice = of_type(events, "voice")
        # §5.3: the checksum conceals one frame and nothing more.
        assert len(voice) == 36 and voice[4]["ok"] is False
        assert all(e["ok"] for i, e in enumerate(voice) if i != 4)
        assert blocks_of(events) == [(blocks[1][0], blocks[1][1:16])]
        assert events[-1]["type"] == "end"


def test_side_channel_grid_search():
    # §5.3: check the last 18 bytes with every byte, begin anew behind a
    # good block and behind a missing byte.
    head = make_head()
    blocks = [t.side_block(0, t.side_head_content(head)),
              t.side_block(1, t.side_text_content(2, 0, 5, b"abcde")),
              t.side_block(2, t.side_via_content(t.call_encode("QR0RPT"), "N", 1))]
    stream = b"".join(blocks) * 2
    receiver = t.Receiver()
    got = []
    for value in stream[7:]:                      # joined in the middle of a block
        got.extend(receiver._side_byte(value))
    assert [e["block_type"] for e in got] == [1, 2, 0, 1, 2]
    receiver.reset()
    got = []
    for i, value in enumerate(stream):
        got.extend(receiver._side_byte(None if i == 20 else value))
    assert [e["block_type"] for e in got] == [0, 2, 0, 1, 2]


def test_withdrawn_sync_words_are_not_taken():
    # §3.2: 0xDA8C and 0xF4C8 are withdrawn; a frame behind one of them is
    # a frame with an unknown sync word (§7.2).
    rng = random.Random(83)
    receiver = t.Receiver()
    for word in t.WITHDRAWN_SYNC_WORDS:
        sync = [3 if (word >> s) & 1 else -3 for s in range(15, -1, -1)]
        for size in (192, 384):
            frame = sync + [rng.choice(ALPHABET[4]) for _ in range(size - 16)]
            assert receiver._find_sync(frame, "narrow" if size == 192 else "wide") == (None, 0)
            assert receiver.feed(frame) == []
    # §3.2: the HEAD word in narrow frames only, the Q25 word in wide
    # frames only, the END word in both.
    receiver = t.Receiver()
    assert receiver._find_sync(t.sync_symbols("HEAD") + [1] * 368, "wide") == (None, 0)
    assert receiver._find_sync(t.sync_symbols("VOICE_Q25") + [1] * 176, "narrow") == (None, 0)
    assert receiver._find_sync(t.sync_symbols("END") + [1] * 368, "wide") == ("END", 1)
    assert receiver._find_sync(t.sync_symbols("END") + [1] * 176, "narrow") == ("END", 1)


def test_broken_data_frame_gives_no_event():
    rng = random.Random(79)
    payloads = [random_bytes(rng, 17) for _ in range(3)]
    head = make_head(kind=9, profile=0, count=3, dst=t.call_encode("QB2BBB"))
    segs = t.data_transmission(head, payloads)
    segs[4] = segs[4][:16] + [rng.choice(ALPHABET[4]) for _ in range(176)]
    data = of_type(run_receiver(segs), "data")
    assert [e["block"] for e in data] == [0, 2]


def unknown_profile_segments(profile, voice_frames, rng, end=True):
    """A transmission with `profile` in its head and a payload that is
    made of O12 VOICE frames, built by hand."""
    head = make_head(profile=profile)
    frame = t.frame_stages("HEAD", t.bytes_to_bits(t.head_pack(head)))["frame"]
    codec = [random_bytes(rng, 35) for _ in range(voice_frames)]
    segs = [t.preamble(), frame, list(frame)]
    segs += [t.frame_stages("VOICE_O12", t.bytes_to_bits(t.voice_pack(2, i, c)))["frame"]
             for i, c in enumerate(codec)]
    if end:
        segs.append(t.frame_stages("END", t.bytes_to_bits(t.head_pack(head)))["frame"])
    return head, codec, segs


def test_unknown_profile_blocks_voice_frames():
    # §7.2: behind a head with a profile the receiver does not know (or
    # that is withdrawn, §6) no VOICE frame goes to a codec until a head
    # or an END frame is decoded; without sight of the carrier VOICE
    # frames are taken again with the third in a row of one profile.
    rng = random.Random(85)
    for profile in (1, 4, 7, 9):
        head, codec, segs = unknown_profile_segments(profile, 2, rng)
        events = run_receiver(segs)
        assert [e["type"] for e in events] == ["head", "ignored", "head", "ignored", "end"]
        assert events[1] == {"type": "ignored", "reason": "profile", "value": profile}
        assert events[0]["head"] == head          # "The head tells who transmits"
    # The third VOICE frame in a row is taken.
    head, codec, segs = unknown_profile_segments(4, 5, rng)
    events = run_receiver(segs)
    assert [e["codec"] for e in of_type(events, "voice")] == codec[2:]
    # A frame length without sync breaks the row.
    head, codec, segs = unknown_profile_segments(4, 5, rng)
    segs.insert(5, [rng.choice(ALPHABET[4]) for _ in range(192)])
    events = run_receiver(segs)
    assert [e["codec"] for e in of_type(events, "voice")] == codec[4:]
    # An END frame ends the blocking: the next VOICE frame is taken at
    # once (late entry).
    receiver = t.Receiver()
    head, codec, segs = unknown_profile_segments(4, 0, rng)
    run_receiver(segs, receiver)
    _, codec2, side2, _ = voice_material(2, 4, rng)
    later = t.voice_transmission(make_head(profile=2), codec2, side2)
    assert [e["codec"] for e in of_type(run_receiver(later[3:], receiver), "voice")] == codec2
    # Without the END frame the blocking stays over a loss of sync.
    receiver = t.Receiver()
    head, codec, segs = unknown_profile_segments(4, 0, rng, end=False)
    run_receiver(segs, receiver)
    for _ in range(4):
        receiver.feed([rng.choice(ALPHABET[4]) for _ in range(192)])
    assert [e["codec"] for e in of_type(run_receiver(later[3:], receiver), "voice")] == codec2[2:]
    # A new head ends it as well.
    assert len(of_type(run_receiver(later, receiver), "voice")) == 4


def test_receiver_without_eight_levels_or_wide():
    # §7.2, §13.2: for a receiver without eight levels P12, Q12 and Q25
    # are unknown profiles; for one without the wide width Q25 is.
    rng = random.Random(86)
    four = t.Receiver(eight_levels=False)
    narrow = t.Receiver(wide=False)
    assert four.profiles == (0, 2) and narrow.profiles == (0, 2, 3, 6)
    assert t.Receiver().profiles == (0, 2, 3, 5, 6)
    assert t.Receiver(eight_levels=False, wide=True).profiles == (0, 2)
    for profile in PROFILES:
        head, codec, side, _ = voice_material(profile, 8, rng)
        segs = t.voice_transmission(head, codec, side)
        for receiver in (four, narrow):
            events = run_receiver(segs, receiver)
            heads = [e["head"] for e in of_type(events, "head")]
            assert heads == [head, head]
            if profile in receiver.profiles:
                assert [e["codec"] for e in of_type(events, "voice")] == codec
                assert not of_type(events, "ignored")
                assert events[-1] == {"type": "end", "head": head}
            else:
                assert not of_type(events, "voice")
                assert of_type(events, "ignored") == [
                    {"type": "ignored", "reason": "profile", "value": profile}] * 2
    # Late entry into a profile the receiver cannot read: nothing.
    head, codec, side, _ = voice_material(6, 8, rng)
    segs = t.voice_transmission(head, codec, side)
    assert run_receiver(segs[3:-1], t.Receiver(eight_levels=False)) == []


def test_unknown_version_and_kind():
    rng = random.Random(87)
    payloads = [random_bytes(rng, 17) for _ in range(3)]
    # §5.2: a transmission whose version the receiver does not know is
    # ignored.
    head = make_head(version=4, kind=9, profile=0, count=3)
    events = run_receiver(t.data_transmission(head, payloads))
    assert events == [{"type": "ignored", "reason": "version", "value": 4}] * 3
    # §7.2, §12.1 rule 1: the payload of an unknown kind is ignored; the
    # head and the END frame are read.
    for kind in (0, 14, 15):
        head = make_head(kind=kind, profile=0, count=3)
        events = run_receiver(t.data_transmission(head, payloads))
        assert [e["type"] for e in events] == ["head", "ignored", "head", "ignored", "end"]
        assert events[1] == {"type": "ignored", "reason": "kind", "value": kind}
    # The next transmission is taken as usual.
    receiver = t.Receiver()
    run_receiver(t.data_transmission(make_head(version=4, kind=9, count=3), payloads), receiver)
    head = make_head(kind=9, profile=0, count=3)
    events = run_receiver(t.data_transmission(head, payloads), receiver)
    assert [e["payload"] for e in of_type(events, "data")] == payloads


# ---------------------------------------------------------------------------

def main():
    tests = sorted((name, obj) for name, obj in globals().items()
                   if name.startswith("test_") and callable(obj))
    failed = 0
    for name, func in tests:
        try:
            func()
        except Exception as exc:                 # noqa: BLE001
            failed += 1
            print("FAIL %s: %s: %s" % (name, type(exc).__name__, exc))
        else:
            print("ok   %s" % name)
    print("%d tests, %d failed" % (len(tests), failed))
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

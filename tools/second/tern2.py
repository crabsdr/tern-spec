# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Dirk Reich (DO1XX)
"""tern2: second implementation of the Tern frame level (bits <-> symbols).

Written from SPEC.md (Tern 1.0 candidate, 2026-12-18) alone, without the
reference library. Scope: symbol mapping with four and eight levels,
preamble, switch frame, sync words, channel coding (tail, convolutional
code, rate matching, interleaving, spreading over four frames, whitening),
CRCs, callsigns, head, voice, side channel blocks, data frames, end frame,
the sequence of a transmission, and a frame level receiver with a Viterbi
decoder. No modem, no codecs, no services.

Conventions:
  bits     lists of ints 0/1 in the order of transmission
  symbols  lists of ints: {-3, -1, +1, +3} in a frame of four levels,
           {-7, -5, ..., +5, +7} in a frame of eight levels. The unit of
           the two alphabets is not the same frequency (§2.1).
  width    "narrow" or "wide"
  levels   4 or 8
  n        payload bits of a frame (§3.1): 352, 736, 528 or 1104

Stage names are those of §4.1: info, info_tail, coded, matched,
interleaved, air, whitened, symbols. "symbols" is stage 7, the payload
without the sync word; "frame" is the sync word followed by stage 7, which
is what a test vector of §13.6 holds under the name `symbols`.

NOTES.md lists the places where SPEC.md 1.0 leaves a choice. None of them
concerns the bits of a frame, so OPTIONS is empty.
"""

# ---------------------------------------------------------------------------
# Switchable readings of SPEC.md
# ---------------------------------------------------------------------------

# The seven readings of the 0.6 text (dibit_first, conv_taps, interleave,
# whiten_offset, wide_end_rate, switch_first, spread_fill) are decided by
# the 1.0 text (NOTES.md part B). The dict is kept for callers that read it.
OPTIONS = {}

# ---------------------------------------------------------------------------
# Constants of SPEC.md
# ---------------------------------------------------------------------------

WIDTHS = ("narrow", "wide")                         # §1.4
LEVELS = (4, 8)                                      # §2.1
BITS_PER_SYMBOL = {4: 2, 8: 3}                       # §2.1
SYMBOL_UNIT_HZ = {4: 800, 8: 390}                    # §2.1: symbol +1, narrow
FRAME_SYMBOLS = {"narrow": 192, "wide": 384}         # §2.1
SYNC_SYMBOLS = 16                                    # §3.1
PAYLOAD_SYMBOLS = {"narrow": 176, "wide": 368}       # §3.1
PAYLOAD_BITS = {                                     # §3.1, keyed (width, levels)
    ("narrow", 4): 352, ("wide", 4): 736,
    ("narrow", 8): 528, ("wide", 8): 1104,
}
TAIL_BITS = 8                                        # §4 step 1
QPP = {                                              # §4 step 4, n: (f1, f2)
    352: (139, 176), 736: (65, 368), 528: (59, 264), 1104: (97, 552),
}
SPREAD_FRAMES = 4                                    # §4 step 5
PREAMBLE_FRAMES = 2                                  # §2.2: 80 ms, in units of 40 ms
PREAMBLE_SYMBOLS = 384                               # §2.2: 80 ms at 4800 baud
SWITCH_SYMBOLS = 384                                 # §2.2: 40 ms at 9600 baud

GENERATORS = {                                       # §4 step 2, octal
    2: (0o561, 0o753),
    3: (0o557, 0o663, 0o711),
}

SYNC_WORDS = {                                       # §3.2
    "HEAD": 0x88F9,
    "VOICE_L12": 0x894F,
    "DATA": 0x93D4,
    "END": 0xA19D,
    "VOICE_O12": 0xC68B,
    "DATA_FAST": 0x87B2,
    "DATA_LONG": 0xF8A1,
    "VOICE_Q12": 0xCB70,
    "VOICE_Q25": 0xC725,
    "VOICE_P12": 0xF12C,
}
# §3.2: words of the withdrawn profiles 4 and 1; never sent, never taken.
WITHDRAWN_SYNC_WORDS = (0xDA8C, 0xF4C8)

# K of §4.1: information bits per frame type, without the 8 tail bits.
FRAME_INFO_BITS = {
    "HEAD": 160,
    "END": 160,
    "VOICE_L12": 72,
    "VOICE_O12": 296,
    "VOICE_P12": 336,
    "VOICE_Q12": 416,
    "VOICE_Q25": 656,
    "DATA": 160,
    "DATA_FAST": 280,
    "DATA_LONG": 96,
}

# Widths in which a frame type is sent; the first is the default.
# §3.2: "The END word is used in both channel widths, the HEAD word in
# narrow frames only; the word of Q25 appears in wide frames only."
FRAME_WIDTHS = {
    "HEAD": ("narrow",),
    "END": ("narrow", "wide"),
    "VOICE_L12": ("narrow",),
    "VOICE_O12": ("narrow",),
    "VOICE_P12": ("narrow",),
    "VOICE_Q12": ("narrow",),
    "VOICE_Q25": ("wide",),
    "DATA": ("narrow",),
    "DATA_FAST": ("narrow",),
    "DATA_LONG": ("narrow",),
}

FRAME_LEVELS = {                                     # §2.1, §3.2
    "HEAD": 4, "END": 4, "DATA": 4, "DATA_FAST": 4, "DATA_LONG": 4,
    "VOICE_L12": 4, "VOICE_O12": 4,
    "VOICE_P12": 8, "VOICE_Q12": 8, "VOICE_Q25": 8,
}

SPREAD_TYPES = ("VOICE_L12", "DATA_LONG")            # §4 step 5

VERSION = 3                                          # §5.2
KIND_VOICE = 1                                       # §8.1
KINDS = tuple(range(1, 14))                          # §8.1: 1 ... 13 assigned

VOICE_TYPE = {                                       # §6, profile number -> frame type
    0: "VOICE_L12", 2: "VOICE_O12", 3: "VOICE_Q12", 5: "VOICE_Q25",
    6: "VOICE_P12",
}
VOICE_PROFILE = {v: k for k, v in VOICE_TYPE.items()}    # §6, frame type -> number
VOICE_NAME = {0: "L12", 2: "O12", 3: "Q12", 5: "Q25", 6: "P12"}      # §6
WITHDRAWN_PROFILES = (1, 4)                          # §6: were C12 and O25
VOICE_CODEC_BYTES = {0: 8, 2: 35, 3: 50, 5: 80, 6: 40}   # §6: 64, 280, 400, 640, 320 bits
VOICE_WIDTH = {p: FRAME_WIDTHS[t][0] for p, t in VOICE_TYPE.items()}   # §6
VOICE_LEVELS = {p: FRAME_LEVELS[t] for p, t in VOICE_TYPE.items()}     # §6

DATA_TYPE = {0: "DATA", 1: "DATA_FAST", 2: "DATA_LONG"}  # §5.2 profile, §5.4
DATA_FORMAT = {v: k for k, v in DATA_TYPE.items()}      # §5.4, frame type -> format
DATA_PAYLOAD_BYTES = {0: 17, 1: 32, 2: 9}            # §5.4

SIDE_BLOCK_BYTES = 18                                # §5.3
SIDE_CONTENT_BYTES = 15                              # §5.3
SIDE_TEXT_BYTES = 13                                 # §5.3: text bytes of a segment
SIDE_TEXT_MAX = 208                                  # §5.3: 16 segments

CALL_ALPHABET = " ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-/."   # §5.1
CALL_LIMIT = 40 ** 9                                 # §5.1
ADDR_EVERYONE = 0xFFFFFFFFFFFF                       # §5.1

HEAD_FIELDS = (                                      # §5.2, in order
    ("src", 48), ("dst", 48), ("version", 4), ("kind", 4), ("profile", 4),
    ("flags", 8), ("number", 8), ("count", 8), ("quality", 8),
    ("capabilities", 4),
)
HEAD_BYTES = 20                                      # §5.2: 18 + CRC-16


# ---------------------------------------------------------------------------
# Checksums (§4.2, §9.8)
# ---------------------------------------------------------------------------

def crc16(data):
    """CRC-16/CCITT-FALSE (§4.2): polynomial 0x1021, start 0xFFFF, not
    reflected, no final XOR."""
    crc = 0xFFFF
    for byte in bytes(data):
        crc ^= byte << 8
        for _ in range(8):
            if crc & 0x8000:
                crc = ((crc << 1) ^ 0x1021) & 0xFFFF
            else:
                crc = (crc << 1) & 0xFFFF
    return crc


def crc8(data):
    """CRC-8 (§4.2): polynomial x^8 + x^4 + x + 1 (0x13), start 0xFF, not
    reflected, no final XOR."""
    crc = 0xFF
    for byte in bytes(data):
        crc ^= byte
        for _ in range(8):
            if crc & 0x80:
                crc = ((crc << 1) ^ 0x13) & 0xFF
            else:
                crc = (crc << 1) & 0xFF
    return crc


def crc32(data):
    """CRC-32 of IEEE 802.3 (§9.8): reflected, start and final XOR
    0xFFFFFFFF."""
    crc = 0xFFFFFFFF
    for byte in bytes(data):
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0xEDB88320
            else:
                crc >>= 1
    return crc ^ 0xFFFFFFFF


# ---------------------------------------------------------------------------
# Bits, bytes, symbols (§2.1)
# ---------------------------------------------------------------------------

def bytes_to_bits(data):
    """Bytes -> bits, most significant bit of every byte first (§1.4)."""
    bits = []
    for byte in bytes(data):
        for shift in range(7, -1, -1):
            bits.append((byte >> shift) & 1)
    return bits


def bits_to_bytes(bits):
    """Bits -> bytes, most significant bit first; the count must be a
    multiple of 8."""
    if len(bits) % 8:
        raise ValueError("bit count %d is not a multiple of 8" % len(bits))
    out = bytearray()
    for i in range(0, len(bits), 8):
        byte = 0
        for bit in bits[i:i + 8]:
            byte = (byte << 1) | (bit & 1)
        out.append(byte)
    return bytes(out)


# §2.1: dibit (b1, b0) -> symbol and tribit (b2, b1, b0) -> symbol. Of the
# consecutive channel bits of a symbol the first is the sign bit.
_BITS_SYMBOL = {
    4: {(0, 1): 3, (0, 0): 1, (1, 0): -1, (1, 1): -3},
    8: {(0, 1, 0): 7, (0, 1, 1): 5, (0, 0, 1): 3, (0, 0, 0): 1,
        (1, 0, 0): -1, (1, 0, 1): -3, (1, 1, 1): -5, (1, 1, 0): -7},
}
_SYMBOL_BITS = {levels: {v: k for k, v in table.items()}
                for levels, table in _BITS_SYMBOL.items()}


def _check_levels(levels):
    if levels not in BITS_PER_SYMBOL:
        raise ValueError("levels must be 4 or 8, got %r" % (levels,))


def bits_to_symbols(bits, levels=4):
    """Channel bits -> symbols: pairs (b1, b0) with four levels, threes
    (b2, b1, b0) with eight (§2.1, §4.1 stage 7)."""
    _check_levels(levels)
    step = BITS_PER_SYMBOL[levels]
    if len(bits) % step:
        raise ValueError("%d bits are not a multiple of %d" % (len(bits), step))
    table = _BITS_SYMBOL[levels]
    return [table[tuple(bits[i:i + step])] for i in range(0, len(bits), step)]


def symbols_to_bits(symbols, levels=4):
    """Symbols -> channel bits (hard decision, exact levels only)."""
    _check_levels(levels)
    table = _SYMBOL_BITS[levels]
    out = []
    for sym in symbols:
        out.extend(table[sym])
    return out


def _slice_symbol(value, levels):
    """Nearest level of the alphabet for any number."""
    top = levels - 1
    level = 2 * int(value // 2) + 1
    return max(-top, min(top, level))


# ---------------------------------------------------------------------------
# Sync words, preamble, switch frame (§2.2, §3)
# ---------------------------------------------------------------------------

def sync_symbols(frame_type):
    """The 16 symbols of a sync word (§3.1): bit 1 -> +3 and bit 0 -> -3 in
    a frame of four levels, +7 and -7 in a frame of eight levels, the most
    significant bit of the word first."""
    word = SYNC_WORDS[frame_type]
    outer = FRAME_LEVELS[frame_type] - 1
    return [outer if (word >> shift) & 1 else -outer for shift in range(15, -1, -1)]


def preamble(frames=PREAMBLE_FRAMES):
    """+3, -3, +3, ... of the four-level alphabet at the narrow rate (§2.2):
    80 ms (384 symbols), or longer in steps of 40 ms (192 symbols)."""
    if int(frames) != frames or frames < PREAMBLE_FRAMES:
        raise ValueError("a preamble has %d or more whole frame lengths" % PREAMBLE_FRAMES)
    return [3 if i % 2 == 0 else -3
            for i in range(int(frames) * FRAME_SYMBOLS["narrow"])]


def switch_frame():
    """384 symbols +3, -3, ... of the four-level alphabet at the wide rate,
    beginning with +3 and ending with -3 (§2.2)."""
    return [3 if i % 2 == 0 else -3 for i in range(SWITCH_SYMBOLS)]


# ---------------------------------------------------------------------------
# Callsigns and addresses (§5.1)
# ---------------------------------------------------------------------------

def call_encode(call):
    """Callsign -> 48 bit value (§5.1): base 40, the first character is the
    least significant digit; small letters are sent as capitals.

    Not in SPEC.md, a notation of this module: the texts "@ALL",
    "@G<number>" and "@#<12 hex digits>" stand for the addresses of §5.1 so
    that call_decode can be turned round."""
    if call.startswith("@"):
        if call == "@ALL":
            return ADDR_EVERYONE
        if call.startswith("@G"):
            group = int(call[2:])
            if not 1 <= group <= 65534:
                raise ValueError("group out of range")
            return 0xFFFF00000000 | group
        if call.startswith("@#"):
            value = int(call[2:], 16)
            if not CALL_LIMIT <= value <= ADDR_EVERYONE:
                raise ValueError("address out of range")
            return value
        raise ValueError("unknown address text %r" % call)
    if len(call) > 9:
        raise ValueError("callsign longer than 9 characters")
    value = 0
    for char in reversed(call.upper()):
        index = CALL_ALPHABET.find(char)
        if index < 0:
            raise ValueError("character %r is not in the base-40 alphabet" % char)
        value = value * 40 + index
    return value


def call_decode(value):
    """48 bit value -> callsign. Trailing spaces (zero digits) are not
    returned. Addresses (values >= 40^9) come back as "@ALL", "@G<n>" or
    "@#<hex>" (a notation of this module, not of SPEC.md)."""
    if not 0 <= value <= ADDR_EVERYONE:
        raise ValueError("value does not fit 48 bits")
    if value >= CALL_LIMIT:
        if value == ADDR_EVERYONE:
            return "@ALL"
        if (value >> 16) == 0xFFFF0000 and 1 <= (value & 0xFFFF) <= 65534:
            return "@G%d" % (value & 0xFFFF)
        return "@#%012X" % value
    chars = []
    while value:
        chars.append(CALL_ALPHABET[value % 40])
        value //= 40
    return "".join(chars)


# ---------------------------------------------------------------------------
# Head (§5.2) and end frame (§5.5)
# ---------------------------------------------------------------------------

def head_pack(head):
    """Head dict -> 20 bytes (§5.2): 144 bits of fields in the order of the
    table, each most significant bit first, then the CRC-16 over these 18
    bytes, high byte first."""
    value = 0
    for name, bits in HEAD_FIELDS:
        field = int(head[name])
        if not 0 <= field < (1 << bits):
            raise ValueError("head field %s does not fit %d bits" % (name, bits))
        value = (value << bits) | field
    body = value.to_bytes(18, "big")
    return body + crc16(body).to_bytes(2, "big")


def head_unpack(data):
    """20 bytes -> head dict, or None when the CRC-16 fails."""
    data = bytes(data)
    if len(data) != HEAD_BYTES:
        return None
    if crc16(data[:18]) != int.from_bytes(data[18:], "big"):
        return None
    value = int.from_bytes(data[:18], "big")
    head = {}
    shift = 144
    for name, bits in HEAD_FIELDS:
        shift -= bits
        head[name] = (value >> shift) & ((1 << bits) - 1)
    return head


# ---------------------------------------------------------------------------
# Voice frame (§5.3)
# ---------------------------------------------------------------------------

def _check_profile(profile):
    if profile in WITHDRAWN_PROFILES:
        raise ValueError("voice profile %d is withdrawn (§6)" % profile)
    if profile not in VOICE_CODEC_BYTES:
        raise ValueError("unknown voice profile %r" % (profile,))


def voice_pack(profile, side, codec):
    """Information field of a voice frame without the tail (§5.3): side
    channel byte, codec payload, and the CRC-8 over both (not in the
    profile L12)."""
    _check_profile(profile)
    codec = bytes(codec)
    if len(codec) != VOICE_CODEC_BYTES[profile]:
        raise ValueError("profile %d takes %d codec bytes, got %d"
                         % (profile, VOICE_CODEC_BYTES[profile], len(codec)))
    if not 0 <= side <= 255:
        raise ValueError("side channel byte out of range")
    body = bytes([side]) + codec
    if profile != 0:
        body += bytes([crc8(body)])
    return body


def voice_unpack(profile, data):
    """Information field -> (side, codec, ok). ok is the CRC-8 result and
    always True in the profile L12, which has no checksum."""
    _check_profile(profile)
    data = bytes(data)
    size = VOICE_CODEC_BYTES[profile]
    want = 1 + size + (0 if profile == 0 else 1)
    if len(data) != want:
        raise ValueError("profile %d has %d bytes, got %d" % (profile, want, len(data)))
    side = data[0]
    codec = data[1:1 + size]
    ok = True if profile == 0 else crc8(data[:1 + size]) == data[1 + size]
    return side, codec, ok


# ---------------------------------------------------------------------------
# Side channel blocks (§5.3)
# ---------------------------------------------------------------------------

def side_block(block_type, content):
    """Type (1), content (15), CRC-16 over these 16 bytes: 18 bytes."""
    content = bytes(content)
    if len(content) != SIDE_CONTENT_BYTES:
        raise ValueError("side channel content must be 15 bytes")
    if not 0 <= block_type <= 255:
        raise ValueError("block type out of range")
    body = bytes([block_type]) + content
    return body + crc16(body).to_bytes(2, "big")


def side_block_ok(block):
    """True when the 18 bytes are a block with a good CRC-16."""
    block = bytes(block)
    if len(block) != SIDE_BLOCK_BYTES:
        return False
    return crc16(block[:16]) == int.from_bytes(block[16:], "big")


def side_head_content(head):
    """Block type 0: src (6), dst (6), version*16 + kind, flags, number."""
    return (int(head["src"]).to_bytes(6, "big")
            + int(head["dst"]).to_bytes(6, "big")
            + bytes([((head["version"] & 15) << 4) | (head["kind"] & 15),
                     head["flags"] & 255, head["number"] & 255]))


def side_text_content(text_number, segment, total_length, chunk):
    """Block type 1: text number*16 + segment, total length in bytes, 13
    bytes of text, zero padded. Segment s carries the bytes 13*s to
    13*s + 12 of the text; a text has at most 208 bytes."""
    chunk = bytes(chunk)
    if len(chunk) > SIDE_TEXT_BYTES:
        raise ValueError("a text segment has at most 13 bytes")
    if not (0 <= text_number <= 15 and 0 <= segment <= 15):
        raise ValueError("text number and segment have 4 bits each")
    if not 0 <= total_length <= SIDE_TEXT_MAX:
        raise ValueError("a text has at most 208 bytes")
    return (bytes([(text_number << 4) | segment, total_length])
            + chunk + bytes(SIDE_TEXT_BYTES - len(chunk)))


def side_text_blocks(text_number, text):
    """All text blocks (18 bytes each) of one text, segment 0 first."""
    text = bytes(text)
    if len(text) > SIDE_TEXT_MAX:
        raise ValueError("a text has at most 208 bytes")
    return [side_block(1, side_text_content(text_number, s // SIDE_TEXT_BYTES, len(text),
                                            text[s:s + SIDE_TEXT_BYTES]))
            for s in range(0, len(text), SIDE_TEXT_BYTES)]


def side_via_content(entry, network, hops):
    """Block type 2: entry repeater (6), network name (8, ASCII, zero
    padded), hops (1)."""
    name = network.encode("ascii")
    if len(name) > 8:
        raise ValueError("network name longer than 8 bytes")
    if not 0 <= hops <= 255:
        raise ValueError("hops out of range")
    return int(entry).to_bytes(6, "big") + name + bytes(8 - len(name)) + bytes([hops])


def side_parse(block_type, content):
    """Content of a block -> dict, or None for what a receiver drops
    (§5.3, §12.1): a block of an unknown type and a text block with a
    total length of more than 208 bytes."""
    content = bytes(content)
    if len(content) != SIDE_CONTENT_BYTES:
        return None
    if block_type == 0:
        return {"block": "head",
                "src": int.from_bytes(content[0:6], "big"),
                "dst": int.from_bytes(content[6:12], "big"),
                "version": content[12] >> 4, "kind": content[12] & 15,
                "flags": content[13], "number": content[14]}
    if block_type == 1:
        if content[1] > SIDE_TEXT_MAX:
            return None
        return {"block": "text", "text_number": content[0] >> 4,
                "segment": content[0] & 15, "total_length": content[1],
                "chunk": content[2:]}
    if block_type == 2:
        return {"block": "via",
                "entry": int.from_bytes(content[0:6], "big"),
                "network": content[6:14].rstrip(b"\x00").decode("ascii", "replace"),
                "hops": content[14]}
    return None


def _side_text(text):
    """Text for the side channel as bytes; None for no text. A text of no
    bytes is no text (§5.3)."""
    if text is None:
        return None
    if isinstance(text, str):
        text = text.encode("utf-8")
    text = bytes(text)
    if len(text) > SIDE_TEXT_MAX:
        raise ValueError("a text has at most 208 bytes")
    return text or None


def _side_number(number):
    if not 0 <= number <= 15:
        raise ValueError("a text number has 4 bits")
    return number


def side_channel_bytes(head, voice_frames, text=None, text_number=0, via=None,
                       changes=()):
    """The side channel of a voice transmission (§5.3): one byte for each
    of `voice_frames` voice frames, block k in the bytes 18*k to 18*k + 17.
    The last block is cut off where the voice frames end.

    head     the head of the transmission; the head blocks repeat its src,
             dst, version, kind, flags and number as they are. A repeater
             passes the head with the `repeated` flag set (§10.3).
    text     bytes or str (sent as UTF-8), set before the first voice
             frame; None or empty for no text. text_number: 0 to 15.
    via      None, or (entry, network, hops) at a repeater that got the
             transmission from its network; entry is the 48-bit value or
             the callsign of the entry repeater.
    changes  (voice_frame, text, text_number) for a text that is set,
             changed or taken away (text None) at a voice frame of the
             transmission.

    Order of the blocks, by the sentences of §5.3:
      - block 0 is a head block;
      - while a text is set, a block is a head block when the two blocks
        before it were none, and a text block otherwise; the segments go
        out in rising order, and behind the last one segment 0 again;
      - without a text every block is a head block, except that with
        `via` every block 1, 4, 7, ... that follows a head block is a via
        block; while a text is set no via block is sent;
      - a change counts from the next block that begins: here the first
        block whose first voice frame is at or after the voice frame of
        the change. A text with another number begins with segment 0; a
        text with the same number has grown and goes on with the segment
        behind the one sent last, or with segment 0 where there is none."""
    if voice_frames < 0:
        raise ValueError("negative number of voice frames")
    current = _side_text(text)
    number = _side_number(text_number)
    waiting = sorted(((int(frame), new_text, new_number)
                      for frame, new_text, new_number in changes),
                     key=lambda change: change[0])
    head_block = side_block(0, side_head_content(head))
    via_block = None
    if via is not None:
        entry, network, hops = via
        if isinstance(entry, str):
            entry = call_encode(entry)
        via_block = side_block(2, side_via_content(entry, network, hops))
    out = bytearray()
    due = 0                 # segment of the next text block
    types = []              # types of the blocks so far: 0, 1 or 2
    for index in range(-(-voice_frames // SIDE_BLOCK_BYTES)):
        while waiting and waiting[0][0] <= SIDE_BLOCK_BYTES * index:
            _, new_text, new_number = waiting.pop(0)
            new_text = _side_text(new_text)
            if new_text is None:
                current = None
            elif current is not None and new_number == number:
                current = new_text
            else:
                current = new_text
                number = _side_number(new_number)
                due = 0
        if (index > 0 and current is not None
                and 0 in types[-2:]):
            segments = -(-len(current) // SIDE_TEXT_BYTES)
            segment = due if due < segments else 0
            due = segment + 1
            first = SIDE_TEXT_BYTES * segment
            out += side_block(1, side_text_content(
                number, segment, len(current), current[first:first + SIDE_TEXT_BYTES]))
            types.append(1)
        elif (index > 0 and current is None and via_block is not None
                and index % 3 == 1 and types[-1] == 0):
            out += via_block
            types.append(2)
        else:
            out += head_block
            types.append(0)
    return bytes(out[:voice_frames])


# ---------------------------------------------------------------------------
# Data frames (§5.4)
# ---------------------------------------------------------------------------

def data_pack(fmt, block, payload):
    """Block number (1), payload, CRC-16 over both."""
    if fmt not in DATA_PAYLOAD_BYTES:
        raise ValueError("unknown data format %r" % (fmt,))
    payload = bytes(payload)
    if len(payload) != DATA_PAYLOAD_BYTES[fmt]:
        raise ValueError("format %d takes %d payload bytes, got %d"
                         % (fmt, DATA_PAYLOAD_BYTES[fmt], len(payload)))
    if not 0 <= block <= 255:
        raise ValueError("block number out of range")
    body = bytes([block]) + payload
    return body + crc16(body).to_bytes(2, "big")


def data_unpack(fmt, data):
    """Information field -> (block, payload), or None when the CRC-16
    fails."""
    if fmt not in DATA_PAYLOAD_BYTES:
        raise ValueError("unknown data format %r" % (fmt,))
    data = bytes(data)
    size = DATA_PAYLOAD_BYTES[fmt]
    if len(data) != size + 3:
        return None
    if crc16(data[:size + 1]) != int.from_bytes(data[size + 1:], "big"):
        return None
    return data[0], data[1:size + 1]


def data_split(fmt, data):
    """Bytes -> payloads of the blocks of one transmission; the last block
    is zero padded (§5.4). At most 255 blocks."""
    if fmt not in DATA_PAYLOAD_BYTES:
        raise ValueError("unknown data format %r" % (fmt,))
    data = bytes(data)
    size = DATA_PAYLOAD_BYTES[fmt]
    if len(data) > 255 * size:
        raise ValueError("format %d carries at most %d bytes" % (fmt, 255 * size))
    return [data[i:i + size] + bytes(size - len(data[i:i + size]))
            for i in range(0, len(data), size)]


# ---------------------------------------------------------------------------
# Channel coding (§4)
# ---------------------------------------------------------------------------

def pn9(n):
    """First n bits of the whitening sequence x^9 + x^5 + 1 (§4 step 6):
    register 0x1FF, output = bit 0, new bit = bit 0 XOR bit 5 shifted in at
    bit 8."""
    reg = 0x1FF
    out = []
    for _ in range(n):
        out.append(reg & 1)
        new = (reg ^ (reg >> 5)) & 1
        reg = (reg >> 1) | (new << 8)
    return out


def payload_bits(frame_type, width=None):
    """n of §3.1 for a frame type; width None is the first width of the
    type."""
    return PAYLOAD_BITS[(_frame_width(frame_type, width), FRAME_LEVELS[frame_type])]


def mother_rate(n_info_bits, n):
    """2 or 3: denominator of the mother code (§4 step 2) of a frame with
    n_info_bits information bits (K, tail not counted) and n payload
    bits: rate 1/3 when 9 * (K + 8) <= 4 * n."""
    return 3 if 9 * (n_info_bits + TAIL_BITS) <= 4 * n else 2


def _parity(value):
    return bin(value).count("1") & 1


def conv_encode(info_bits, rate):
    """Appends the 8 tail bits and encodes with the K = 9 mother code of
    the given rate (2 or 3). §4 step 2: the input bit is shifted in at bit
    0 of a register of 9 bits, an output bit is the parity of the register
    masked with a generator, output bits in generator order."""
    masks = GENERATORS[rate]
    reg = 0
    out = []
    for bit in list(info_bits) + [0] * TAIL_BITS:
        reg = ((reg << 1) | (bit & 1)) & 0x1FF
        for mask in masks:
            out.append(_parity(reg & mask))
    return out


def _punctured(i, dropped, total):
    """True when coded bit i (from 0) is dropped: floor((i+1)*D/N) differs
    from floor(i*D/N) (§4 step 3)."""
    return ((i + 1) * dropped) // total != (i * dropped) // total


def rate_match(coded, n):
    """N coded bits -> n bits (§4 step 3): even puncturing when N > n,
    the first n - N bits again at the end when N < n."""
    coded = list(coded)
    total = len(coded)
    if total > n:
        dropped = total - n
        return [bit for i, bit in enumerate(coded)
                if not _punctured(i, dropped, total)]
    if n - total > total:
        raise ValueError("n - N > N does not occur (§4 step 3)")
    return coded + coded[:n - total]


def _rate_dematch(soft, total):
    """n soft values -> N: zeros at punctured places, repeated places
    added (§4, "Soft bits at the receiver")."""
    n = len(soft)
    if total > n:
        dropped = total - n
        out = []
        j = 0
        for i in range(total):
            if _punctured(i, dropped, total):
                out.append(0)
            else:
                out.append(soft[j])
                j += 1
        return out
    out = list(soft[:total])
    for i in range(n - total):
        out[i] += soft[total + i]
    return out


def qpp(n):
    """The permutation pi of §4 step 4 for n payload bits."""
    if n not in QPP:
        raise ValueError("no interleaver for %d bits" % n)
    f1, f2 = QPP[n]
    return [(f1 * i + f2 * i * i) % n for i in range(n)]


def interleave(bits):
    """QPP interleaver over n = len(bits): out[pi(i)] = in[i]."""
    perm = qpp(len(bits))
    out = [0] * len(bits)
    for i, value in enumerate(bits):
        out[perm[i]] = value
    return out


def deinterleave(values):
    """Inverse of interleave(): out[i] = in[pi(i)]."""
    perm = qpp(len(values))
    return [values[perm[i]] for i in range(len(values))]


def whiten(bits):
    """XOR with PN9, started anew at the first channel bit of every frame
    (§4 step 6). The function is its own inverse."""
    return [bit ^ pn for bit, pn in zip(bits, pn9(len(bits)))]


def spread(frames):
    """Spreading over four frames (§4 step 5).

    frames: the interleaved bit lists (stage 4) of the K consecutive
    spread frames of one transmission. Returns the K + 3 bit lists of
    stage 5 (air): bit i of frame k is at position i of output frame
    k + (i mod 4); positions that no frame fills carry 0. An empty list
    stays empty."""
    count = len(frames)
    if count == 0:
        return []
    n = len(frames[0])
    for frame in frames:
        if len(frame) != n:
            raise ValueError("spread frames differ in length")
    out = []
    for m in range(count + SPREAD_FRAMES - 1):
        air = []
        for i in range(n):
            k = m - (i % SPREAD_FRAMES)
            air.append(frames[k][i] if 0 <= k < count else 0)
        out.append(air)
    return out


def _frame_width(frame_type, width):
    if frame_type not in FRAME_INFO_BITS:
        raise ValueError("unknown frame type %r" % (frame_type,))
    allowed = FRAME_WIDTHS[frame_type]
    if width is None:
        return allowed[0]
    if width not in allowed:
        raise ValueError("%s is not sent %s" % (frame_type, width))
    return width


def _air_stages(frame_type, air):
    """Stages 5 to 7 of one frame on the air, and the frame with its sync
    word."""
    whitened = whiten(air)
    symbols = bits_to_symbols(whitened, FRAME_LEVELS[frame_type])
    return {
        "air": list(air),
        "whitened": whitened,
        "symbols": symbols,
        "frame": sync_symbols(frame_type) + symbols,
    }


def frame_stages(frame_type, info_bits, width=None):
    """The stages of §4.1 for one frame, as a dict by stage name.

    A frame that is not spread has all of them: info, info_tail, coded,
    matched, interleaved, air (equal to interleaved), whitened, symbols
    (stage 7, without the sync word), and "frame": the sync word followed
    by the symbols of stage 7.

    For VOICE_L12 and DATA_LONG the result ends with "interleaved": the
    stages 5 to 7 belong to the frames on the air and come from
    spread_stages()."""
    width = _frame_width(frame_type, width)
    info_bits = [bit & 1 for bit in info_bits]
    if len(info_bits) != FRAME_INFO_BITS[frame_type]:
        raise ValueError("%s has %d information bits, got %d"
                         % (frame_type, FRAME_INFO_BITS[frame_type], len(info_bits)))
    n = payload_bits(frame_type, width)
    coded = conv_encode(info_bits, mother_rate(len(info_bits), n))
    matched = rate_match(coded, n)
    stages = {
        "info": info_bits,
        "info_tail": info_bits + [0] * TAIL_BITS,
        "coded": coded,
        "matched": matched,
        "interleaved": interleave(matched),
    }
    if frame_type not in SPREAD_TYPES:
        stages.update(_air_stages(frame_type, stages["interleaved"]))
    return stages


def spread_stages(frame_type, info_bits_list):
    """The stages of the K consecutive frames of a spread type (VOICE_L12,
    DATA_LONG) in one transmission.

    Returns a dict: "frames" is the list of the K dicts of
    frame_stages() (stages 0 to 4 of each code word); "air", "whitened",
    "symbols" and "frame" are lists with one entry for each of the K + 3
    frames on the air (stages 5 to 7 and the frame with its sync word)."""
    if frame_type not in SPREAD_TYPES:
        raise ValueError("%s is not spread" % (frame_type,))
    frames = [frame_stages(frame_type, bits) for bits in info_bits_list]
    out = {"frames": frames, "air": [], "whitened": [], "symbols": [], "frame": []}
    for air in spread([f["interleaved"] for f in frames]):
        for name, value in _air_stages(frame_type, air).items():
            out[name].append(value)
    return out


# ---------------------------------------------------------------------------
# Whole transmissions (§7.1)
# ---------------------------------------------------------------------------

def _opening(head, preamble_frames):
    """Preamble and the two HEAD frames, bit for bit the same (§5.2)."""
    frame = frame_stages("HEAD", bytes_to_bits(head_pack(head)))["frame"]
    return [preamble(preamble_frames), frame, list(frame)]


def _end_frame(head, width, end_quality):
    """END frame: the content of the head, `quality` replaced where a
    later estimate is given (§5.5)."""
    end = dict(head)
    if end_quality is not None:
        end["quality"] = end_quality
    return frame_stages("END", bytes_to_bits(head_pack(end)), width)["frame"]


def _payload_frames(frame_type, fields):
    """Information fields (bytes) of consecutive frames of one type ->
    list of frames on the air (with sync word), spread where the type is
    spread."""
    infos = [bytes_to_bits(field) for field in fields]
    if frame_type in SPREAD_TYPES:
        return spread_stages(frame_type, infos)["frame"]
    return [frame_stages(frame_type, info)["frame"] for info in infos]


def voice_transmission(head, codec_frames, side_bytes=None, end_quality=None,
                       preamble_frames=PREAMBLE_FRAMES):
    """Preamble, HEAD, HEAD, [switch frame], VOICE frames, [3 more VOICE
    frames in the profile L12], END (§7.1). One list of symbols for each
    segment.

    head["kind"] must be 1 and head["profile"] a voice profile.
    side_bytes: one side channel byte for each voice frame; None gives
    the side channel of a station without text, side_channel_bytes(head,
    len(codec_frames)). The END frame
    repeats the head; end_quality replaces its `quality` (§5.5). The
    switch frame and the wide END frame are sent in the profile Q25 also
    when there is no voice frame (§2.2, §5.5)."""
    if head["kind"] != KIND_VOICE:
        raise ValueError("a voice transmission has kind 1 (§8.1)")
    profile = head["profile"]
    _check_profile(profile)
    codec_frames = list(codec_frames)
    if side_bytes is None:
        side_bytes = side_channel_bytes(head, len(codec_frames))
    if len(side_bytes) < len(codec_frames):
        raise ValueError("fewer side channel bytes than voice frames")
    width = VOICE_WIDTH[profile]
    segments = _opening(head, preamble_frames)
    if width == "wide":
        segments.append(switch_frame())
    fields = [voice_pack(profile, side_bytes[i], codec)
              for i, codec in enumerate(codec_frames)]
    segments.extend(_payload_frames(VOICE_TYPE[profile], fields))
    segments.append(_end_frame(head, width, end_quality))
    return segments


def data_transmission(head, payloads, blocks=None, end_quality=None,
                      preamble_frames=PREAMBLE_FRAMES):
    """Preamble, HEAD, HEAD, DATA frames of the format in head["profile"],
    [3 more frames for DATA long], END (§7.1). All narrow, four levels.

    payloads: one payload for each DATA frame. blocks: their block
    numbers; None numbers them from 0 (a repeat of single blocks carries
    the original numbers, §9.1 step 3). An empty list of payloads gives a
    transmission without payload frames; head["profile"] is then not
    looked at (§5.2: it may be an interval of presence)."""
    if head["kind"] == KIND_VOICE:
        raise ValueError("kind 1 carries VOICE frames (§8.1)")
    payloads = list(payloads)
    segments = _opening(head, preamble_frames)
    if payloads:
        fmt = head["profile"]
        if fmt not in DATA_TYPE:
            raise ValueError("head['profile'] is no data format: %r" % (fmt,))
        if blocks is None:
            blocks = range(len(payloads))
        blocks = list(blocks)
        if len(blocks) != len(payloads):
            raise ValueError("%d block numbers for %d payloads"
                             % (len(blocks), len(payloads)))
        if len(payloads) > 255:
            raise ValueError("more than 255 blocks")
        fields = [data_pack(fmt, block, payload)
                  for block, payload in zip(blocks, payloads)]
        segments.extend(_payload_frames(DATA_TYPE[fmt], fields))
    segments.append(_end_frame(head, "narrow", end_quality))
    return segments


# ---------------------------------------------------------------------------
# Decoder
# ---------------------------------------------------------------------------

_TRELLIS = {}


def _trellis(rate):
    """For every new state t (the last 8 input bits, newest = bit 0): the
    output patterns of the two branches that lead into it, from the
    predecessors t >> 1 and (t >> 1) | 0x80. A pattern has the first
    generator in its most significant bit."""
    if rate not in _TRELLIS:
        masks = GENERATORS[rate]
        from_low = []
        from_high = []
        for t in range(256):
            bit = t & 1
            for pred, table in ((t >> 1, from_low), ((t >> 1) | 0x80, from_high)):
                reg = (pred << 1) | bit
                pattern = 0
                for mask in masks:
                    pattern = (pattern << 1) | _parity(reg & mask)
                table.append(pattern)
        _TRELLIS[rate] = (from_low, from_high)
    return _TRELLIS[rate]


def _viterbi(soft, rate):
    """Viterbi decoder for the K = 9 codes. soft: one value per mother
    coded bit, positive = 1, 0 = no information. The path starts and ends
    in state 0. Returns the decoded input bits including the tail."""
    steps = len(soft) // rate
    from_low, from_high = _trellis(rate)
    patterns = 1 << rate
    minus = -(1 << 40)
    metric = [minus] * 256
    metric[0] = 0
    decisions = []
    states = range(256)
    for step in range(steps):
        chunk = soft[step * rate:(step + 1) * rate]
        branch = []
        for pattern in range(patterns):
            total = 0
            for j in range(rate):
                if (pattern >> (rate - 1 - j)) & 1:
                    total += chunk[j]
                else:
                    total -= chunk[j]
            branch.append(total)
        new = [0] * 256
        decision = [0] * 256
        for t in states:
            pred = t >> 1
            low = metric[pred] + branch[from_low[t]]
            high = metric[pred | 0x80] + branch[from_high[t]]
            if high > low:
                new[t] = high
                decision[t] = 1
            else:
                new[t] = low
        metric = new
        decisions.append(decision)
    bits = [0] * steps
    state = 0
    for step in range(steps - 1, -1, -1):
        bits[step] = state & 1
        state = (state >> 1) | (decisions[step][state] << 7)
    return bits


def _decode_air(soft_air, n_info_bits):
    """De-whitened soft values of stage 5 for one code word (n values, in
    the order of the bits on the air) -> information bits."""
    n = len(soft_air)
    rate = mother_rate(n_info_bits, n)
    total = rate * (n_info_bits + TAIL_BITS)
    decoded = _viterbi(_rate_dematch(deinterleave(soft_air), total), rate)
    return decoded[:n_info_bits]


def _payload_soft(symbols, levels):
    """Payload symbols -> de-whitened soft bits +1 / -1 (positive = 1), in
    the order of the bits on the air."""
    hard = symbols_to_bits([_slice_symbol(s, levels) for s in symbols], levels)
    return [(1 if bit else -1) * (-1 if pn else 1)
            for bit, pn in zip(hard, pn9(len(hard)))]


def _check_payload(frame_type, symbols, width):
    width = _frame_width(frame_type, width)
    if len(symbols) != PAYLOAD_SYMBOLS[width]:
        raise ValueError("%s payload has %d symbols, got %d"
                         % (width, PAYLOAD_SYMBOLS[width], len(symbols)))
    return width


def decode_payload(symbols, frame_type, width=None):
    """Stage 7 of one frame that is not spread (176 symbols narrow, 368
    wide, without the sync word) -> information bits (stage 0)."""
    if frame_type in SPREAD_TYPES:
        raise ValueError("%s is spread: use decode_spread()" % (frame_type,))
    _check_payload(frame_type, symbols, width)
    soft = _payload_soft(symbols, FRAME_LEVELS[frame_type])
    return _decode_air(soft, FRAME_INFO_BITS[frame_type])


def _gather(air_frames, n):
    """Soft values of one code word out of four consecutive frames on the
    air (§4 step 5): position i comes from the frame (i mod 4) places
    after the first. A frame that is None gives zeros."""
    out = []
    for i in range(n):
        frame = air_frames[i % SPREAD_FRAMES]
        out.append(0 if frame is None else frame[i])
    return out


def decode_spread(frame_type, symbol_frames):
    """Stage 7 of the m + 3 consecutive frames on the air of a spread
    type (without sync words) -> list of the m information bit lists.

    An entry None is a frame that was not delivered (§4 step 5): it gives
    zeros to the three voice frames (DATA long frames) it carries a
    quarter of, and the one whose fourth frame it is is not decoded:
    the result has None in its place."""
    if frame_type not in SPREAD_TYPES:
        raise ValueError("%s is not spread" % (frame_type,))
    soft = []
    for symbols in symbol_frames:
        if symbols is None:
            soft.append(None)
            continue
        _check_payload(frame_type, symbols, None)
        soft.append(_payload_soft(symbols, FRAME_LEVELS[frame_type]))
    n = payload_bits(frame_type)
    out = []
    for k in range(len(soft) - SPREAD_FRAMES + 1):
        if soft[k + SPREAD_FRAMES - 1] is None:
            out.append(None)
        else:
            out.append(_decode_air(_gather(soft[k:k + SPREAD_FRAMES], n),
                                   FRAME_INFO_BITS[frame_type]))
    return out


class Receiver:
    """Frame level receiver.

    feed() takes one segment as voice_transmission() and
    data_transmission() return them (a preamble, a switch frame, or a
    frame with its sync word) and gives back a list of events:

      {"type": "head", "head": {...}}        a HEAD frame with a good CRC
      {"type": "end", "head": {...}}         an END frame with a good CRC
      {"type": "voice", "profile", "side", "codec", "ok"}
      {"type": "data", "format", "block", "payload"}
      {"type": "side_block", "block_type", "content"}
      {"type": "ignored", "reason": "version" | "kind" | "profile", "value"}

    Sync words (§3.2). A segment is taken as the output of the receive
    filter, one sample for each symbol. A lock needs a sync word with at
    most 1 wrong bit behind a preamble, and without a wrong bit and with
    a normalised correlation of 0.75 at late entry, in either polarity
    (§2.1). The first frame after a lock gives its events only when the
    sync word of the next segment is found; without one the lock is
    dropped. Once locked, a sync word is taken with at most 2 wrong
    bits, a normalised correlation of 0.45 and the polarity of the lock.
    A segment without a sync word behind a VOICE frame is decoded as a
    VOICE frame of the same profile, behind a DATA frame as a DATA frame
    of the same format, and counts as delivered. A frame of the format
    DATA that is decoded in this way and has a good CRC-16 is the END
    frame when its fields are those of the head decoded in this lock,
    `quality` aside; it is dropped when no head was decoded in this lock.
    Behind a HEAD frame nothing is decoded without a sync word. The END
    frame or the third segment in a row without a sync word ends the
    reception, and the third is not decoded.

    Frames spread over four frames are gathered; side channel blocks are
    put together. eight_levels and wide: what the receiver can receive
    (capability bits 3 and 1, §5.2); without them P12, Q12 and Q25 are
    unknown profiles (§7.2). The choices made where SPEC.md leaves the
    behaviour open are listed in NOTES.md part D."""

    LOST_AFTER = 3              # frames without sync that end a reception (§3.2, §5.5)
    UNBLOCK_AFTER = 3           # VOICE frames in a row behind an unknown profile (§7.2, §12)
    ERRORS_ARMED = 1            # wrong sync bits behind a preamble (§3.2)
    ERRORS_LATE = 0             # at late entry (§3.2)
    ERRORS_LOCKED = 2           # once locked (§3.2)
    CORRELATION_PREAMBLE = 0.7  # normalised correlation of the preamble (§3.2)
    CORRELATION_LATE = 0.75     # of a sync word at late entry (§3.2)
    CORRELATION_LOCKED = 0.45   # of a sync word once locked (§3.2)

    def __init__(self, eight_levels=True, wide=True):
        self.profiles = tuple(
            profile for profile in sorted(VOICE_TYPE)
            if (eight_levels or VOICE_LEVELS[profile] == 4)
            and ((wide and eight_levels) or VOICE_WIDTH[profile] == "narrow"))
        self.wide = bool(wide)
        self.reset()

    def reset(self):
        """Starts over: idle, no polarity, no frame held, no spread frames
        kept, no side channel bytes kept, no transmission being ignored."""
        self._voice_blocked = False  # §7.2: no VOICE frame to a codec
        self._run_type = None        # VOICE frames in a row of one profile
        self._run = 0
        self._preamble_level = 0.0   # amplitude of the last preamble, in Hz of the narrow width
        self._end_transmission()

    def _end_transmission(self):
        self._state = "idle"         # "idle", "armed" (preamble seen), "locked"
        self._polarity = 0           # 0 unknown, +1 as sent, -1 inverted
        self._misses = 0             # frame lengths in a row without a sync word
        self._pending = None         # first frame after a lock: (frame type, symbols)
        self._last_type = None       # type of the frame before, or "MISSED"
        self._head = None            # head decoded from a HEAD frame in this lock
        self._expected = None        # spread type by the head of this transmission (§5.2)
        self._head_wide = False      # that head has a wide profile
        self._ignore_data = False    # DATA frames behind an unknown kind or version
        self._spread_reset()
        self._side = []              # side channel bytes since the last new start

    def _spread_reset(self):
        self._spread_type = None
        self._spread = []            # the last de-whitened air frames or None
        self._spread_count = 0       # frame lengths since the run began

    # -- sync ---------------------------------------------------------------

    def _known_types(self, width):
        """Frame types whose sync word this receiver takes in a frame of
        the given width."""
        out = []
        for name in SYNC_WORDS:
            if width not in FRAME_WIDTHS[name]:
                continue
            if name in VOICE_PROFILE and VOICE_PROFILE[name] not in self.profiles:
                continue
            out.append(name)
        return out

    def _find_sync(self, symbols, width):
        """(frame type, polarity) of the sync word at the start of a
        segment, or (None, 0). The measures are those of §3.2: a bit is
        the sign of its sample against the mean of the 16 samples; the
        normalised correlation is the magnitude of the sum of the
        samples, each with the sign of its symbol in the pattern, divided
        by the sum of their magnitudes; the amplitude is the magnitude of
        that sum divided by 16."""
        samples = symbols[:SYNC_SYMBOLS]
        total = sum(abs(s) for s in samples)
        if total == 0:
            return None, 0
        mean = sum(samples) / float(SYNC_SYMBOLS)
        word = 0
        for sample in samples:
            word = (word << 1) | (1 if sample > mean else 0)
        if self._state == "locked":
            errors, polarities = self.ERRORS_LOCKED, (self._polarity,)
        elif self._state == "armed":
            errors, polarities = self.ERRORS_ARMED, (1, -1)
        else:
            errors, polarities = self.ERRORS_LATE, (1, -1)
        best = None
        for polarity in polarities:
            seen = word if polarity > 0 else word ^ 0xFFFF
            for name in self._known_types(width):
                pattern = SYNC_WORDS[name]
                distance = bin(seen ^ pattern).count("1")
                if distance > errors:
                    continue
                magnitude = abs(sum(
                    sample if (pattern >> (15 - i)) & 1 else -sample
                    for i, sample in enumerate(samples)))
                if self._state == "locked":
                    if magnitude < self.CORRELATION_LOCKED * total:
                        continue
                elif self._state == "armed":
                    amplitude = (magnitude / float(SYNC_SYMBOLS)
                                 * SYMBOL_UNIT_HZ[FRAME_LEVELS[name]])
                    if 2 * amplitude < self._preamble_level:
                        continue
                elif magnitude < self.CORRELATION_LATE * total:
                    continue
                if best is None or distance < best[2]:
                    best = (name, polarity, distance)
        if best is None:
            return None, 0
        return best[0], best[1]

    def _alternating(self, symbols):
        """Mean magnitude of a segment that is a preamble or a switch
        frame, else None: 32 or more symbols whose normalised correlation
        with the alternating pattern is 0.7 or more (§3.2)."""
        if len(symbols) < 32:
            return None
        total = sum(abs(s) for s in symbols)
        if total == 0:
            return None
        magnitude = abs(sum(s if i % 2 == 0 else -s for i, s in enumerate(symbols)))
        if magnitude < self.CORRELATION_PREAMBLE * total:
            return None
        return total / float(len(symbols))

    # -- side channel ---------------------------------------------------------

    def _side_byte(self, value):
        """Takes the side channel byte of the next voice frame (None when
        it is missing) and returns a block event when one is complete.
        §5.3: the last 18 bytes are checked as soon as there are 18 in a
        row and again with every further byte; the search begins anew
        behind a good block and behind a missing byte."""
        if value is None:
            self._side = []
            return []
        self._side.append(value)
        if len(self._side) < SIDE_BLOCK_BYTES:
            return []
        block = bytes(self._side)
        if side_block_ok(block):
            self._side = []
            return [{"type": "side_block", "block_type": block[0],
                     "content": block[1:16]}]
        del self._side[0]
        return []

    # -- frames ---------------------------------------------------------------

    def _voice_event(self, profile, info_bits):
        side, codec, ok = voice_unpack(profile, bits_to_bytes(info_bits))
        events = [{"type": "voice", "profile": profile, "side": side,
                   "codec": codec, "ok": ok}]
        # §5.3: the side channel byte of a frame whose checksum fails is
        # treated as missing.
        events.extend(self._side_byte(side if ok else None))
        return events

    def _data_event(self, fmt, info_bits):
        result = data_unpack(fmt, bits_to_bytes(info_bits))
        if result is None:
            return []
        return [{"type": "data", "format": fmt, "block": result[0],
                 "payload": result[1]}]

    def _spread_push(self, frame_type, soft):
        """Takes the next frame on the air of a spread type (soft is None
        for a frame that was not delivered) and decodes the code word
        that is complete with it. §7.2: decoding begins with the fourth
        frame in a row. §4 step 5: a frame that was missed gives zeros,
        and a code word whose fourth frame is not delivered is not
        decoded."""
        if self._spread_type != frame_type:
            self._spread_reset()
            self._spread_type = frame_type
        self._spread.append(soft)
        self._spread_count += 1
        if len(self._spread) > SPREAD_FRAMES:
            del self._spread[0]
        if self._spread_count < SPREAD_FRAMES:
            return []
        if soft is None:
            if frame_type in VOICE_PROFILE:
                return self._side_byte(None)
            return []
        info = _decode_air(_gather(self._spread, len(soft)),
                           FRAME_INFO_BITS[frame_type])
        if frame_type in VOICE_PROFILE:
            return self._voice_event(VOICE_PROFILE[frame_type], info)
        return self._data_event(DATA_FORMAT[frame_type], info)

    def _head_event(self, head):
        """A HEAD frame with a good CRC: what follows it is taken or
        ignored (§5.2, §7.2, §12.1 rule 1)."""
        self._voice_blocked = False
        self._ignore_data = False
        self._expected = None
        self._head_wide = False
        # The first voice frame behind a head carries the first byte of a
        # block (§5.3).
        self._side = []
        self._spread_reset()
        if head["version"] != VERSION:
            self._voice_blocked = True
            self._ignore_data = True
            return [{"type": "ignored", "reason": "version", "value": head["version"]}]
        events = [{"type": "head", "head": head}]
        kind, profile = head["kind"], head["profile"]
        if kind not in KINDS:
            self._voice_blocked = True
            self._ignore_data = True
            events.append({"type": "ignored", "reason": "kind", "value": kind})
        elif kind == KIND_VOICE:
            self._head_wide = VOICE_WIDTH.get(profile) == "wide"
            if profile not in self.profiles:
                self._voice_blocked = True
                events.append({"type": "ignored", "reason": "profile", "value": profile})
            elif VOICE_TYPE[profile] in SPREAD_TYPES:
                self._expected = VOICE_TYPE[profile]
        elif head["count"] > 0 and DATA_TYPE.get(profile) in SPREAD_TYPES:
            self._expected = DATA_TYPE[profile]
        return events

    def _voice_allowed(self, frame_type):
        """§7.2: behind a head with an unknown profile, VOICE frames are
        taken again with the third in a row of one profile, each behind a
        sync word that was found."""
        if self._run_type == frame_type:
            self._run += 1
        else:
            self._run_type = frame_type
            self._run = 1
        if not self._voice_blocked:
            return True
        if self._run < self.UNBLOCK_AFTER:
            return False
        self._voice_blocked = False
        self._spread_reset()
        self._side = []
        return True

    def _frame(self, frame_type, symbols, found):
        """Decodes one frame of the given type. found is False for a
        segment without a sync word that is decoded as a frame of the
        profile or format before it (§3.2)."""
        if self._polarity < 0:
            symbols = [-s for s in symbols]
        is_voice = frame_type in VOICE_PROFILE
        if is_voice:
            if found and not self._voice_allowed(frame_type):
                self._last_type = None
                return []
        else:
            self._run = 0
        soft = _payload_soft(symbols[SYNC_SYMBOLS:], FRAME_LEVELS[frame_type])

        if frame_type in SPREAD_TYPES:
            self._last_type = frame_type
            if not is_voice and self._ignore_data:
                return []
            return self._spread_push(frame_type, soft)

        self._spread_reset()
        info = _decode_air(soft, FRAME_INFO_BITS[frame_type])
        events = []
        if frame_type == "HEAD":
            head = head_unpack(bits_to_bytes(info))
            if head is not None:
                self._head = head
                events.extend(self._head_event(head))
            self._last_type = frame_type
        elif frame_type == "END":
            events.extend(self._end_event(head_unpack(bits_to_bytes(info))))
        elif is_voice:
            events.extend(self._voice_event(VOICE_PROFILE[frame_type], info))
            self._last_type = frame_type
        else:
            self._last_type = frame_type
            if not found and frame_type == "DATA":
                # §3.2: an END frame is coded as a frame of the format
                # DATA and has its CRC-16 over the same 18 bytes.
                head = head_unpack(bits_to_bytes(info))
                if head is not None:
                    if self._head is None:
                        return []               # MUST NOT be taken at all
                    if all(head[name] == self._head[name]
                           for name, _ in HEAD_FIELDS if name != "quality"):
                        return self._end_event(head)
            if not self._ignore_data:
                events.extend(self._data_event(DATA_FORMAT[frame_type], info))
        return events

    def _end_event(self, head):
        """An END frame; head is None when its CRC-16 fails. §3.2: the END
        frame ends the transmission."""
        events = []
        if head is not None:
            self._voice_blocked = False         # §7.2: the transmission is over
            if head["version"] != VERSION:
                events.append({"type": "ignored", "reason": "version",
                               "value": head["version"]})
            else:
                events.append({"type": "end", "head": head})
        self._end_transmission()
        return events

    def _sync_found(self, frame_type, polarity, symbols, width):
        """A segment whose sync word was found."""
        if self._state != "locked":
            # §3.2: the first frame after a lock is delivered only after
            # the sync word behind it has been found.
            self._state = "locked"
            self._polarity = polarity
            self._misses = 0
            self._pending = (frame_type, symbols)
            return []
        events = []
        self._misses = 0
        if self._pending is not None:
            first_type, first_symbols = self._pending
            self._pending = None
            events.extend(self._frame(first_type, first_symbols, True))
            if self._state != "locked":         # the first frame was an END frame
                return events + self.feed(symbols)
        events.extend(self._frame(frame_type, symbols, True))
        return events

    def _no_sync(self, symbols, width):
        """A frame length without a sync word this receiver takes;
        symbols is None for a segment it cannot read."""
        self._run = 0
        if self._state == "idle":
            return []
        if self._state == "armed":
            self._misses += 1
            if self._misses >= self.LOST_AFTER:
                self._end_transmission()
            return []
        if self._pending is not None:
            # §3.2: a lock whose first frame has no sync word behind it is
            # dropped. The segment is looked at again as a new entry.
            self._end_transmission()
            if symbols is not None:
                frame_type, polarity = self._find_sync(symbols, width)
                if frame_type is not None:
                    return self._sync_found(frame_type, polarity, symbols, width)
            return []
        self._misses += 1
        if self._misses >= self.LOST_AFTER:
            self._end_transmission()            # §3.2: the third is not decoded
            return []
        last = self._last_type
        if (symbols is not None and (last in VOICE_PROFILE or last in DATA_FORMAT)
                and width in FRAME_WIDTHS[last]):
            # §3.2: behind a VOICE frame a frame is there all the same; it
            # is decoded as a VOICE frame of the same profile and counts
            # as delivered. Behind a DATA frame of any format the same.
            return self._frame(last, symbols, False)
        if self._expected is not None and last in ("HEAD", "MISSED"):
            # Behind the second HEAD the first frame of a spread type was
            # missed: it gives zeros (§4 step 5).
            self._last_type = "MISSED"
            return self._spread_push(self._expected, None)
        return []

    def _pattern(self, length, level):
        """A preamble or a switch frame."""
        if self._state == "locked":
            if (self._pending is None and self._last_type == "HEAD"
                    and self._head_wide and length == SWITCH_SYMBOLS):
                self._misses += 1               # the switch frame has no sync word
                return []
            # A first frame without a sync word behind it (§3.2), or the
            # preamble of another transmission: the lock is dropped.
            self._end_transmission()
        self._state = "armed"                   # §3.2: the preamble arms the hunt
        self._misses = 0
        self._preamble_level = level * SYMBOL_UNIT_HZ[4]
        return []

    def feed(self, symbols):
        """One segment (a frame with its sync word, a preamble or a switch
        frame) -> list of events. The events of the first frame after a
        lock come with the segment behind it."""
        symbols = list(symbols)
        level = self._alternating(symbols)
        if level is not None:
            return self._pattern(len(symbols), level)
        if len(symbols) == FRAME_SYMBOLS["narrow"]:
            width = "narrow"
        elif len(symbols) == FRAME_SYMBOLS["wide"]:
            width = "wide"
        else:
            return []
        if width == "wide" and not self.wide:
            return self._no_sync(None, width)   # a frame length it cannot read
        frame_type, polarity = self._find_sync(symbols, width)
        if frame_type is None:
            return self._no_sync(symbols, width)
        return self._sync_found(frame_type, polarity, symbols, width)

"""HamText, Ragtime's text table 0 (docs/PROTOCOL.md, "Text coding"), in
Python: the same canonical Huffman code as core/src/text/HamText.cpp, so
the words on a board cost about five bits a character, as chat does.

Codes go complemented, so the rarest code (EMPTY) is all zeros and zero
padding reads as the end. Bytes outside printable ASCII go as ESC and the
raw byte, so any UTF-8 comes back exactly."""

from .bits import BitReader, BitWriter, Short
from .hamtext_table import PHRASES, SYMBOL_BITS

PRINTABLE = 95
FIRST_PHRASE = PRINTABLE
SYMBOL_COUNT = len(SYMBOL_BITS)
ESC = SYMBOL_COUNT - 2
EMPTY = SYMBOL_COUNT - 1


def _build():
    max_bits = max(SYMBOL_BITS)
    count = [0] * (max_bits + 2)
    for b in SYMBOL_BITS:
        count[b] += 1
    offset = [0] * (max_bits + 2)
    ordered = []
    for length in range(1, max_bits + 1):
        offset[length] = len(ordered)
        ordered += [s for s in range(SYMBOL_COUNT) if SYMBOL_BITS[s] == length]
    first = [0] * (max_bits + 2)
    code = [0] * SYMBOL_COUNT
    nxt = 0
    for length in range(1, max_bits + 1):
        if length > 1:
            nxt = (nxt + count[length - 1]) << 1
        first[length] = nxt
        for i in range(count[length]):
            s = ordered[offset[length] + i]
            code[s] = ~(nxt + i) & ((1 << length) - 1)
    by_length = sorted(range(len(PHRASES)), key=lambda k: -len(PHRASES[k]))
    return max_bits, count, offset, ordered, first, code, by_length


_MAX, _COUNT, _OFFSET, _SORTED, _FIRST, _CODE, _BY_LENGTH = _build()
_PHRASE_BYTES = [p.encode("ascii") for p in PHRASES]


def _symbols(data):
    i = 0
    while i < len(data):
        for k in _BY_LENGTH:
            p = _PHRASE_BYTES[k]
            if data.startswith(p, i):
                yield FIRST_PHRASE + k, None
                i += len(p)
                break
        else:
            c = data[i]
            yield (c - 0x20, None) if 0x20 <= c < 0x7F else (ESC, c)
            i += 1


def write(writer, text):
    """Codes `text` (str) into a BitWriter, without padding."""
    for s, raw in _symbols(text.encode("utf-8")):
        writer.put(_CODE[s], SYMBOL_BITS[s])
        if raw is not None:
            writer.put(raw, 8)


def bit_count(text):
    return sum(SYMBOL_BITS[s] + (8 if raw is not None else 0) for s, raw in _symbols(text.encode("utf-8")))


def encode(text):
    w = BitWriter()
    write(w, text)
    return w.to_bytes()


def read(reader, end_bit=None):
    """Text from a BitReader up to `end_bit` (default: the end), stopping
    at EMPTY or a code cut short, as HamText::decode does."""
    end = reader.end if end_bit is None else end_bit
    out = bytearray()
    while reader.at < end:
        value, symbol, at = 0, -1, reader.at
        for length in range(1, _MAX + 1):
            if at >= end:
                break
            value = (value << 1) | (1 - ((reader.data[at // 8] >> (7 - at % 8)) & 1))
            at += 1
            index = value - _FIRST[length]
            if 0 <= index < _COUNT[length]:
                symbol = _SORTED[_OFFSET[length] + index]
                break
        if symbol < 0 or symbol == EMPTY or (symbol == ESC and at + 8 > end):
            break
        reader.at = at
        if symbol == ESC:
            out.append(reader.get(8))
        elif symbol >= FIRST_PHRASE:
            out += _PHRASE_BYTES[symbol - FIRST_PHRASE]
        else:
            out.append(0x20 + symbol)
    reader.at = end
    return out.decode("utf-8", "replace")


def decode(data):
    try:
        return read(BitReader(data))
    except Short:
        return ""

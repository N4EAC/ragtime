"""Bits, most significant first, as Ragtime packs them; and the callsign
and locator packings Ragtime's records use (docs/PROTOCOL.md, "Fields")."""


class BitWriter:
    def __init__(self):
        self.bits = []

    def put(self, value, count):
        if value < 0 or value >= (1 << count):
            raise ValueError("%d doesn't fit in %d bits" % (value, count))
        for i in range(count - 1, -1, -1):
            self.bits.append((value >> i) & 1)

    def put_signed(self, value, count):
        """Two's complement in count bits."""
        lo, hi = -(1 << (count - 1)), (1 << (count - 1)) - 1
        if value < lo or value > hi:
            raise ValueError("%d doesn't fit in %d signed bits" % (value, count))
        self.put(value & ((1 << count) - 1), count)

    def put_bytes(self, data):
        for b in data:
            self.put(b, 8)

    def __len__(self):
        return len(self.bits)

    def to_bytes(self):
        """Zero padded to a whole byte."""
        out = bytearray((len(self.bits) + 7) // 8)
        for i, bit in enumerate(self.bits):
            if bit:
                out[i // 8] |= 0x80 >> (i % 8)
        return bytes(out)


class Short(ValueError):
    """The bits ran out."""


class BitReader:
    def __init__(self, data, start_bit=0):
        self.data = bytes(data)
        self.at = start_bit
        self.end = len(self.data) * 8

    def left(self):
        return self.end - self.at

    def get(self, count):
        if self.at + count > self.end:
            raise Short("wanted %d bits, %d left" % (count, self.left()))
        value = 0
        for _ in range(count):
            value = (value << 1) | ((self.data[self.at // 8] >> (7 - self.at % 8)) & 1)
            self.at += 1
        return value

    def get_signed(self, count):
        value = self.get(count)
        if value >= 1 << (count - 1):
            value -= 1 << count
        return value

    def get_bytes(self, n):
        return bytes(self.get(8) for _ in range(n))


# Callsigns: three characters to a 16-bit word, base 40, ended by a zero
# code (Fields.cpp, putCallsign).
_RADIX = 40


def _code(c):
    if "A" <= c <= "Z":
        return 1 + ord(c) - ord("A")
    if "0" <= c <= "9":
        return 27 + ord(c) - ord("0")
    return {"/": 37, "-": 38}.get(c, -1)


def _char(code):
    if 1 <= code <= 26:
        return chr(ord("A") + code - 1)
    if 27 <= code <= 36:
        return chr(ord("0") + code - 27)
    return {37: "/", 38: "-"}.get(code)


def normal_call(call):
    call = (call or "").upper()
    if not call or len(call) > 10 or any(_code(c) < 0 for c in call):
        return ""
    return call


def pack_call(call):
    call = normal_call(call)
    if not call:
        raise ValueError("not a callsign: %r" % (call,))
    codes = [_code(c) for c in call] + [0]
    while len(codes) % 3:
        codes.append(0)
    out = bytearray()
    for i in range(0, len(codes), 3):
        word = (codes[i] * _RADIX + codes[i + 1]) * _RADIX + codes[i + 2]
        out += bytes([word >> 8, word & 0xFF])
    return bytes(out)


def read_call(reader):
    """A packed callsign from a BitReader at a byte boundary or not."""
    call = ""
    while True:
        word = reader.get(16)
        if word >= _RADIX ** 3:
            raise ValueError("not a packed callsign")
        for code in (word // (_RADIX * _RADIX), (word // _RADIX) % _RADIX, word % _RADIX):
            if code == 0:
                if not call:
                    raise ValueError("an empty callsign")
                return call
            c = _char(code)
            if c is None:
                raise ValueError("not a packed callsign")
            call += c
        if len(call) > 10:
            raise ValueError("a callsign over 10 characters")


# Locators: four or six characters in a number below 32400 * 577 + 1, so
# 25 bits (Fields.cpp, packLocator). 0 is none.
LOCATOR_BITS = 25


def pack_locator(locator):
    if len(locator) not in (4, 6):
        return 0

    def letter(c, last):
        c = c.upper()
        return ord(c) - ord("A") if "A" <= c <= last else -1

    f1, f2 = letter(locator[0], "R"), letter(locator[1], "R")
    if f1 < 0 or f2 < 0 or not locator[2].isdigit() or not locator[3].isdigit():
        return 0
    square = ((f1 * 18 + f2) * 10 + int(locator[2])) * 10 + int(locator[3])
    sub = 0
    if len(locator) == 6:
        s1, s2 = letter(locator[4], "X"), letter(locator[5], "X")
        if s1 < 0 or s2 < 0:
            return 0
        sub = 1 + s1 * 24 + s2
    return square * 577 + sub + 1


def unpack_locator(packed):
    if packed == 0 or packed > 32400 * 577:
        return ""
    value = packed - 1
    sub, square = value % 577, value // 577
    d2 = square % 10
    square //= 10
    d1 = square % 10
    square //= 10
    out = chr(ord("A") + square // 18) + chr(ord("A") + square % 18) + str(d1) + str(d2)
    if sub:
        out += chr(ord("a") + (sub - 1) // 24) + chr(ord("a") + (sub - 1) % 24)
    return out

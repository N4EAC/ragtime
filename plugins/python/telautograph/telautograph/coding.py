"""What a board's App records hold (README.md, "The bytes").

Every record starts with a type byte. A batch names its board (owner's
callsign and board number) and the sender's batch number, then packs its
entries as bits, most significant first, each starting with a 4-bit kind.
Kind 0, or the record's end, ends the batch; zero padding reads as kind
0, so a batch needs no count.
"""

from . import hamtext
from .bits import LOCATOR_BITS, BitReader, BitWriter, Short, pack_call, pack_locator, read_call, unpack_locator

WIDTH = 1024        # the canvas, in units: 1024 by 768, 4:3
HEIGHT = 768

BATCH = 1           # the record types

# Entry kinds.
END = 0
STROKE = 1
SHAPE = 2
TEXT = 3
PIN = 4
ERASE = 5
MOVE = 6
HIDE = 7
OPEN = 8
LOCK = 9
CLOSE = 10
PLACE = 11

MAX_ENTRIES = 64    # in one batch: the index is 6 bits
MAX_POINTS = 64     # in one stroke; longer strokes go as several
MAX_ERASE = 16      # refs in one erase
MAX_TEXT_BYTES = 200

LINE, ARROW, BOX, ELLIPSE = range(4)
SHAPE_NAMES = ("line", "arrow", "box", "ellipse")

# A step between a stroke's points: 2 bits saying how it is coded, then
# dx and dy in that many signed bits each, or (class 3) the point itself.
_STEP_BITS = (3, 5, 7)


class Ref:
    """An entry by who made it: (author, batch, index)."""

    __slots__ = ("author", "batch", "index")

    def __init__(self, author, batch, index):
        self.author, self.batch, self.index = author, batch, index

    def key(self):
        return (self.author, self.batch, self.index)

    def __eq__(self, other):
        return isinstance(other, Ref) and self.key() == other.key()

    def __hash__(self):
        return hash(self.key())

    def __repr__(self):
        return "Ref(%s, %d, %d)" % self.key()


class Entry:
    """One entry: `kind` and its fields as attributes.

    STROKE: colour, width, points [(x, y), ...]
    SHAPE: colour, width, shape (LINE...), points [(x1, y1), (x2, y2)]
    TEXT: colour, size, points [(x, y)], text
    PIN: points [(x, y)], text (its note), locator
    ERASE: refs [(batch, index), ...] (the author's own)
    MOVE: refs [(batch, index)], dx, dy
    HIDE: target (a Ref: anyone's)
    OPEN: sealed, locator, text (the title)
    LOCK: locked
    CLOSE
    PLACE: locator ("" takes the pin off)
    """

    def __init__(self, kind, **fields):
        self.kind = kind
        self.colour = 0
        self.width = 0
        self.size = 0
        self.shape = LINE
        self.points = []
        self.text = ""
        self.locator = ""
        self.refs = []
        self.dx = 0
        self.dy = 0
        self.target = None
        self.sealed = False
        self.locked = True
        for k, v in fields.items():
            if not hasattr(self, k):
                raise TypeError("no field %s" % k)
            setattr(self, k, v)

    def __eq__(self, other):
        return isinstance(other, Entry) and vars(self) == vars(other)

    def __repr__(self):
        shown = {k: v for k, v in vars(self).items() if v not in (0, "", [], None, False) or k == "kind"}
        return "Entry(%r)" % (shown,)


def clamp_point(x, y):
    return (min(WIDTH - 1, max(0, int(round(x)))), min(HEIGHT - 1, max(0, int(round(y)))))


def _put_point(w, p):
    x, y = clamp_point(*p)
    w.put(x, 10)
    w.put(y, 10)


def _get_point(r):
    return (r.get(10), r.get(10))


def _put_text(w, text, limit=255):
    coded = hamtext.encode(text)
    if len(coded) > limit:
        raise ValueError("text too long: %d bytes coded" % len(coded))
    w.put(len(coded), 8)
    w.put_bytes(coded)


def _get_text(r):
    n = r.get(8)
    return hamtext.decode(r.get_bytes(n))


def _put_locator(w, locator):
    packed = pack_locator(locator) if locator else 0
    w.put(1 if packed else 0, 1)
    if packed:
        w.put(packed, LOCATOR_BITS)


def _get_locator(r):
    return unpack_locator(r.get(LOCATOR_BITS)) if r.get(1) else ""


def write_entry(w, e):
    w.put(e.kind, 4)
    if e.kind == STROKE:
        pts = [clamp_point(*p) for p in e.points]
        if not 1 <= len(pts) <= MAX_POINTS:
            raise ValueError("a stroke has 1 to %d points" % MAX_POINTS)
        w.put(e.colour, 3)
        w.put(e.width, 2)
        w.put(len(pts) - 1, 6)
        _put_point(w, pts[0])
        for (px, py), (x, y) in zip(pts, pts[1:]):
            dx, dy = x - px, y - py
            for cls, bits in enumerate(_STEP_BITS):
                lim = 1 << (bits - 1)
                if -lim <= dx < lim and -lim <= dy < lim:
                    w.put(cls, 2)
                    w.put_signed(dx, bits)
                    w.put_signed(dy, bits)
                    break
            else:
                w.put(3, 2)
                _put_point(w, (x, y))
    elif e.kind == SHAPE:
        w.put(e.colour, 3)
        w.put(e.width, 2)
        w.put(e.shape, 2)
        _put_point(w, e.points[0])
        _put_point(w, e.points[1])
    elif e.kind == TEXT:
        w.put(e.colour, 3)
        w.put(e.size, 2)
        _put_point(w, e.points[0])
        _put_text(w, e.text, MAX_TEXT_BYTES)
    elif e.kind == PIN:
        _put_point(w, e.points[0])
        _put_locator(w, e.locator)
        _put_text(w, e.text, MAX_TEXT_BYTES)
    elif e.kind == ERASE:
        if not 1 <= len(e.refs) <= MAX_ERASE:
            raise ValueError("an erase names 1 to %d entries" % MAX_ERASE)
        w.put(len(e.refs) - 1, 4)
        for batch, index in e.refs:
            w.put(batch, 16)
            w.put(index, 6)
    elif e.kind == MOVE:
        batch, index = e.refs[0]
        w.put(batch, 16)
        w.put(index, 6)
        w.put_signed(e.dx, 11)
        w.put_signed(e.dy, 11)
    elif e.kind == HIDE:
        for byte in pack_call(e.target.author):
            w.put(byte, 8)
        w.put(e.target.batch, 16)
        w.put(e.target.index, 6)
    elif e.kind == OPEN:
        w.put(1, 4)                 # the board's version
        w.put(1 if e.sealed else 0, 1)
        _put_locator(w, e.locator)
        _put_text(w, e.text, 64)
    elif e.kind == LOCK:
        w.put(1 if e.locked else 0, 1)
    elif e.kind == CLOSE:
        pass
    elif e.kind == PLACE:
        _put_locator(w, e.locator)
    else:
        raise ValueError("no such kind: %r" % e.kind)


def read_entry(r):
    """The next entry, or None at kind 0, a kind this version doesn't know
    or the end. Raises Short when an entry is cut off."""
    if r.left() < 4:
        return None
    kind = r.get(4)
    if kind == STROKE:
        e = Entry(STROKE, colour=r.get(3), width=r.get(2))
        n = r.get(6) + 1
        pts = [_get_point(r)]
        for _ in range(n - 1):
            cls = r.get(2)
            if cls == 3:
                pts.append(_get_point(r))
            else:
                bits = _STEP_BITS[cls]
                x, y = pts[-1]
                pts.append((x + r.get_signed(bits), y + r.get_signed(bits)))
        e.points = [clamp_point(*p) for p in pts]
        return e
    if kind == SHAPE:
        e = Entry(SHAPE, colour=r.get(3), width=r.get(2), shape=r.get(2))
        e.points = [_get_point(r), _get_point(r)]
        return e
    if kind == TEXT:
        e = Entry(TEXT, colour=r.get(3), size=r.get(2))
        e.points = [_get_point(r)]
        e.text = _get_text(r)
        return e
    if kind == PIN:
        e = Entry(PIN, points=[_get_point(r)])
        e.locator = _get_locator(r)
        e.text = _get_text(r)
        return e
    if kind == ERASE:
        n = r.get(4) + 1
        return Entry(ERASE, refs=[(r.get(16), r.get(6)) for _ in range(n)])
    if kind == MOVE:
        ref = (r.get(16), r.get(6))
        return Entry(MOVE, refs=[ref], dx=r.get_signed(11), dy=r.get_signed(11))
    if kind == HIDE:
        author = read_call(r)
        return Entry(HIDE, target=Ref(author, r.get(16), r.get(6)))
    if kind == OPEN:
        version = r.get(4)
        if version != 1:
            return None
        e = Entry(OPEN, sealed=bool(r.get(1)))
        e.locator = _get_locator(r)
        e.text = _get_text(r)
        return e
    if kind == LOCK:
        return Entry(LOCK, locked=bool(r.get(1)))
    if kind == CLOSE:
        return Entry(CLOSE)
    if kind == PLACE:
        return Entry(PLACE, locator=_get_locator(r))
    return None                     # END, or a kind from a later version


class Batch:
    """One App record's worth of entries on one board."""

    def __init__(self, owner, board, batch, entries=None):
        self.owner = owner
        self.board = board
        self.batch = batch
        self.entries = list(entries or [])

    def __eq__(self, other):
        return isinstance(other, Batch) and vars(self) == vars(other)

    def __repr__(self):
        return "Batch(%s/%d #%d, %d entries)" % (self.owner, self.board, self.batch, len(self.entries))


def _batch_writer(owner, board, batch):
    w = BitWriter()
    w.put(BATCH, 8)
    w.put_bytes(pack_call(owner))
    w.put(board, 16)
    w.put(batch, 16)
    return w


def encode_batch(b):
    if len(b.entries) > MAX_ENTRIES:
        raise ValueError("at most %d entries in a batch" % MAX_ENTRIES)
    w = _batch_writer(b.owner, b.board, b.batch)
    for e in b.entries:
        write_entry(w, e)
    return w.to_bytes()


def entry_bits(e):
    w = BitWriter()
    write_entry(w, e)
    return len(w)


def header_bytes(owner):
    return 1 + len(pack_call(owner)) + 4


def pack(owner, board, first_batch, entries, room):
    """Packs entries into as few batches as fit `room` bytes each, in
    order; batch numbers count up from `first_batch`. An entry too big for
    any batch raises ValueError."""
    out = []
    head = header_bytes(owner) * 8
    current, bits = [], head
    for e in entries:
        n = entry_bits(e)
        if head + n > room * 8:
            raise ValueError("an entry too big for one record")
        if current and (bits + n > room * 8 or len(current) >= MAX_ENTRIES):
            out.append(Batch(owner, board, first_batch + len(out), current))
            current, bits = [], head
        current.append(e)
        bits += n
    if current:
        out.append(Batch(owner, board, first_batch + len(out), current))
    return out


def decode(data):
    """A record's data: a Batch, or None if it isn't one this version
    reads. A batch cut off mid-entry keeps the entries before."""
    if not data or data[0] != BATCH:
        return None
    r = BitReader(data, 8)
    try:
        owner = read_call(r)
        board, batch = r.get(16), r.get(16)
    except (Short, ValueError):
        return None
    b = Batch(owner, board, batch)
    while len(b.entries) < MAX_ENTRIES:
        try:
            e = read_entry(r)
        except (Short, ValueError):
            break
        if e is None:
            break
        b.entries.append(e)
    return b

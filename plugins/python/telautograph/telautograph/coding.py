"""What a board's App records hold (README.md, "The bytes").

Every record starts with a type byte. A batch names its board (owner's
callsign and board number) and the sender's batch number, then packs its
entries as bits, most significant first, each starting with a 4-bit kind.
Kind 0, or the record's end, ends the batch; zero padding reads as kind
0, so a batch needs no count.

The other types are whole bytes: an invitation to a board, a summary of
the batches a station holds of one (for catching up in a ragchew), and
copies of batches, each with its author and the time that orders it; a
request for a board (a summary, to its owner), and a tally: each
author's last batch number and the board's stamp, sent when the board
goes quiet so a station that lost the last batches knows.
"""

from . import hamtext
from .bits import LOCATOR_BITS, BitReader, BitWriter, Short, pack_call, pack_locator, read_call, unpack_locator

WIDTH = 1024        # the canvas, in units: 1024 by 768, 4:3
HEIGHT = 768

BATCH = 1           # the record types
INVITE = 2
HAVE = 3
COPIES = 4
REQUEST = 5
TALLY = 6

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


# --- The other records: whole bytes ---------------------------------------


class Invite:
    """Come and see the board (owner, board), titled `title`."""

    def __init__(self, owner, board, title=""):
        self.owner, self.board, self.title = owner, board, title

    def __eq__(self, other):
        return isinstance(other, Invite) and vars(self) == vars(other)

    def __repr__(self):
        return "Invite(%s/%d %r)" % (self.owner, self.board, self.title)


class Have:
    """What a station holds of a board: for each author, the highest batch
    number held and the set of batch numbers held."""

    def __init__(self, owner, board, authors=None):
        self.owner, self.board = owner, board
        self.authors = dict(authors or {})      # call -> (top, set of numbers)

    def holds(self, author, number):
        top, held = self.authors.get(author, (0, ()))
        return number <= top and number in held

    def __eq__(self, other):
        return isinstance(other, Have) and vars(self) == vars(other)

    def __repr__(self):
        return "Have(%s/%d, %s)" % (self.owner, self.board, {a: t for a, (t, _) in self.authors.items()})


class Request(Have):
    """A late joiner asking the owner for a board on D2G: what it holds,
    as a summary does, so the owner sends only what it lacks."""

    def __eq__(self, other):
        return isinstance(other, Request) and vars(self) == vars(other)

    def __repr__(self):
        return "Request(%s/%d, %s)" % (self.owner, self.board, {a: t for a, (t, _) in self.authors.items()})


class Copies:
    """Batches passed on: [(author, time, batch bytes)]."""

    def __init__(self, copies=None):
        self.copies = list(copies or [])

    def __eq__(self, other):
        return isinstance(other, Copies) and self.copies == other.copies

    def __repr__(self):
        return "Copies(%d)" % len(self.copies)


class Tally:
    """The last batch number of each author on the board (owner, board)
    as the sender holds it, {call: top}, and its stamp (Board.stamp)."""

    def __init__(self, owner, board, stamp=0, tops=None):
        self.owner, self.board, self.stamp = owner, board, stamp
        self.tops = dict(tops or {})

    def __eq__(self, other):
        return isinstance(other, Tally) and vars(self) == vars(other)

    def __repr__(self):
        return "Tally(%s/%d %04X, %s)" % (self.owner, self.board, self.stamp, self.tops)


MAX_HAVE_AUTHORS = 255
MAX_COPIES = 255
MAX_TITLE_BYTES = 64


def _u16(n):
    return bytes([(n >> 8) & 0xFF, n & 0xFF])


def _title_bytes(title):
    """The title's HamText, cut to whole characters within the limit."""
    while True:
        coded = hamtext.encode(title)
        if len(coded) <= MAX_TITLE_BYTES:
            return coded
        title = title[:-1]


def encode_invite(i):
    coded = _title_bytes(i.title)
    return bytes([INVITE]) + pack_call(i.owner) + _u16(i.board) + bytes([len(coded)]) + coded


def encode_tally(t, room=None):
    """A tally; when it won't fit `room`, the authors with the fewest
    batches are left out (the owner's last)."""
    tops = dict(t.tops)
    while True:
        if len(tops) > MAX_HAVE_AUTHORS:
            raise ValueError("at most %d authors in a tally" % MAX_HAVE_AUTHORS)
        out = bytearray([TALLY]) + pack_call(t.owner) + _u16(t.board) + _u16(t.stamp) + bytes([len(tops)])
        for author in sorted(tops):
            out += pack_call(author) + _u16(tops[author])
        if room is None or len(out) <= room or not tops:
            return bytes(out)
        least = min(tops, key=lambda a: (a == t.owner, tops[a], a))
        del tops[least]


def encode_have(h):
    if len(h.authors) > MAX_HAVE_AUTHORS:
        raise ValueError("at most %d authors in a summary" % MAX_HAVE_AUTHORS)
    kind = REQUEST if isinstance(h, Request) else HAVE
    out = bytearray([kind]) + pack_call(h.owner) + _u16(h.board) + bytes([len(h.authors)])
    for author in sorted(h.authors):
        top, held = h.authors[author]
        out += pack_call(author) + _u16(top)
        bits = bytearray((max(0, top - 1) + 7) // 8)
        for n in held:
            if 1 <= n < top:
                bits[(n - 1) // 8] |= 0x80 >> ((n - 1) % 8)
        out += bits
    return bytes(out)


def encode_request(r, room):
    """A Request in at most `room` bytes: when what it holds won't fit,
    the authors it holds least of are left out, and the owner sends all
    of theirs."""
    authors = dict(r.authors)
    while True:
        data = encode_have(Request(r.owner, r.board, authors))
        if len(data) <= room or not authors:
            return data
        least = min(authors, key=lambda a: (len(authors[a][1]), a))
        del authors[least]


def have_bytes(authors):
    """What a summary of these authors {call: top} takes, header aside."""
    return sum(len(pack_call(a)) + 2 + (max(0, top - 1) + 7) // 8 for a, top in authors.items())


def copy_bytes(author, data):
    return len(pack_call(author)) + 4 + 1 + len(data)


def encode_copies(c):
    if len(c.copies) > MAX_COPIES:
        raise ValueError("at most %d copies in a record" % MAX_COPIES)
    out = bytearray([COPIES, len(c.copies)])
    for author, time, data in c.copies:
        if len(data) > 255:
            raise ValueError("a batch over 255 bytes")
        t = int(time)
        out += pack_call(author) + bytes([(t >> 24) & 0xFF, (t >> 16) & 0xFF, (t >> 8) & 0xFF, t & 0xFF])
        out += bytes([len(data)]) + bytes(data)
    return bytes(out)


def pack_copies(copies, room):
    """[(author, time, data)] into as few Copies records as fit `room`."""
    out, current, size = [], [], 2
    for author, time, data in copies:
        n = copy_bytes(author, data)
        if 2 + n > room:
            raise ValueError("a copy too big for one record")
        if current and (size + n > room or len(current) >= MAX_COPIES):
            out.append(Copies(current))
            current, size = [], 2
        current.append((author, time, data))
        size += n
    if current:
        out.append(Copies(current))
    return out


def _reader(data):
    return BitReader(data, 8)


def decode_any(data):
    """Any record this version reads: a Batch, Invite, Have, Copies,
    Request or Tally, or None."""
    if not data:
        return None
    kind = data[0]
    if kind == BATCH:
        return decode(data)
    r = _reader(data)
    try:
        if kind == INVITE:
            owner = read_call(r)
            board = r.get(16)
            return Invite(owner, board, hamtext.decode(r.get_bytes(r.get(8))))
        if kind in (HAVE, REQUEST):
            owner = read_call(r)
            board = r.get(16)
            h = (Request if kind == REQUEST else Have)(owner, board)
            for _ in range(r.get(8)):
                author = read_call(r)
                top = r.get(16)
                held = {top} if top else set()
                for byte_at in range((max(0, top - 1) + 7) // 8):
                    byte = r.get(8)
                    for bit in range(8):
                        n = byte_at * 8 + bit + 1
                        if n < top and byte & (0x80 >> bit):
                            held.add(n)
                h.authors[author] = (top, held)
            return h
        if kind == TALLY:
            t = Tally(read_call(r), r.get(16), r.get(16))
            for _ in range(r.get(8)):
                author = read_call(r)
                t.tops[author] = r.get(16)
            return t
        if kind == COPIES:
            c = Copies()
            for _ in range(r.get(8)):
                author = read_call(r)
                time = r.get(32)
                c.copies.append((author, time, r.get_bytes(r.get(8))))
            return c
    except (Short, ValueError):
        return None
    return None

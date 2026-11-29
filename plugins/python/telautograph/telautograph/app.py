"""Telautograph's own logic, apart from any window: the boards it keeps,
what the operator drew and hasn't sent, batching, and the menu Ragtime
shows. The window (window.py) draws this and calls into it; the tests
drive it with no window at all.

Nothing goes on the air yet: a batch is kept on this station's disk,
and the board's line says so. Sending boards on D2G and in ragchews is
the next step; what goes then is exactly these batches.
"""

import time as _time

from . import coding
from .coding import Entry, Ref
from .model import Board
from .simplify import simplify, split

QUIET_S = 20.0              # what the operator drew goes after this long without drawing
DEFAULT_ROOM = 225          # bytes in one batch until Ragtime says (never less on D2G)
MENU_BOARDS = 12            # boards on the Open board submenu


class Telautograph:
    def __init__(self, plugin, store, clock=None):
        self.plugin = plugin
        self.store = store
        self.clock = clock or _time.time
        self.boards = {}                # (owner, number) -> Board
        self.pending = {}               # (owner, number) -> [Entry]: drawn, not yet sent
        self._timers = {}
        self.views = []                 # objects with board_changed(board) and others
        self.local_hidden = {}          # (owner, number) -> set of authors hidden here only
        for board in store.load_all():
            self.boards[board.key] = board

        plugin.on_ready(self._ready)
        plugin.on_menu(self._menu)
        plugin.on_window_raise(lambda: self._show(None))
        plugin.on_station(lambda call, locator: self.update_menu())
        plugin.on_shutdown(self.send_all)

    # --- Who we are -------------------------------------------------------

    @property
    def me(self):
        return self.plugin.call or ""

    def room(self):
        return self.plugin.max_data.get("broadcast") or DEFAULT_ROOM

    # --- The menu ---------------------------------------------------------

    def _ready(self):
        self.update_menu()

    def recent_boards(self):
        def last(board):
            batches = board.batches()
            return batches[-1][1] if batches else 0

        return sorted(self.boards.values(), key=last, reverse=True)

    def update_menu(self):
        if not self.plugin.ready:
            return
        items = [{"id": "new", "label": "New board..."}]
        recent = self.recent_boards()[:MENU_BOARDS]
        if recent:
            items.append({"id": "open", "label": "Open board", "items": [
                {"id": "open:%s:%d" % b.key, "label": _label(b.title)} for b in recent]})
        items.append({"id": "boards", "label": "All boards..."})
        self.plugin.set_menu(items)

    def _menu(self, item, call, source):
        if item == "new":
            self._show_new(call)
        elif item == "boards":
            self._show(None)
        elif item.startswith("open:"):
            try:
                _, owner, number = item.split(":")
                self._show(self.boards.get((owner, int(number))))
            except ValueError:
                pass

    def _show(self, board):
        for v in self.views:
            v.show(board)

    def _show_new(self, call):
        for v in self.views:
            v.ask_new_board(call)

    # --- Boards -----------------------------------------------------------

    def new_board(self, title, locator="", sealed=False):
        """A board of ours: its Open entry goes at once."""
        if not self.me:
            raise RuntimeError("no callsign set in Ragtime")
        taken = {n for (o, n) in self.boards if o == self.me}
        number = next(n for n in range(1, 65536) if n not in taken)
        board = Board(self.me, number)
        self.boards[board.key] = board
        self.pending[board.key] = [Entry(coding.OPEN, text=title[:40], locator=locator, sealed=sealed)]
        self.send_now(board)
        self.update_menu()
        return board

    def changed(self, board):
        for v in self.views:
            v.board_changed(board)

    def is_mine(self, ref):
        return ref.author == self.me

    # --- Drawing ----------------------------------------------------------

    def can_draw(self, board):
        return not board.closed and (not board.locked or board.owner == self.me)

    def add(self, board, entry):
        """Something the operator drew: it waits, shown dashed, until
        QUIET_S without drawing or Send now."""
        if not self.can_draw(board):
            return False
        self.pending.setdefault(board.key, []).append(entry)
        self._quiet(board)
        self.changed(board)
        return True

    def stroke(self, board, path, colour, width):
        """A pen path in canvas units: simplified, and split if long."""
        pts = simplify([coding.clamp_point(x, y) for x, y in path])
        if not pts:
            return []
        added = []
        for part in split(pts, coding.MAX_POINTS):
            e = Entry(coding.STROKE, colour=colour, width=width, points=part)
            if self.add(board, e):
                added.append(e)
        return added

    def drop_pending(self, board, entry):
        """Takes back something not yet sent."""
        waiting = self.pending.get(board.key, [])
        if entry in waiting:
            waiting.remove(entry)
            self.changed(board)
            return True
        return False

    def erase(self, board, refs):
        """Erases entries of ours that went already."""
        own = [(r.batch, r.index) for r in refs if self.is_mine(r)]
        for i in range(0, len(own), coding.MAX_ERASE):
            self.add(board, Entry(coding.ERASE, refs=own[i:i + coding.MAX_ERASE]))

    def move(self, board, ref, dx, dy):
        if self.is_mine(ref) and (dx or dy):
            dx = max(-1024, min(1023, int(round(dx))))
            dy = max(-1024, min(1023, int(round(dy))))
            self.add(board, Entry(coding.MOVE, refs=[(ref.batch, ref.index)], dx=dx, dy=dy))

    def hide(self, board, ref):
        """The owner hides anyone's entry, for everyone."""
        if board.owner == self.me:
            self.add(board, Entry(coding.HIDE, target=ref))

    def set_locked(self, board, locked):
        if board.owner == self.me:
            self.add(board, Entry(coding.LOCK, locked=locked))
            self.send_now(board)

    def close(self, board):
        if board.owner == self.me:
            self.add(board, Entry(coding.CLOSE))
            self.send_now(board)

    def set_place(self, board, locator):
        if board.owner == self.me:
            self.add(board, Entry(coding.PLACE, locator=locator))

    def hide_author_here(self, board, author, hidden):
        s = self.local_hidden.setdefault(board.key, set())
        (s.add if hidden else s.discard)(author)
        self.changed(board)

    def hidden_here(self, board):
        return self.local_hidden.get(board.key, set())

    # --- Sending ----------------------------------------------------------

    def _quiet(self, board):
        t = self._timers.pop(board.key, None)
        if t is not None:
            t.cancel()
        self._timers[board.key] = self.plugin.after(QUIET_S, self.send_now, board)

    def shown(self, board):
        """[(Drawn, waiting)] to draw: the board with what waits applied,
        each flagged if it hasn't gone yet."""
        waiting = self.pending.get(board.key, [])
        ids = {id(e) for e in waiting}
        return [(d, id(d.entry) in ids) for d in board.live_with(self.me, self.clock(), waiting)]

    def waiting(self, board):
        return list(self.pending.get(board.key, []))

    def waiting_bytes(self, board):
        entries = self.waiting(board)
        if not entries:
            return 0
        try:
            batches = coding.pack(board.owner, board.number, 1, entries, self.room())
        except ValueError:
            return 0
        return sum(len(coding.encode_batch(b)) for b in batches)

    def send_now(self, board):
        """What waits on this board becomes batches, numbered and kept."""
        t = self._timers.pop(board.key, None)
        if t is not None:
            t.cancel()
        entries = self.pending.pop(board.key, [])
        if not entries:
            return []
        now = self.clock()
        batches = coding.pack(board.owner, board.number, board.next_batch(self.me), entries, self.room())
        for b in batches:
            data = coding.encode_batch(b)
            board.add(self.me, now, b)
            self.store.append(board, self.me, now, data)
        self.changed(board)
        self.update_menu()
        return batches

    def send_all(self):
        for key in list(self.pending):
            board = self.boards.get(key)
            if board is not None:
                self.send_now(board)

    def ref_of(self, board, entry):
        """The Ref of an entry of ours already sent, by identity."""
        for d in board.live():
            if d.entry is entry:
                return d.ref
        return None


def _label(title):
    return title if len(title) <= 48 else title[:47] + "…"


__all__ = ["Telautograph", "QUIET_S", "Ref"]

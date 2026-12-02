"""Telautograph's own logic, apart from any window: the boards it keeps,
what the operator drew and hasn't sent, batching, what goes on the air
and what is heard, and the menu Ragtime shows. Its tabs in Ragtime's
window (tabs.py) draw this and call into it; the tests drive it with no
tabs at all.

A board lives on D2G ("net": its batches are broadcast, and anyone who
hears them may draw) or in ragchews ("ragchew": its batches go only to
the partner of a ragchew it has been shown in). Showing a board in a
ragchew swaps summaries of what each side holds, and each side then
sends what the other lacks, so the two end with the same board. A
station that tunes in late to a board on D2G asks its owner for it with
the same kind of summary (a Request), and the owner, once its operator
says so, sends what it lacks again as copies, sealed on a sealed board.

A board's last batches can be lost with nothing to show for it, so when
a board goes quiet the station that drew last sends a tally: each
author's last batch number and the board's stamp. A station that hears
one learns what it lacks, and asks the owner for it by itself, after a
few seconds and only if nobody else has asked; the owner answers by
itself when the copies take little airtime. A tally that rides along
with a burst going anyway costs no keying of its own. Sealed boards
need none: their seals do this already.
"""

import random as _random
import time as _time

from . import coding
from .air import Air, Job
from .coding import Entry, Ref
from .model import Board
from .simplify import simplify, split

QUIET_S = 20.0              # what the operator drew goes after this long without drawing
QUIET_SESSION_S = 5.0       # on a board shown in the ragchew up now
DEFAULT_ROOM = 225          # bytes in one batch until Ragtime says (never less on D2G)
MAX_BATCH = 255             # a batch fits one D2G record, wherever it goes first
MENU_BOARDS = 12            # boards on each submenu
MENU_STATIONS = 32          # stations with a Boards from submenu
NOTICE_BYTES = 48
REQUEST_GAP_S = 120.0       # a board is asked for at most once in this long

# Tallies, and catching up by ourselves.
TALLY_QUIET_S = 60.0        # the last to draw tallies after this long without drawing
TALLY_QUIET_SESSION_S = 10.0    # on a ragchew board in the ragchew up now
TALLY_RIDE_S = 120          # a tally waits this long for a burst that goes anyway
TALLY_ANSWER_S = (5.0, 25.0)    # a tally behind ours is answered after this, unless another answers
TALLY_ANSWER_GAP_S = 120.0  # and at most once in this long per board
TALLIES_KEPT = 8            # the latest tallies kept per board, by sender
ASK_S = (5.0, 25.0)         # a board found lacking is asked for after this, unless another asks
AUTO_ASKS = 3               # times asked by ourselves with nothing new between
AUTO_ANSWER_S = 10.0        # airtime the owner spends answering by itself, per board in REQUEST_GAP_S
CATCH_UP_RECENT_S = 1800.0  # a board drawn on this recently is caught up on, open or not

# Far stations see each mark drawn out, one after another.
DRAW_S_PER_UNIT = 0.0025    # a stroke takes this long per canvas unit of its length
DRAW_MIN_S = 0.25
DRAW_MAX_S = 1.5
DRAW_AHEAD_S = 8.0          # marks heard past this much drawing waiting show at once


class Arrival:
    __slots__ = ("ref", "start", "length")

    def __init__(self, ref, start, length):
        self.ref, self.start, self.length = ref, start, length

    @property
    def end(self):
        return self.start + self.length


def _named(board, limit=None):
    """The board in words: the board “Net map”, its title in quotes so it
    reads as a name, or (no title known) board AG7EW/1. `limit` cuts the
    title to fit that many bytes in all."""
    title = (board.state.title or board.hint).replace("\n", " ")
    if not title:
        return "board %s/%d" % (board.owner, board.number)
    while True:
        text = "the board \u201c%s\u201d" % title
        if limit is None or len(text.encode("utf-8")) <= limit or len(title) <= 1:
            return text
        title = title[:-2] + "\u2026"


def _notice(words, board):
    """A notice of at most NOTICE_BYTES: `words` (with %s for the board),
    the title cut to fit."""
    room = NOTICE_BYTES - len((words % "").encode("utf-8"))
    text = words % _named(board, room)
    return text if len(text.encode("utf-8")) <= NOTICE_BYTES else (words % "board")[:NOTICE_BYTES]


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
        self.air = Air(plugin)
        self.joined = set()             # boards shown in the ragchew up now
        self._have_sent = set()         # boards we sent our summary of in it
        self.to_show = {}               # call -> [board key]: to show once a ragchew with it starts
        self.arrivals = {}              # board key -> [Arrival]
        self._menu_for = set()
        self._on_way = set()            # (board key, number): batches of ours handed to the air
        self.sealed_ours = {}           # board key -> {number}: batches of ours whose seal has gone
        self.awaiting_seal = {}         # board key -> {number}: sent sealed, the seal still to go
        self.asked = {}                 # board key -> when we last asked its owner for it
        self.requests = {}              # board key -> {call: Request}: asks for a board of ours, unanswered
        self._resending = set()         # (board key, author, number): copies on their way for a request
        self.tallies = {}               # board key -> {call: (when heard, Tally)}, ours too
        self.last_new = {}              # board key -> when a batch new here last came or went
        self._tally_timers = {}         # board key -> Timer: our tally due
        self._tally_answered = {}       # board key -> when we last answered a tally behind ours
        self._ask_timers = {}           # board key -> Timer: asking for it by ourselves
        self._auto_asks = {}            # board key -> times asked by ourselves, nothing new since
        self._others_asked = {}         # board key -> when another station was heard asking for it
        self._auto_spent = {}           # board key -> [(when, seconds)] answered by ourselves
        self.random = _random.Random()
        for board in store.load_all():
            self.boards[board.key] = board

        plugin.on_ready(self._ready)
        plugin.on_menu(self._menu)
        plugin.on_window_raise(lambda: self._show(None))
        plugin.on_station(lambda call, locator: self.update_menu())
        plugin.on_message(self._heard)
        plugin.on_notice_opened(self._opened)
        plugin.on_session(self._session)
        plugin.on_transport(self.air.ready)
        plugin.on_shutdown(self.send_all)

    # --- Who we are -------------------------------------------------------

    @property
    def me(self):
        return self.plugin.call or ""

    @property
    def partner(self):
        return self.plugin.partner

    def room(self):
        return min(MAX_BATCH, self.plugin.max_data.get("broadcast") or DEFAULT_ROOM)

    def batch_room(self, board):
        """Bytes in one of our batches on this board. On D2G a batch leaves
        room for a copy's few bytes around it, so the owner can send it
        again to a station that asks for the board."""
        room = self.room()
        if board.home == "net" and self.me:
            room -= coding.copy_bytes(self.me, b"") + 2
        return room

    # --- The menu ---------------------------------------------------------

    def _ready(self):
        self.update_menu()
        # Batches of ours that never went (Ragtime closed first) go now.
        for board in self.boards.values():
            if board.home == "net":
                for author, number in sorted(board.unsent, key=lambda k: k[1]):
                    if author == self.me:
                        self._put_on_air(board, number)

    def recent_boards(self):
        def last(board):
            batches = board.batches()
            return batches[-1][1] if batches else 0

        return sorted(self.boards.values(), key=last, reverse=True)

    def update_menu(self):
        if not self.plugin.ready:
            return
        items = [{"id": "new", "label": "New board..."}]
        recent = self.recent_boards()
        if recent:
            items.append({"id": "open", "label": "Open board", "items": [
                {"id": "open:%s:%d" % b.key, "label": _label(b.title)} for b in recent[:MENU_BOARDS]]})
        mine = [b for b in recent if b.owner == self.me and not b.closed]
        if mine:
            items.append({"id": "show", "label": "Show this station my board", "items": [
                {"id": "show:%d" % b.number, "label": _label(b.title)} for b in mine[:MENU_BOARDS]]})
        items.append({"id": "boards", "label": "All boards..."})
        self.plugin.set_menu(items)

        # Boards from K7ABC: on each owner's own menu.
        owners = []
        for b in recent:
            if b.owner != self.me and b.owner not in owners:
                owners.append(b.owner)
        owners = owners[:MENU_STATIONS]
        for owner in owners:
            theirs = [b for b in recent if b.owner == owner]
            items = [{
                "id": "from", "label": _label("Boards from %s (%d)" % (owner, len(theirs))),
                "items": [{"id": "open:%s:%d" % b.key, "label": _label(b.title)} for b in theirs[:MENU_BOARDS]]}]
            askable = [b for b in theirs if self.can_request(b)]
            if askable:
                items.append({"id": "ask", "label": _label("Request a board from %s" % owner), "items": [
                    {"id": "ask:%s:%d" % b.key, "label": _label(b.title)} for b in askable[:MENU_BOARDS]]})
            self.plugin.set_menu_for(owner, items)
        for gone in self._menu_for - set(owners):
            self.plugin.set_menu_for(gone, [])
        self._menu_for = set(owners)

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
        elif item.startswith("ask:"):
            try:
                _, owner, number = item.split(":")
                board = self.boards.get((owner, int(number)))
            except ValueError:
                board = None
            if board is not None:
                self.request(board)
                self._show(board)
        elif item.startswith("show:"):
            try:
                board = self.boards.get((self.me, int(item.split(":")[1])))
            except ValueError:
                board = None
            if board is not None and call:
                self.show_to(board, call)

    def _show(self, board):
        for v in self.views:
            v.show(board)

    def _show_new(self, call):
        for v in self.views:
            v.ask_new_board(call)

    # --- Boards -----------------------------------------------------------

    def new_board(self, title, locator="", sealed=False, home="net", show_to=None):
        """A board of ours: its Open entry goes at once (on D2G), or when
        it is first shown in a ragchew. `show_to` invites a station."""
        if not self.me:
            raise RuntimeError("no callsign set in Ragtime")
        taken = {n for (o, n) in self.boards if o == self.me}
        taken |= {n for (o, n) in self.store.deleted if o == self.me}
        number = next(n for n in range(1, 65536) if n not in taken)
        board = Board(self.me, number)
        board.home = home
        self.boards[board.key] = board
        self.store.note(board, home=home)
        self.pending[board.key] = [Entry(coding.OPEN, text=title[:40], locator=locator, sealed=sealed)]
        self.send_now(board)
        if show_to and show_to != self.me:
            self.show_to(board, show_to)
        self.update_menu()
        return board

    def board(self, owner, number, home="net"):
        """The board (owner, number), made empty if we don't know it."""
        key = (owner, number)
        board = self.boards.get(key)
        if board is None:
            board = Board(owner, number)
            board.home = home
            self.boards[key] = board
            self.store.note(board, home=home)
        return board

    def delete(self, board):
        """The board goes from this station: its file, its tab, what of
        ours on it hasn't gone. Other stations keep their copies, and what
        is heard of it later is let go, unless it is shown to us again. A
        number of ours is never used again."""
        if self.boards.get(board.key) is not board:
            return
        key = board.key
        del self.boards[key]
        for timers in (self._timers, self._tally_timers, self._ask_timers):
            t = timers.pop(key, None)
            if t is not None:
                t.cancel()
        self.air.drop(board)
        for d in (self.pending, self.local_hidden, self.arrivals, self.sealed_ours, self.awaiting_seal,
                  self.asked, self.requests, self.tallies, self.last_new, self._tally_answered, self._auto_asks,
                  self._others_asked, self._auto_spent):
            d.pop(key, None)
        self.joined.discard(key)
        self._have_sent.discard(key)
        self._on_way = {k for k in self._on_way if k[0] != key}
        self._resending = {k for k in self._resending if k[0] != key}
        for call in list(self.to_show):
            self.to_show[call] = [k for k in self.to_show[call] if k != key]
            if not self.to_show[call]:
                del self.to_show[call]
        self.store.delete(board)
        for v in self.views:
            v.board_deleted(board)
        self.update_menu()

    def is_deleted(self, owner, number):
        return (owner, number) in self.store.deleted

    def changed(self, board):
        for v in self.views:
            v.board_changed(board)

    def is_mine(self, ref):
        return ref.author == self.me

    # --- Drawing ----------------------------------------------------------

    def can_draw(self, board):
        return not board.closed and (not board.locked or board.owner == self.me)

    def add(self, board, entry):
        """Something the operator drew: it waits, shown pale, until a
        quiet spell without drawing or Send now."""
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

    def quiet_s(self, board):
        return QUIET_SESSION_S if board.key in self.joined else QUIET_S

    def _quiet(self, board):
        t = self._timers.pop(board.key, None)
        if t is not None:
            t.cancel()
        self._timers[board.key] = self.plugin.after(self.quiet_s(board), self.send_now, board)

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
            batches = coding.pack(board.owner, board.number, 1, entries, self.batch_room(board))
        except ValueError:
            return 0
        return sum(len(coding.encode_batch(b)) for b in batches)

    def send_now(self, board):
        """What waits on this board becomes batches, numbered, kept, and
        sent where the board goes."""
        t = self._timers.pop(board.key, None)
        if t is not None:
            t.cancel()
        entries = self.pending.pop(board.key, [])
        if not entries:
            return []
        now = self.clock()
        batches = coding.pack(board.owner, board.number, board.next_batch(self.me), entries, self.batch_room(board))
        for b in batches:
            data = coding.encode_batch(b)
            board.add(self.me, now, b, data)
            board.unsent.add((self.me, b.batch))
            self.store.append(board, self.me, now, data, unsent=True)
        self.last_new[board.key] = now
        for b in batches:
            self._put_on_air(board, b.batch)
        self.changed(board)
        self.update_menu()
        return batches

    def send_all(self):
        for key in list(self.pending):
            board = self.boards.get(key)
            if board is not None:
                self.send_now(board)

    def _put_on_air(self, board, number):
        """A batch of ours goes: on D2G for a board on the net, into the
        ragchew for a ragchew board shown there; a ragchew board's waits
        for the next ragchew it is shown in."""
        got = board.raw(self.me, number)
        if got is None:
            return
        if board.home == "net":
            path = "broadcast"
        elif board.key in self.joined and self.partner:
            path = "session"
        else:
            return
        if (board.key, number) in self._on_way:
            return
        self._on_way.add((board.key, number))
        sealed = path == "broadcast" and self.seals(board)
        self.air.send(Job(path, got[1], board=board, sealed=sealed,
                          on_gone=lambda out: self._went(board, number, out, sealed),
                          on_lost=lambda out: self._on_way.discard((board.key, number)),
                          on_sealed=lambda out: self._sealed(board, number)))

    def seals(self, board):
        """Its batches go sealed: a sealed board, and Ragtime lets us seal."""
        return board.sealed and bool(self.plugin.seals)

    def _sealed(self, board, number):
        if self.boards.get(board.key) is not board:
            return
        self.awaiting_seal.get(board.key, set()).discard(number)
        self.sealed_ours.setdefault(board.key, set()).add(number)
        self.changed(board)

    def _went(self, board, number, out, sealed=False):
        """A batch of ours is on the air: the time its record carried
        orders it, here as everywhere."""
        self._on_way.discard((board.key, number))
        if self.boards.get(board.key) is not board:
            return                  # deleted meanwhile
        if sealed and out.sealed:
            self.awaiting_seal.setdefault(board.key, set()).add(number)
        made = out.made if out.made is not None else out.time
        if made is not None:
            board.retime(self.me, number, made)
        if (self.me, number) in board.unsent:
            board.unsent.discard((self.me, number))
            self.store.settle(board, self.me, number, made if made is not None else self.clock())
        # A partner in a ragchew may not hear D2G meanwhile: a copy for it.
        if out.path == "broadcast" and board.key in self.joined and self.partner:
            self._send_copies(board, [(self.me, number) + board.raw(self.me, number)])
        self._plan_tally(board, restart=True)
        self.changed(board)

    def _send_copies(self, board, copies):
        """[(author, number, time, bytes)] into the ragchew, as Copies."""
        room = self.plugin.room("session") or DEFAULT_ROOM
        for c in coding.pack_copies([(a, t, d) for a, n, t, d in copies], room):
            self.air.send(Job("session", coding.encode_copies(c), board=board))

    def going(self, board):
        """What of this board is on its way: [(job, why)]."""
        return self.air.going(board)

    # --- Showing boards ---------------------------------------------------

    def show_to(self, board, call):
        """Show `call` a board: in the ragchew with it, a summary that
        starts the catch-up; on D2G, an invitation it sees in its
        Broadcast tab. A ragchew board asks the operator to call `call`
        first."""
        if self.partner == call:
            self._share(board, call)
            return "session"
        if board.home == "ragchew":
            self.to_show.setdefault(call, [])
            if board.key not in self.to_show[call]:
                self.to_show[call].append(board.key)
            self.plugin.request_call(call, why="to show %s" % _named(board))
            return "call"
        notice = _notice("shows " + call + " %s", board)
        data = coding.encode_invite(coding.Invite(board.owner, board.number, board.title))
        self.air.send(Job("broadcast", data, board=board, to=call, notice=notice))
        return "broadcast"

    def _share(self, board, call):
        notice = _notice("shows " + call + " %s", board)
        self.air.send(Job("session", coding.encode_invite(coding.Invite(board.owner, board.number, board.title)),
                          board=board, to=call, notice=notice))
        self.joined.add(board.key)
        self._send_have(board)
        self.changed(board)

    def _send_have(self, board):
        self._have_sent.add(board.key)
        have = board.have(leave_out=board.unsent)
        data = coding.encode_have(have)
        self.air.send(Job("session", data, board=board))

    def _session(self, state, partner, params):
        if state == "started":
            for key in self.to_show.pop(partner, []):
                board = self.boards.get(key)
                if board is not None:
                    self._share(board, partner)
        elif state == "ended":
            self.air.session_over()
            joined, self.joined = self.joined, set()
            self._have_sent = set()
            for key in joined:
                board = self.boards.get(key)
                if board is not None:
                    self.changed(board)

    # --- Asking for a board, and answering --------------------------------

    def can_request(self, board):
        """A board of another station's we may ask it for: on D2G, or one
        we could catch up on in a ragchew with its owner."""
        if board.owner == self.me or not self.me:
            return False
        return board.home == "net" or self.partner == board.owner

    def missing(self, board):
        """Whether the board is known to lack something: its Open entry
        unheard, a gap in an author's batches, or batches a tally heard
        names that we haven't."""
        return not board.opened or self.missing_count(board) > 0

    def missing_count(self, board):
        """Batches known of and not held: gaps, and those past the last
        we hold that a tally names."""
        tops = board.tops()
        for _, tally in self.tallies.get(board.key, {}).values():
            for author, top in tally.tops.items():
                tops[author] = max(tops.get(author, 0), top)
        count = 0
        for author, top in tops.items():
            held, _ = board.heard_of(author)
            count += max(0, top - held)
        return count

    def request_wait_s(self, board):
        """Seconds until the board may be asked for again; 0 now."""
        last = self.asked.get(board.key)
        if last is None:
            return 0.0
        return max(0.0, last + REQUEST_GAP_S - self.clock())

    def request(self, board):
        """Asks the owner for the board: in a ragchew with it, the
        catch-up a shown board has; on D2G, a Request with a summary of
        what we hold, which its owner answers with what we lack. Returns
        where it went ("session", "broadcast"), or why not ("wait", "no")."""
        if not self.can_request(board):
            return "no"
        if self.partner == board.owner:
            self.joined.add(board.key)
            self._send_have(board)
            self.changed(board)
            return "session"
        if self.request_wait_s(board) > 0:
            return "wait"
        self.asked[board.key] = self.clock()
        have = board.have(leave_out=board.unsent)
        data = coding.encode_request(coding.Request(board.owner, board.number, have.authors), self.room())
        notice = _notice("asks " + board.owner + " for %s", board)
        self.air.send(Job("broadcast", data, board=board, to=board.owner, notice=notice))
        self.changed(board)
        return "broadcast"

    def to_resend(self, board, request):
        """[(author, number, time, bytes)] a Request lacks that we can send
        again: not ours still unsent, not on their way already, and each
        fitting one copy."""
        room = self.room()
        return [c for c in board.lacking(request)
                if (c[0], c[1]) not in board.unsent
                and (board.key, c[0], c[1]) not in self._resending
                and coding.copy_bytes(c[0], c[3]) + 2 <= room]

    def asks(self, board):
        """[(call, batches, bytes)]: the unanswered asks for a board of ours."""
        out = []
        for call, request in self.requests.get(board.key, {}).items():
            copies = self.to_resend(board, request)
            out.append((call, len(copies), sum(coding.copy_bytes(a, d) for a, n, t, d in copies)))
        return out

    def answer_request(self, board, call, send=True):
        """The operator's answer to `call` asking for a board of ours: what
        it lacks goes again on D2G as copies (sealed on a sealed board),
        or nothing. Returns how many batches go."""
        asks = self.requests.get(board.key, {})
        request = asks.pop(call, None)
        if not asks:
            self.requests.pop(board.key, None)
        if not send or request is None:
            self.changed(board)
            return 0
        copies = self.to_resend(board, request)
        records = coding.pack_copies([(a, t, d) for a, n, t, d in copies], self.room())
        sealed = self.seals(board)
        notice = _notice("sends " + call + " %s", board)
        if records:
            self._others_asked.pop(board.key, None)
        for i, c in enumerate(records):
            keys = set()
            for author, _, data in c.copies:
                b = coding.decode(data)
                if b is not None:
                    keys.add((board.key, author, b.batch))
            self._resending |= keys
            done = (lambda out, keys=keys: self._resending.difference_update(keys))
            self.air.send(Job("broadcast", coding.encode_copies(c), board=board, to=call,
                              notice=notice if i == 0 else None, sealed=sealed, on_gone=done, on_lost=done))
        if records:
            # A tally after them, riding with them, says they are all.
            self._send_tally(board)
        self.changed(board)
        return len(copies)

    def answer_airtime_s(self, board, request):
        """Seconds of airtime the copies a request lacks would take, at
        the gear in use; None when Ragtime hasn't said."""
        bps = getattr(self.plugin.transport, "bytes_per_s", None)
        if not bps:
            return None
        copies = self.to_resend(board, request)
        records = coding.pack_copies([(a, t, d) for a, n, t, d in copies], self.room())
        return sum(len(coding.encode_copies(c)) for c in records) / float(bps)

    def _auto_answer(self, board, request):
        """Whether to answer a request by ourselves: an unsealed board, and
        its copies within AUTO_ANSWER_S of airtime with what we answered
        by ourselves on it in the last REQUEST_GAP_S."""
        if self.seals(board) or board.sealed:
            return False
        secs = self.answer_airtime_s(board, request)
        if secs is None:
            return False
        now = self.clock()
        spent = [(t, s) for t, s in self._auto_spent.get(board.key, []) if t > now - REQUEST_GAP_S]
        if sum(s for _, s in spent) + secs > AUTO_ANSWER_S:
            self._auto_spent[board.key] = spent
            return False
        spent.append((now, secs))
        self._auto_spent[board.key] = spent
        return True

    def _asked(self, board, call, request):
        """A station asks for a board of ours: answered by ourselves when
        it takes little airtime, else kept for the operator to answer,
        unless there is nothing to send."""
        self.requests.setdefault(board.key, {})[call] = request
        if not self.to_resend(board, request):
            self.answer_request(board, call, send=False)
            return
        if self._auto_answer(board, request):
            self.answer_request(board, call)
            return
        for v in self.views:
            ask = getattr(v, "request_heard", None)
            if ask is not None:
                ask(board, call)
        self.changed(board)

    # --- Tallies ----------------------------------------------------------

    def tally_path(self, board):
        """Where a tally of the board goes: "broadcast" for a board on D2G
        not sent sealed, "session" for a ragchew board in the ragchew up
        now; None where none goes."""
        if board.home == "net":
            return None if self.seals(board) or board.sealed else "broadcast"
        if board.key in self.joined and self.partner:
            return "session"
        return None

    def tally_quiet_s(self, board):
        return TALLY_QUIET_SESSION_S if board.home == "ragchew" else TALLY_QUIET_S

    def _cancel_tally(self, board):
        t = self._tally_timers.pop(board.key, None)
        if t is not None:
            t.cancel()

    def _plan_tally(self, board, restart=False):
        """Our tally falls due when the board has gone quiet and the last
        batch on it is ours. `restart` (a batch of ours just went) starts
        the quiet again."""
        last = board.batches()
        if self.tally_path(board) is None or not last or last[-1][0] != self.me:
            self._cancel_tally(board)
            return
        if restart:
            self._cancel_tally(board)
        if board.key not in self._tally_timers:
            self._tally_timers[board.key] = self.plugin.after(self.tally_quiet_s(board), self._tally_due, board)

    def _tally_due(self, board):
        self._tally_timers.pop(board.key, None)
        if self.boards.get(board.key) is not board:
            return
        if self.pending.get(board.key) or board.unsent:
            return              # more of ours to go: its own tally follows it
        self._send_tally(board)

    def tally_of(self, board):
        """Our tally of the board, as we hold it now."""
        leave = set(board.unsent)
        return coding.Tally(board.owner, board.number, board.stamp(leave), board.tops(leave))

    def _send_tally(self, board):
        path = self.tally_path(board)
        if path is None or not board.batches():
            return
        self._cancel_tally(board)
        tally = self.tally_of(board)
        data = coding.encode_tally(tally, self.room())

        def gone(out):
            if self.boards.get(board.key) is board:
                self._keep_tally(board, self.me, tally)
                self.changed(board)

        self.air.send(Job(path, data, board=board, ride_s=TALLY_RIDE_S, on_gone=gone))

    def _keep_tally(self, board, call, tally):
        kept = self.tallies.setdefault(board.key, {})
        kept[call] = (self.clock(), tally)
        while len(kept) > TALLIES_KEPT:
            del kept[min(kept, key=lambda c: kept[c][0])]

    def _tally_heard(self, board, sender, tally, path):
        """A station's tally: what it names that we lack we ask for; what
        we hold that it lacks our own tally tells, unless another station
        tells it first."""
        if sender == self.me:
            return
        self._keep_tally(board, sender, tally)
        ours = board.tops(board.unsent)
        behind = any(top > tally.tops.get(author, 0) for author, top in ours.items())
        if not behind:
            self._cancel_tally(board)       # it says all we would
        elif self.tally_path(board) is not None:
            last = self._tally_answered.get(board.key)
            if last is None or self.clock() - last >= TALLY_ANSWER_GAP_S:
                self._tally_answered[board.key] = self.clock()
                self._cancel_tally(board)
                wait = self.random.uniform(*TALLY_ANSWER_S)
                self._tally_timers[board.key] = self.plugin.after(wait, self._tally_due, board)
        self._maybe_ask(board)
        self.changed(board)

    def freshness(self, board):
        """How sure we are we hold the whole board: (state, count, call,
        when). "missing": `count` batches known of and lacking; "fresh":
        `call`'s tally at `when` matched ours, or came after the last new
        batch; "unconfirmed": no such tally (`when` the latest heard, or
        None); "" for a sealed board lacking nothing, which its seals
        keep."""
        count = self.missing_count(board)
        if count or not board.opened:
            return ("missing", count, board.owner, None)
        if board.sealed:
            return ("", 0, None, None)
        stamp = board.stamp(board.unsent)
        since = self.last_new.get(board.key, 0)
        best = latest = None
        for call, (when, tally) in self.tallies.get(board.key, {}).items():
            if latest is None or when > latest:
                latest = when
            if (tally.stamp == stamp or when >= since) and (best is None or when > best[1]):
                best = (call, when)
        if best is not None:
            return ("fresh", 0, best[0], best[1])
        return ("unconfirmed", 0, None, latest)

    # --- Catching up by ourselves ------------------------------------------

    def is_open(self, board):
        return any(getattr(v, "is_open", lambda b: False)(board) for v in self.views)

    def board_shown(self, board):
        """A board's tab opened: a board found lacking is caught up on."""
        self._maybe_ask(board)

    def _catch_up_on(self, board):
        """Boards we ask for by ourselves: on D2G and another station's,
        open in a tab or drawn on lately."""
        if board.home != "net" or not self.can_request(board):
            return False
        return self.is_open(board) or self.clock() - self.last_new.get(board.key, -1e18) <= CATCH_UP_RECENT_S

    def _ask_wait_s(self, board):
        others = self._others_asked.get(board.key)
        held = max(0.0, others + REQUEST_GAP_S - self.clock()) if others is not None else 0.0
        return max(self.request_wait_s(board), held)

    def _maybe_ask(self, board):
        """A board found lacking is asked for after a few seconds, unless
        another station asks first; at most AUTO_ASKS times with nothing
        new between."""
        key = board.key
        if not self.missing(board) or not self._catch_up_on(board) or self._auto_asks.get(key, 0) >= AUTO_ASKS:
            t = self._ask_timers.pop(key, None)
            if t is not None:
                t.cancel()
            return
        if key in self._ask_timers:
            return
        wait = self._ask_wait_s(board) + self.random.uniform(*ASK_S)
        self._ask_timers[key] = self.plugin.after(wait, self._auto_ask, board)

    def _auto_ask(self, board):
        self._ask_timers.pop(board.key, None)
        if self.boards.get(board.key) is not board:
            return
        if self.missing(board) and self._catch_up_on(board) and self._ask_wait_s(board) == 0:
            if self.request(board) == "broadcast":
                self._auto_asks[board.key] = self._auto_asks.get(board.key, 0) + 1
        self._maybe_ask(board)

    # --- Hearing ----------------------------------------------------------

    def _opened(self, m):
        """Telautograph's name clicked on a notice line: the board it was
        about, in its tab; the Boards list when that board isn't here."""
        self._show(self.board_of(m.data))

    def board_of(self, data):
        """The board a record of ours or a station's is about, if we hold it."""
        rec = coding.decode_any(data)
        if isinstance(rec, coding.Copies):
            rec = next((b for b in (coding.decode(d) for _, _, d in rec.copies) if b is not None), None)
        if rec is None or not hasattr(rec, "owner"):
            return None
        if self.is_deleted(rec.owner, rec.board):
            return None
        return self.boards.get((rec.owner, rec.board))

    def _heard(self, m):
        rec = coding.decode_any(m.data)
        if rec is None:
            return
        time = m.time if m.time is not None else self.clock()
        home = "ragchew" if m.path == "session" else "net"
        if isinstance(rec, coding.Batch):
            if self.is_deleted(rec.owner, rec.board):
                return
            board = self.board(rec.owner, rec.board, home)
            if m.path == "session":
                self.joined.add(board.key)
            if m.sealed and not board.sealed_heard:
                # A sealed board, though its Open entry may be lost: what
                # we draw on it goes sealed too.
                board.sealed_heard = True
                self.store.note(board, sealed=True)
            self._take(board, [(m.sender, time, rec, m.data)])
        elif isinstance(rec, coding.Request):
            if m.path != "broadcast" or m.sender == self.me:
                return
            board = self.boards.get((rec.owner, rec.board))
            if board is None or board.home != "net":
                return
            if rec.owner == self.me and m.for_me:
                self._asked(board, m.sender, rec)
            elif rec.owner != self.me:
                # Another station asks: its copies may bring what we lack.
                self._others_asked[board.key] = self.clock()
                t = self._ask_timers.pop(board.key, None)
                if t is not None:
                    t.cancel()
                self._maybe_ask(board)
        elif isinstance(rec, coding.Tally):
            if not self.is_deleted(rec.owner, rec.board) and (rec.owner, rec.board) in self.boards:
                self._tally_heard(self.boards[(rec.owner, rec.board)], m.sender, rec, m.path)
        elif isinstance(rec, coding.Copies):
            taken = {}
            for author, t, data in rec.copies:
                b = coding.decode(data)
                if b is None or self.is_deleted(b.owner, b.board):
                    continue
                board = self.board(b.owner, b.board, home)
                if m.path == "session":
                    self.joined.add(board.key)
                if m.sealed and not board.sealed_heard:
                    board.sealed_heard = True
                    self.store.note(board, sealed=True)
                taken.setdefault(board.key, []).append((author, t, b, data))
            for key, items in taken.items():
                self._take(self.boards[key], items)
        elif isinstance(rec, coding.Invite):
            if self.is_deleted(rec.owner, rec.board):
                if not m.for_me:
                    return
                self.store.undelete((rec.owner, rec.board))    # shown to us anew: welcome again
            board = self.board(rec.owner, rec.board, home)
            if rec.title and not board.opened and board.hint != rec.title:
                board.hint = rec.title
                self.store.note(board, hint=rec.title)
            if m.for_me:
                tab = "session" if m.path == "session" else "broadcast"
                self.plugin.note("%s shows you %s: it is on %s's menu, Telautograph > Boards from %s."
                                 % (m.sender, _named(board), rec.owner, rec.owner), tab=tab, call=m.sender)
            self.changed(board)
            self.update_menu()
        elif isinstance(rec, coding.Have):
            if m.path != "session" or m.sender != self.partner or self.is_deleted(rec.owner, rec.board):
                return
            board = self.board(rec.owner, rec.board, "ragchew")
            self.joined.add(board.key)
            lacking = board.lacking(rec)
            ours = [(a, n) for a, n, t, d in lacking if (a, n) in board.unsent]
            copies = [c for c in lacking if (c[0], c[1]) not in board.unsent]
            if copies:
                self._send_copies(board, copies)
            for _, n in ours:
                if board.home != "net":
                    self._put_on_air(board, n)
            if board.key not in self._have_sent:
                self._send_have(board)
            self.changed(board)
            self.update_menu()

    def _take(self, board, items):
        """Batches heard [(author, time, Batch, bytes)]: kept, and drawn out."""
        new = []
        for author, time, b, data in items:
            data = data if data is not None else coding.encode_batch(b)
            if board.add(author, time, b, data):
                self.store.append(board, author, time, data)
                new.extend(Ref(author, b.batch, i) for i in range(len(b.entries)))
        if not new:
            return
        self.last_new[board.key] = self.clock()
        self._auto_asks.pop(board.key, None)
        self._plan_tally(board)
        self._maybe_ask(board)
        self._arrive(board, new)
        self.changed(board)
        self.update_menu()

    # --- Drawing out what arrives ------------------------------------------

    def _arrive(self, board, refs):
        now = self.clock()
        queue = [a for a in self.arrivals.get(board.key, []) if a.end > now]
        start = max(now, queue[-1].end if queue else now)
        for ref in refs:
            d = board.find(ref)
            if d is None:
                continue
            if start - now > DRAW_AHEAD_S:
                break
            length = _draw_time(d.points) if d.entry.kind == coding.STROKE else DRAW_MIN_S
            queue.append(Arrival(ref, start, length))
            start += length
        self.arrivals[board.key] = queue

    def drawing_out(self, board):
        """{Ref: how much of it to draw, 0 to 1} for marks still arriving;
        empty when none are."""
        now = self.clock()
        queue = [a for a in self.arrivals.get(board.key, []) if a.end > now]
        if queue:
            self.arrivals[board.key] = queue
        else:
            self.arrivals.pop(board.key, None)
        return {a.ref: max(0.0, min(1.0, (now - a.start) / a.length)) for a in queue}

    # --- What the tabs say -------------------------------------------------

    def where(self, board):
        """Where the board's marks go, in words."""
        if board.key in self.joined and self.partner:
            if board.home == "net":
                return "on D2G, and in the ragchew with %s" % self.partner
            return "in the ragchew with %s" % self.partner
        if board.home == "net":
            if board.sealed and not self.plugin.seals:
                return "on D2G, unsealed (May seal is off in Ragtime's Settings > Plugins)"
            return "on D2G, sealed" if board.sealed else "on D2G"
        return "a ragchew board: it goes when you show it in a ragchew"

    def seal_words(self, board):
        """How the seals over our batches stand: "" when there is nothing
        to say."""
        n = len(self.awaiting_seal.get(board.key, ()))
        if n:
            return "%d of yours waiting for their seal" % n
        return "yours sealed" if self.sealed_ours.get(board.key) else ""

    def request_words(self, board):
        """Asks for the board, ours or theirs, in words: "" for none."""
        if board.owner == self.me:
            asks = sorted(self.requests.get(board.key, {}))
            return "%s asks for it (Board > Answer)" % ", ".join(asks) if asks else ""
        if not self.can_request(board):
            return ""
        if self.request_wait_s(board) > 0:
            return "asked %s for it" % board.owner
        if self.missing(board):
            if board.key in self._ask_timers:
                return "asking %s for it shortly" % board.owner
            return "Board > Request this board"
        return ""

    def ref_of(self, board, entry):
        """The Ref of an entry of ours already sent, by identity."""
        for d in board.live():
            if d.entry is entry:
                return d.ref
        return None


def _draw_time(points):
    length = sum(((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5 for (x0, y0), (x1, y1) in zip(points, points[1:]))
    return max(DRAW_MIN_S, min(DRAW_MAX_S, length * DRAW_S_PER_UNIT))


def _label(title):
    return title if len(title) <= 48 else title[:47] + "…"


__all__ = ["Telautograph", "QUIET_S", "QUIET_SESSION_S", "REQUEST_GAP_S", "Ref"]

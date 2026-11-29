"""A pretend Ragtime for a plugin's tests: no window, no radio, no process.

`FakeRagtime` plays Ragtime's end of the wire (docs/PLUGINS.md) in
memory, as the real one would answer: it answers hello, takes sends and
moves them through their states, keeps the menu and the notes, and lets
a test play the operator (`invoke_menu`, `raise_window`) and the air
(`hear`, `start_session`, `hold`). `pair(a, b)` joins two of them, so
what one transmits the other hears, as two stations on the bench.

    fake = FakeRagtime(call="AG7EW")
    plugin = make_my_plugin()
    fake.attach(plugin)
    fake.pump()
    fake.invoke_menu("hello", "K7ABC")
    fake.pump()
    assert fake.sent[0].to == "K7ABC"

Nothing runs by itself: `pump()` lets both ends handle what is waiting,
and `advance(seconds)` moves the clock (and the plugin's timers) on.
"""

import json
import re

from .plugin import (
    API_VERSION,
    INVALID_PARAMS,
    INVALID_REQUEST,
    METHOD_NOT_FOUND,
    NOT_STARTED,
    API_NOT_SPOKEN,
    WRONG_APP,
    MAX_NOTE,
    MAX_NOTICE,
    b64decode,
    b64encode,
)

_CALL = re.compile(r"^[A-Z0-9/-]{1,10}$")


def valid_call(call):
    return isinstance(call, str) and bool(_CALL.match(call))


def _plain(text):
    return all(0x20 <= ord(c) != 0x7F for c in text)


class FakeClock:
    """A clock that moves only when told: `monotonic()` for the plugin's
    timers, `wall()` for the Unix times Ragtime would send."""

    def __init__(self, wall=1795905000.0):
        self.now = 0.0
        self.wall_start = float(wall)

    def __call__(self):
        return self.now

    def wall(self):
        return int(self.wall_start + self.now)


class Sent:
    """A message the plugin sent, as the fake took it."""

    def __init__(self, mid, path, to, data, notice, start, sealed=False):
        self.id = mid
        self.path = path
        self.to = to
        self.data = data
        self.notice = notice
        self.start = start
        self.sealed = sealed
        self.state = "accepted"
        self.time = None
        self.made = None
        self.lost = False       # the paired fake didn't hear it (lose_next)

    def __repr__(self):
        return "Sent(%d, %s to %s, %r, %s)" % (self.id, self.path, self.to, self.data, self.state)


class FakeRagtime:
    """Ragtime's end of one plugin's wire, in memory.

    `call` and `locator` are this station's. `app` (optional) is the app
    number the plugin's manifest would name; a hello with another is
    refused, as Ragtime refuses it. `auto=True` (the default) transmits
    what waits on each `pump()`; `auto=False` leaves that to
    `transmit()`. `seals=True` lets the plugin send sealed, as a manifest
    with "seals": true and the operator's May seal would: a sealed
    message's seal goes `SEAL_AFTER_S` after it, or at `seal()`, and a
    paired fake that lost it (`lose_next`) then hears it mended."""

    SEAL_AFTER_S = 60

    VERSION = "0.0-fake"

    def __init__(self, call="AG7EW", locator="CN85pm", app=None, clock=None, auto=True,
                 room_broadcast=229, room_session=4096, seals=False):
        self.call = call
        self.locator = locator
        self.app = app
        self.clock = clock or FakeClock()
        self.auto = auto
        self.room = {"broadcast": room_broadcast, "session": room_session}
        self.plugin = None
        self.peer = None
        self.started = False
        self.stopped = False
        self.hello = None
        self.max_data = None

        # The link, as `transport` says it.
        self.host_up = True
        self.held = {"broadcast": None, "session": None}
        self.mode = "n10-r1/2"
        self.partner = None
        self.partner_has_app = None
        self.seconds_left = 60.0
        self.window_s = 600
        self.seals = seals
        self._lose = 0

        # What the plugin did.
        self.sent = []          # every Sent, in order
        self.notes = []         # (tab, text, call)
        self.menu = []
        self.menu_for = {}
        self.call_requests = []  # (call, why)
        self.active = 0          # operator.active calls
        self.errors = []         # (method, code) of requests refused
        self.answers = {}        # id of a request of ours -> result or error

        self._from_plugin = []
        self._deliver = None
        self._next_id = 1
        self._next_request = 1
        self._reject_next = None

    # --- The wire, as the plugin sees it ----------------------------------

    def start(self, deliver):
        self._deliver = deliver

    def write(self, line):
        self._from_plugin.append(line)

    def _to_plugin(self, obj):
        if self.stopped:
            return
        self._deliver(json.dumps(obj, separators=(",", ":")))

    def notify(self, method, params=None):
        msg = {"jsonrpc": "2.0", "method": method}
        if params is not None:
            msg["params"] = params
        self._to_plugin(msg)

    def request(self, method, params=None):
        rid = "rt%d" % self._next_request
        self._next_request += 1
        msg = {"jsonrpc": "2.0", "id": rid, "method": method}
        if params is not None:
            msg["params"] = params
        self._to_plugin(msg)
        return rid

    def _answer(self, rid, result):
        self._to_plugin({"jsonrpc": "2.0", "id": rid, "result": result})

    def _refuse(self, rid, method, code, message):
        self.errors.append((method, code))
        self._to_plugin({"jsonrpc": "2.0", "id": rid, "error": {"code": code, "message": message}})

    # --- Joining ----------------------------------------------------------

    def attach(self, plugin):
        """Give the plugin this fake as its wire (and the fake's clock),
        and start it: its hello is waiting."""
        self.plugin = plugin
        plugin._clock = self.clock
        plugin.start(wire=self)

    # --- Turning the handle -----------------------------------------------

    def pump(self, limit=1000):
        """Let both ends handle everything waiting, until quiet."""
        pump(self, limit=limit)

    def advance(self, seconds):
        """Move the clock on, pumping as the plugin's timers come due."""
        advance(seconds, self)

    def _step(self):
        did = False
        while self._from_plugin:
            did = True
            line = self._from_plugin.pop(0)
            self._line(line)
        if self.plugin is not None and self.plugin.running:
            if self.plugin._step(0.0):
                did = True
        if self.auto and self.transmit():
            did = True
        if self.auto and self._seal_due():
            did = True
        return did

    # --- Lines from the plugin --------------------------------------------

    def _line(self, line):
        if isinstance(line, bytes):
            line = line.decode("utf-8")
        assert line.endswith("\n"), "a line must end with a newline"
        assert "\n" not in line[:-1], "one message per line"
        msg = json.loads(line)
        assert msg.get("jsonrpc") == "2.0", "every message says jsonrpc 2.0"
        if "method" not in msg:
            rid = msg.get("id")
            self.answers[rid] = msg.get("error") or msg.get("result")
            return
        rid = msg.get("id")
        if rid is None:
            return                       # a notification: Ragtime takes none from plugins
        method = msg["method"]
        p = msg.get("params") or {}
        if method != "hello" and not self.started:
            return self._refuse(rid, method, NOT_STARTED, "hello first")
        handler = {
            "hello": self._hello,
            "ping": lambda rid, p: self._answer(rid, {}),
            "send": self._send,
            "transport.get": lambda rid, p: self._answer(rid, self.transport()),
            "menu.set": self._menu_set,
            "menu.set_for": self._menu_set_for,
            "chat.note": self._note,
            "session.request_call": self._request_call,
            "operator.active": self._operator_active,
        }.get(method)
        if handler is None:
            return self._refuse(rid, method, METHOD_NOT_FOUND, "no such method")
        if not isinstance(p, dict):
            return self._refuse(rid, method, INVALID_REQUEST, "params must be an object")
        handler(rid, p)

    def _hello(self, rid, p):
        if p.get("api") != API_VERSION:
            return self._refuse(rid, "hello", API_NOT_SPOKEN, "this Ragtime speaks 1")
        if self.app is not None and p.get("app") != self.app:
            return self._refuse(rid, "hello", WRONG_APP, "not the manifest's app")
        if not isinstance(p.get("app"), int):
            return self._refuse(rid, "hello", INVALID_PARAMS, "hello needs api and app")
        self.hello = p
        self.max_data = p.get("max_data")
        self.started = True
        self._answer(rid, {
            "api": API_VERSION,
            "ragtime": self.VERSION,
            "call": self.call,
            "locator": self.locator,
            "max_data": self.limits(),
            "seals": bool(self.seals),
        })
        self.notify("transport", self.transport())

    def limits(self):
        cap = self.max_data
        return {path: (min(room, cap) if cap else room) for path, room in self.room.items()}

    def _send(self, rid, p):
        path = p.get("path")
        if path not in ("broadcast", "session"):
            return self._refuse(rid, "send", INVALID_PARAMS, "path")
        try:
            data = b64decode(p.get("data", ""))
        except ValueError:
            return self._refuse(rid, "send", INVALID_PARAMS, "data must be base64")
        to = p.get("to", "")
        notice = p.get("notice", "")
        start = p.get("start", False)
        sealed = p.get("sealed", False)
        if not isinstance(to, str) or not isinstance(notice, str) or not isinstance(start, bool) \
                or not isinstance(sealed, bool):
            return self._refuse(rid, "send", INVALID_PARAMS, "to, notice, start, sealed")
        sealed = sealed and path == "broadcast"
        mid = self._next_id
        self._next_id += 1

        def reject(reason, retry, after_s=None):
            r = {"id": mid, "state": "rejected", "reason": reason, "retry": retry}
            if after_s is not None:
                r["after_s"] = after_s
            self._answer(rid, r)

        taken = len(data) + (len(notice.encode("utf-8")) + 1 if notice else 0)
        if len(notice.encode("utf-8")) > MAX_NOTICE or not _plain(notice):
            return reject("bad_notice", "no")
        if taken > self.limits()[path] or (not data and not notice):
            return reject("too_big", "no")
        if to and not valid_call(to):
            return reject("bad_to", "no")
        if not self.host_up or not self.call:
            return reject("host_down", "when_ready")
        if path == "session":
            if not self.partner:
                return reject("no_session", "when_ready")
            if to and to != self.partner:
                return reject("bad_to", "no")
        if sealed and not self.seals:
            return reject("no_seals", "no")
        if self._waiting() >= 8:
            return reject("queue_full", "after", 5.0)
        if self._reject_next is not None:
            reason, retry, after_s = self._reject_next
            self._reject_next = None
            return reject(reason, retry, after_s)

        s = Sent(mid, path, to or None, data, notice or None, start, sealed)
        self.sent.append(s)
        self._answer(rid, {"id": mid, "state": "accepted"})
        self._queue(s)

    def _queue(self, s):
        held = self.held.get(s.path)
        state = {"id": s.id, "state": "queued", "why": "held" if held else "channel"}
        if held:
            state["held"] = held
        s.state = "queued"
        self.notify("send.state", state)

    def _waiting(self):
        return sum(1 for s in self.sent if s.state in ("accepted", "queued"))

    def _menu_set(self, rid, p):
        items = p.get("items")
        why = _check_items(items, top=True)
        if why:
            return self._refuse(rid, "menu.set", INVALID_PARAMS, why)
        self.menu = items
        self._answer(rid, {})

    def _menu_set_for(self, rid, p):
        call = p.get("call")
        items = p.get("items")
        why = _check_items(items, top=True)
        if not valid_call(call):
            why = "call must be a callsign"
        if why:
            return self._refuse(rid, "menu.set_for", INVALID_PARAMS, why)
        if items:
            if call not in self.menu_for and len(self.menu_for) >= 32:
                return self._refuse(rid, "menu.set_for", INVALID_PARAMS, "items for more than 32 stations")
            self.menu_for[call] = items
        else:
            self.menu_for.pop(call, None)
        self._answer(rid, {})

    def _note(self, rid, p):
        tab, text = p.get("tab"), p.get("text")
        if tab not in ("broadcast", "session") or not isinstance(text, str) or not text \
                or len(text) > MAX_NOTE or not _plain(text):
            return self._refuse(rid, "chat.note", INVALID_PARAMS, "tab and text")
        self.notes.append((tab, text, p.get("call")))
        self._answer(rid, {})

    def _request_call(self, rid, p):
        call = p.get("call")
        if not valid_call(call) or call == self.call:
            return self._answer(rid, {"asked": False, "reason": "bad_call"})
        if self.partner:
            return self._answer(rid, {"asked": False, "reason": "busy"})
        if not self.host_up:
            return self._answer(rid, {"asked": False, "reason": "host_down"})
        self.call_requests.append((call, p.get("why", "")))
        self._answer(rid, {"asked": True})

    def _operator_active(self, rid, p):
        self.active += 1
        self._answer(rid, {})

    # --- The air ----------------------------------------------------------

    def transmit(self):
        """Send everything waiting that isn't held: transmitted, and in a
        ragchew delivered too. A paired fake hears it. True if anything
        went."""
        did = False
        for s in self.sent:
            if s.state != "queued" or self.held.get(s.path):
                continue
            if not self.host_up or (s.path == "session" and not self.partner):
                continue
            did = True
            s.state = "transmitted"
            s.time = self.clock.wall()
            s.made = s.time
            self.notify("send.state", {"id": s.id, "state": "transmitted", "time": s.time, "made": s.made})
            if self._lose > 0 and s.path == "broadcast":
                self._lose -= 1
                s.lost = True
            elif self.peer is not None:
                self.peer._heard_from(self, s)
            if s.path == "session":
                s.state = "delivered"
                self.notify("send.state", {"id": s.id, "state": "delivered"})
        return did

    def lose_next(self, n=1):
        """The next `n` messages on D2G go on the air but the paired fake
        doesn't hear them (a sealed one comes to it mended at its seal)."""
        self._lose += n

    def seal(self):
        """The seal over every sealed message transmitted goes now: each is
        `sealed`, and one the pair lost comes to it, repaired. True if any
        was."""
        did = False
        for s in self.sent:
            if not s.sealed or s.state != "transmitted":
                continue
            did = True
            s.state = "sealed"
            self.notify("send.state", {"id": s.id, "state": "sealed"})
            if s.lost and self.peer is not None:
                s.lost = False
                self.peer._heard_from(self, s, repaired=True)
        return did

    def _seal_due(self):
        now = self.clock.wall()
        if any(s.sealed and s.state == "transmitted" and now - s.time >= self.SEAL_AFTER_S for s in self.sent):
            return self.seal()
        return False

    def _heard_from(self, other, s, repaired=False):
        if s.path == "session" and self.partner != other.call:
            return
        self.hear(s.data, other.call, to=s.to, path=s.path, notice=s.notice, start=s.start,
                  locator=other.locator, time=s.made, sealed=s.sealed, repaired=repaired)

    def hear(self, data, sender, to=None, path="broadcast", notice=None, start=False, snr=None,
             locator=None, time=None, sealed=False, repaired=False):
        """Another station's App record for this plugin, heard."""
        p = {
            "path": path,
            "from": sender,
            "for_me": not to or to == self.call,
            "data": b64encode(data),
            "start": bool(start),
            "time": self.clock.wall() if time is None else time,
            "heard": self.clock.wall(),
        }
        if to:
            p["to"] = to
        if notice:
            p["notice"] = notice
        if snr is not None:
            p["snr"] = snr
        if locator:
            p["locator"] = locator
        if sealed:
            p["sealed"] = True
        if repaired:
            p["repaired"] = True
        self.notify("message", p)

    # --- The operator and the link ----------------------------------------

    def transport(self):
        b = {"ready": self.host_up and not self.held["broadcast"], "mode": self.mode}
        if self.held["broadcast"]:
            b["held"] = self.held["broadcast"]
        s = {"up": bool(self.partner)}
        if self.partner:
            s["partner"] = self.partner
            s["ready"] = self.host_up and not self.held["session"]
            if self.held["session"]:
                s["held"] = self.held["session"]
        else:
            s["ready"] = False
        return {
            "host": "up" if self.host_up else "down",
            "broadcast": b,
            "session": s,
            "budget": {"seconds_left": self.seconds_left, "window_s": self.window_s},
        }

    def _transport_changed(self):
        if self.started:
            self.notify("transport", self.transport())

    def invoke_menu(self, item, call, source="stations"):
        self.notify("menu.invoked", {"item": item, "call": call, "from": source})

    def raise_window(self):
        self.notify("window.raise", {})

    def set_host(self, up):
        self.host_up = bool(up)
        self._transport_changed()

    def hold(self, reason, path=None):
        """Hold sending ("paused", "away", ...) on one path or both."""
        for p in ([path] if path else ["broadcast", "session"]):
            self.held[p] = reason
            for s in self.sent:
                if s.path == p and s.state == "queued":
                    self.notify("send.state", {"id": s.id, "state": "queued", "why": "held", "held": reason})
        self._transport_changed()

    def release(self, path=None):
        for p in ([path] if path else ["broadcast", "session"]):
            self.held[p] = None
        self._transport_changed()

    def reject_next(self, reason="budget", retry="after", after_s=30.0):
        """The next send is rejected, whatever it is."""
        self._reject_next = (reason, retry, after_s if retry == "after" else None)

    def set_station(self, call=None, locator=None):
        if call is not None:
            self.call = call
        if locator is not None:
            self.locator = locator
        self.notify("station", {"call": self.call, "locator": self.locator})

    def set_room(self, broadcast=None, session=None):
        if broadcast is not None:
            self.room["broadcast"] = broadcast
        if session is not None:
            self.room["session"] = session
        self.notify("limits", {"max_data": self.limits(), "seals": bool(self.seals)})

    def set_seals(self, may):
        """The operator ticks or unticks May seal."""
        self.seals = bool(may)
        self.notify("limits", {"max_data": self.limits(), "seals": self.seals})

    def start_session(self, partner, has_app=None):
        """A ragchew with `partner` starts. With `has_app` given, the
        partner's Hello comes too, saying whether it runs this app."""
        self.partner = partner
        self.partner_has_app = has_app
        self.notify("session", {"state": "started", "partner": partner})
        if has_app is not None:
            self.notify("session", {"state": "started", "partner": partner, "has_app": bool(has_app)})
        self._transport_changed()

    def end_session(self, reason="left"):
        partner = self.partner
        self.partner = None
        self.partner_has_app = None
        undelivered = [s.id for s in self.sent if s.path == "session" and s.state == "transmitted"]
        for s in self.sent:
            if s.path == "session" and s.state == "queued":
                s.state = "rejected"
                self.notify("send.state", {"id": s.id, "state": "rejected", "reason": "session_ended",
                                           "retry": "when_ready"})
        p = {"state": "ended", "partner": partner, "reason": reason}
        if undelivered:
            p["undelivered"] = undelivered
        self.notify("session", p)
        self._transport_changed()

    def ping(self):
        return self.request("ping")

    def shutdown(self):
        """Ragtime's shutdown request; then stdin closes."""
        rid = self.request("shutdown")
        self.pump()
        self.close()
        return rid

    def close(self):
        """Close the plugin's stdin, as when Ragtime goes away."""
        if not self.stopped:
            self._deliver(None)
            self.stopped = True


def _check_items(items, top):
    if not isinstance(items, list):
        return "items must be a list"
    if len(items) > 12:
        return "at most 12 items"
    for item in items:
        if not isinstance(item, dict):
            return "an item must be an object"
        if not isinstance(item.get("id"), str) or not item["id"] or len(item["id"]) > 32:
            return "an item's id: a string of at most 32 characters"
        if not isinstance(item.get("label"), str) or not item["label"] or len(item["label"]) > 48:
            return "an item's label: a string of at most 48 characters"
        if item.get("needs", "any") not in ("any", "broadcast", "session"):
            return "needs: any, broadcast or session"
        if "check" in item and not isinstance(item["check"], bool):
            return "check must be true or false"
        if "items" in item:
            if not top:
                return "submenus are one level deep"
            why = _check_items(item["items"], top=False)
            if why:
                return why
    return None


def pair(a, b):
    """Join two fakes as two stations on one air: what either transmits,
    the other hears (in a ragchew, when each has the other as partner).
    They share `a`'s clock."""
    a.peer = b
    b.peer = a
    b.clock = a.clock
    if b.plugin is not None:
        b.plugin._clock = a.clock


def start_session(a, b, has_app=True):
    """A ragchew between two paired fakes."""
    a.start_session(b.call, has_app)
    b.start_session(a.call, has_app)


def pump(*fakes, limit=1000):
    """Let every fake and its plugin handle what is waiting, until all are
    quiet. Pumping one fake pumps its pair too."""
    seen = []
    for f in fakes:
        for g in (f, f.peer):
            if g is not None and g not in seen:
                seen.append(g)
    for _ in range(limit):
        if not any([f._step() for f in seen]):
            return
    raise AssertionError("still busy after %d rounds: do the two ends answer each other for ever?" % limit)


def advance(seconds, *fakes, step=0.1):
    """Move the shared clock on by `seconds`, in small steps, pumping as
    the plugins' timers come due."""
    clock = fakes[0].clock
    end = clock.now + seconds
    pump(*fakes)
    while clock.now < end:
        clock.now = min(end, clock.now + step)
        pump(*fakes)

"""A plugin's end of Ragtime's plugin API, version 1 (docs/PLUGINS.md).

`Plugin` speaks JSON-RPC 2.0 to Ragtime over the process's stdin and
stdout, one message per line. It says hello, answers Ragtime's pings and
shutdown, keeps what Ragtime last said of the link and the station, and
follows each message the plugin sends through its states. The plugin's
own code sees plain Python: bytes, callsigns and callbacks.

Everything happens on one thread: the one that calls `run()` (or
`poll()`, from a GUI's own loop). Handlers run there, and so must calls
into the plugin. Another thread hands work over with `call_soon()`.
"""

import base64
import binascii
import heapq
import itertools
import json
import os
import queue
import sys
import threading
import time

API_VERSION = 1

# What one notice may hold, in bytes of UTF-8 (PLUGINS.md, "Sending").
MAX_NOTICE = 48
# What one chat.note may hold, in characters.
MAX_NOTE = 200

# Ragtime's error codes, beside JSON-RPC's own (PLUGINS.md, "Errors").
PARSE_ERROR = -32700
INVALID_REQUEST = -32600
METHOD_NOT_FOUND = -32601
INVALID_PARAMS = -32602
NOT_STARTED = -32002
API_NOT_SPOKEN = -32003
WRONG_APP = -32004


class RpcError(Exception):
    """A JSON-RPC error answer: `code`, `message` and maybe `data`."""

    def __init__(self, code, message, data=None):
        super().__init__("%s (%d)" % (message, code))
        self.code = code
        self.message = message
        self.data = data


def b64encode(data):
    return base64.b64encode(bytes(data)).decode("ascii")


def b64decode(text):
    if not isinstance(text, str):
        raise ValueError("base64 must be a string")
    try:
        return base64.b64decode(text.encode("ascii"), validate=True)
    except (binascii.Error, UnicodeEncodeError) as e:
        raise ValueError("not base64: %s" % e)


def menu_item(id, label, needs=None, check=None, items=None):
    """One item for `set_menu` or `set_menu_for` (PLUGINS.md, "The
    callsign menu"). `needs` is "any", "broadcast" or "session"; `check`
    makes it a tick box, ticked or not; `items` makes it a submenu."""
    item = {"id": id, "label": label}
    if needs is not None:
        item["needs"] = needs
    if check is not None:
        item["check"] = bool(check)
    if items is not None:
        item["items"] = list(items)
    return item


class Message:
    """An App record for this plugin that Ragtime heard."""

    def __init__(self, params):
        self.raw = params
        self.path = params.get("path", "broadcast")
        self.sender = params.get("from", "")
        self.to = params.get("to")
        self.for_me = bool(params.get("for_me", False))
        self.data = b64decode(params.get("data", ""))
        self.notice = params.get("notice")
        self.start = bool(params.get("start", False))
        self.sealed = bool(params.get("sealed", False))
        self.repaired = bool(params.get("repaired", False))
        self.time = params.get("time")
        self.heard = params.get("heard")
        self.snr = params.get("snr")
        self.locator = params.get("locator")

    def __repr__(self):
        return "Message(%s from %s to %s, %d bytes)" % (self.path, self.sender, self.to, len(self.data))


class Transport:
    """What Ragtime last said of the link (the `transport` notification)."""

    def __init__(self, params=None):
        self.raw = params or {}
        b = self.raw.get("broadcast") or {}
        s = self.raw.get("session") or {}
        budget = self.raw.get("budget") or {}
        self.host_up = self.raw.get("host") == "up"
        self.broadcast_ready = bool(b.get("ready", False))
        self.broadcast_held = b.get("held")
        self.mode = b.get("mode")
        self.session_up = bool(s.get("up", False))
        self.partner = s.get("partner")
        self.session_ready = bool(s.get("ready", False))
        self.session_held = s.get("held")
        self.seconds_left = budget.get("seconds_left")
        self.window_s = budget.get("window_s")

    def ready(self, path):
        """Would a message on `path` ("broadcast" or "session") go now?"""
        return self.session_ready if path == "session" else self.broadcast_ready

    def held(self, path):
        return self.session_held if path == "session" else self.broadcast_held

    def __repr__(self):
        return "Transport(%r)" % (self.raw,)


class Outgoing:
    """One message the plugin sent, followed through its states.

    `state` is "sending" until Ragtime answers, then "accepted", "queued",
    "transmitted", "sealed" (sent sealed on D2G: its seal has gone),
    "delivered" (ragchew only) or "rejected". `lost` is set when a ragchew
    ended with it transmitted and never delivered. Once transmitted,
    `time` is when it went and `made` the time in its record's header, as
    the far end hears it.
    """

    def __init__(self, path, to, data, notice, start, on_state, sealed=False):
        self.path = path
        self.to = to
        self.data = data
        self.notice = notice
        self.start = start
        self.sealed = sealed and path == "broadcast"
        self.on_state = on_state
        self.id = None
        self.state = "sending"
        self.why = None
        self.held = None
        self.reason = None
        self.retry = None
        self.after_s = None
        self.time = None
        self.made = None
        self.lost = False

    @property
    def rejected(self):
        return self.state == "rejected"

    @property
    def gone(self):
        """It went on the air (it may still be delivered, or sealed)."""
        return self.state in ("transmitted", "sealed", "delivered")

    @property
    def done(self):
        """Nothing more will happen to it."""
        if self.state in ("rejected", "delivered", "sealed") or self.lost:
            return True
        return self.state == "transmitted" and self.path == "broadcast" and not self.sealed

    def _apply(self, params):
        self.state = params.get("state", self.state)
        self.why = params.get("why") if self.state == "queued" else None
        self.held = params.get("held") if self.state == "queued" else None
        if self.state == "transmitted":
            self.time = params.get("time")
            self.made = params.get("made")
        if self.state == "rejected" or "reason" in params:
            self.reason = params.get("reason")
            self.retry = params.get("retry")
        self.after_s = params.get("after_s")

    def __repr__(self):
        return "Outgoing(id=%s, %s, %s)" % (self.id, self.path, self.state)


class Timer:
    """A callback due later, from `Plugin.after`. `cancel()` stops it."""

    def __init__(self, due, fn):
        self.due = due
        self.fn = fn
        self.cancelled = False

    def cancel(self):
        self.cancelled = True


class _StdioWire:
    """The real wire: Ragtime's lines on stdin, ours on stdout.

    The plugin's stdout belongs to the wire, so anything else printed
    there would break it: stdout's file descriptor is moved aside for the
    wire, and descriptor 1 and `sys.stdout` then go to stderr, the
    plugin's log."""

    def __init__(self):
        try:
            sys.stdout.flush()
            fd = os.dup(1)
            os.dup2(2, 1)
            self._out = os.fdopen(fd, "wb", buffering=0)
        except (OSError, ValueError, AttributeError):
            self._out = sys.stdout.buffer
        sys.stdout = sys.stderr

    def start(self, deliver):
        # Read the descriptor itself, not sys.stdin's buffer: a thread
        # blocked in a buffered read would stop the interpreter exiting.
        try:
            fd = sys.stdin.fileno()
        except (OSError, ValueError, AttributeError):
            fd = 0

        def read():
            pending = b""
            while True:
                try:
                    chunk = os.read(fd, 65536)
                except OSError:
                    chunk = b""
                if not chunk:
                    if pending:
                        deliver(pending)
                    deliver(None)
                    return
                pending += chunk
                while True:
                    end = pending.find(b"\n")
                    if end < 0:
                        break
                    deliver(pending[:end + 1])
                    pending = pending[end + 1:]

        threading.Thread(target=read, name="ragtime-plugin-stdin", daemon=True).start()

    def write(self, line):
        self._out.write(line)
        try:
            self._out.flush()
        except OSError:
            pass


class Plugin:
    """A Ragtime plugin. Make one, give it handlers, then `run()` it::

        plugin = Plugin(app=0xF000, name="Hello", version="1.0")

        @plugin.on_menu
        def menu(item, call, source):
            plugin.send(b"hi", to=call, notice="says hello")

        raise SystemExit(plugin.run())

    Handlers (each a decorator; several may be given for one event):

    - `on_ready()`: hello is answered; `call`, `max_data` and the rest
      are known, and the plugin may send.
    - `on_message(message)`: a `Message` for this app was heard.
    - `on_transport(transport)`: the link changed (`Transport`).
    - `on_session(state, partner, info)`: a ragchew "started" or
      "ended"; `info` is the notification's params (has_app, reason,
      undelivered).
    - `on_menu(item, call, source)`: the operator picked an item.
    - `on_window_raise()`: the operator asked for the plugin's window.
    - `on_station(call, locator)`: this station's callsign or locator
      changed.
    - `on_limits(max_data)`: the most a message may hold changed, or
      whether it may send sealed (`seals`).
    - `on_shutdown()`: Ragtime is stopping the plugin, or went away.
    """

    def __init__(self, app, name, version, max_data=None, wire=None, clock=None):
        self.app = int(app)
        self.name = name
        self.version = version
        self.requested_max_data = max_data
        self._wire = wire
        self._clock = clock or time.monotonic
        self._inbox = queue.Queue()
        self._lock = threading.Lock()
        self._ids = itertools.count(1)
        self._pending = {}              # our request id -> (on_result, on_error)
        self._outgoing = {}             # Ragtime's message id -> Outgoing
        self._early = {}                # send.state for an id not yet answered
        self._timers = []
        self._timer_order = itertools.count()
        self._handlers = {}
        self._stop_hooks = []
        self._started = False
        self.running = False
        self.ready = False
        self.failed = None
        self.api = None
        self.ragtime_version = None
        self.call = ""
        self.locator = ""
        self.max_data = {"broadcast": 0, "session": 0}
        self.seals = False          # it may send sealed: hello's answer and limits say
        self.transport = Transport()
        self.partner = None
        self.partner_has_app = None
        self.plugin_dir = os.environ.get("RAGTIME_PLUGIN_DIR") or os.getcwd()
        self.data_dir = os.environ.get("RAGTIME_DATA_DIR")

    # --- Handlers ---------------------------------------------------------

    def _register(self, event, fn):
        self._handlers.setdefault(event, []).append(fn)
        return fn

    def on_ready(self, fn):
        return self._register("ready", fn)

    def on_message(self, fn):
        return self._register("message", fn)

    def on_transport(self, fn):
        return self._register("transport", fn)

    def on_session(self, fn):
        return self._register("session", fn)

    def on_menu(self, fn):
        return self._register("menu", fn)

    def on_window_raise(self, fn):
        return self._register("window_raise", fn)

    def on_station(self, fn):
        return self._register("station", fn)

    def on_limits(self, fn):
        return self._register("limits", fn)

    def on_shutdown(self, fn):
        return self._register("shutdown", fn)

    def _fire(self, event, *args):
        for fn in list(self._handlers.get(event, ())):
            try:
                fn(*args)
            except Exception as e:      # a handler's mistake mustn't stop the plugin
                self._report(event, e)

    def _report(self, where, e):
        import traceback

        self.log("error in %s handler: %r" % (where, e))
        traceback.print_exc(file=sys.stderr)

    # --- Running ----------------------------------------------------------

    def start(self, wire=None):
        """Open the wire and say hello. `run()` and `attach_tk()` call
        this; tests hand in a wire of their own (`FakeRagtime`)."""
        if self._started:
            return
        self._started = True
        self.running = True
        if wire is not None:
            self._wire = wire
        if self._wire is None:
            self._wire = _StdioWire()
        self._wire.start(self._inbox.put)
        params = {"api": API_VERSION, "app": self.app, "name": self.name, "version": self.version}
        if self.requested_max_data is not None:
            params["max_data"] = int(self.requested_max_data)
        self.request("hello", params, self._hello_answered, self._hello_failed, before_ready=True)

    def run(self):
        """Run until Ragtime stops the plugin. Returns an exit status: 0,
        or 1 when hello was refused."""
        self.start()
        while self.running:
            self._step(self._wait_time())
        return 1 if self.failed else 0

    def poll(self, timeout=0.0):
        """Handle what has come and the timers that are due, waiting up to
        `timeout` seconds for something. For a GUI's own loop. Returns
        False once the plugin has stopped."""
        if not self._started:
            self.start()
        if self.running:
            self._step(min(timeout, self._wait_time()) if timeout else 0.0)
        return self.running

    def attach_tk(self, root, every_ms=50):
        """Drive the plugin from a tkinter window's loop: `root.mainloop()`
        then runs both, and the window closes when Ragtime stops the
        plugin."""
        self._stop_hooks.append(root.destroy)

        def tick():
            if self.poll():
                root.after(every_ms, tick)

        root.after(0, tick)

    def stop(self):
        """Stop running, as after Ragtime's shutdown."""
        if not self.running:
            return
        self.running = False
        self._fire("shutdown")
        for hook in self._stop_hooks:
            try:
                hook()
            except Exception:
                pass

    def call_soon(self, fn, *args):
        """Run `fn(*args)` on the plugin's thread, soon. Safe from any
        thread."""
        self._inbox.put(("call", fn, args))

    def after(self, seconds, fn, *args):
        """Run `fn(*args)` on the plugin's thread in `seconds`."""
        t = Timer(self._clock() + max(0.0, seconds), lambda: fn(*args))
        heapq.heappush(self._timers, (t.due, next(self._timer_order), t))
        return t

    def log(self, *words):
        """A line in the plugin's log (stderr), which Ragtime keeps."""
        print(*words, file=sys.stderr, flush=True)

    def _wait_time(self):
        while self._timers and self._timers[0][2].cancelled:
            heapq.heappop(self._timers)
        if not self._timers:
            return 1.0
        return max(0.0, min(1.0, self._timers[0][0] - self._clock()))

    def _step(self, timeout):
        """One turn: what came, then the timers due. True if anything
        happened."""
        did = False
        try:
            item = self._inbox.get(timeout=timeout) if timeout > 0 else self._inbox.get_nowait()
            while True:
                did = True
                self._take(item)
                if not self.running:
                    return did
                item = self._inbox.get_nowait()
        except queue.Empty:
            pass
        now = self._clock()
        while self.running and self._timers and self._timers[0][0] <= now:
            _, _, t = heapq.heappop(self._timers)
            if t.cancelled:
                continue
            did = True
            try:
                t.fn()
            except Exception as e:
                self._report("timer", e)
        return did

    def _take(self, item):
        if item is None:                # Ragtime closed our stdin
            self.stop()
            return
        if isinstance(item, tuple):
            _, fn, args = item
            try:
                fn(*args)
            except Exception as e:
                self._report("call_soon", e)
            return
        if isinstance(item, (bytes, bytearray)):
            item = item.decode("utf-8", "replace")
        if isinstance(item, str):
            item = item.strip()
            if not item:
                return
            try:
                item = json.loads(item)
            except ValueError:
                self.log("ignored a line from Ragtime that isn't JSON: %r" % item[:80])
                return
        if not isinstance(item, dict):
            return
        if "method" in item:
            if "id" in item and item["id"] is not None:
                self._request_from_ragtime(item)
            else:
                self._notification(item.get("method"), item.get("params") or {})
        elif "id" in item:
            self._answer(item)

    # --- The wire ---------------------------------------------------------

    def _write(self, obj):
        line = (json.dumps(obj, separators=(",", ":"), ensure_ascii=False) + "\n").encode("utf-8")
        with self._lock:
            self._wire.write(line)

    def request(self, method, params=None, on_result=None, on_error=None, before_ready=False):
        """Send Ragtime a request. `on_result(result)` gets the answer,
        `on_error(RpcError)` a refusal (logged when none is given)."""
        if not before_ready and not self.ready:
            raise RuntimeError("Ragtime hasn't answered hello yet: wait for on_ready")
        rid = next(self._ids)
        self._pending[rid] = (on_result, on_error, method)
        msg = {"jsonrpc": "2.0", "id": rid, "method": method}
        if params is not None:
            msg["params"] = params
        self._write(msg)
        return rid

    def _answer(self, item):
        entry = self._pending.pop(item.get("id"), None)
        if entry is None:
            return
        on_result, on_error, method = entry
        if "error" in item:
            err = item.get("error") or {}
            e = RpcError(err.get("code", 0), err.get("message", ""), err.get("data"))
            if on_error is not None:
                on_error(e)
            else:
                self.log("Ragtime refused %s: %s" % (method, e))
        elif on_result is not None:
            on_result(item.get("result"))

    def _reply(self, rid, result=None, error=None):
        msg = {"jsonrpc": "2.0", "id": rid}
        if error is not None:
            msg["error"] = {"code": error[0], "message": error[1]}
        else:
            msg["result"] = {} if result is None else result
        self._write(msg)

    def _request_from_ragtime(self, item):
        method = item.get("method")
        if method == "ping":
            self._reply(item["id"])
        elif method == "shutdown":
            self._reply(item["id"])
            self.stop()
        else:
            self._reply(item["id"], error=(METHOD_NOT_FOUND, "no such method: %s" % method))

    # --- hello ------------------------------------------------------------

    def _hello_answered(self, result):
        result = result or {}
        self.api = result.get("api")
        self.ragtime_version = result.get("ragtime")
        self.call = result.get("call", "")
        self.locator = result.get("locator", "")
        self._set_max_data(result.get("max_data"))
        self.seals = bool(result.get("seals", False))
        self.ready = True
        self._fire("ready")

    def _hello_failed(self, e):
        self.failed = e
        self.log("Ragtime refused hello: %s" % e)
        self.stop()

    def _set_max_data(self, m):
        if isinstance(m, dict):
            self.max_data = {"broadcast": int(m.get("broadcast", 0)), "session": int(m.get("session", 0))}

    # --- Notifications ----------------------------------------------------

    def _notification(self, method, p):
        if method == "transport":
            self.transport = Transport(p)
            self._fire("transport", self.transport)
        elif method == "limits":
            self._set_max_data(p.get("max_data"))
            if "seals" in p:
                self.seals = bool(p.get("seals"))
            self._fire("limits", self.max_data)
        elif method == "station":
            self.call = p.get("call", self.call)
            self.locator = p.get("locator", self.locator)
            self._fire("station", self.call, self.locator)
        elif method == "message":
            try:
                m = Message(p)
            except ValueError as e:
                self.log("ignored a message with bad data: %s" % e)
                return
            self._fire("message", m)
        elif method == "send.state":
            self._send_state(p)
        elif method == "session":
            self._session(p)
        elif method == "menu.invoked":
            self._fire("menu", p.get("item", ""), p.get("call", ""), p.get("from", "other"))
        elif method == "window.raise":
            self._fire("window_raise")
        # Anything else is from a later API version: ignored.

    def _send_state(self, p):
        out = self._outgoing.get(p.get("id"))
        if out is None:
            self._early.setdefault(p.get("id"), []).append(p)
            return
        out._apply(p)
        self._changed(out)

    def _changed(self, out):
        if out.done:
            self._outgoing.pop(out.id, None)
        if out.on_state is not None:
            try:
                out.on_state(out)
            except Exception as e:
                self._report("send state", e)

    def _session(self, p):
        state = p.get("state")
        partner = p.get("partner")
        if state == "started":
            self.partner = partner
            self.partner_has_app = p.get("has_app")
        elif state == "ended":
            self.partner = None
            self.partner_has_app = None
            for mid in p.get("undelivered") or ():
                out = self._outgoing.get(mid)
                if out is not None:
                    out.lost = True
                    self._changed(out)
        self._fire("session", state, partner, p)

    # --- What the plugin asks of Ragtime ----------------------------------

    def send(self, data=b"", path="broadcast", to=None, notice=None, start=False, on_state=None, sealed=False):
        """Send `data` (bytes) on D2G ("broadcast") or in the ragchew
        ("session"). Returns an `Outgoing`; `on_state(outgoing)` is called
        each time its state changes. `sealed=True` seals it on D2G, when
        `seals` says this plugin may (docs/PLUGINS.md, "Sealed sends")."""
        if path not in ("broadcast", "session"):
            raise ValueError('path must be "broadcast" or "session"')
        data = bytes(data)
        out = Outgoing(path, to, data, notice, bool(start), on_state, sealed=bool(sealed))
        params = {"path": path, "data": b64encode(data)}
        if to:
            params["to"] = to
        if notice:
            params["notice"] = notice
        if start:
            params["start"] = True
        if out.sealed:
            params["sealed"] = True

        def answered(result):
            result = result or {}
            out.id = result.get("id")
            out._apply(result)
            self._outgoing[out.id] = out
            early = self._early.pop(out.id, [])
            self._changed(out)
            for p in early:
                if out.done:
                    break
                out._apply(p)
                self._changed(out)

        def refused(e):
            out.state = "rejected"
            out.reason = "error"
            out.retry = "no"
            self.log("Ragtime refused a send: %s" % e)
            self._changed(out)

        self.request("send", params, answered, refused)
        return out

    def room(self, path="broadcast", notice=None):
        """How many bytes of data one message on `path` may carry with
        this notice."""
        room = self.max_data.get(path, 0)
        if notice:
            room -= len(notice.encode("utf-8")) + 1
        return max(0, room)

    def get_transport(self, on_result=None):
        def answered(result):
            self.transport = Transport(result)
            if on_result is not None:
                on_result(self.transport)

        self.request("transport.get", None, answered)

    def set_menu(self, items):
        """The items every station's menu gets (`menu_item()` makes them)."""
        self.request("menu.set", {"items": list(items)})

    def set_menu_for(self, call, items):
        """Extra items for one station; an empty list removes them."""
        self.request("menu.set_for", {"call": call, "items": list(items)})

    def note(self, text, tab="broadcast", call=None):
        """A line in the Broadcast or Session tab, on this station only."""
        params = {"tab": tab, "text": text}
        if call:
            params["call"] = call
        self.request("chat.note", params)

    def request_call(self, call, why="", on_result=None):
        """Ask the operator to call `call` for a ragchew. `on_result` gets
        `(asked, reason)`."""

        def answered(result):
            result = result or {}
            if on_result is not None:
                on_result(bool(result.get("asked")), result.get("reason"))

        self.request("session.request_call", {"call": call, "why": why}, answered)

    def operator_active(self):
        """The operator used the plugin's own window."""
        self.request("operator.active")

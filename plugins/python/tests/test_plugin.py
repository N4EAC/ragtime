"""Tests for ragtime_plugin: the plugin's end against FakeRagtime, and the
real stdio wire in a child process."""

import json
import os
import subprocess
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
PACKAGE_ROOT = os.path.dirname(HERE)
sys.path.insert(0, PACKAGE_ROOT)
sys.path.insert(0, os.path.join(PACKAGE_ROOT, "examples", "hello"))

from ragtime_plugin import (  # noqa: E402
    FakeRagtime,
    Plugin,
    advance,
    menu_item,
    pair,
    pump,
    start_session,
)
import hello  # noqa: E402

APP = 0xF001


def started(plugin=None, **kwargs):
    plugin = plugin or Plugin(app=APP, name="Test", version="1.2.3")
    fake = FakeRagtime(**kwargs)
    fake.attach(plugin)
    fake.pump()
    return fake, plugin


class Hello(unittest.TestCase):
    def test_hello_says_who_it_is(self):
        plugin = Plugin(app=APP, name="Test", version="1.2.3", max_data=100)
        ready = []
        plugin.on_ready(lambda: ready.append(True))
        fake, _ = started(plugin, call="AG7EW", locator="CN85pm")
        self.assertEqual(fake.hello, {"api": 1, "app": APP, "name": "Test", "version": "1.2.3", "max_data": 100})
        self.assertEqual(ready, [True])
        self.assertTrue(plugin.ready)
        self.assertEqual(plugin.call, "AG7EW")
        self.assertEqual(plugin.locator, "CN85pm")
        self.assertEqual(plugin.max_data, {"broadcast": 100, "session": 100})
        self.assertTrue(plugin.transport.host_up)
        self.assertTrue(plugin.transport.broadcast_ready)
        self.assertFalse(plugin.transport.session_up)

    def test_without_max_data_ragtime_gives_its_room(self):
        _, plugin = started()
        self.assertEqual(plugin.max_data, {"broadcast": 229, "session": 4096})
        self.assertEqual(plugin.room("broadcast", notice="hi"), 229 - 3)

    def test_nothing_before_hello_is_answered(self):
        plugin = Plugin(app=APP, name="Test", version="1")
        with self.assertRaises(RuntimeError):
            plugin.send(b"x")

    def test_a_refused_hello_stops_the_plugin(self):
        plugin = Plugin(app=APP, name="Test", version="1")
        stopped = []
        plugin.on_shutdown(lambda: stopped.append(True))
        fake, _ = started(plugin, app=APP + 1)
        self.assertFalse(plugin.running)
        self.assertEqual(plugin.failed.code, -32004)
        self.assertEqual(stopped, [True])
        self.assertEqual(fake.errors, [("hello", -32004)])


class Sending(unittest.TestCase):
    def test_a_send_goes_through_its_states(self):
        fake, plugin = started(auto=False)
        states = []
        out = plugin.send(b"\x01\x02", to="K7ABC", notice="knocks", start=True,
                          on_state=lambda o: states.append(o.state))
        fake.pump()
        self.assertEqual(states, ["accepted", "queued"])
        self.assertEqual(out.why, "channel")
        sent = fake.sent[0]
        self.assertEqual((sent.path, sent.to, sent.data, sent.notice, sent.start),
                         ("broadcast", "K7ABC", b"\x01\x02", "knocks", True))
        fake.transmit()
        fake.pump()
        self.assertEqual(states, ["accepted", "queued", "transmitted"])
        self.assertEqual(out.time, fake.clock.wall())
        self.assertTrue(out.gone)
        self.assertTrue(out.done)

    def test_too_big_is_rejected_with_no_retry(self):
        fake, plugin = started()
        out = plugin.send(b"x" * 227, notice="ab")
        fake.pump()
        self.assertEqual((out.state, out.reason, out.retry), ("rejected", "too_big", "no"))
        out = plugin.send(b"x" * 226, notice="ab")
        fake.pump()
        self.assertEqual(out.state, "transmitted")

    def test_budget_says_when_to_try_again(self):
        fake, plugin = started()
        fake.reject_next("budget", "after", 42.0)
        out = plugin.send(b"x")
        fake.pump()
        self.assertEqual((out.reason, out.retry, out.after_s), ("budget", "after", 42.0))
        self.assertTrue(out.done)

    def test_no_host_waits_for_ready(self):
        fake, plugin = started()
        fake.set_host(False)
        fake.pump()
        self.assertFalse(plugin.transport.host_up)
        out = plugin.send(b"x")
        fake.pump()
        self.assertEqual((out.reason, out.retry), ("host_down", "when_ready"))

    def test_a_held_message_waits_then_goes(self):
        fake, plugin = started()
        fake.hold("away")
        fake.pump()
        self.assertEqual(plugin.transport.broadcast_held, "away")
        self.assertFalse(plugin.transport.ready("broadcast"))
        out = plugin.send(b"x")
        fake.pump()
        self.assertEqual((out.state, out.why, out.held), ("queued", "held", "away"))
        fake.release()
        fake.pump()
        self.assertEqual(out.state, "transmitted")
        self.assertIsNone(out.why)

    def test_a_state_before_the_answer_is_kept_for_it(self):
        plugin = Plugin(app=APP, name="Test", version="1")
        fake = FakeRagtime(auto=False)
        fake.attach(plugin)
        fake.pump()
        out = plugin.send(b"x")
        # Ragtime's answer and a later state, read in one go: the state
        # is applied once the answer has said whose it is.
        fake._step()
        fake.transmit()
        plugin._step(0.0)
        self.assertEqual(out.state, "transmitted")
        # And a state that came first is held until the answer comes.
        out2 = plugin.send(b"y")
        rid = max(plugin._pending)
        plugin._take(json.dumps({"jsonrpc": "2.0", "method": "send.state",
                                 "params": {"id": 99, "state": "transmitted", "time": 5}}))
        plugin._take(json.dumps({"jsonrpc": "2.0", "id": rid, "result": {"id": 99, "state": "accepted"}}))
        self.assertEqual((out2.id, out2.state, out2.time), (99, "transmitted", 5))

    def test_a_malformed_send_is_an_error(self):
        fake, plugin = started()
        out = plugin.send(b"x", path="broadcast")
        out2 = None
        # A path the SDK won't send.
        with self.assertRaises(ValueError):
            out2 = plugin.send(b"x", path="elsewhere")
        fake.pump()
        self.assertIsNone(out2)
        self.assertEqual(out.state, "transmitted")


class Hearing(unittest.TestCase):
    def test_a_message_comes_as_bytes_with_its_sender(self):
        fake, plugin = started(call="AG7EW")
        heard = []
        plugin.on_message(heard.append)
        fake.hear(b"\x00\xff", "K7ABC", to="AG7EW", notice="hi", snr=-7.5, locator="DM43")
        fake.hear(b"\x01", "W1AW", to="K7ABC")
        fake.pump()
        self.assertEqual(len(heard), 2)
        m = heard[0]
        self.assertEqual((m.path, m.sender, m.to, m.for_me, m.data, m.notice, m.snr, m.locator),
                         ("broadcast", "K7ABC", "AG7EW", True, b"\x00\xff", "hi", -7.5, "DM43"))
        self.assertFalse(heard[1].for_me)

    def test_bad_lines_from_ragtime_are_ignored(self):
        fake, plugin = started()
        heard = []
        plugin.on_message(heard.append)
        plugin._take("not json")
        plugin._take(json.dumps({"jsonrpc": "2.0", "method": "message", "params": {"data": "%%%"}}))
        plugin._take(json.dumps({"jsonrpc": "2.0", "method": "from.later", "params": {}}))
        fake.hear(b"ok", "K7ABC")
        fake.pump()
        self.assertEqual([m.data for m in heard], [b"ok"])
        self.assertTrue(plugin.running)

    def test_a_handler_that_raises_does_not_stop_the_plugin(self):
        fake, plugin = started()
        heard = []

        @plugin.on_message
        def bad(m):
            raise RuntimeError("oops")

        plugin.on_message(heard.append)
        fake.hear(b"x", "K7ABC")
        fake.pump()
        self.assertEqual(len(heard), 1)
        self.assertTrue(plugin.running)


class Menus(unittest.TestCase):
    def test_menu_and_its_picks(self):
        fake, plugin = started()
        picks = []
        plugin.on_menu(lambda item, call, source: picks.append((item, call, source)))
        plugin.set_menu([menu_item("play", "Play", needs="broadcast"),
                         menu_item("more", "More", items=[menu_item("a", "A", check=True)])])
        plugin.set_menu_for("K7ABC", [menu_item("rematch", "Rematch")])
        fake.pump()
        self.assertEqual(fake.menu[0], {"id": "play", "label": "Play", "needs": "broadcast"})
        self.assertEqual(fake.menu[1]["items"], [{"id": "a", "label": "A", "check": True}])
        self.assertEqual(fake.menu_for["K7ABC"][0]["id"], "rematch")
        plugin.set_menu_for("K7ABC", [])
        fake.invoke_menu("play", "K7ABC", "recent")
        fake.pump()
        self.assertEqual(fake.menu_for, {})
        self.assertEqual(picks, [("play", "K7ABC", "recent")])
        self.assertEqual(fake.errors, [])

    def test_a_bad_menu_is_refused(self):
        fake, plugin = started()
        errors = []
        plugin.request("menu.set", {"items": [{"id": "x" * 33, "label": "X"}]}, on_error=errors.append)
        fake.pump()
        self.assertEqual(errors[0].code, -32602)

    def test_window_note_call_and_active(self):
        fake, plugin = started(call="AG7EW")
        raised = []
        plugin.on_window_raise(lambda: raised.append(True))
        fake.raise_window()
        plugin.note("K7ABC played the centre", call="K7ABC")
        plugin.operator_active()
        answers = []
        plugin.request_call("K7ABC", "for a game", lambda asked, reason: answers.append((asked, reason)))
        plugin.request_call("AG7EW", "myself", lambda asked, reason: answers.append((asked, reason)))
        fake.pump()
        self.assertEqual(raised, [True])
        self.assertEqual(fake.notes, [("broadcast", "K7ABC played the centre", "K7ABC")])
        self.assertEqual(fake.active, 1)
        self.assertEqual(fake.call_requests, [("K7ABC", "for a game")])
        self.assertEqual(answers, [(True, None), (False, "bad_call")])

    def test_station_and_limits_changes(self):
        fake, plugin = started()
        seen = []
        plugin.on_station(lambda call, loc: seen.append((call, loc)))
        plugin.on_limits(lambda m: seen.append(m))
        fake.set_station(call="W1AW", locator="FN31")
        fake.set_room(broadcast=225)
        fake.pump()
        self.assertEqual(plugin.call, "W1AW")
        self.assertEqual(seen, [("W1AW", "FN31"), {"broadcast": 225, "session": 4096}])


class Sessions(unittest.TestCase):
    def test_session_events_and_delivery(self):
        fake, plugin = started(auto=False)
        events = []
        plugin.on_session(lambda state, partner, info: events.append((state, partner, info.get("has_app"))))
        out = plugin.send(b"x", path="session")
        fake.pump()
        self.assertEqual(out.reason, "no_session")
        fake.start_session("K7ABC", has_app=True)
        fake.pump()
        self.assertEqual(events, [("started", "K7ABC", None), ("started", "K7ABC", True)])
        self.assertEqual(plugin.partner, "K7ABC")
        self.assertTrue(plugin.partner_has_app)
        self.assertTrue(plugin.transport.session_up)
        out = plugin.send(b"x", path="session", to="W1AW")
        fake.pump()
        self.assertEqual(out.reason, "bad_to")
        states = []
        out = plugin.send(b"x", path="session", on_state=lambda o: states.append(o.state))
        fake.pump()
        fake.transmit()
        fake.pump()
        self.assertEqual(states, ["accepted", "queued", "transmitted", "delivered"])
        self.assertTrue(out.done)

    def test_a_ragchew_lost_with_a_message_in_flight(self):
        fake, plugin = started(auto=False)
        fake.start_session("K7ABC", has_app=True)
        fake.pump()
        out = plugin.send(b"x", path="session")
        fake.pump()
        # Transmitted, but the far end never acknowledged it.
        s = fake.sent[0]
        s.state = "transmitted"
        fake.notify("send.state", {"id": s.id, "state": "transmitted", "time": 1})
        waiting = plugin.send(b"y", path="session")
        fake.pump()
        fake.end_session("link_lost")
        fake.pump()
        self.assertTrue(out.lost)
        self.assertTrue(out.done)
        self.assertEqual((waiting.state, waiting.reason), ("rejected", "session_ended"))
        self.assertIsNone(plugin.partner)


class Stopping(unittest.TestCase):
    def test_pings_are_answered(self):
        fake, plugin = started()
        rid = fake.ping()
        fake.pump()
        self.assertEqual(fake.answers[rid], {})

    def test_shutdown_is_answered_then_it_stops(self):
        fake, plugin = started()
        stopped = []
        plugin.on_shutdown(lambda: stopped.append(True))
        rid = fake.shutdown()
        self.assertEqual(fake.answers[rid], {})
        self.assertFalse(plugin.running)
        self.assertEqual(stopped, [True])

    def test_stdin_closing_stops_it(self):
        fake, plugin = started()
        fake.close()
        plugin.poll()
        self.assertFalse(plugin.running)

    def test_an_unknown_request_is_refused(self):
        fake, plugin = started()
        rid = fake.request("from.later")
        fake.pump()
        self.assertEqual(fake.answers[rid]["code"], -32601)

    def test_timers_and_call_soon(self):
        fake, plugin = started()
        fired = []
        plugin.after(2.0, fired.append, "two")
        t = plugin.after(1.0, fired.append, "never")
        plugin.after(0.5, fired.append, "half")
        t.cancel()
        plugin.call_soon(fired.append, "soon")
        fake.advance(1.0)
        self.assertEqual(fired, ["soon", "half"])
        fake.advance(1.5)
        self.assertEqual(fired, ["soon", "half", "two"])


class Pairs(unittest.TestCase):
    def test_a_sealed_send_is_sealed_and_mended(self):
        a = FakeRagtime(call="AG7EW", seals=True)
        b = FakeRagtime(call="K7ABC", seals=True)
        pa = Plugin(app=APP, name="Test", version="1")
        pb = Plugin(app=APP, name="Test", version="1")
        heard = []
        pb.on_message(lambda m: heard.append(m))
        a.attach(pa)
        b.attach(pb)
        pair(a, b)
        pump(a, b)
        self.assertTrue(pa.seals)
        states = []
        a.lose_next()
        out = pa.send(b"\x05", sealed=True, on_state=lambda o: states.append(o.state))
        pump(a, b)
        self.assertEqual(states[-1], "transmitted")
        self.assertFalse(out.done)          # its seal is still to come
        self.assertEqual(heard, [])         # lost on the way
        advance(a.SEAL_AFTER_S + 1, a, b)
        self.assertEqual(states[-1], "sealed")
        self.assertTrue(out.done and out.gone)
        self.assertEqual(len(heard), 1)
        self.assertTrue(heard[0].sealed and heard[0].repaired)
        self.assertEqual(heard[0].data, b"\x05")
        self.assertEqual(heard[0].time, out.made)

    def test_sealing_needs_leave(self):
        fake, plugin = started()
        self.assertFalse(plugin.seals)
        out = plugin.send(b"\x01", sealed=True)
        fake.pump()
        self.assertEqual((out.state, out.reason, out.retry), ("rejected", "no_seals", "no"))
        fake.set_seals(True)
        fake.pump()
        self.assertTrue(plugin.seals)
        out = plugin.send(b"\x01", sealed=True)
        fake.pump()
        self.assertEqual(out.state, "transmitted")
        self.assertTrue(fake.sent[-1].sealed)
        # In a ragchew sealed is no matter: the stream is reliable.
        fake.start_session("K7ABC")
        fake.pump()
        out = plugin.send(b"\x02", path="session", sealed=True)
        fake.pump()
        self.assertEqual(out.state, "delivered")
        self.assertFalse(fake.sent[-1].sealed)

    def test_two_stations_say_hello(self):
        a = FakeRagtime(call="AG7EW")
        b = FakeRagtime(call="K7ABC")
        pa, pb = hello.make_plugin(), hello.make_plugin()
        a.attach(pa)
        b.attach(pb)
        pair(a, b)
        pump(a, b)
        self.assertEqual(a.menu, [{"id": "hello", "label": "Say hello"}])
        a.invoke_menu("hello", "K7ABC")
        pump(a, b)
        self.assertEqual(b.notes, [("broadcast", "AG7EW says hello", "AG7EW")])
        self.assertEqual(a.notes, [("broadcast", "K7ABC says hello back", "K7ABC")])
        self.assertEqual([(s.to, s.notice) for s in a.sent], [("K7ABC", "says hello")])
        self.assertEqual([(s.to, s.notice) for s in b.sent], [("AG7EW", "says hello back")])

    def test_in_a_ragchew_it_answers_in_the_ragchew(self):
        a = FakeRagtime(call="AG7EW")
        b = FakeRagtime(call="K7ABC")
        pa, pb = hello.make_plugin(), hello.make_plugin()
        a.attach(pa)
        b.attach(pb)
        pair(a, b)
        start_session(a, b)
        pump(a)
        pa.send(hello.HELLO, path="session")
        pump(a)
        self.assertEqual(b.notes, [("session", "AG7EW says hello", "AG7EW")])
        self.assertEqual(a.notes, [("session", "K7ABC says hello back", "K7ABC")])
        self.assertEqual(b.sent[0].state, "delivered")

    def test_a_shared_clock(self):
        a = FakeRagtime(call="AG7EW")
        b = FakeRagtime(call="K7ABC")
        pa = Plugin(app=APP, name="A", version="1")
        pb = Plugin(app=APP, name="B", version="1")
        a.attach(pa)
        b.attach(pb)
        pair(a, b)
        heard = []
        pb.on_message(heard.append)
        pump(a)
        pa.after(3.0, lambda: pa.send(b"late"))
        advance(2.0, a)
        self.assertEqual(heard, [])
        advance(2.0, a)
        self.assertEqual([m.data for m in heard], [b"late"])
        self.assertEqual(heard[0].time, a.clock.wall_start + 3)


class RealProcess(unittest.TestCase):
    """The stdio wire, with Hello in a child process."""

    def test_hello_over_stdio(self):
        script = os.path.join(PACKAGE_ROOT, "examples", "hello", "hello.py")
        env = dict(os.environ, PYTHONPATH=PACKAGE_ROOT, RAGTIME_PLUGIN_API="1")
        proc = subprocess.Popen([sys.executable, "-c",
                                 "import runpy, sys; print('a stray print'); "
                                 "sys.argv = [sys.argv[1]]; runpy.run_path(sys.argv[0], run_name='__main__')",
                                 script],
                                stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        try:
            def read():
                line = proc.stdout.readline()
                self.assertTrue(line.endswith(b"\n"), line)
                return json.loads(line)

            def write(obj):
                proc.stdin.write((json.dumps(obj) + "\n").encode())
                proc.stdin.flush()

            # The stray print comes before the plugin has the wire, so it
            # still lands on stdout; once running, prints go to stderr.
            first = proc.stdout.readline()
            self.assertEqual(first, b"a stray print\n")
            m = read()
            self.assertEqual((m["method"], m["params"]["app"]), ("hello", 0xF000))
            write({"jsonrpc": "2.0", "id": m["id"], "result": {
                "api": 1, "ragtime": "test", "call": "AG7EW", "locator": "",
                "max_data": {"broadcast": 32, "session": 32}}})
            m = read()
            self.assertEqual(m["method"], "menu.set")
            write({"jsonrpc": "2.0", "id": m["id"], "result": {}})
            write({"jsonrpc": "2.0", "id": "p1", "method": "ping"})
            self.assertEqual(read(), {"jsonrpc": "2.0", "id": "p1", "result": {}})
            write({"jsonrpc": "2.0", "method": "menu.invoked",
                   "params": {"item": "hello", "call": "K7ABC", "from": "stations"}})
            m = read()
            self.assertEqual(m["method"], "send")
            self.assertEqual(m["params"], {"path": "broadcast", "data": "AQ==", "to": "K7ABC",
                                           "notice": "says hello"})
            write({"jsonrpc": "2.0", "id": "s1", "method": "shutdown"})
            self.assertEqual(read(), {"jsonrpc": "2.0", "id": "s1", "result": {}})
            proc.stdin.close()
            self.assertEqual(proc.wait(timeout=10), 0)
        finally:
            if proc.poll() is None:
                proc.kill()
            proc.stdout.close()
            proc.stderr.close()

    def test_prints_inside_a_plugin_go_to_its_log(self):
        code = (
            "from ragtime_plugin import Plugin\n"
            "p = Plugin(app=61440, name='P', version='1')\n"
            "p.on_ready(lambda: print('ready, printed'))\n"
            "raise SystemExit(p.run())\n"
        )
        env = dict(os.environ, PYTHONPATH=PACKAGE_ROOT)
        proc = subprocess.Popen([sys.executable, "-c", code], stdin=subprocess.PIPE,
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=env)
        hello_line = json.loads(proc.stdout.readline())
        answer = {"jsonrpc": "2.0", "id": hello_line["id"], "result": {
            "api": 1, "ragtime": "test", "call": "AG7EW", "locator": "",
            "max_data": {"broadcast": 229, "session": 4096}}}
        out, err = proc.communicate((json.dumps(answer) + "\n").encode(), timeout=10)
        self.assertEqual(proc.returncode, 0)
        self.assertEqual(out, b"")
        self.assertIn(b"ready, printed", err)


if __name__ == "__main__":
    unittest.main()

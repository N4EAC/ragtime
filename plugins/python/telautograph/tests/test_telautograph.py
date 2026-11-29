"""Telautograph's tests: the bytes, the board, keeping boards on disk, and
the plugin against the SDK's FakeRagtime. No window is opened."""

import math
import os
import random
import re
import shutil
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
PLUGIN = os.path.dirname(HERE)
sys.path.insert(0, PLUGIN)
sys.path.insert(0, os.path.dirname(PLUGIN))     # plugins/python: ragtime_plugin

from ragtime_plugin import FakeRagtime, Plugin  # noqa: E402
from telautograph import coding, hamtext, hamtext_table  # noqa: E402
from telautograph.app import QUIET_S, Telautograph  # noqa: E402
from telautograph.bits import pack_call, pack_locator, unpack_locator  # noqa: E402
from telautograph.coding import Batch, Entry, Ref  # noqa: E402
from telautograph.model import Board  # noqa: E402
from telautograph.simplify import simplify, split  # noqa: E402
from telautograph.store import Store  # noqa: E402

REPO = os.path.dirname(os.path.dirname(os.path.dirname(PLUGIN)))
TABLE_H = os.path.join(REPO, "core", "include", "ragtime", "text", "HamTextTable.h")


class HamText(unittest.TestCase):
    def test_the_same_table_as_ragtime(self):
        if not os.path.exists(TABLE_H):
            self.skipTest("not in Ragtime's checkout")
        h = open(TABLE_H, encoding="utf-8").read()
        phrases = re.findall(r'^\s*"((?:[^"\\]|\\.)*)",', re.search(r"PHRASES\[\] = \{(.*?)\};", h, re.S).group(1),
                             re.M)
        body = re.search(r"SYMBOL_BITS\[[^\]]*\] = \{(.*?)\};", h, re.S).group(1)
        bits = [int(n) for line in body.splitlines() for n in re.findall(r"\d+", line.split("//")[0])]
        self.assertEqual(hamtext_table.PHRASES, phrases)
        self.assertEqual(hamtext_table.SYMBOL_BITS, bits)

    def test_the_same_bytes_as_ragtime(self):
        # Coded by core/src/text/HamText.cpp.
        for text, coded in (("73 de W1AW", "088873ea531f"),
                            ("Antenna here, thanks!", "4d48ed297118782a1d"),
                            ("héllo", "680270c026a6b5c0")):
            self.assertEqual(hamtext.encode(text).hex(), coded)
            self.assertEqual(hamtext.decode(bytes.fromhex(coded)), text)

    def test_any_text_comes_back(self):
        rng = random.Random(4)
        for _ in range(200):
            text = "".join(chr(rng.choice([rng.randrange(32, 127), rng.randrange(160, 0x2FF)]))
                           for _ in range(rng.randrange(0, 30)))
            self.assertEqual(hamtext.decode(hamtext.encode(text)), text)


class Bits(unittest.TestCase):
    def test_callsigns_as_ragtime_packs_them(self):
        self.assertEqual(pack_call("AG7EW").hex(), "077a22d8")    # AG7, EW + end
        self.assertEqual(len(pack_call("VE7/KC2ABC")), 8)

    def test_locators(self):
        for loc in ("CN85", "CN85pm", "AA00aa", "RR99xx"):
            self.assertEqual(unpack_locator(pack_locator(loc)), loc)
        self.assertEqual(pack_locator("ZZ99"), 0)
        self.assertLess(pack_locator("RR99xx"), 1 << 25)


def stroke(n, start=(100, 100), step=(3, 2), colour=1, width=1):
    pts = [(start[0] + i * step[0], start[1] + i * step[1] + (i % 2)) for i in range(n)]
    return Entry(coding.STROKE, colour=colour, width=width, points=pts)


class Coding(unittest.TestCase):
    def test_every_kind_comes_back(self):
        entries = [
            stroke(10),
            Entry(coding.STROKE, colour=7, width=3, points=[(0, 0), (1023, 767), (500, 300), (502, 301)]),
            Entry(coding.STROKE, colour=2, width=0, points=[(5, 5)]),
            Entry(coding.SHAPE, colour=3, width=2, shape=coding.ARROW, points=[(10, 20), (300, 400)]),
            Entry(coding.TEXT, colour=4, size=2, points=[(50, 60)], text="Antenna here"),
            Entry(coding.PIN, points=[(70, 80)], text="Mast", locator="CN85pm"),
            Entry(coding.PIN, points=[(71, 81)], text=""),
            Entry(coding.ERASE, refs=[(3, 0), (65535, 63)]),
            Entry(coding.MOVE, refs=[(2, 5)], dx=-1024, dy=1023),
            Entry(coding.HIDE, target=Ref("K7ABC", 9, 4)),
            Entry(coding.OPEN, text="Field Day antenna", locator="CN85", sealed=True),
            Entry(coding.LOCK, locked=False),
            Entry(coding.CLOSE),
            Entry(coding.PLACE, locator=""),
        ]
        data = coding.encode_batch(Batch("AG7EW", 3, 17, entries))
        self.assertEqual(data[0], coding.BATCH)
        self.assertEqual(coding.decode(data), Batch("AG7EW", 3, 17, entries))

    def test_what_it_costs(self):
        # The design's figures: a 10-point stroke about 13 bytes, a shape about 6.
        self.assertLessEqual(coding.entry_bits(stroke(10)), 14 * 8)
        shape = Entry(coding.SHAPE, colour=1, shape=coding.BOX, points=[(1, 2), (300, 200)])
        self.assertLessEqual(coding.entry_bits(shape), 7 * 8)
        self.assertEqual(coding.header_bytes("AG7EW"), 9)

    def test_packing_fills_records(self):
        entries = [stroke(10, start=(10 * i, 5 * i)) for i in range(40)]
        batches = coding.pack("AG7EW", 1, 5, entries, 225)
        self.assertGreater(len(batches), 1)
        self.assertEqual([b.batch for b in batches], list(range(5, 5 + len(batches))))
        self.assertEqual(sum(len(b.entries) for b in batches), 40)
        for b in batches:
            self.assertLessEqual(len(coding.encode_batch(b)), 225)
        # About fifteen strokes to a record.
        self.assertGreaterEqual(len(batches[0].entries), 14)

    def test_a_cut_batch_keeps_what_came_before(self):
        data = coding.encode_batch(Batch("AG7EW", 1, 1, [stroke(5), stroke(30)]))
        b = coding.decode(data[:19])
        self.assertEqual(len(b.entries), 1)
        self.assertIsNone(coding.decode(b"\x09rest"))
        self.assertIsNone(coding.decode(b""))

    def test_zero_padding_ends_a_batch(self):
        data = coding.encode_batch(Batch("AG7EW", 1, 1, [stroke(2)]))
        self.assertEqual(len(coding.decode(data + b"\x00\x00").entries), 1)


class Simplify(unittest.TestCase):
    def test_a_straight_line_is_its_ends(self):
        self.assertEqual(simplify([(i, 2 * i) for i in range(50)]), [(0, 0), (49, 98)])

    def test_a_corner_is_kept(self):
        path = [(i, 0) for i in range(20)] + [(19, j) for j in range(1, 20)]
        self.assertEqual(simplify(path), [(0, 0), (19, 0), (19, 19)])

    def test_long_paths_split(self):
        parts = split(list(range(150)), 64)
        self.assertEqual([len(p) for p in parts], [64, 64, 24])
        self.assertEqual(parts[1][0], parts[0][-1])


def board_with(*batches):
    b = Board("AG7EW", 1)
    for author, time, batch in batches:
        b.add(author, time, batch)
    return b


def B(n, *entries, owner="AG7EW"):
    return Batch(owner, 1, n, list(entries))


OPEN = Entry(coding.OPEN, text="Antennas")


class Boards(unittest.TestCase):
    def test_open_and_draw(self):
        b = board_with(("AG7EW", 100, B(1, OPEN)), ("AG7EW", 110, B(2, stroke(3), stroke(4))),
                       ("K7ABC", 105, B(1, stroke(5))))
        self.assertEqual(b.title, "Antennas")
        self.assertEqual([d.ref.key() for d in b.live()],
                         [("K7ABC", 1, 0), ("AG7EW", 2, 0), ("AG7EW", 2, 1)])
        self.assertEqual(b.authors(), ["K7ABC", "AG7EW"])
        self.assertEqual(b.next_batch("AG7EW"), 3)
        self.assertEqual(b.heard_of("K7ABC"), (1, 1))

    def test_any_order_heard_gives_the_same_board(self):
        batches = [("AG7EW", 100, B(1, OPEN)),
                   ("K7ABC", 101, B(1, stroke(3))),
                   ("AG7EW", 102, B(2, stroke(4))),
                   ("K7ABC", 103, B(2, Entry(coding.MOVE, refs=[(1, 0)], dx=5, dy=-5))),
                   ("K7ABC", 104, B(3, Entry(coding.ERASE, refs=[(1, 0)]))),
                   ("AG7EW", 105, B(3, Entry(coding.LOCK)))]

        def shown(order):
            b = board_with(*order)
            return [(d.ref.key(), d.points) for d in b.live()], b.locked

        want = shown(batches)
        for seed in range(10):
            mixed = list(batches)
            random.Random(seed).shuffle(mixed)
            self.assertEqual(shown(mixed), want)

    def test_only_authors_erase_and_move_their_own(self):
        b = board_with(("AG7EW", 100, B(1, OPEN, stroke(3))),
                       ("K7ABC", 101, B(1, Entry(coding.ERASE, refs=[(1, 1)]),
                                         Entry(coding.MOVE, refs=[(1, 1)], dx=9, dy=9))))
        d = b.find(Ref("AG7EW", 1, 1))
        self.assertIsNotNone(d)
        self.assertEqual(d.points, stroke(3).points)
        b.add("AG7EW", 102, B(2, Entry(coding.MOVE, refs=[(1, 1)], dx=10, dy=0)))
        self.assertEqual(b.find(Ref("AG7EW", 1, 1)).points[0], (110, 100))
        b.add("AG7EW", 103, B(3, Entry(coding.ERASE, refs=[(1, 1)])))
        self.assertEqual(b.live(), [])

    def test_the_owner_hides_locks_and_closes(self):
        b = board_with(("AG7EW", 100, B(1, OPEN)), ("K7ABC", 101, B(1, stroke(3))),
                       ("W1AW", 102, B(1, Entry(coding.LOCK), Entry(coding.HIDE, target=Ref("AG7EW", 1, 0)))))
        self.assertFalse(b.locked)                      # W1AW isn't the owner
        b.add("AG7EW", 103, B(2, Entry(coding.HIDE, target=Ref("K7ABC", 1, 0)), Entry(coding.LOCK)))
        self.assertEqual(b.live(), [])
        self.assertTrue(b.locked)
        b.add("K7ABC", 104, B(2, stroke(4)))            # after the lock: greyed, never drawn
        self.assertEqual(len(b.after_lock()), 1)
        self.assertEqual(b.live(), [])
        b.add("AG7EW", 105, B(3, stroke(5), Entry(coding.CLOSE)))
        b.add("AG7EW", 106, B(4, stroke(6)))            # after the close: nothing
        self.assertTrue(b.closed)
        self.assertEqual([d.ref.key() for d in b.live()], [("AG7EW", 3, 0)])

    def test_a_late_open_and_another_board(self):
        b = Board("AG7EW", 1)
        self.assertFalse(b.add("AG7EW", 1, Batch("AG7EW", 2, 1, [OPEN])))
        self.assertTrue(b.add("K7ABC", 101, B(1, stroke(3))))
        self.assertFalse(b.add("K7ABC", 101, B(1, stroke(3))))  # held already
        self.assertFalse(b.opened)
        b.add("AG7EW", 100, B(1, OPEN))
        self.assertTrue(b.opened)
        self.assertEqual(len(b.live()), 1)


class Disk(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.dir)

    def test_a_board_read_back_is_the_same(self):
        store = Store(self.dir)
        b = Board("AG7EW", 1)
        for author, time, batch in (("AG7EW", 100, B(1, OPEN)), ("K7ABC", 101, B(1, stroke(3)))):
            b.add(author, time, batch)
            store.append(b, author, time, coding.encode_batch(batch))
        with open(os.path.join(self.dir, "AG7EW_1.board"), "a") as f:
            f.write('{"torn')
        again = Store(self.dir).load_all()
        self.assertEqual(len(again), 1)
        self.assertEqual(again[0].title, "Antennas")
        self.assertEqual([d.ref.key() for d in again[0].live()], [("K7ABC", 1, 0)])


class Clock:
    def __init__(self, fake):
        self.fake = fake

    def __call__(self):
        return self.fake.clock.wall()


class View:
    def __init__(self):
        self.shown = []
        self.asked = []
        self.changes = 0

    def show(self, board):
        self.shown.append(board)

    def ask_new_board(self, call):
        self.asked.append(call)

    def board_changed(self, board):
        self.changes += 1


class Plugged(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()
        self.fake = FakeRagtime(call="AG7EW", app=3)
        self.plugin = Plugin(app=3, name="Telautograph", version="0.1")
        self.app = Telautograph(self.plugin, Store(self.dir), clock=Clock(self.fake))
        self.view = View()
        self.app.views.append(self.view)
        self.fake.attach(self.plugin)
        self.fake.pump()

    def tearDown(self):
        shutil.rmtree(self.dir)

    def test_its_menu(self):
        self.assertEqual([i["id"] for i in self.fake.menu], ["new", "boards"])
        self.fake.invoke_menu("new", "K7ABC")
        self.fake.invoke_menu("boards", "K7ABC")
        self.fake.pump()
        self.assertEqual(self.view.asked, ["K7ABC"])
        self.assertEqual(self.view.shown, [None])

    def test_a_board_drawn_and_kept(self):
        board = self.app.new_board("Field Day", locator="CN85")
        self.fake.pump()
        self.assertEqual(board.title, "Field Day")
        self.assertEqual(board.locator, "CN85")
        self.assertEqual(self.fake.menu[1]["items"][0], {"id": "open:AG7EW:1", "label": "Field Day"})

        # Strokes wait until the operator stops drawing for QUIET_S.
        path = [(100 + i, 200 + 30 * math.sin(i / 40.0)) for i in range(200)]
        self.app.stroke(board, path, colour=1, width=1)
        self.assertEqual(len(self.app.waiting(board)), 1)
        self.assertGreater(self.app.waiting_bytes(board), 0)
        self.fake.advance(QUIET_S - 1)
        self.app.add(board, Entry(coding.SHAPE, shape=coding.BOX, points=[(1, 1), (50, 50)]))
        self.fake.advance(QUIET_S - 1)
        self.assertEqual(len(self.app.waiting(board)), 2)
        self.fake.advance(2)
        self.assertEqual(self.app.waiting(board), [])
        self.assertEqual(len(board.live()), 2)
        self.assertEqual(board.next_batch("AG7EW"), 3)

        # Erase one, take back one not yet sent.
        ref = board.live()[1].ref
        self.app.erase(board, [ref, Ref("K7ABC", 1, 0)])
        extra = self.app.add(board, Entry(coding.TEXT, points=[(5, 5)], text="gone")) and \
            self.app.waiting(board)[-1]
        self.assertTrue(self.app.drop_pending(board, extra))
        self.app.send_now(board)
        self.assertEqual(len(board.live()), 1)
        self.assertGreater(self.view.changes, 0)

        # Nothing went on the air.
        self.fake.pump()
        self.assertEqual(self.fake.sent, [])

        # And it all comes back from the disk.
        again = Store(self.dir).load_all()[0]
        self.assertEqual([d.ref for d in again.live()], [d.ref for d in board.live()])

    def test_what_waits_shows_its_erases_and_moves(self):
        board = self.app.new_board("Shown")
        self.app.add(board, stroke(3))
        self.app.add(board, stroke(4, start=(300, 300)))
        self.app.send_now(board)
        first, second = [d.ref for d in board.live()]
        self.app.erase(board, [first])
        self.app.move(board, second, 10, 0)
        new = stroke(2, start=(500, 500))
        self.app.add(board, new)
        shown = self.app.shown(board)
        self.assertEqual([(d.ref.key()[:2], waiting) for d, waiting in shown],
                         [(("AG7EW", 2), False), (("AG7EW", 3), True)])
        self.assertEqual(shown[0][0].points[0], (310, 300))
        self.assertIs(shown[1][0].entry, new)
        self.assertEqual(len(board.live()), 2)      # nothing changed until it goes

    def test_shutdown_keeps_what_waits(self):
        board = self.app.new_board("Quick")
        self.app.stroke(board, [(0, 0), (10, 10)], 0, 0)
        self.fake.shutdown()
        self.assertEqual(Store(self.dir).load_all()[0].heard_of("AG7EW"), (2, 2))

    def test_a_locked_board_takes_only_the_owners(self):
        b = Board("K7ABC", 4)
        b.add("K7ABC", 100, Batch("K7ABC", 4, 1, [OPEN, Entry(coding.LOCK)]))
        self.app.boards[b.key] = b
        self.assertFalse(self.app.add(b, stroke(3)))
        mine = self.app.new_board("Mine")
        self.app.set_locked(mine, True)
        self.assertTrue(self.app.add(mine, stroke(3)))


if __name__ == "__main__":
    unittest.main()

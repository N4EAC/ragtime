# Telautograph, the community whiteboard

Telautograph is a Ragtime plugin (app 3, docs/PROTOCOL.md "App
numbers") for shared drawings. Stations draw pen strokes, lines, arrows,
boxes, ellipses, words and pins on a board. Every change is a few bytes
of vector, never pixels. The name comes from Elisha Gray's telautograph
of 1888, which sent handwriting down a telegraph line to a pen at the
far end.

It is plain Python with nothing to install: the standard library, with
tkinter for its windows, and the `ragtime_plugin` package from the
folder above.

## What it does so far

Boards are kept on this station only: nothing goes on the air yet.

- **Opening a board.** Telautograph's submenu, on any callsign's menu
  in Ragtime, has New board..., Open board (the twelve latest) and All
  boards... A new board asks for a title and, if wanted, a locator to
  pin it on Globus later.
- **Drawing.** Each board has a window of its own. The tools are pen,
  line, arrow, box, ellipse, text, pin, erase and move, with eight
  colours and four widths. The canvas is 1024 by 768 units, scaled to
  the window. Words take the width as their size.
- **Waiting, then kept.** What the operator draws waits, shown pale,
  until 20 s pass without drawing or Send now is pressed. It then goes
  as batches: the same App records that will go on the air, kept in
  the plugin's data folder. The line under the canvas says what waits,
  and how many bytes it will take.
- **The board's own rules.** Erase and Move work only on the
  operator's own marks. The owner can hide anyone's mark for everyone,
  lock the board (only the owner may draw then), unlock it, close it
  for good, and pin it on Globus or take the pin off.
- **Local only.** Who lists everyone who has drawn. Unticking a name
  hides that station's marks on this screen only.

Coming next: boards on D2G and in ragchews; sealed boards, snapshots
and Request this board; a Boards tab once plugins have tabs; and the
Whiteboards layer on Globus.

## Trying it

    build/tests/ragtime_fake_air &
    build/app/ragtime --config a.conf --plugin plugins/python/telautograph

Right-click a callsign, then Telautograph > New board... `plugin.json`
runs `python3 main.py`, so the `python3` on the path needs tkinter
(Debian and Ubuntu: `python3-tk`). Without tkinter or a display,
Telautograph still runs and keeps its boards, but shows nothing.

The tests need no window and no Ragtime: run
`python3 -m unittest discover -s tests` in this folder. ctest runs them
too, as `ragtime_telautograph_test`.

## The bytes

Each App record's data starts with a type byte. Type 1 is a batch:

| Field | Size | Meaning |
| --- | --- | --- |
| type | 1 byte | `1`, a batch |
| owner | 2 bytes per 3 characters | The board owner's callsign, packed as Ragtime packs callsigns (PROTOCOL.md, "Fields") |
| board | 2 bytes | The owner's number for the board |
| batch | 2 bytes | The sender's own count of batches on this board, from 1 |
| entries | bits | Each entry: a 4-bit kind and its fields, most significant bit first |

The sender is in the record's header, so a batch doesn't name it. An
entry is known by (sender, batch, index), its index being its place in
the batch, from 0; at most 64 entries go in one batch. Kind 0, or fewer
than four bits left, ends the batch, so zero padding needs no count. A
reader keeps the entries before a kind it doesn't know, or before one
cut short.

| Kind | Entry | Fields after the kind |
| --- | --- | --- |
| 1 | Stroke | colour 3, width 2, points less one 6, first point (x 10, y 10), then each step: 2 bits saying how, then dx and dy signed in 3, 5 or 7 bits each, or (3) the next point whole |
| 2 | Shape | colour 3, width 2, shape 2 (line, arrow, box, ellipse), two points |
| 3 | Text | colour 3, size 2, a point, the words |
| 4 | Pin | a point, a locator, a note (words) |
| 5 | Erase | count less one 4, then each of the sender's own entries: batch 16, index 6 |
| 6 | Move | one of the sender's own entries (batch 16, index 6), dx and dy signed 11 bits each |
| 7 | Hide | owner only: anyone's entry: callsign packed, batch 16, index 6 |
| 8 | Open | owner only: version 4 (1), sealed 1, a locator, the title (words) |
| 9 | Lock | owner only: locked 1 (0 unlocks) |
| 10 | Close | owner only: nothing; the board takes no more entries |
| 11 | Place | owner only: a locator (none takes the pin off) |

A point is x then y, 10 bits each, on the 1024 by 768 canvas. Words are
a byte count (8 bits) and then that many bytes of HamText, Ragtime's
text table 0 (PROTOCOL.md, "Text coding"; at most 200 bytes, a title at
most 64). A locator is a flag bit, then when set the 25-bit number
Ragtime packs locators into. Colours are black, red, blue, green,
orange, purple, brown and grey. Widths are 2, 4, 8 and 14 units, and
text sizes 18, 28, 42 and 64.

A ten-point stroke takes about 13 bytes and a shape about 6, so one
record holds about fifteen strokes.

### What a board shows

Every station works a board out from the batches it holds, in one
order: the record's time, then the sender's callsign, then the batch
number. Two stations holding the same batches show the same board,
whatever order they heard them in.

- Only the owner's first Open counts.
- Lock, Close, Hide and Place count only from the owner.
- Nothing counts after Close.
- While the board is locked, others' marks are kept apart, as after
  the lock, and never drawn.
- A board draws at most 2,000 marks, and counts any more as dropped.

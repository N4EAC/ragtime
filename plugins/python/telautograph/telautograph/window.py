"""Telautograph's windows, in tkinter from Python's standard library: one
window per open board, and a Boards window listing them (it stands in
for the Boards tab until plugins have tabs).

The window only draws the board and turns the mouse into entries; what
an entry means, and when it goes, is app.py's.
"""

import tkinter as tk
from tkinter import messagebox, simpledialog

from . import coding
from .coding import Entry

COLOURS = ("#000000", "#d62728", "#1f77b4", "#2ca02c", "#ff7f0e", "#9467bd", "#8c564b", "#7f7f7f")
COLOUR_NAMES = ("black", "red", "blue", "green", "orange", "purple", "brown", "grey")
WIDTHS = (2, 4, 8, 14)              # pen widths, in canvas units
TEXT_SIZES = (18, 28, 42, 64)       # text heights, in canvas units
TOOLS = (("pen", "Pen"), ("line", "Line"), ("arrow", "Arrow"), ("box", "Box"), ("ellipse", "Ellipse"),
         ("text", "Text"), ("pin", "Pin"), ("erase", "Erase"), ("move", "Move"))
SHAPES = {"line": coding.LINE, "arrow": coding.ARROW, "box": coding.BOX, "ellipse": coding.ELLIPSE}
ACTIVE_EVERY_S = 60                 # tell Ragtime the operator is here at most this often
FRAME_MS = 40                       # while marks heard are drawn out


class Gui:
    """The views app.py talks to: show a board, ask for a new one, redraw."""

    def __init__(self, root, app):
        self.root = root
        self.app = app
        self.windows = {}           # board key -> BoardWindow
        self.list = None
        self._active_at = None

    def operator_here(self):
        now = self.app.clock()
        if self._active_at is None or now - self._active_at >= ACTIVE_EVERY_S:
            self._active_at = now
            if self.app.plugin.ready:
                self.app.plugin.operator_active()

    def show(self, board):
        if board is None:
            self.show_list()
            return
        w = self.windows.get(board.key)
        if w is None:
            w = BoardWindow(self, board)
            self.windows[board.key] = w
        w.raise_()

    def show_list(self):
        if self.list is None:
            self.list = BoardList(self)
        self.list.refresh()
        _raise(self.list.top)

    def ask_new_board(self, call):
        NewBoard(self, call)

    def request_heard(self, board, call):
        """A station asks for a board of ours: the operator answers."""
        RequestPrompt(self, board, call)

    def board_changed(self, board):
        w = self.windows.get(board.key)
        if w is not None:
            w.redraw()
        if self.list is not None:
            self.list.refresh()

    def closed(self, window):
        self.windows.pop(window.board.key, None)


def _tint(colour):
    """A colour halfway to white: what hasn't gone yet."""
    r, g, b = (int(colour[i:i + 2], 16) for i in (1, 3, 5))
    return "#%02x%02x%02x" % tuple((v + 255) // 2 for v in (r, g, b))


def _part(points, f):
    """The first fraction f of a path, by its length."""
    if f >= 1 or len(points) < 2:
        return list(points)
    legs = [((x1 - x0) ** 2 + (y1 - y0) ** 2) ** 0.5 for (x0, y0), (x1, y1) in zip(points, points[1:])]
    left = sum(legs) * f
    out = [points[0]]
    for (x0, y0), (x1, y1), leg in zip(points, points[1:], legs):
        if leg >= left:
            t = left / leg if leg else 1.0
            out.append((x0 + (x1 - x0) * t, y0 + (y1 - y0) * t))
            return out
        out.append((x1, y1))
        left -= leg
    return out


def _raise(top):
    top.deiconify()
    top.lift()
    try:
        top.focus_force()
    except tk.TclError:
        pass


_WHY = {"channel": "the next burst", "budget": "airtime budget", "held": "sending held",
        "session": "after a file", "accepted": "handed to Ragtime", "sending": "handed to Ragtime"}


class BoardList:
    def __init__(self, gui):
        self.gui = gui
        self.top = tk.Toplevel(gui.root)
        self.top.title("Boards · Telautograph")
        self.top.protocol("WM_DELETE_WINDOW", self.close)
        self.box = tk.Listbox(self.top, width=56, height=12)
        self.box.pack(fill="both", expand=True, padx=8, pady=(8, 4))
        self.box.bind("<Double-Button-1>", lambda e: self.open())
        row = tk.Frame(self.top)
        row.pack(fill="x", padx=8, pady=(0, 8))
        tk.Button(row, text="Open", command=self.open).pack(side="left")
        tk.Button(row, text="New board...", command=lambda: gui.ask_new_board("")).pack(side="left", padx=6)
        self.boards = []

    def refresh(self):
        self.boards = self.gui.app.recent_boards()
        self.box.delete(0, "end")
        for b in self.boards:
            waiting = len(self.gui.app.waiting(b))
            line = "%s  ·  %s  ·  %s  ·  %d drew" % (b.title, b.owner, "D2G" if b.home == "net" else "ragchew",
                                                       len(b.authors()))
            if waiting:
                line += "  ·  %d waiting" % waiting
            if b.closed:
                line += "  ·  closed"
            self.box.insert("end", line)

    def open(self):
        sel = self.box.curselection()
        if sel:
            self.gui.show(self.boards[sel[0]])

    def close(self):
        self.top.destroy()
        self.gui.list = None


class NewBoard:
    def __init__(self, gui, call):
        self.gui = gui
        app = gui.app
        self.top = tk.Toplevel(gui.root)
        self.top.title("New board · Telautograph")
        self.top.resizable(False, False)
        f = tk.Frame(self.top, padx=12, pady=12)
        f.pack()
        tk.Label(f, text="Title").grid(row=0, column=0, sticky="w")
        self.title = tk.Entry(f, width=36)
        self.title.grid(row=0, column=1, sticky="we", pady=2)
        self.title.insert(0, "Board with %s" % call if call else "")
        self.pin = tk.BooleanVar(value=False)
        tk.Checkbutton(f, text="Pin on Globus at", variable=self.pin).grid(row=1, column=0, sticky="w")
        self.locator = tk.Entry(f, width=8)
        self.locator.insert(0, app.plugin.locator or "")
        self.locator.grid(row=1, column=1, sticky="w")
        self.call = call if call and call != app.me else ""
        self.home = tk.StringVar(value="ragchew" if self.call and app.partner == self.call else "net")
        tk.Radiobutton(f, text="On D2G, where anyone may join", value="net", variable=self.home).grid(
            row=2, column=0, columnspan=2, sticky="w", pady=(8, 0))
        if self.call:
            tk.Radiobutton(f, text="Only in a ragchew with %s" % self.call, value="ragchew",
                           variable=self.home).grid(row=3, column=0, columnspan=2, sticky="w")
            self.invite = tk.BooleanVar(value=True)
            tk.Checkbutton(f, text="Show it to %s" % self.call, variable=self.invite).grid(
                row=4, column=0, columnspan=2, sticky="w", pady=(4, 0))
        else:
            self.invite = tk.BooleanVar(value=False)
        tk.Label(f, text="A ragchew board goes only to the station you show it to, in a ragchew.",
                 fg="#555555").grid(row=5, column=0, columnspan=2, sticky="w", pady=(8, 0))
        # Seals cost airtime: off unless asked for, and only on D2G.
        self.sealed = tk.BooleanVar(value=False)
        may = bool(app.plugin.seals)
        self.seal_box = tk.Checkbutton(f, text="Seal this board", variable=self.sealed,
                                       state="normal" if may else "disabled")
        self.seal_box.grid(row=6, column=0, columnspan=2, sticky="w", pady=(8, 0))
        why = ("On D2G, stations that miss marks ask for them again. Each seal is a burst of its own: "
               "about one more for every batch, 5 to 10 s at the slow gears." if may else
               "Sealing is off for Telautograph in Ragtime's Settings > Plugins (May seal).")
        tk.Label(f, text=why, fg="#555555", wraplength=380, justify="left").grid(
            row=7, column=0, columnspan=2, sticky="w")
        self.home.trace_add("write", lambda *a: self._home_changed())
        self._home_changed()
        row = tk.Frame(f)
        row.grid(row=8, column=0, columnspan=2, sticky="e", pady=(10, 0))
        tk.Button(row, text="Cancel", command=self.top.destroy).pack(side="right")
        tk.Button(row, text="Open board", command=self.ok, default="active").pack(side="right", padx=6)
        self.top.bind("<Return>", lambda e: self.ok())
        self.top.bind("<Escape>", lambda e: self.top.destroy())
        _raise(self.top)
        self.title.focus_set()

    def _home_changed(self):
        on_net = self.home.get() == "net" and bool(self.gui.app.plugin.seals)
        self.seal_box["state"] = "normal" if on_net else "disabled"
        if not on_net:
            self.sealed.set(False)

    def ok(self):
        title = self.title.get().strip() or "Board"
        locator = self.locator.get().strip() if self.pin.get() else ""
        if locator and not coding.pack_locator(locator):
            messagebox.showerror("Telautograph", "A locator has 4 or 6 characters, such as CN85 or CN85pm.",
                                 parent=self.top)
            return
        try:
            home = self.home.get()
            show = self.call if (self.invite.get() or home == "ragchew") else None
            board = self.gui.app.new_board(title, locator=locator, sealed=self.sealed.get() and home == "net",
                                           home=home, show_to=show)
        except RuntimeError as e:
            messagebox.showerror("Telautograph", str(e), parent=self.top)
            return
        self.top.destroy()
        self.gui.show(board)


class RequestPrompt:
    """Another station asks for a board of ours: send it what it lacks,
    or not."""

    def __init__(self, gui, board, call):
        self.gui, self.app, self.board, self.call = gui, gui.app, board, call
        found = [a for a in self.app.asks(board) if a[0] == call]
        if not found:
            return
        _, batches, size = found[0]
        self.top = tk.Toplevel(gui.root)
        self.top.title("Telautograph: %s asks for a board" % call)
        how = "sealed, on D2G" if self.app.seals(board) else "on D2G"
        tk.Label(self.top, justify="left", wraplength=420, padx=12, pady=10,
                 text="%s asks for your board %s.\n\nIt lacks %d batch%s, about %d bytes, which go again %s "
                      "for anyone to hear, out of your airtime budget."
                      % (call, board.title, batches, "" if batches == 1 else "es", size, how)).pack(anchor="w")
        row = tk.Frame(self.top)
        row.pack(fill="x", padx=12, pady=(0, 10))
        tk.Button(row, text="Not now", command=lambda: self.answer(False)).pack(side="right")
        tk.Button(row, text="Send it", default="active", command=lambda: self.answer(True)).pack(side="right", padx=6)
        self.top.protocol("WM_DELETE_WINDOW", self.top.destroy)
        _raise(self.top)

    def answer(self, send):
        self.app.answer_request(self.board, self.call, send)
        self.top.destroy()


class BoardWindow:
    def __init__(self, gui, board):
        self.gui = gui
        self.app = gui.app
        self.board = board
        self.top = tk.Toplevel(gui.root)
        self.top.protocol("WM_DELETE_WINDOW", self.close)
        self.tool = tk.StringVar(value="pen")
        self.colour = tk.IntVar(value=0)
        self.width = tk.IntVar(value=1)
        self.items = {}             # canvas tag -> ("ref", Ref) or ("pend", Entry)
        self.drag = None
        self.who = {}
        self._frame = None

        bar = tk.Frame(self.top)
        bar.pack(fill="x", padx=6, pady=4)
        for name, label in TOOLS:
            tk.Radiobutton(bar, text=label, value=name, variable=self.tool, indicatoron=False,
                           padx=6).pack(side="left")
        tk.Frame(bar, width=10).pack(side="left")
        self.colour_buttons = []
        for i, c in enumerate(COLOURS):
            b = tk.Radiobutton(bar, value=i, variable=self.colour, indicatoron=False, bg=c, selectcolor=c,
                               activebackground=c, fg="white" if i in (0, 2, 5, 6) else "black",
                               activeforeground="white", width=2)
            b.pack(side="left", padx=1)
            self.colour_buttons.append(b)
        self.colour.trace_add("write", lambda *a: self.mark_colour())
        self.mark_colour()
        tk.Frame(bar, width=10).pack(side="left")
        for i in range(len(WIDTHS)):
            tk.Radiobutton(bar, text="•" * (i + 1), value=i, variable=self.width,
                           indicatoron=False, padx=4).pack(side="left")
        self.send_button = tk.Button(bar, text="Send now", command=self.send_now)
        self.send_button.pack(side="right")
        self.board_button = tk.Menubutton(bar, text="Board", relief="raised")
        self.board_menu = tk.Menu(self.board_button, tearoff=False)
        self.board_button["menu"] = self.board_menu
        self.board_button.pack(side="right", padx=6)

        body = tk.Frame(self.top)
        body.pack(fill="both", expand=True)
        self.canvas = tk.Canvas(body, width=768, height=576, bg="#e4e4e4", highlightthickness=0)
        self.canvas.pack(side="left", fill="both", expand=True)
        side = tk.Frame(body, padx=6)
        side.pack(side="right", fill="y")
        tk.Label(side, text="Who").pack(anchor="w")
        self.who_frame = tk.Frame(side)
        self.who_frame.pack(anchor="w", fill="x")
        self.status = tk.Label(self.top, anchor="w", fg="#444444")
        self.status.pack(fill="x", padx=6, pady=(2, 4))

        c = self.canvas
        c.bind("<Configure>", lambda e: self.redraw())
        c.bind("<ButtonPress-1>", self.press)
        c.bind("<B1-Motion>", self.motion)
        c.bind("<ButtonRelease-1>", self.release)
        c.bind("<ButtonPress-3>", self.context)
        self.redraw()

    def mark_colour(self):
        for i, b in enumerate(self.colour_buttons):
            b["text"] = "\u2713" if i == self.colour.get() else ""

    # --- Geometry ---------------------------------------------------------

    def scale(self):
        w = max(1, self.canvas.winfo_width())
        h = max(1, self.canvas.winfo_height())
        return min(w / float(coding.WIDTH), h / float(coding.HEIGHT))

    def to_board(self, x, y):
        s = self.scale()
        return (x / s, y / s)

    def to_screen(self, points):
        s = self.scale()
        return [v * s for p in points for v in p]

    # --- Drawing the board ------------------------------------------------

    def redraw(self):
        b = self.board
        self.top.title("Board · %s" % b.title)
        c = self.canvas
        c.delete("all")
        self.items.clear()
        s = self.scale()
        c.create_rectangle(0, 0, coding.WIDTH * s, coding.HEIGHT * s, fill="white", outline="#bbbbbb", tags="frame")
        hidden = self.app.hidden_here(b)
        arriving = self.app.drawing_out(b)
        for n, (d, waiting) in enumerate(self.app.shown(b)):
            if d.ref.author in hidden:
                continue
            f = 1.0 if waiting else arriving.get(d.ref, 1.0)
            if f <= 0:
                continue
            tag = "e%d" % n
            self.draw(d.entry, d.points, tag, pending=waiting, part=f)
            self.items[tag] = ("pend", d.entry) if waiting else ("ref", d.ref)
        self.update_side()
        if arriving and self._frame is None:
            self._frame = self.top.after(FRAME_MS, self._next_frame)

    def _next_frame(self):
        self._frame = None
        self.redraw()

    def draw(self, e, points, tag, pending, part=1.0):
        c = self.canvas
        s = self.scale()
        if part < 1.0 and e.kind in (coding.STROKE, coding.SHAPE):
            if e.kind == coding.STROKE or e.shape in (coding.LINE, coding.ARROW):
                points = _part(points, part)
                if e.kind == coding.SHAPE and len(points) < 2:
                    return
            else:
                (x0, y0), (x1, y1) = points
                points = [(x0, y0), (x0 + (x1 - x0) * part, y0 + (y1 - y0) * part)]
        xy = self.to_screen(points)
        colour = _tint(COLOURS[e.colour]) if pending else COLOURS[e.colour]
        w = max(1.0, WIDTHS[e.width] * s)
        dash = (6, 4) if pending and w < 4 else ()       # wide dashes look broken: the tint says it
        cap = "butt" if dash else "round"
        if e.kind == coding.STROKE:
            if len(points) == 1:
                x, y = xy
                c.create_oval(x - w / 2, y - w / 2, x + w / 2, y + w / 2, fill=colour, outline="", tags=tag)
            else:
                c.create_line(*xy, fill=colour, width=w, capstyle=cap, joinstyle="round", dash=dash,
                              tags=tag)
        elif e.kind == coding.SHAPE:
            if e.shape == coding.BOX:
                c.create_rectangle(*xy, outline=colour, width=w, dash=dash, tags=tag)
            elif e.shape == coding.ELLIPSE:
                c.create_oval(*xy, outline=colour, width=w, dash=dash, tags=tag)
            else:
                c.create_line(*xy, fill=colour, width=w, dash=dash, tags=tag,
                              arrow="last" if e.shape == coding.ARROW else "none",
                              arrowshape=(4 * w + 4, 4 * w + 6, 1.5 * w + 3))
        elif e.kind == coding.TEXT:
            size = max(6, int(TEXT_SIZES[e.size] * s))
            c.create_text(*xy, text=e.text, anchor="nw", fill=colour, tags=tag,
                          font=("TkDefaultFont", -size, "italic" if pending else "normal"))
        elif e.kind == coding.PIN:
            x, y = xy
            r = max(4.0, 7 * s)
            c.create_oval(x - r, y - r, x + r, y + r, fill="#d62728", outline="#000000", dash=dash, tags=tag)
            if e.text:
                c.create_text(x + r + 3, y, text=e.text, anchor="w", tags=tag,
                              font=("TkDefaultFont", -max(8, int(18 * s))))

    def update_side(self):
        b = self.board
        for child in self.who_frame.winfo_children():
            child.destroy()
        self.who = {}
        hidden = self.app.hidden_here(b)
        for author in b.authors():
            var = tk.BooleanVar(value=author not in hidden)
            held, top = b.heard_of(author)
            text = author if held == top else "%s (%d of %d)" % (author, held, top)
            tk.Checkbutton(self.who_frame, text=text, variable=var,
                           command=lambda a=author, v=var: self.app.hide_author_here(b, a, not v.get())
                           ).pack(anchor="w")
            self.who[author] = var
        late = len(b.after_lock())
        if late:
            tk.Label(self.who_frame, text="%d after the lock" % late, fg="#777777").pack(anchor="w")

        waiting = self.app.waiting(b)
        parts = []
        if waiting:
            parts.append("Waiting: %d, about %d bytes (goes after %d s quiet, or Send now)"
                         % (len(waiting), self.app.waiting_bytes(b), int(self.app.quiet_s(b))))
        else:
            parts.append("Nothing waiting")
        going = self.app.going(b)
        if going:
            whys = sorted({why for _, why in going})
            parts.append("%d on the way (%s)" % (len(going), ", ".join(_WHY.get(w, w) for w in whys)))
        elif b.unsent and b.home == "ragchew":
            parts.append("%d to go when shown in a ragchew" % len(b.unsent))
        parts.append(self.app.where(b))
        seals = self.app.seal_words(b)
        if seals:
            parts.append(seals)
        asks = self.app.request_words(b)
        if asks:
            parts.append(asks)
        if b.locator:
            parts.append("pinned at %s" % b.locator)
        if b.closed:
            parts.append("closed")
        elif b.locked:
            parts.append("locked")
        self.status["text"] = "  ·  ".join(parts)
        self.send_button["state"] = "normal" if waiting else "disabled"

        m = self.board_menu
        m.delete(0, "end")
        mine = b.owner == self.app.me
        state = "normal" if mine and not b.closed else "disabled"
        m.add_command(label="Unlock" if b.locked else "Lock", state=state,
                      command=lambda: self.app.set_locked(b, not b.locked))
        m.add_command(label="Pin on Globus...", state=state, command=self.place)
        m.add_command(label="Close the board", state=state, command=self.close_board)
        if mine:
            for call, batches, size in self.app.asks(b):
                m.add_command(label="Answer %s's request..." % call,
                              command=lambda c=call: RequestPrompt(self.gui, b, c))
        else:
            m.add_separator()
            ask = "normal" if self.app.can_request(b) and self.app.request_wait_s(b) == 0 else "disabled"
            m.add_command(label="Request this board from %s" % b.owner, state=ask,
                          command=lambda: self.app.request(b))

    # --- The mouse --------------------------------------------------------

    def target(self, x, y):
        """What is under the pointer: ("ref", Ref) or ("pend", Entry)."""
        for item in reversed(self.canvas.find_overlapping(x - 4, y - 4, x + 4, y + 4)):
            for tag in self.canvas.gettags(item):
                if tag in self.items:
                    return tag, self.items[tag]
        return None, None

    def press(self, ev):
        self.gui.operator_here()
        if not self.app.can_draw(self.board):
            self.top.bell()
            return
        tool = self.tool.get()
        p = self.to_board(ev.x, ev.y)
        if tool == "pen":
            self.drag = {"path": [p], "last": (ev.x, ev.y)}
        elif tool in SHAPES:
            self.drag = {"start": p, "preview": None}
        elif tool == "text":
            words = simpledialog.askstring("Text", "Words for the board:", parent=self.top)
            if words:
                self.app.add(self.board, Entry(coding.TEXT, colour=self.colour.get(), size=self.width.get(),
                                               points=[coding.clamp_point(*p)], text=words[:120]))
        elif tool == "pin":
            note = simpledialog.askstring("Pin", "A short note for the pin:", parent=self.top)
            if note is not None:
                self.app.add(self.board, Entry(coding.PIN, points=[coding.clamp_point(*p)], text=note[:60]))
        elif tool == "erase":
            self.erase_at(ev.x, ev.y)
        elif tool == "move":
            tag, what = self.target(ev.x, ev.y)
            if what is not None and (what[0] == "pend" or self.app.is_mine(what[1])):
                self.drag = {"tag": tag, "what": what, "from": (ev.x, ev.y), "last": (ev.x, ev.y)}

    def motion(self, ev):
        d = self.drag
        if d is None:
            return
        tool = self.tool.get()
        if tool == "pen":
            d["path"].append(self.to_board(ev.x, ev.y))
            lx, ly = d["last"]
            w = max(1.0, WIDTHS[self.width.get()] * self.scale())
            self.canvas.create_line(lx, ly, ev.x, ev.y, fill=COLOURS[self.colour.get()], width=w,
                                    capstyle="round", tags="live")
            d["last"] = (ev.x, ev.y)
        elif tool in SHAPES:
            if d["preview"] is not None:
                self.canvas.delete(d["preview"])
            sx, sy = self.to_screen([d["start"]])
            kind = {"box": self.canvas.create_rectangle, "ellipse": self.canvas.create_oval}.get(
                tool, self.canvas.create_line)
            d["preview"] = kind(sx, sy, ev.x, ev.y, dash=(4, 3))
        elif tool == "move":
            lx, ly = d["last"]
            self.canvas.move(d["tag"], ev.x - lx, ev.y - ly)
            d["last"] = (ev.x, ev.y)

    def release(self, ev):
        d, self.drag = self.drag, None
        if d is None:
            return
        tool = self.tool.get()
        if tool == "pen":
            self.canvas.delete("live")
            self.app.stroke(self.board, d["path"], self.colour.get(), self.width.get())
            self.redraw()
        elif tool in SHAPES:
            end = self.to_board(ev.x, ev.y)
            a, b = coding.clamp_point(*d["start"]), coding.clamp_point(*end)
            if a != b:
                self.app.add(self.board, Entry(coding.SHAPE, colour=self.colour.get(), width=self.width.get(),
                                               shape=SHAPES[tool], points=[a, b]))
            else:
                self.redraw()
        elif tool == "move":
            s = self.scale()
            dx = (ev.x - d["from"][0]) / s
            dy = (ev.y - d["from"][1]) / s
            kind, what = d["what"]
            if kind == "pend":
                what.points = [coding.clamp_point(x + dx, y + dy) for x, y in what.points]
                self.app.changed(self.board)
            else:
                self.app.move(self.board, what, dx, dy)

    def erase_at(self, x, y):
        _, what = self.target(x, y)
        if what is None:
            return
        kind, thing = what
        if kind == "pend":
            self.app.drop_pending(self.board, thing)
        elif self.app.is_mine(thing):
            self.app.erase(self.board, [thing])
            self.redraw()
        elif self.board.owner == self.app.me:
            if messagebox.askyesno("Telautograph", "Hide %s's mark for everyone?" % thing.author, parent=self.top):
                self.app.hide(self.board, thing)
        else:
            self.top.bell()

    def context(self, ev):
        _, what = self.target(ev.x, ev.y)
        menu = tk.Menu(self.top, tearoff=False)
        if what is not None and what[0] == "ref":
            ref = what[1]
            menu.add_command(label="Hide %s's marks here" % ref.author,
                             command=lambda: self.app.hide_author_here(self.board, ref.author, True))
            if self.board.owner == self.app.me and not self.app.is_mine(ref):
                menu.add_command(label="Hide this mark for everyone", command=lambda: self.app.hide(self.board, ref))
        menu.add_command(label="Send now", command=self.send_now,
                         state="normal" if self.app.waiting(self.board) else "disabled")
        menu.tk_popup(ev.x_root, ev.y_root)

    # --- Board commands ---------------------------------------------------

    def send_now(self):
        self.gui.operator_here()
        self.app.send_now(self.board)

    def place(self):
        loc = simpledialog.askstring("Pin on Globus", "Locator, 4 or 6 characters (empty takes the pin off):",
                                     initialvalue=self.board.locator or self.app.plugin.locator or "",
                                     parent=self.top)
        if loc is None:
            return
        loc = loc.strip()
        if loc and not coding.pack_locator(loc):
            messagebox.showerror("Telautograph", "A locator has 4 or 6 characters, such as CN85 or CN85pm.",
                                 parent=self.top)
            return
        self.app.set_place(self.board, loc)

    def close_board(self):
        if messagebox.askyesno("Telautograph", "Close \"%s\"? Nobody can draw on it after." % self.board.title,
                               parent=self.top):
            self.app.close(self.board)

    def raise_(self):
        _raise(self.top)

    def close(self):
        self.app.send_now(self.board)
        if self._frame is not None:
            self.top.after_cancel(self._frame)
        self.top.destroy()
        self.gui.closed(self)

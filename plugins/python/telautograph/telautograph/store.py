"""Boards on disk, in the plugin's data folder: one file per board, each
line a batch as it came (who sent it, when, and its bytes in base64),
so a board read back is worked out exactly as it was."""

import base64
import json
import os
import re

from . import coding
from .model import Board

_NAME = re.compile(r"^([A-Z0-9-]+)_(\d+)\.board$")


def board_path(folder, owner, number):
    return os.path.join(folder, "%s_%d.board" % (owner.replace("/", "-"), number))


class Store:
    def __init__(self, folder):
        self.folder = folder
        if folder:
            os.makedirs(folder, exist_ok=True)

    def append(self, board, author, time, data):
        """One batch, at the end of its board's file."""
        if not self.folder:
            return
        line = json.dumps({"from": author, "time": int(time), "data": base64.b64encode(data).decode("ascii")})
        with open(board_path(self.folder, board.owner, board.number), "a", encoding="utf-8") as f:
            f.write(line + "\n")

    def load_all(self):
        """Every board in the folder."""
        boards = []
        if not self.folder or not os.path.isdir(self.folder):
            return boards
        for name in sorted(os.listdir(self.folder)):
            if not _NAME.match(name):
                continue
            board = self.load(os.path.join(self.folder, name))
            if board is not None:
                boards.append(board)
        return boards

    def load(self, path):
        board = None
        with open(path, encoding="utf-8") as f:
            for line in f:
                try:
                    rec = json.loads(line)
                    data = base64.b64decode(rec["data"])
                    batch = coding.decode(data)
                except (ValueError, KeyError, TypeError):
                    continue                # a torn last line, say
                if batch is None:
                    continue
                if board is None:
                    board = Board(batch.owner, batch.board)
                board.add(rec["from"], rec["time"], batch)
        return board

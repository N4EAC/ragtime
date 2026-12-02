"""Telautograph's program, as plugin.json runs it."""

import os
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
try:
    import ragtime_plugin  # noqa: F401
except ImportError:  # in Ragtime's checkout, the package is one folder up
    sys.path.insert(0, os.path.dirname(HERE))

from ragtime_plugin import Plugin  # noqa: E402

from telautograph import __version__  # noqa: E402
from telautograph.app import Telautograph  # noqa: E402
from telautograph.store import Store  # noqa: E402
from telautograph.tabs import TabsView  # noqa: E402

APP = 3


def main():
    plugin = Plugin(app=APP, name="Telautograph", version=__version__)
    folder = os.path.join(plugin.data_dir or os.path.join(tempfile.gettempdir(), "telautograph"), "boards")
    app = Telautograph(plugin, Store(folder))
    app.views.append(TabsView(plugin, app))
    status = plugin.run()
    app.send_all()
    return status


if __name__ == "__main__":
    raise SystemExit(main())

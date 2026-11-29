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

APP = 3


def main():
    plugin = Plugin(app=APP, name="Telautograph", version=__version__)
    folder = os.path.join(plugin.data_dir or os.path.join(tempfile.gettempdir(), "telautograph"), "boards")
    app = Telautograph(plugin, Store(folder))
    try:
        import tkinter

        root = tkinter.Tk()
        root.withdraw()
    except Exception as e:  # no tkinter, or no display: boards are kept, nothing is shown
        plugin.log("Telautograph can't open windows here (%s); its menu still answers." % e)
        return plugin.run()

    from telautograph.window import Gui

    app.views.append(Gui(root, app))
    plugin.attach_tk(root)
    root.mainloop()
    app.send_all()
    return 1 if plugin.failed else 0


if __name__ == "__main__":
    raise SystemExit(main())

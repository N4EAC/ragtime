"""Hello: the smallest Ragtime plugin worth having, a template to start from.

It puts "Say hello" on every callsign's menu. Picked, it sends that
station a one-byte App record with the notice "says hello", and a
station running Hello that hears it puts a line in its Broadcast tab and
says hello back. It uses app number 0xF000, from the range kept for
experiments (docs/PROTOCOL.md, "App numbers"): a plugin of your own gets
its own number.
"""

import os
import sys

try:
    import ragtime_plugin
except ImportError:  # run from Ragtime's checkout: the package is two folders up
    sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
    import ragtime_plugin

from ragtime_plugin import Plugin, menu_item

APP = 0xF000
HELLO = b"\x01"
HELLO_BACK = b"\x02"


def make_plugin(**kwargs):
    plugin = Plugin(app=APP, name="Hello", version="1.0.0", max_data=32, **kwargs)

    @plugin.on_ready
    def ready():
        plugin.set_menu([menu_item("hello", "Say hello")])

    @plugin.on_menu
    def picked(item, call, source):
        if item == "hello":
            plugin.send(HELLO, to=call, notice="says hello")

    @plugin.on_message
    def heard(message):
        if not message.for_me or message.sender == plugin.call:
            return
        tab = message.path
        if message.data == HELLO:
            plugin.note("%s says hello" % message.sender, tab=tab, call=message.sender)
            plugin.send(HELLO_BACK, path=message.path, to=message.sender, notice="says hello back")
        elif message.data == HELLO_BACK:
            plugin.note("%s says hello back" % message.sender, tab=tab, call=message.sender)

    return plugin


if __name__ == "__main__":
    raise SystemExit(make_plugin().run())

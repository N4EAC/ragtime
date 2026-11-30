#!/usr/bin/env python3
"""Installs a Python plugin from Ragtime's checkout into Ragtime's plugins
folder (docs/PLUGINS.md, "Installing"), for example Telautograph:

    python3 plugins/python/install.py plugins/python/telautograph

The plugin's folder is copied to plugins/<id>/ under Ragtime's data
folder (or beside a settings file given with --config FILE, as Ragtime
looks for it there), with the ragtime_plugin package beside its program,
and its plugin.json made to run this Python. Then, in Ragtime, Settings >
Plugins lists it, switched off until you tick it. Installing again
replaces the program and keeps what the plugin has saved (that is kept
apart, in its data folder).
"""

import argparse
import json
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PACKAGE = os.path.join(HERE, "ragtime_plugin")
LEFT_OUT = shutil.ignore_patterns("__pycache__", "*.pyc", "tests")
PYTHONS = ("python3", "python", "py")


def data_dir():
    """Ragtime's data folder, as the app works it out (Prefs' appDataDir)."""
    if sys.platform == "win32":
        return os.path.join(os.environ.get("APPDATA") or os.path.expanduser("~"), "Ragtime")
    if sys.platform == "darwin":
        return os.path.expanduser("~/Library/Application Support/Ragtime")
    base = os.environ.get("XDG_DATA_HOME", "")
    if not os.path.isabs(base):
        base = os.path.expanduser("~/.local/share")
    return os.path.join(base, "ragtime")


def plugins_dir(config=None):
    if config:
        return os.path.abspath(config) + ".plugins"
    return os.path.join(data_dir(), "plugins")


def install(folder, plugins):
    """Copies the plugin in `folder` to `plugins`/<id>/; returns its
    manifest and where it went."""
    with open(os.path.join(folder, "plugin.json"), encoding="utf-8") as f:
        manifest = json.load(f)
    pid = manifest.get("id")
    if not pid:
        raise ValueError("%s has no id" % os.path.join(folder, "plugin.json"))
    target = os.path.join(plugins, pid)
    if os.path.exists(target):
        shutil.rmtree(target)
    shutil.copytree(folder, target, ignore=LEFT_OUT)
    shutil.copytree(PACKAGE, os.path.join(target, "ragtime_plugin"), ignore=LEFT_OUT)
    run = manifest.get("run") or []
    if run and run[0] in PYTHONS:
        # This Python, by its full path: Ragtime never has to find one.
        manifest["run"] = [sys.executable] + run[1:]
        with open(os.path.join(target, "plugin.json"), "w", encoding="utf-8") as f:
            json.dump(manifest, f, indent=2)
            f.write("\n")
    return manifest, target


def main(argv=None):
    p = argparse.ArgumentParser(description="Install a Python plugin into Ragtime's plugins folder.")
    p.add_argument("folder", help="the plugin's folder, holding its plugin.json")
    p.add_argument("--config", metavar="FILE", help="for a Ragtime run with --config FILE")
    p.add_argument("--to", metavar="DIR", help="a plugins folder of your choosing")
    args = p.parse_args(argv)

    plugins = os.path.abspath(args.to) if args.to else plugins_dir(args.config)
    os.makedirs(plugins, exist_ok=True)
    try:
        manifest, target = install(os.path.abspath(args.folder), plugins)
    except (OSError, ValueError) as e:
        print("Not installed: %s" % e, file=sys.stderr)
        return 1
    print("Installed %s %s in %s" % (manifest.get("name", manifest["id"]), manifest.get("version", ""), target))
    print("In Ragtime, open Settings > Plugins and tick it to switch it on.")
    try:
        import tkinter  # noqa: F401
    except ImportError:
        print("This Python has no tkinter, so a plugin with windows (Telautograph) can't open them. "
              "On Debian or Ubuntu: sudo apt install python3-tk", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())

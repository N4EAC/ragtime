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


def _read(path):
    try:
        with open(path, encoding="utf-8") as f:
            return f.read().strip()
    except OSError:
        return None


def _full(commit):
    return commit if commit and len(commit) == 40 and all(c in "0123456789abcdef" for c in commit) else None


def git_commit(folder):
    """The commit checked out in the git checkout holding `folder`, read
    from git's files (no git run), or None: as Ragtime's Install plugin...
    finds it."""
    d = os.path.abspath(folder)
    while True:
        git = os.path.join(d, ".git")
        if os.path.isdir(git):
            git_dir = git
            break
        text = _read(git) if os.path.isfile(git) else None
        if text is not None:
            if not text.startswith("gitdir: "):
                return None
            git_dir = os.path.join(d, text[8:].strip())
            break
        up = os.path.dirname(d)
        if up == d:
            return None
        d = up
    head = _read(os.path.join(git_dir, "HEAD"))
    if not head:
        return None
    if not head.startswith("ref: "):
        return _full(head)
    ref = head[5:].strip()
    common = git_dir
    commondir = _read(os.path.join(git_dir, "commondir"))
    if commondir:
        common = os.path.join(git_dir, commondir)
    for base in (git_dir, common):
        found = _full(_read(os.path.join(base, *ref.split("/"))))
        if found:
            return found
    for line in (_read(os.path.join(common, "packed-refs")) or "").splitlines():
        parts = line.split(" ")
        if len(parts) == 2 and parts[1] == ref and _full(parts[0]):
            return parts[0]
    return None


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
    changed = False
    if run and run[0] in PYTHONS:
        # This Python, by its full path: Ragtime never has to find one.
        manifest["run"] = [sys.executable] + run[1:]
        changed = True
    if not manifest.get("commit"):
        # The commit it was built from, so Ragtime can say which build runs.
        commit = git_commit(folder)
        if commit:
            manifest = dict([("commit", commit)] + list(manifest.items()))
            changed = True
    if changed:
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
    commit = manifest.get("commit")
    print("Installed %s %s%s in %s" % (manifest.get("name", manifest["id"]), manifest.get("version", ""),
                                       " (%s)" % commit[:7] if commit else "", target))
    print("In Ragtime, open Settings > Plugins and tick it to switch it on.")
    return 0


if __name__ == "__main__":
    sys.exit(main())

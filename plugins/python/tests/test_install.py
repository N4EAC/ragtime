"""Tests for install.py: a plugin copied into a plugins folder with the
ragtime_plugin package beside it, runs from there on its own."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, ROOT)

import install  # noqa: E402


class Install(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.mkdtemp()

    def tearDown(self):
        shutil.rmtree(self.dir)

    def test_telautograph(self):
        manifest, target = install.install(os.path.join(ROOT, "telautograph"), self.dir)
        self.assertEqual(target, os.path.join(self.dir, "telautograph"))
        self.assertEqual(manifest["id"], "telautograph")
        for part in ("plugin.json", "main.py", "telautograph/app.py", "ragtime_plugin/plugin.py"):
            self.assertTrue(os.path.exists(os.path.join(target, part)), part)
        self.assertFalse(os.path.exists(os.path.join(target, "tests")))
        with open(os.path.join(target, "plugin.json"), encoding="utf-8") as f:
            run = json.load(f)["run"]
        self.assertEqual(run, [sys.executable, "main.py"])
        # It finds its package where it was put, not in the checkout.
        found = subprocess.run([sys.executable, "-I", "-c",
                                "import sys; sys.path.insert(0, '.'); import ragtime_plugin, telautograph.app; "
                                "print(ragtime_plugin.__file__)"],
                               cwd=target, capture_output=True, text=True)
        self.assertEqual(found.returncode, 0, found.stderr)
        self.assertTrue(os.path.realpath(found.stdout.strip()).startswith(os.path.realpath(target)))

    def test_the_commit_it_came_from(self):
        a = "da438c7e0f1b2a3c4d5e6f708192a3b4c5d6e7f8"
        repo = os.path.join(self.dir, "repo")
        plugin = os.path.join(repo, "plugins", "tanks")
        os.makedirs(os.path.join(repo, ".git", "refs", "heads"))
        os.makedirs(plugin)
        with open(os.path.join(repo, ".git", "HEAD"), "w") as f:
            f.write("ref: refs/heads/main\n")
        with open(os.path.join(repo, ".git", "refs", "heads", "main"), "w") as f:
            f.write(a + "\n")
        with open(os.path.join(plugin, "plugin.json"), "w") as f:
            json.dump({"id": "tanks", "name": "Tank Wars", "version": "3.0-beta", "api": 1, "app": 9,
                       "run": ["./tanks"]}, f)
        self.assertEqual(install.git_commit(plugin), a)
        with open(os.path.join(repo, ".git", "HEAD"), "w") as f:
            f.write("ref: refs/heads/other\n")
        with open(os.path.join(repo, ".git", "packed-refs"), "w") as f:
            f.write("# pack-refs\n%s refs/heads/other\n" % a.replace("d", "e"))
        self.assertEqual(install.git_commit(plugin), a.replace("d", "e"))
        plugins = os.path.join(self.dir, "plugins")
        manifest, target = install.install(plugin, plugins)
        with open(os.path.join(target, "plugin.json"), encoding="utf-8") as f:
            kept = json.load(f)
        self.assertEqual(kept["commit"], a.replace("d", "e"))
        self.assertEqual(kept["run"], ["./tanks"])

    def test_again_replaces_it(self):
        _, target = install.install(os.path.join(ROOT, "examples", "hello"), self.dir)
        stale = os.path.join(target, "stale.txt")
        open(stale, "w").close()
        install.install(os.path.join(ROOT, "examples", "hello"), self.dir)
        self.assertFalse(os.path.exists(stale))
        self.assertTrue(os.path.exists(os.path.join(target, "hello.py")))

    def test_where_ragtime_looks(self):
        if os.name == "posix":
            self.assertEqual(install.plugins_dir("/home/op/a.conf"), "/home/op/a.conf.plugins")
        if sys.platform.startswith("linux"):
            old = os.environ.get("XDG_DATA_HOME")
            os.environ["XDG_DATA_HOME"] = "/home/op/data"
            try:
                self.assertEqual(install.plugins_dir(), "/home/op/data/ragtime/plugins")
            finally:
                if old is None:
                    del os.environ["XDG_DATA_HOME"]
                else:
                    os.environ["XDG_DATA_HOME"] = old


if __name__ == "__main__":
    unittest.main()

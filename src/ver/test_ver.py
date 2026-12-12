"""Integration tests for the actual USSR commands and the Ukraine HTTP peer."""
import base64
import hashlib
from http.client import HTTPConnection
import os
from pathlib import Path
import socket
import subprocess
import tempfile
import time
import unittest

HERE = Path(__file__).resolve().parent
USSR = Path(os.environ.get("USSR_BIN", HERE.parents[1] / ("ussr.exe" if os.name == "nt" else "ussr"))).resolve()


class VerTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        tmp = tempfile.TemporaryDirectory()
        cls.addClassCleanup(tmp.cleanup)
        cls.client = Path(tmp.name) / "ver.ru"
        cls.server = Path(tmp.name) / "server.ru"
        for out in (cls.client, cls.server):
            subprocess.run([USSR, "-c", HERE / (out.stem + ".su"), out], check=True)

    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.work = self.root / "project"
        self.work.mkdir()
        self.env = {k: v for k, v in os.environ.items()
                    if not k.lower().endswith("_proxy") and k not in ("VER_TOKEN", "VER_REMOTE")}
        self.ver(self.work, "init")

    def ver(self, cwd, *args, fail=False):
        p = subprocess.run([USSR, self.client, *args], cwd=cwd, env=self.env,
                           capture_output=True, encoding="utf8", timeout=30)
        self.assertEqual(p.returncode, int(fail), (args, p.stdout, p.stderr))
        if fail:
            self.assertIn("ver:", p.stderr)
        else:
            self.assertEqual(p.stderr, "")
        return p.stdout.strip()

    def test_stage_and_branches(self):
        w = self.work
        (w / "src").mkdir()
        f = w / "src" / "hello world.c"
        f.write_bytes(b"first\n")
        (w / "empty").touch()
        (w / "binary").write_bytes(bytes(range(256)))
        self.ver(w, "add")
        f.write_bytes(b"second\n")
        self.assertIn("+first", self.ver(w, "diff --cached"))
        self.assertIn("+second", self.ver(w, "diff --unstaged"))
        self.ver(w, 'commit -m "first version"')
        self.ver(w, "branch", "stable")
        self.ver(w, 'add "src/hello world.c"')
        self.ver(w, "commit")
        self.ver(w, "switch", "stable")
        self.assertEqual(f.read_bytes(), b"first\n")
        self.assertIn("* stable", self.ver(w, "branch"))
        self.ver(self.root, "clone", w.as_uri(), "peer")
        peer = self.root / "peer"
        self.assertEqual((peer / "binary").read_bytes(), bytes(range(256)))
        self.assertEqual((peer / "empty").read_bytes(), b"")
        self.assertIn("first version", self.ver(peer, "log"))
        self.ver(peer, "switch", "main")
        self.assertEqual((peer / "src" / f.name).read_bytes(), b"second\n")
        self.assertEqual(self.ver(peer, "status"), "")

    def test_delta_and_offline_history(self):
        f = self.work / "kernel.c"
        original = b"line\n" * 700
        f.write_bytes(original)
        self.ver(self.work, "add")
        self.ver(self.work, "commit")
        self.ver(self.work, "branch", "old")
        updated = original[:1500] + b"EDIT!\n" + original[1506:]
        f.write_bytes(updated)
        self.ver(self.work, "add")
        self.ver(self.work, "commit")
        base = hashlib.sha256(base64.b64encode(original)).hexdigest().encode()
        self.assertIn(b"@" + base + b" ", (self.work / ".ver/repo.kv").read_bytes())
        self.ver(self.root, "clone", "project", "peer")
        peer = self.root / "peer"
        self.work.rename(self.root / "offline")
        self.assertEqual((peer / f.name).read_bytes(), updated)
        self.ver(peer, "switch", "old")
        self.assertEqual((peer / f.name).read_bytes(), original)
        self.assertEqual(len(self.ver(peer, "log").splitlines()), 1)

    def test_conflicts_and_deletions(self):
        w = self.work
        f = w / "a"
        f.write_bytes(b"one")
        self.ver(w, "add")
        self.ver(w, "commit")
        self.ver(self.root, "clone", "project", "peer")
        p = self.root / "peer"
        (p / "a").unlink()
        self.ver(p, "add", "a")
        self.ver(p, "commit")
        f.write_bytes(b"dirty")
        self.ver(p, "push", fail=True)
        self.assertEqual(f.read_bytes(), b"dirty")
        f.write_bytes(b"one")
        self.ver(p, "push")
        self.assertFalse(f.exists())
        for repo, value in [(w, b"left"), (p, b"right")]:
            (repo / "a").write_bytes(value)
            self.ver(repo, "add")
            self.ver(repo, "commit")
        self.ver(p, "push", fail=True)
        self.ver(p, "pull", fail=True)
        self.assertEqual(f.read_bytes(), b"left")
        self.assertEqual((p / "a").read_bytes(), b"right")

    def test_invalid_paths_and_rollback(self):
        w = self.work
        for path in ("../outside", ".ver/repo.kv", "/absolute", "a/../x"):
            self.ver(w, "add", path, fail=True)
        (w / "a").write_bytes(b"kept")
        self.ver(w, "add", "a", "missing", fail=True)
        self.ver(w, "commit", fail=True)
        self.ver(w, "add")
        self.ver(w, "commit")
        self.ver(self.root, "clone", "project", "peer")
        p = self.root / "peer"
        (w / "a").write_bytes(b"changed")
        (w / "z").mkdir()
        (w / "z" / "child").touch()
        self.ver(w, "add")
        self.ver(w, "commit")
        (p / "z").write_bytes(b"block parent directory")
        self.ver(p, "pull", fail=True)
        self.assertEqual((p / "a").read_bytes(), b"kept")
        self.assertFalse((p / ".ver/lock").exists())
        (p / "z").unlink()
        self.ver(p, "pull")
        self.assertEqual((p / "a").read_bytes(), b"changed")

    def test_network(self):
        bare = self.root / "bare"
        bare.mkdir()
        self.ver(bare, "init --bare")
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", 0))
            port = sock.getsockname()[1]
        url = f"http://127.0.0.1:{port}/repo"
        self.env.update(VER_REMOTE=url, VER_TOKEN="test-ver")
        proc = subprocess.Popen([USSR, self.server, str(port)], cwd=bare, env=self.env)
        try:
            for _ in range(100):
                with socket.socket() as sock:
                    if sock.connect_ex(("127.0.0.1", port)) == 0:
                        break
                time.sleep(.03)
            else:
                self.fail("Ver server never opened the test port")
            # A valid content hash does not make a traversal path acceptable.
            blob = b"eA=="
            blob_id = hashlib.sha256(blob).hexdigest()
            for path in ("../outside", ".ver/repo.kv", "sub/../../file"):
                commit = f"-\t1 forged\t{blob_id} {path}"
                tip = hashlib.sha256(commit.encode()).hexdigest()
                pack = (f"VER1\tmain\nref/main\t{tip}\nc/{tip}\t{commit}\n"
                        f"b/{blob_id}\t{blob.decode()}")
                connection = HTTPConnection("127.0.0.1", port, timeout=5)
                try:
                    connection.request("POST", "/repo", pack,
                                       {"Authorization": "Bearer test-ver"})
                    self.assertEqual(connection.getresponse().status, 409)
                finally:
                    connection.close()
            self.assertEqual(self.ver(bare, "log"), "")
            self.env["VER_TOKEN"] = "wrong"
            self.ver(self.root, "clone", url, "bad", fail=True)
            self.env["VER_TOKEN"] = "test-ver"
            self.ver(self.root, "clone", url, "peer")
            f = self.work / "network"
            f.write_bytes(b"network test")
            self.ver(self.work, "add")
            self.ver(self.work, "commit")
            self.ver(self.work, "push", url)
            p = self.root / "peer"
            self.ver(p, "pull")
            self.assertEqual((p / f.name).read_bytes(), f.read_bytes())
            self.ver(p, "branch", "next")
            self.ver(p, "switch", "next")
            (p / "new").write_bytes(b"next")
            self.ver(p, "add")
            self.ver(p, "commit")
            self.ver(p, "push")
            self.ver(self.work, "pull")
            self.assertFalse((self.work / "new").exists())
            self.ver(self.work, "switch", "next")
            self.assertEqual((self.work / "new").read_bytes(), b"next")
        finally:
            proc.terminate()
            proc.wait(timeout=5)


if __name__ == "__main__":
    unittest.main()

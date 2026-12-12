"""Smart HTTP interoperability. Only the test peer and oracle use Git."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import base64
import ssl
import os
from pathlib import Path
import subprocess
import tempfile
import threading
import unittest

HERE = Path(__file__).resolve().parent
USSR = Path(os.environ.get("USSR_BIN", HERE.parents[1] / ("ussr.exe" if os.name == "nt" else "ussr"))).resolve()


class GitHTTP(BaseHTTPRequestHandler):
    def do_GET(self):
        if self.headers.get("Authorization") != getattr(self.server, "auth", None):
            self.send_error(401)
            return
        path, _, query = self.path.partition("?")
        length = self.headers.get("Content-Length", "0")
        env = dict(os.environ, GIT_PROJECT_ROOT=str(self.server.root),
                   GIT_HTTP_EXPORT_ALL="1", REQUEST_METHOD=self.command,
                   PATH_INFO=path, QUERY_STRING=query, CONTENT_LENGTH=length,
                   CONTENT_TYPE=self.headers.get("Content-Type", ""),
                   REMOTE_USER="tester", REMOTE_ADDR="127.0.0.1")
        result = subprocess.run(["git", "http-backend"], env=env,
                                input=self.rfile.read(int(length)), stdout=subprocess.PIPE, check=True)
        head, body = result.stdout.split(b"\r\n\r\n", 1)
        if getattr(self.server, "damage", False) and self.command == "POST":
            body = body[:-1] + bytes([body[-1] ^ 1])
        headers = dict(line.split(": ", 1) for line in head.decode().splitlines())
        self.send_response(int(headers.pop("Status", "200 OK").split()[0]))
        for key, value in headers.items():
            if key.lower() != "content-length":
                self.send_header(key, value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    do_POST = do_GET


class GitTest(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.client = self.root / "ver.ru"
        self.env = {k: v for k, v in os.environ.items()
                    if not k.lower().endswith("_proxy") and not k.startswith(("GIT_", "VER_"))}
        self.env.update(GIT_AUTHOR_NAME="Ver Test", GIT_AUTHOR_EMAIL="test@example.org",
                        GIT_COMMITTER_NAME="Git Test", GIT_COMMITTER_EMAIL="git@example.org")
        subprocess.run([USSR, "-c", HERE / ("portable.su" if os.getenv("VER_TEST_PORTABLE") else "ver.su"), self.client], check=True)
        self.remote = self.root / "remote.git"
        self.peer = self.root / "peer"
        self.work = self.root / "remote"
        self.git(self.root, "init", "--bare", "-b", "trunk", "remote.git")
        self.git(self.remote, "config", "http.receivepack", "true")
        self.git(self.root, "clone", "remote.git", "peer")
        server = ThreadingHTTPServer(("127.0.0.1", 0), GitHTTP)
        self.server = server
        server.root = self.root
        self.addCleanup(server.server_close)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.shutdown)
        self.url = f"http://127.0.0.1:{server.server_port}/remote.git"

    def git(self, cwd, *args):
        return subprocess.check_output(["git", *args], cwd=cwd, env=self.env, text=True).strip()

    def ver(self, *args, cwd=None, fail=False):
        p = subprocess.run([USSR, self.client, *args], cwd=cwd or self.work, env=self.env,
                           capture_output=True, encoding="utf8", timeout=45)
        self.assertEqual(p.returncode, int(fail), (args, p.stdout, p.stderr))
        return p.stdout.strip()

    def publish(self, text):
        (self.peer / "note").write_text(text, encoding="utf8")
        self.git(self.peer, "add", "-A")
        self.git(self.peer, "commit", "-m", "Git peer update")
        self.git(self.peer, "push", "origin", "HEAD")
        return self.git(self.peer, "rev-parse", "HEAD")

    def test_merge_history(self):
        self.publish("base")
        self.git(self.peer, "switch", "-c", "side")
        (self.peer / "side").write_bytes(b"side")
        self.git(self.peer, "add", "side")
        self.git(self.peer, "commit", "-m", "second parent")
        side = self.git(self.peer, "rev-parse", "HEAD")
        self.git(self.peer, "switch", "trunk")
        self.publish("first parent")
        self.git(self.peer, "merge", "--no-ff", "-m", "merge", "side")
        self.git(self.peer, "push", "origin", "HEAD")
        self.ver("clone", "--git", self.url, cwd=self.root)
        (self.work / "note").write_bytes(b"after merge")
        self.ver("add note")
        self.ver("commit")
        self.ver("push")
        self.assertEqual(self.git(self.remote, "rev-parse", "HEAD^^2"), side)
        self.assertEqual(self.git(self.remote, "show", "HEAD:side"), "side")
        self.git(self.remote, "fsck", "--full", "--strict")

    def test_divergence(self):
        self.publish("base")
        self.ver("clone", self.url, cwd=self.root)
        (self.work / "note").write_bytes(b"local")
        self.ver("add note")
        local = self.ver("commit")
        remote = self.publish("remote")
        self.ver("pull", fail=True)
        self.ver("push", fail=True)
        self.assertTrue(self.ver("log").startswith(local))
        self.assertEqual((self.work / "note").read_bytes(), b"local")
        self.assertEqual(self.git(self.remote, "rev-parse", "HEAD"), remote)

    def test_empty_and_rejected_push(self):
        self.ver("clone", self.url, cwd=self.root)
        (self.work / "note").write_bytes(b"first")
        self.ver("add")
        tip = self.ver("commit")
        self.git(self.remote, "config", "receive.hideRefs", "refs/heads/main")
        self.ver("push", fail=True)
        self.assertEqual(self.git(self.remote, "branch"), "")
        self.git(self.remote, "config", "--unset", "receive.hideRefs")
        self.ver("push")
        self.assertEqual(self.git(self.remote, "rev-parse", "main"), tip)
        self.git(self.remote, "fsck", "--strict")

    def test_http_credentials_and_corruption(self):
        self.publish("base")
        self.env.update(VER_TOKEN="dummy", VER_REMOTE=self.url)
        self.ver("clone", self.url, cwd=self.root, fail=True)
        self.assertFalse(self.work.exists())
        self.env.pop("VER_TOKEN")
        self.server.damage = True
        self.ver("clone", self.url, cwd=self.root, fail=True)
        self.assertFalse(self.work.exists())

    def test_https(self):
        certs = HERE.parents[1] / "tests/ryazan"
        cert = certs / "localhost.cert.pem"
        ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        ctx.load_cert_chain(cert, certs / "localhost.key.pem")
        server = ThreadingHTTPServer(("127.0.0.1", 0), GitHTTP)
        server.socket = ctx.wrap_socket(server.socket, server_side=True)
        server.root = self.root
        server.auth = "Basic " + base64.b64encode(b"x-access-token:fake-token").decode()
        self.addCleanup(server.server_close)
        threading.Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.shutdown)
        url = f"https://127.0.0.1:{server.server_port}/remote.git"
        self.publish("base")
        self.env.update(RYAZAN_CA_FILE=str(cert), VER_TOKEN="fake-token", VER_REMOTE=self.url)
        self.ver("clone", url, cwd=self.root, fail=True)
        self.env["VER_REMOTE"] = url
        self.ver("clone", url, cwd=self.root)
        (self.work / "note").write_bytes(b"tls")
        self.ver("add")
        tip = self.ver("commit")
        self.ver("push")
        self.assertEqual(self.git(self.remote, "rev-parse", "HEAD"), tip)
        self.assertNotIn(b"fake-token", (self.work / ".ver/repo.kv").read_bytes())

    @unittest.skipIf(os.name == "nt" or os.getenv("VER_TEST_PORTABLE"), "POSIX permissions")
    def test_modes_and_link_obstruction(self):
        script = self.peer / "build.sh"
        script.write_bytes(b"echo ok")
        script.chmod(0o755)
        self.publish("base")
        self.ver("clone", self.url, cwd=self.root)
        script = self.work / "build.sh"
        self.assertTrue(script.stat().st_mode & 0o100)
        script.write_bytes(b"echo updated")
        self.ver("add")
        self.ver("commit")
        self.ver("push")
        self.assertTrue(self.git(self.remote, "ls-tree", "HEAD", "build.sh").startswith("100755"))
        self.git(self.peer, "pull", "--ff-only")
        (self.peer / "src").mkdir()
        (self.peer / "src/file").write_bytes(b"new")
        self.publish("next")
        (self.work / "src").symlink_to(self.root, target_is_directory=True)
        self.ver("pull", fail=True)
        self.assertFalse((self.root / "file").exists())
        self.assertEqual((self.work / "note").read_bytes(), b"base")

    def test_roundtrip(self):
        (self.peer / "src").mkdir()
        (self.peer / "src" / "raw").write_bytes(bytes(range(256)))
        (self.peer / "empty").touch()
        (self.peer / "src.c").write_bytes(b"source")
        self.publish("initial\n" * 150)
        first = self.publish("initial\n" * 149 + "edited\n")
        self.ver("clone", self.url, cwd=self.root)
        self.assertTrue(self.ver("log").startswith(first))
        self.assertEqual(self.ver("branch"), "* trunk")
        self.assertEqual((self.work / "src" / "raw").read_bytes(), bytes(range(256)))
        self.assertEqual((self.work / "empty").read_bytes(), b"")
        self.assertFalse((self.work / ".git").exists())
        f = self.work / "note"
        f.write_bytes(b"from Ver\n")
        self.ver("add note")
        f.write_bytes(b"later edit\n")
        tip = self.ver('commit -m "Ver change"')
        self.assertIn("+later edit", self.ver("diff"))
        self.ver("push")
        self.assertEqual(self.git(self.remote, "rev-parse", "HEAD"), tip)
        self.assertEqual(self.git(self.remote, "show", "HEAD:note"), "from Ver")
        self.git(self.remote, "fsck", "--full", "--strict")
        self.git(self.peer, "pull", "--ff-only")
        second = self.publish("from Git\n")
        self.ver("pull", fail=True)
        self.assertEqual(f.read_bytes(), b"later edit\n")
        f.write_bytes(b"from Ver\n")
        self.ver("pull")
        self.assertTrue(self.ver("log").startswith(second))
        self.assertEqual(f.read_text(), "from Git\n")
        self.ver("branch topic")
        self.ver("switch topic")
        (self.work / "src.c").unlink()
        self.ver("add")
        branch = self.ver("commit")
        self.ver("push")
        self.assertEqual(self.git(self.remote, "rev-parse", "topic"), branch)
        self.ver("switch trunk")
        self.assertEqual((self.work / "src.c").read_bytes(), b"source")
        self.git(self.remote, "fsck", "--full", "--strict")


if __name__ == "__main__":
    unittest.main()

"""Offline HTTP integration test. Run from the repository root with Python 3."""
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import os
from pathlib import Path
import subprocess
from threading import Thread
import unittest


class PageHandler(BaseHTTPRequestHandler):
    def do_GET(self):
        self.server.visits.append(self.path)
        status, mime, body = self.server.pages.get(self.path, (404, "text/plain", ""))
        data = body.encode("utf-8")
        self.send_response(status)
        if status == 302:
            self.send_header("Location", "/blocked.js")
        self.send_header("Content-Type", mime + "; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        self.end_headers()
        self.wfile.write(data)

    def log_message(self, *args):
        pass


class BrowserTest(unittest.TestCase):
    def serve(self):
        server = ThreadingHTTPServer(("127.0.0.1", 0), PageHandler)
        server.visits = []
        server.pages = {}
        self.addCleanup(server.server_close)
        Thread(target=server.serve_forever, daemon=True).start()
        self.addCleanup(server.shutdown)
        return server

    def test_external_resources(self):
        other = self.serve()
        site = self.serve()
        blocked = "document.title='Unexpected';"
        other.pages["/third.js"] = (200, "text/javascript", blocked)
        site.pages = {
            "/": (200, "text/html", f"""<!doctype html>
                <title>Before</title>
                <base href="/assets/">
                <link rel="stylesheet" href="theme.css">
                <link rel="stylesheet" media="print" href="print.css">
                <script src="app.js" defer></script>
                <script src="/redirect.js"></script>
                <script src="/wrong.js"></script>
                <script src="http://127.0.0.1:{other.server_port}/third.js"></script>
                <main><p data-message>Pending</p><p class="hidden">Hidden</p></main>"""),
            "/assets/theme.css": (200, "text/css", '@charset "UTF-8"; @media screen { .hidden { display:none } }'),
            "/assets/app.js": (200, "application/javascript", """
                const msg = document.querySelector('main > [data-message]');
                if (msg) { msg.textContent = 'Привет ' + (6 * 7); document.title = 'After'; }
            """),
            "/redirect.js": (302, "text/javascript", ""),
            "/blocked.js": (200, "text/javascript", blocked),
            "/wrong.js": (200, "text/plain", blocked),
        }
        env = {k: v for k, v in os.environ.items() if not k.lower().endswith("_proxy")}
        url = f"http://127.0.0.1:{site.server_port}/"
        result = subprocess.run(
            [str(RUNTIME), "src/kazan/kazan.su", "--dump", url],
            env=env, encoding="utf-8", capture_output=True, timeout=20, check=True,
        )
        self.assertEqual(result.stdout.splitlines()[1:], ["After", "Привет 42"])
        self.assertEqual(site.visits, ["/", "/assets/theme.css", "/assets/app.js",
                                       "/redirect.js", "/wrong.js"])
        self.assertEqual(other.visits, [])


RUNTIME = Path(os.environ.get("USSR_BIN", "ussr.exe" if os.name == "nt" else "ussr")).resolve()
if __name__ == "__main__":
    unittest.main()

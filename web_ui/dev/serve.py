"""Static file server for the web UI dev tools (no mock logic: the ESP is simulated by web_ui/demo/demo-mock.js).

Serves the repository root on 127.0.0.1:<port>; GET /delay?ms=<n> answers a 1x1 GIF after n ms (holds the
page's load event for headless-Chrome screenshots). POST is answered 405: the page must never reach a server.
With an access log file every request is appended to it as a line "<method> <path>" (smoke.sh checks it).
Usage: python3 -I web_ui/dev/serve.py <port> [access log file]
"""
import os
import sys
import time
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
GIF = b"GIF89a\x01\x00\x01\x00\x00\x00\x00;"
PORT = int(sys.argv[1])
LOG = sys.argv[2] if len(sys.argv) > 2 else None


class Handler(SimpleHTTPRequestHandler):
    def do_GET(self):
        url = urlparse(self.path)
        if url.path != "/delay":
            return super().do_GET()
        try:
            ms = int(parse_qs(url.query).get("ms", ["0"])[0])
        except ValueError:
            ms = 0
        time.sleep(min(max(ms, 0), 60000) / 1000)
        try:
            self.send_response(200)
            self.send_header("Content-Type", "image/gif")
            self.send_header("Content-Length", str(len(GIF)))
            self.end_headers()
            self.wfile.write(GIF)
        except (BrokenPipeError, ConnectionResetError):
            pass   # Chrome already took its screenshot and closed the page

    def do_POST(self):
        self.send_error(405)

    def log_request(self, code="-", size="-"):
        # One line per request (send_error would log a second, free-text line via log_message).
        if LOG:
            with open(LOG, "a") as f:
                f.write("%s %s\n" % (getattr(self, "command", "-"), getattr(self, "path", "-")))

    def log_message(self, *args):
        pass


ThreadingHTTPServer(("127.0.0.1", PORT), partial(Handler, directory=ROOT)).serve_forever()

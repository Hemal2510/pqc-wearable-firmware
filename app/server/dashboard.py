"""Read-only dashboard bound to the laptop's loopback interface."""
import asyncio
from concurrent.futures import TimeoutError
from contextlib import contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import logging
from pathlib import Path
import sqlite3
from threading import Thread
from urllib.parse import parse_qs, urlsplit

@contextmanager
def serve_dashboard(snapshot, port=8765, history=None):
    loop = asyncio.get_running_loop()
    page = Path(__file__).with_name("dashboard.html").read_bytes()

    class Handler(BaseHTTPRequestHandler):
        def do_GET(self):
            if self.headers.get("Host") != f"127.0.0.1:{self.server.server_port}":
                self.respond(403, "text/plain", b"Open the dashboard using its loopback URL")
                return
            url = urlsplit(self.path)
            if url.path == "/":
                self.respond(200, "text/html; charset=utf-8", page)
            elif url.path == "/api/status":
                self.respond_json(snapshot())
            elif url.path == "/api/history" and history is not None:
                params = parse_qs(url.query)
                try:
                    device = int(params.get("device", [""])[0])
                    before = int(params.get("before", [str(2**32)])[0])
                    if not (0 < device < 2**32 and 0 < before <= 2**32):
                        raise ValueError
                except ValueError:
                    self.respond(400, "text/plain", b"Invalid history query")
                    return
                self.respond_json(history(device, before))
            else:
                self.respond(404, "text/plain", b"Not found")

        def respond_json(self, result):
            pending = asyncio.run_coroutine_threadsafe(result, loop)
            try:
                body = json.dumps(pending.result(timeout=2)).encode("utf-8")
            except TimeoutError:
                pending.cancel()
                self.respond(503, "text/plain", b"Server busy")
                return
            except sqlite3.Error:
                self.respond(500, "text/plain", b"History unavailable")
                return
            self.respond(200, "application/json", body)

        def respond(self, status, content_type, body):
            self.send_response(status)
            self.send_header("Content-Type", content_type)
            self.send_header("Content-Length", str(len(body)))
            self.send_header("Cache-Control", "no-store")
            self.send_header("X-Content-Type-Options", "nosniff")
            self.send_header("Content-Security-Policy",
                             "default-src 'none'; connect-src 'self'; script-src 'unsafe-inline'; "
                             "style-src 'unsafe-inline'; frame-ancestors 'none'")
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, format, *args):
            pass

    with ThreadingHTTPServer(("127.0.0.1", port), Handler) as http:
        thread = Thread(target=http.serve_forever, kwargs={"poll_interval": 0.1}, daemon=True)
        thread.start()
        logging.getLogger("pqc_server").info("Dashboard at http://127.0.0.1:%s", http.server_port)
        try:
            yield http.server_port
        finally:
            http.shutdown()
            thread.join()

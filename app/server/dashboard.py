"""Read-only dashboard bound to the laptop's loopback interface."""
import asyncio
from concurrent.futures import TimeoutError
from contextlib import closing, contextmanager
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
import json
import logging
from pathlib import Path
import sqlite3
from threading import Thread
from urllib.parse import parse_qs, urlsplit

HISTORY_FILE = Path(__file__).with_name("reading_history.sqlite3")
PAGE_SIZE = 50


class ReadingHistory:
    def __init__(self, connection):
        self.connection = connection
        with connection:
            connection.execute("""
                CREATE TABLE IF NOT EXISTS readings (
                    device_id INTEGER NOT NULL, sequence INTEGER NOT NULL,
                    received_at TEXT NOT NULL, heart_rate INTEGER NOT NULL,
                    spo2 INTEGER NOT NULL, raw_ir INTEGER NOT NULL,
                    PRIMARY KEY (device_id, sequence)
                )
            """)

    def record(self, device_id, sequence, received_at, sensor):
        with self.connection:
            self.connection.execute(
                "INSERT OR IGNORE INTO readings VALUES (?, ?, ?, ?, ?, ?)",
                (device_id, sequence, received_at, sensor["heart_rate"],
                 sensor["spo2"], sensor["raw_ir"]),
            )

    def page(self, device_id, before):
        rows = self.connection.execute("""
            SELECT sequence, received_at, heart_rate, spo2, raw_ir FROM readings
            WHERE device_id = ? AND sequence < ? ORDER BY sequence DESC LIMIT ?
        """, (device_id, before, PAGE_SIZE + 1)).fetchall()
        fields = ("sequence", "received_at", "heart_rate", "spo2", "raw_ir")
        return {"readings": [dict(zip(fields, row)) for row in rows[:PAGE_SIZE]],
                "next_before": rows[PAGE_SIZE - 1][0] if len(rows) > PAGE_SIZE else None}


@contextmanager
def open_history(path=HISTORY_FILE):
    with closing(sqlite3.connect(path)) as connection:
        yield ReadingHistory(connection)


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

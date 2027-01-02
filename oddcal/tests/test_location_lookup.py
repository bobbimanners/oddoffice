#!/usr/bin/env python3
"""Test address lookup against a local mock Nominatim, never the public API."""
import http.server
import json
import os
from pathlib import Path
import tempfile
import threading
import time
from urllib.parse import parse_qs, urlsplit

import pexpect
from tty_screen import Screen

app = Path(__file__).resolve().parents[1] / "oddcal"
requests = []


def wait_screen(ch, text):
    """Observe the rendered screen rather than assuming full redraws."""
    if not hasattr(ch, "screen"):
        ch.screen = Screen(40, 120)
    until = time.monotonic() + 8
    while time.monotonic() < until:
        try:
            ch.screen.feed(ch.read_nonblocking(65536, timeout=.15))
        except pexpect.TIMEOUT:
            if text.encode() in ch.screen.snapshot():
                return
    raise AssertionError((text, ch.screen.snapshot()))


class Handler(http.server.BaseHTTPRequestHandler):
    def do_GET(self):
        params = parse_qs(urlsplit(self.path).query)
        query = params["q"][0]
        requests.append((query, params, self.headers["User-Agent"]))
        if query == "Broken":
            payload = b'{"error": "bad query"}'
        elif query == "Nothing":
            payload = b"[]"
        else:
            payload = json.dumps([
                {"display_name": "First result", "nested": {"display_name": "ignore"}},
                {"display_name": 'Café "Central", Montréal, Canada 🏠'},
                {"display_name": "First result"},
            ]).encode()
        self.send_response(200)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def log_message(self, *args):
        pass


server = http.server.HTTPServer(("127.0.0.1", 0), Handler)
thread = threading.Thread(target=server.serve_forever, daemon=True)
thread.start()
try:
    with tempfile.TemporaryDirectory() as tmp:
        home = Path(tmp)
        cal = home / "calendar"
        cal.mkdir()
        rc = home / ".oddcalrc"
        env = dict(os.environ, HOME=tmp, TERM="xterm", LC_ALL="C.UTF-8",
                   ODDCAL_CONFIG=str(rc), ODDOFFICE_CONFIG=str(home / ".oddofficerc"),
                   NO_PROXY="127.0.0.1")
        commands = ["--path", str(cal), "--timezone", "UTC", "new", "--title",
                    "Lookup test", "--location", "Private original"]
        rc.write_text("")
        ch = pexpect.spawn(str(app), commands, env=env, dimensions=(40, 120), timeout=6)
        try:
            wait_screen(ch, "New event")
            ch.send("\t" * 10)
            wait_screen(ch, "F2 lookup")
            ch.send("\x1bOQ")
            wait_screen(ch, "Set nominatim_url")
            assert not requests
            ch.send("\x1b")
            ch.expect(pexpect.EOF)
        finally:
            ch.close(force=True)

        rc.write_text("nominatim_url = http://127.0.0.1:%d/search\nmouse = on\n" % server.server_port)
        ch = pexpect.spawn(str(app), commands, env=env, dimensions=(40, 120), timeout=8)
        try:
            wait_screen(ch, "New event")
            ch.send("\t" * 10)
            wait_screen(ch, "F2 lookup")
            x, y = ch.screen.find("[Lookup F2]")
            ch.send("\x1b[<0;%d;%dM" % (x + 1, y))
            wait_screen(ch, "Public place/address")
            ch.send("\x1b")  # cancelling prompt sends nothing
            wait_screen(ch, "F2 lookup")
            assert not requests

            ch.send("\x1bOQ")
            wait_screen(ch, "Public place/address")
            query = 'Cafe & $(not-a-command), Toronto'
            ch.send(query + "\r")
            wait_screen(ch, "Address lookup results")
            wait_screen(ch, "OpenStreetMap contributors")
            ch.send("\x1b")  # cancelling picker leaves original intact
            wait_screen(ch, "Private original")
            assert len(requests) == 1

            # Repeating the query uses the cache.
            ch.send("\x1bOQ")
            wait_screen(ch, "Public place/address")
            ch.send(query + "\r")
            wait_screen(ch, "Address lookup results")
            ch.send("\x1b[B\r")
            wait_screen(ch, "Caf")
            ch.send("\x13")
            ch.expect(pexpect.EOF)
            ch.close()
            assert ch.exitstatus == 0
            assert len(requests) == 1
            q, params, agent = requests[0]
            assert q == query and params["format"] == ["jsonv2"] and params["limit"] == ["10"]
            assert "Oddcal" in agent
            event = next(cal.glob("*.ics")).read_text()
            assert 'LOCATION:Café "Central"\\, Montréal\\, Canada 🏠' in event, event
            assert "Private original" not in event
        finally:
            ch.close(force=True)

        for query, expected in [("Nothing", "No matching addresses"),
                                ("Broken", "Invalid location response")]:
            ch = pexpect.spawn(str(app), commands, env=env, dimensions=(40, 120), timeout=8)
            try:
                wait_screen(ch, "New event")
                ch.send("\t" * 10)
                wait_screen(ch, "F2 lookup")
                ch.send("\x1bOQ")
                wait_screen(ch, "Public place/address")
                ch.send(query + "\r")
                wait_screen(ch, expected)
                ch.send("\x1b")
                ch.expect(pexpect.EOF)
            finally:
                ch.close(force=True)
        assert len(list(cal.glob("*.ics"))) == 1
finally:
    server.shutdown()
    server.server_close()
print("Location lookup: opt-in, cancellation, escaping, caching, selection and error handling passed.")

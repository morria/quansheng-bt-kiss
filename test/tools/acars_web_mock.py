#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Serve the bridge's ACARS page from the Mac with made-up messages, to work
on firmware/main/web/index.html without a radio or an ESP32.

  acars_web_mock.py [--port 8642] [--every 4]

Same routes and JSON as firmware/main/wifi_web.c. The messages are invented
samples in the real field layout; they are not recorded traffic.
"""
import argparse
import json
import os
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import parse_qs, urlparse

PAGE = os.path.join(os.path.dirname(__file__), "..", "..", "firmware", "main",
                    "web", "index.html")
START = time.time()

# Stand-in for firmware/main/timepos.c (no grid maths here: the locator is
# only echoed back).
STATE = {"source": "none", "set_at": 0.0, "pos_set": False, "lat": 0.0,
         "lon": 0.0, "alt": 0.0, "grid": "", "feed": True}


def timepos():
    known = STATE["source"] != "none"
    out = {"time_source": STATE["source"],
           "time_set_age_s": int(time.time() - STATE["set_at"]) if known else 0,
           "unix_s": int(time.time()) if known else 0,
           "pos_set": STATE["pos_set"], "feed_on": STATE["feed"],
           "radio_takes_it": True,
           "feeding": STATE["feed"] and known and STATE["pos_set"],
           "sentences": 0}
    if STATE["pos_set"]:
        out.update(lat=STATE["lat"], lon=STATE["lon"], alt_m=STATE["alt"],
                   grid=STATE["grid"] or "??")
    if out["feeding"]:
        out["sentences"] = int((time.time() - STATE["set_at"]) * 2)
    return out


SAMPLES = [
    ("N12345", "UA0123", "H1", "3", "down", "M01A", False,
     "#M1BPOS N5128.1W00027.3,EGLL,1423,350,-52\nFOB 18.4 ETA 1512"),
    ("N54321", "", "_d", "B", "up", "", False, ""),
    ("N801DL", "DL0042", "Q0", "5", "down", "S12A", False, ""),
    ("G-VABC", "VS0003", "5Z", "1", "down", "M33A", False,
     "OS EGLL /GATE B22 ARR 1418 BAGS CAROUSEL 4"),
    ("N990JB", "", "RA", "C", "up", "", True,
     "QULHROPB6~1PDC 045 B6 1234 A320 EGLL-EGPH\nCLEARED AS FILED\nSQUAWK 4321"),
    ("C-FTJP", "AC0756", "QA", "2", "down", "D04A", False, "EGLL1402"),
]


def message(seq):
    reg, flight, label, blk, direction, msn, more, text = \
        SAMPLES[(seq - 1) % len(SAMPLES)]
    return {"seq": seq, "t": 0, "mode": "2", "reg": reg, "ack": "!",
            "label": label, "blk": blk, "dir": direction, "more": more,
            "msn": msn, "flight": flight, "text": text}


class Handler(BaseHTTPRequestHandler):
    every = 4.0

    def log_message(self, *args):
        pass

    def send(self, body, ctype):
        data = body if isinstance(body, bytes) else body.encode()
        self.send_response(200)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(data)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        url = urlparse(self.path)
        now_ms = int((time.time() - START) * 1000)
        last = 3 + int((time.time() - START) / self.every)
        if url.path == "/":
            with open(PAGE, "rb") as f:
                self.send(f.read(), "text/html; charset=utf-8")
        elif url.path == "/api/messages":
            since = int(parse_qs(url.query).get("since", ["0"])[0])
            msgs = []
            for seq in range(max(since + 1, last - 31), last + 1):
                m = message(seq)
                m["t"] = max(0, now_ms - int((last - seq) * self.every * 1000))
                msgs.append(m)
            self.send(json.dumps({"now": now_ms, "messages": msgs}),
                      "application/json")
        elif url.path == "/api/status":
            self.send(json.dumps({"now": now_ms, "radio": True,
                                  "usb_id": "36b7:ffff",
                                  "acars_last_seq": last}),
                      "application/json")
        elif url.path == "/api/timepos":
            self.send(json.dumps(timepos()), "application/json")
        else:
            self.send_error(404)

    def do_POST(self):
        url = urlparse(self.path)
        q = parse_qs(url.query)
        if url.path == "/api/time":
            STATE["set_at"] = time.time()
            STATE["source"] = "phone"
        elif url.path == "/api/position":
            if "clear" in q:
                STATE.update(pos_set=False, lat=0.0, lon=0.0, alt=0.0, grid="")
            if "grid" in q:
                STATE["grid"] = q["grid"][0][:6]
                STATE["pos_set"] = True
            if "lat" in q and "lon" in q:
                STATE["lat"], STATE["lon"] = float(q["lat"][0]), float(q["lon"][0])
                STATE["pos_set"] = True
            if "alt" in q:
                STATE["alt"] = float(q["alt"][0])
            if "feed" in q:
                STATE["feed"] = q["feed"][0] == "1"
        else:
            self.send_error(404)
            return
        self.send(json.dumps(timepos()), "application/json")


def main():
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--port", type=int, default=8642)
    ap.add_argument("--every", type=float, default=4.0,
                    help="seconds between new sample messages")
    args = ap.parse_args()
    Handler.every = args.every
    print(f"http://localhost:{args.port}/  (Ctrl-C to stop)")
    ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()


if __name__ == "__main__":
    main()

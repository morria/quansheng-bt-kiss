#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Talk to the radio's KISS TNC app directly over its USB serial port.

Bench tool for testing without the ESP32: a KISS monitor that prints every
frame the radio sends (heard on the air, or the key-2 test frame) with its
AX.25 addresses, and can send a test frame, but NOT by default.

  radio_serial.py                      monitor (first /dev/cu.usbmodem* or
                                       /dev/ttyACM*); never transmits
  radio_serial.py --port /dev/ttyACM0 --hex
  radio_serial.py --send               dry run: show the frame only
  radio_serial.py --send --transmit    really send it (KEYS UP unless the
                                       radio is in RX ONLY)

The radio only sends while the host asserts DTR; pyserial raises DTR on open
and this tool keeps it raised. If the radio leaves the bus (RF on the cable
at key-up: its `re` counter goes up) the tool waits for the port and reopens.
"""
from __future__ import annotations

import argparse
import glob
import sys
import time

import serial

from ax25kiss import (DEFAULT_TOCALL, KissDecoder, ax25_ui, describe,
                      kiss_data, kiss_param)

RADIO_VID, RADIO_PID = 0x36B7, 0xFFFF

RX_ONLY_REMINDER = """\
  REMINDER: start with the radio in RX ONLY (key 3 in the KISS TNC app; the
  status bar shows "RX ONLY"). Host frames are then counted on `drop N` and
  never transmitted. Key 2 sends a test frame to the host without RF."""


def stamp() -> str:
    return time.strftime("%H:%M:%S")


def find_port() -> str | None:
    try:
        from serial.tools import list_ports
        for p in list_ports.comports():
            if p.vid == RADIO_VID and p.pid == RADIO_PID:
                return p.device
    except Exception:
        pass
    for pattern in ("/dev/cu.usbmodem*", "/dev/ttyACM*"):
        hits = sorted(glob.glob(pattern))
        if hits:
            return hits[0]
    return None


def open_port(path: str) -> serial.Serial:
    # The baud rate is ignored by the radio (native USB CDC).
    s = serial.Serial(path, 9600, timeout=0.1, write_timeout=2,
                      rtscts=False, dsrdtr=False)
    try:
        s.dtr = True
        s.rts = False
    except OSError:
        # A pseudo-terminal (the tests) has no modem lines. A real port
        # that refuses DTR will not get any data from the radio.
        print(f"warning: {path} has no DTR line (not a USB serial port?)")
    return s


def reopen(path: str | None, timeout: float) -> serial.Serial:
    print(f"{stamp()} USB link lost (the radio left the bus: usually RF on "
          f"the cable at key-up). Waiting up to {timeout:.0f} s ...")
    end = time.time() + timeout
    while time.time() < end:
        time.sleep(0.25)
        target = path or find_port()
        if not target:
            continue
        try:
            s = open_port(target)
            print(f"{stamp()} reopened {target}")
            return s
        except (OSError, serial.SerialException):
            continue
    sys.exit("the radio did not come back")


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--port", help="serial device (default: autodetect)")
    ap.add_argument("--listen", type=float, default=0,
                    help="seconds to listen (default: until Ctrl-C when "
                         "nothing is sent, else 10 s after sending)")
    ap.add_argument("--hex", action="store_true", help="dump raw bytes too")
    ap.add_argument("--reopen-timeout", type=float, default=30.0)
    g = ap.add_argument_group("sending (off the air unless --transmit)")
    g.add_argument("--send", action="store_true", help="build a test frame")
    g.add_argument("--transmit", action="store_true",
                   help="actually write the frame to the radio")
    g.add_argument("--call", default="W2ASM", help="source callsign[-SSID]")
    g.add_argument("--dest", default=DEFAULT_TOCALL)
    g.add_argument("--path", type=lambda s: [p for p in s.split(",") if p],
                   default=[])
    g.add_argument("--info", default=">quansheng-bt-kiss test")
    g.add_argument("--count", type=int, default=1)
    g.add_argument("--interval", type=float, default=5.0,
                   help="seconds between frames (the radio keeps one host "
                        "frame at a time)")
    g.add_argument("--txdelay", type=int, help="send KISS TXDELAY (10 ms)")
    g.add_argument("--persist", type=int, help="send KISS P (0-255)")
    args = ap.parse_args()
    if args.transmit and not args.send:
        ap.error("--transmit needs --send")

    path = args.port or find_port()
    if not path:
        sys.exit("no USB serial port found (is the KISS TNC app running "
                 "and the cable a data cable?)")
    try:
        port = open_port(path)
    except (OSError, serial.SerialException) as e:
        sys.exit(f"cannot open {path}: {e}")
    print(f"opened {path}, DTR asserted")
    print(RX_ONLY_REMINDER)

    outbox: list[tuple[float, bytes, str]] = []
    now = time.time()
    if args.txdelay is not None:
        outbox.append((now, kiss_param(1, args.txdelay),
                       f"TXDELAY {args.txdelay}"))
    if args.persist is not None:
        outbox.append((now, kiss_param(2, args.persist), f"P {args.persist}"))
    if args.send:
        wire = kiss_data(ax25_ui(args.call, args.dest, args.path,
                                 args.info.encode("ascii")))
        print(f"test frame: {describe(wire[1:-1])}")
        print(f"  {len(wire)} B on the wire: {wire.hex()}")
        if args.transmit:
            for n in range(args.count):
                outbox.append((now + 0.5 + n * args.interval, wire,
                               f"frame {n + 1}/{args.count}"))
        else:
            print("  DRY RUN: nothing sent. Add --transmit to send it. "
                  "Unless the radio is in RX ONLY it will KEY UP on its VFO "
                  "frequency: free APRS channel or dummy load, low power.")

    sending = bool(outbox)
    if args.listen > 0:
        deadline = now + args.listen
    elif sending:
        deadline = outbox[-1][0] + 10
    else:
        deadline = None
        print("monitoring; Ctrl-C to stop")

    decoder = KissDecoder()
    frames = 0
    try:
        while deadline is None or time.time() < deadline:
            try:
                while outbox and time.time() >= outbox[0][0]:
                    _, data, label = outbox.pop(0)
                    port.write(data)
                    port.flush()
                    print(f"{stamp()} TX  {label}")
                data = port.read(256)
            except (OSError, serial.SerialException):
                try:
                    port.close()
                except Exception:
                    pass
                port = reopen(args.port, args.reopen_timeout)
                decoder = KissDecoder()
                continue
            if not data:
                continue
            if args.hex:
                print(f"{stamp()} raw {data.hex()}")
            for frame in decoder.feed(data):
                frames += 1
                print(f"{stamp()} RX  {describe(frame)}")
    except KeyboardInterrupt:
        pass
    finally:
        try:
            port.close()
        except Exception:
            pass
    print(f"RX total: {frames} frames, {decoder.bad} bad")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Pretend to be the phone app: a BLE-KISS client for the bridge.

Scans for the BLE-KISS service UUID, connects, subscribes to RX and prints
every KISS frame the TNC sends, decoded. It can also send a test frame, but
NOT by default:

  ble_tnc.py                         scan, connect, listen (never transmits)
  ble_tnc.py --scan                  list TNCs and exit
  ble_tnc.py --send                  dry run: show the frame, send nothing
  ble_tnc.py --send --transmit       really send it (the radio will KEY UP
                                     unless it is in RX ONLY)
  ble_tnc.py --txdelay 30 --persist 63   set KISS parameters (no RF)

Safe end-to-end test: put the radio in RX ONLY (key 3 in the KISS TNC app),
then --send --transmit. Nothing goes on the air and the radio's `drop N`
line counts the frame, which proves phone -> BLE -> USB -> radio.
"""
from __future__ import annotations

import argparse
import asyncio
import sys
import time

from bleak import BleakClient, BleakScanner

from ax25kiss import (DEFAULT_TOCALL, KissDecoder, ax25_ui, describe,
                      kiss_data, kiss_param)

SERVICE = "00000001-ba2a-46c9-ae49-01b0961f68bb"
TX_CHAR = "00000002-ba2a-46c9-ae49-01b0961f68bb"  # app -> TNC
RX_CHAR = "00000003-ba2a-46c9-ae49-01b0961f68bb"  # TNC -> app

RX_ONLY_REMINDER = """\
  ┌──────────────────────────────────────────────────────────────────────┐
  │ REMINDER: start with the radio in RX ONLY (key 3 in the KISS TNC     │
  │ app; the status bar shows "RX ONLY"). Frames from the host are then  │
  │ counted on the `drop N` line and never transmitted.                  │
  └──────────────────────────────────────────────────────────────────────┘"""


def stamp() -> str:
    return time.strftime("%H:%M:%S")


async def find(name: str | None, timeout: float, list_only: bool):
    print(f"scanning {timeout:.0f} s for service {SERVICE} ...")
    try:
        found = await asyncio.wait_for(
            BleakScanner.discover(timeout=timeout, service_uuids=[SERVICE],
                                  return_adv=True),
            timeout + 8)
    except asyncio.TimeoutError:
        sys.exit("the scan never started. On macOS that means the app this "
                 "runs under (Terminal, iTerm, ...) has no Bluetooth "
                 "permission: System Settings > Privacy & Security > "
                 "Bluetooth, or answer the permission prompt.")
    hits = []
    for dev, adv in found.values():
        label = adv.local_name or dev.name or "?"
        print(f"  {label!r:24} {dev.address}  rssi {adv.rssi}")
        if name is None or name.lower() in label.lower():
            hits.append((adv.rssi, dev))
    if list_only:
        return None
    if not hits:
        sys.exit("no BLE-KISS TNC found (is it powered, and not already "
                 "connected to the phone?)")
    return max(hits, key=lambda h: h[0])[1]


async def write_chunked(client, data: bytes, chunk: int, response: bool):
    for i in range(0, len(data), chunk):
        await client.write_gatt_char(TX_CHAR, data[i:i + chunk],
                                     response=response)


async def run(args) -> int:
    dev = await find(args.name, args.scan_time, args.scan)
    if dev is None:
        return 0

    decoder = KissDecoder()
    counts = {"frames": 0, "bytes": 0, "units": 0}

    def on_rx(_, data: bytearray):
        counts["bytes"] += len(data)
        counts["units"] += 1
        if args.hex:
            print(f"{stamp()} rx unit {len(data):3} B  {bytes(data).hex()}")
        for frame in decoder.feed(bytes(data)):
            counts["frames"] += 1
            print(f"{stamp()} RX  {describe(frame)}")

    async with BleakClient(dev) as client:
        tx = client.services.get_characteristic(TX_CHAR)
        rx = client.services.get_characteristic(RX_CHAR)
        if tx is None or rx is None:
            sys.exit("device lacks the BLE-KISS characteristics")
        # max_write_without_response_size is ATT_MTU - 3 as CoreBluetooth
        # reports it; the phone apps see the same number.
        chunk = args.chunk or tx.max_write_without_response_size or 20
        print(f"connected to {dev.name!r} ({dev.address})")
        print(f"  TX props {sorted(tx.properties)}  RX props "
              f"{sorted(rx.properties)}")
        print(f"  write chunk {chunk} B (ATT MTU {chunk + 3})")
        missing = {"write", "write-without-response"} - set(tx.properties)
        if missing or "notify" not in rx.properties:
            print(f"  WARNING: spec wants TX write(+no-response) and RX "
                  f"notify; missing {sorted(missing) or 'notify'}")
        await client.start_notify(RX_CHAR, on_rx)
        print(RX_ONLY_REMINDER)

        with_response = not args.no_response
        if args.txdelay is not None:
            await write_chunked(client, kiss_param(1, args.txdelay), chunk,
                                with_response)
            print(f"{stamp()} TX  TXDELAY {args.txdelay} (x10 ms; the radio "
                  f"uses x1.5 flags)")
        if args.persist is not None:
            await write_chunked(client, kiss_param(2, args.persist), chunk,
                                with_response)
            print(f"{stamp()} TX  P {args.persist}")

        if args.send:
            ax25 = ax25_ui(args.call, args.dest, args.path,
                           args.info.encode("ascii"))
            wire = kiss_data(ax25)
            print(f"test frame: {describe(wire[1:-1])}")
            print(f"  {len(wire)} B on the wire: {wire.hex()}")
            if not args.transmit:
                print("  DRY RUN: nothing sent. Add --transmit to send it. "
                      "Unless the radio is in RX ONLY it will KEY UP on its "
                      "VFO frequency: use a free APRS channel or a dummy "
                      "load, low power.")
            else:
                for n in range(args.count):
                    await write_chunked(client, wire, chunk, with_response)
                    print(f"{stamp()} TX  frame {n + 1}/{args.count} sent "
                          f"({'with' if with_response else 'without'} "
                          f"response, {chunk} B chunks)")
                    if n + 1 < args.count:
                        await asyncio.sleep(args.interval)

        try:
            if args.listen > 0:
                await asyncio.sleep(args.listen)
            elif not args.send and args.txdelay is None \
                    and args.persist is None:
                print("listening; Ctrl-C to stop")
                while client.is_connected:
                    await asyncio.sleep(0.5)
        except asyncio.CancelledError:
            pass
        finally:
            if client.is_connected:
                # Spec: unsubscribe, then disconnect.
                await client.stop_notify(RX_CHAR)
        print(f"RX total: {counts['frames']} frames, {counts['bytes']} B in "
              f"{counts['units']} notifications, {decoder.bad} bad")
    return 0


def main() -> int:
    ap = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawTextHelpFormatter)
    ap.add_argument("--name", help="only TNCs whose name contains this")
    ap.add_argument("--scan", action="store_true", help="list TNCs and exit")
    ap.add_argument("--scan-time", type=float, default=6.0)
    ap.add_argument("--listen", type=float, default=0,
                    help="seconds to listen (default: until Ctrl-C when "
                         "nothing is sent, else exit after sending)")
    ap.add_argument("--hex", action="store_true",
                    help="dump each notification")
    g = ap.add_argument_group("sending (off the air unless --transmit)")
    g.add_argument("--send", action="store_true", help="build a test frame")
    g.add_argument("--transmit", action="store_true",
                   help="actually write the frame to the TNC")
    g.add_argument("--call", default="W2ASM", help="source callsign[-SSID]")
    g.add_argument("--dest", default=DEFAULT_TOCALL)
    g.add_argument("--path", type=lambda s: [p for p in s.split(",") if p],
                   default=[], help="digipeater path, e.g. WIDE1-1 "
                                    "(default: none, a test stays local)")
    g.add_argument("--info", default=">quansheng-bt-kiss test")
    g.add_argument("--count", type=int, default=1)
    g.add_argument("--interval", type=float, default=5.0)
    g.add_argument("--chunk", type=int, default=0,
                   help="bytes per write (default: the negotiated MTU - 3); "
                        "try 20 to exercise reassembly")
    g.add_argument("--no-response", action="store_true",
                   help="write without response")
    g.add_argument("--txdelay", type=int, help="send KISS TXDELAY (10 ms)")
    g.add_argument("--persist", type=int, help="send KISS P (0-255)")
    args = ap.parse_args()
    if args.transmit and not args.send:
        ap.error("--transmit needs --send")
    try:
        return asyncio.run(run(args))
    except KeyboardInterrupt:
        return 0


if __name__ == "__main__":
    sys.exit(main())

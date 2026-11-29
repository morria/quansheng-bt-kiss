# SPDX-License-Identifier: GPL-3.0-or-later
"""radio_serial.py against a pseudo-terminal standing in for the radio."""
import os
import pty
import select
import subprocess
import sys
import time

from ax25kiss import ax25_ui, kiss_data

TOOL = os.path.join(os.path.dirname(__file__), "radio_serial.py")


def run(extra, feed=b"", seconds=2.0):
    master, slave = pty.openpty()
    proc = subprocess.Popen(
        [sys.executable, TOOL, "--port", os.ttyname(slave), "--listen",
         str(seconds)] + extra,
        stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    time.sleep(0.5)
    if feed:
        os.write(master, feed)
    got = b""
    end = time.time() + seconds + 1
    while time.time() < end and proc.poll() is None:
        if select.select([master], [], [], 0.1)[0]:
            got += os.read(master, 4096)
    out = proc.communicate(timeout=5)[0]
    os.close(master)
    os.close(slave)
    return out, got


def test_monitor_decodes_and_sends_nothing():
    heard = kiss_data(ax25_ui("N0CALL-9", "APRS", ["WIDE1-1"], b"!4041.00N/"))
    out, got = run([], feed=heard[:10] + heard[10:])
    assert "RX  N0CALL-9>APRS,WIDE1-1:!4041.00N/" in out
    assert "RX ONLY" in out
    assert got == b""


def test_send_without_transmit_is_a_dry_run():
    out, got = run(["--send"])
    assert "DRY RUN" in out
    assert "W2ASM>APZQBK:>quansheng-bt-kiss test" in out
    assert got == b""


def test_send_with_transmit_writes_the_frame():
    out, got = run(["--send", "--transmit", "--call", "W2ASM-7"])
    want = kiss_data(ax25_ui("W2ASM-7", "APZQBK", [],
                             b">quansheng-bt-kiss test"))
    assert got == want
    assert "TX  frame 1/1" in out

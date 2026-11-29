# SPDX-License-Identifier: GPL-3.0-or-later
"""KISS framing and just enough AX.25 to build and print UI frames.

Shared by ble_tnc.py (the pretend phone) and radio_serial.py (the radio's USB
port directly). Mirrors firmware/components/kiss_core/kiss.c; test_ax25kiss.py
pins the two to the same vectors.
"""
from __future__ import annotations

FEND, FESC, TFEND, TFESC = 0xC0, 0xDB, 0xDC, 0xDD

CMD_NAMES = {0: "DATA", 1: "TXDELAY", 2: "P", 3: "SLOTTIME", 4: "TXTAIL",
             5: "FULLDUPLEX", 6: "SETHARDWARE"}

# Experimental tocall (APZxxx is reserved for experimental software).
DEFAULT_TOCALL = "APZQBK"


def kiss_encode(frame: bytes) -> bytes:
    """Escape `frame` (command byte included) between two FENDs."""
    out = bytearray([FEND])
    for b in frame:
        if b == FEND:
            out += bytes([FESC, TFEND])
        elif b == FESC:
            out += bytes([FESC, TFESC])
        else:
            out.append(b)
    out.append(FEND)
    return bytes(out)


def kiss_data(ax25: bytes, port: int = 0) -> bytes:
    return kiss_encode(bytes([(port & 0x0F) << 4]) + ax25)


def kiss_param(cmd: int, value: int, port: int = 0) -> bytes:
    return kiss_encode(bytes([(port & 0x0F) << 4 | cmd, value & 0xFF]))


class KissDecoder:
    """Streaming decoder: feed() any byte chunks, get whole frames back."""

    def __init__(self, max_frame: int = 1024):
        self.max_frame = max_frame
        self.buf = bytearray()
        self.in_frame = False
        self.escaped = False
        self.discard = False
        self.bad = 0

    def feed(self, data: bytes) -> list[bytes]:
        frames = []
        for b in data:
            if b == FEND:
                if self.in_frame and self.buf and not self.discard \
                        and not self.escaped:
                    frames.append(bytes(self.buf))
                elif self.escaped or self.discard:
                    self.bad += 1
                self.buf.clear()
                self.escaped = self.discard = False
                self.in_frame = True
                continue
            if not self.in_frame or self.discard:
                continue
            if self.escaped:
                self.escaped = False
                if b == TFEND:
                    b = FEND
                elif b == TFESC:
                    b = FESC
                else:
                    self.discard = True
                    continue
            elif b == FESC:
                self.escaped = True
                continue
            if len(self.buf) >= self.max_frame:
                self.discard = True
                continue
            self.buf.append(b)
        return frames


# --- AX.25 -----------------------------------------------------------------

def parse_call(text: str) -> tuple[str, int]:
    name, _, ssid = text.strip().upper().partition("-")
    n = int(ssid) if ssid else 0
    if not (1 <= len(name) <= 6) or not name.isalnum() or not 0 <= n <= 15:
        raise ValueError(f"bad callsign: {text!r}")
    return name, n


def ax25_addr(call: str, last: bool, h_bit: bool = False) -> bytes:
    name, ssid = parse_call(call)
    body = bytes(c << 1 for c in name.ljust(6).encode("ascii"))
    return body + bytes([0x60 | (0x80 if h_bit else 0) | (ssid << 1) | last])


def ax25_ui(src: str, dest: str = DEFAULT_TOCALL, path: list[str] | None = None,
            info: bytes = b"") -> bytes:
    """AX.25 UI frame without FCS (the TNC adds it): what KISS carries."""
    path = path or []
    if len(path) > 8:
        raise ValueError("at most 8 digipeaters")
    out = ax25_addr(dest, last=False) + ax25_addr(src, last=not path)
    for i, hop in enumerate(path):
        out += ax25_addr(hop, last=(i == len(path) - 1))
    return out + b"\x03\xf0" + info


def ax25_decode(frame: bytes) -> str:
    """TNC2-style one-liner: SRC>DEST,PATH*:info. Never raises."""
    calls, used, i = [], [], 0
    while i + 7 <= len(frame):
        a = frame[i:i + 7]
        name = bytes(x >> 1 for x in a[:6]).decode("ascii", "replace").strip()
        ssid = (a[6] >> 1) & 0x0F
        calls.append(name + (f"-{ssid}" if ssid else ""))
        used.append(bool(a[6] & 0x80))
        i += 7
        if a[6] & 1:
            break
    else:
        return f"?? not AX.25 ({len(frame)} B): {frame.hex()}"
    if len(calls) < 2 or i >= len(frame):
        return f"?? short AX.25 ({len(frame)} B): {frame.hex()}"
    ctrl = frame[i]
    path = "".join("," + c + ("*" if u else "")
                   for c, u in zip(calls[2:], used[2:]))
    head = f"{calls[1]}>{calls[0]}{path}"
    if ctrl & 0xEF == 0x03 and i + 1 < len(frame):       # UI
        pid = frame[i + 1]
        info = frame[i + 2:].decode("ascii", "replace")
        info = "".join(ch if ch.isprintable() else "." for ch in info)
        tag = "" if pid == 0xF0 else f" [pid {pid:02x}]"
        return f"{head}{tag}:{info}"
    return f"{head} [ctrl {ctrl:02x}] {frame[i + 1:].hex()}"


def describe(frame: bytes) -> str:
    """Describe one unescaped KISS frame (command byte first)."""
    if not frame:
        return "(empty)"
    if frame[0] == 0xFF:
        return "RETURN (exit KISS)"
    port, cmd = frame[0] >> 4, frame[0] & 0x0F
    p = f"port {port} " if port else ""
    if cmd == 0:
        return p + ax25_decode(frame[1:])
    name = CMD_NAMES.get(cmd, f"cmd {cmd}")
    return f"{p}{name} {frame[1:].hex()}"

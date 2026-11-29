# SPDX-License-Identifier: GPL-3.0-or-later
import pytest

from ax25kiss import (KissDecoder, ax25_decode, ax25_ui, describe, kiss_data,
                      kiss_encode, kiss_param, parse_call)


def test_encode_matches_c_vectors():
    # Same vectors as test/host/test_kiss.c
    assert kiss_encode(bytes([0, 0x41, 0x42])) == bytes.fromhex("c0004142c0")
    assert kiss_encode(bytes([0, 0xC0, 0xDB, 0xDC, 0xDD])) == \
        bytes.fromhex("c000dbdcdbdddcddc0")
    assert len(kiss_encode(b"\xc0" * 329)) == 660


def test_roundtrip_any_chunking():
    frame = bytes([0]) + bytes(range(256)) * 2
    wire = kiss_encode(frame) * 3
    for chunk in (1, 2, 7, 20, 182, 244, len(wire)):
        d = KissDecoder()
        got = []
        for i in range(0, len(wire), chunk):
            got += d.feed(wire[i:i + chunk])
        assert got == [frame] * 3


def test_decoder_drops_bad_escape_and_recovers():
    d = KissDecoder()
    got = d.feed(bytes.fromhex("c000db4142c00007c0"))
    assert got == [bytes([0, 7])]
    assert d.bad == 1


def test_decoder_ignores_noise_and_empty_frames():
    d = KissDecoder()
    assert d.feed(b"\x55\xaa\xc0\xc0\xc0\x00\x01\xc0\xc0") == [b"\x00\x01"]


def test_ui_frame_bytes():
    f = ax25_ui("W2ASM", "APZQBK", [], b">hi")
    assert len(f) == 14 + 2 + 3
    assert f[:7] == bytes(c << 1 for c in b"APZQBK") + b"\x60"
    assert f[7:14] == bytes(c << 1 for c in b"W2ASM ") + b"\x61"  # last addr
    assert f[14:16] == b"\x03\xf0"


def test_decode_with_path_and_ssid():
    f = ax25_ui("W2ASM-7", "APZQBK", ["WIDE1-1", "WIDE2-1"], b">test")
    assert ax25_decode(f) == "W2ASM-7>APZQBK,WIDE1-1,WIDE2-1:>test"
    assert describe(kiss_data(f)[1:-1]) == ax25_decode(f)


def test_decode_marks_used_digi():
    f = bytearray(ax25_ui("N0CALL", "APRS", ["WIDE1-1"], b"x"))
    f[20] |= 0x80
    assert ax25_decode(bytes(f)) == "N0CALL>APRS,WIDE1-1*:x"


def test_decode_never_raises_on_junk():
    for junk in (b"", b"\x00", b"\xff" * 5, bytes(range(40))):
        assert isinstance(ax25_decode(junk), str)


def test_params_and_describe():
    assert kiss_param(1, 30) == bytes.fromhex("c0011ec0")
    assert describe(bytes([0x01, 30])) == "TXDELAY 1e"
    assert describe(b"\xff") == "RETURN (exit KISS)"


def test_bad_calls():
    for bad in ("", "TOOLONG1", "W2ASM-16", "W2 ASM"):
        with pytest.raises(ValueError):
            parse_call(bad)

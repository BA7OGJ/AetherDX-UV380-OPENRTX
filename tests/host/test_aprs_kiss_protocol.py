#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Host-side tests for the pure KISS/AX.25 helpers in scripts/aprs_kiss.py."""

import sys
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPTS_DIR = REPO_ROOT / "scripts"
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

from aprs_kiss import (  # noqa: E402
    FEND,
    FESC,
    KISS_DATA,
    KISS_MAX_FRAME,
    TFEND,
    TFESC,
    KissParser,
    build_ax25_frame,
    build_ui_frame,
    crc16_x25,
    decode_ax25,
    kiss_encode,
    parse_call,
)

GOLDEN_UI_HEX = (
    "82A0A4A640406084826E9E8E9472AE92888A624063"
    "03F03E4F70656E525458204B4953532074657374"
)
DIRECT_UI_HEX = "82A0A4A640406084826E9E8E947303F03E646972656374"


class ParseCallTests(unittest.TestCase):
    def test_valid_callsigns(self):
        cases = {
            "BA7OGJ-09": ("BA7OGJ", 9),
            "ba7ogj-09": ("BA7OGJ", 9),
            "  BA7OGJ-09  ": ("BA7OGJ", 9),
            "APRS": ("APRS", 0),
            "K1ABC-15": ("K1ABC", 15),
            "A-1": ("A", 1),
            "ABCDEF-0": ("ABCDEF", 0),
        }
        for text, expected in cases.items():
            with self.subTest(text=text):
                self.assertEqual(parse_call(text), expected)

    def test_ssid_is_parsed_in_base_ten(self):
        self.assertEqual(parse_call("BA7OGJ-09"), ("BA7OGJ", 9))
        self.assertEqual(parse_call("BA7OGJ-08"), ("BA7OGJ", 8))
        self.assertEqual(parse_call("BA7OGJ-00"), ("BA7OGJ", 0))
        self.assertEqual(parse_call("BA7OGJ-15"), ("BA7OGJ", 15))

    def test_invalid_callsigns_and_ssids_raise(self):
        invalid = [
            "",
            "   ",
            "ABCDEFG",
            "ABCDEFG-1",
            "BA7OGJ-16",
            "BA7OGJ--1",
            "BA7OGJ-ABC",
            "BA7OGJ-",
            "-1",
            "AB CD",
            "AB.CD",
            "BA7OGJ!",
        ]
        for text in invalid:
            with self.subTest(text=text):
                with self.assertRaises(ValueError):
                    parse_call(text)

    def test_callsign_must_be_ascii_alphanumeric(self):
        for text in ("ÄBC", "BA7ÖGJ", "ＡＢＣ", "CALLé"):
            with self.subTest(text=text):
                with self.assertRaises(ValueError):
                    parse_call(text)


class FrameBuildTests(unittest.TestCase):
    def test_crc16_x25_check_value(self):
        self.assertEqual(crc16_x25(b"123456789"), 0x906E)

    def test_golden_ui_payload(self):
        frame = build_ui_frame("BA7OGJ-9", "APRS", ("WIDE1-1",),
                               ">OpenRTX KISS test")
        self.assertEqual(frame.hex().upper(), GOLDEN_UI_HEX)
        self.assertEqual(len(frame), 41)

    def test_decode_ax25_round_trip_with_path(self):
        frame = build_ui_frame("BA7OGJ-9", "APRS", ("WIDE1-1",),
                               ">OpenRTX KISS test")
        self.assertEqual(
            decode_ax25(frame),
            {
                "source": "BA7OGJ-9",
                "dest": "APRS",
                "path": ["WIDE1-1"],
                "control": 0x03,
                "pid": 0xF0,
                "info": ">OpenRTX KISS test",
            },
        )

    def test_direct_path_round_trip(self):
        frame = build_ui_frame("BA7OGJ-9", "APRS", (), ">direct")
        self.assertEqual(frame.hex().upper(), DIRECT_UI_HEX)
        self.assertEqual(
            decode_ax25(frame),
            {
                "source": "BA7OGJ-9",
                "dest": "APRS",
                "path": [],
                "control": 0x03,
                "pid": 0xF0,
                "info": ">direct",
            },
        )

    def test_build_ax25_frame_appends_matching_fcs(self):
        raw = build_ax25_frame("BA7OGJ-9", "APRS", ("WIDE1-1",),
                               ">OpenRTX KISS test")
        body = raw[:-2]
        crc = crc16_x25(body)
        self.assertEqual(raw[-2:], bytes((crc & 0xFF, (crc >> 8) & 0xFF)))
        self.assertEqual(
            body,
            build_ui_frame("BA7OGJ-9", "APRS", ("WIDE1-1",),
                           ">OpenRTX KISS test"),
        )
        self.assertEqual(body.hex().upper(), GOLDEN_UI_HEX)

    def test_build_ui_frame_size_limit(self):
        # Direct-path UI payload: 14 address bytes + 2 control/PID bytes
        # + 298 info bytes = 314 bytes.
        info = "A" * 298
        frame = build_ui_frame("BA7OGJ-9", "APRS", (), info)
        self.assertEqual(len(frame), 314)
        with self.assertRaises(ValueError) as raised:
            build_ui_frame("BA7OGJ-9", "APRS", (), info + "A")
        self.assertEqual(len(info + "A"), 299)
        self.assertIn("too long", str(raised.exception))


class KissEncodeTests(unittest.TestCase):
    def test_wraps_with_fend_and_port_zero_data_command(self):
        payload = b"\x01\x02"
        wire = kiss_encode(payload)
        self.assertEqual(wire, bytes((FEND, 0x00)) + payload + bytes((FEND,)))
        self.assertEqual(wire[1], KISS_DATA)
        self.assertEqual(KISS_DATA, 0x00)

    def test_port_is_encoded_in_command_nibble(self):
        for port, command in ((1, 0x10), (3, 0x30), (15, 0xF0)):
            with self.subTest(port=port):
                wire = kiss_encode(b"\x01", port=port)
                self.assertEqual(wire[1], command)

    def test_escapes_fend_and_fesc_and_preserves_binary_bytes(self):
        payload = bytes((0x00, 0xFF, FEND, FESC, 0x41, FEND, FESC))
        escaped = bytes((0x00, 0xFF, FESC, TFEND, FESC, TFESC,
                         0x41, FESC, TFEND, FESC, TFESC))
        wire = kiss_encode(payload)
        self.assertEqual(
            wire,
            bytes((FEND, KISS_DATA)) + escaped + bytes((FEND,)),
        )

    def test_payload_size_limit(self):
        self.assertEqual(KISS_MAX_FRAME, 314)
        accepted = kiss_encode(b"\x55" * KISS_MAX_FRAME)
        self.assertEqual(len(accepted), KISS_MAX_FRAME + 3)
        with self.assertRaises(ValueError):
            kiss_encode(b"\x55" * (KISS_MAX_FRAME + 1))


class KissParserTests(unittest.TestCase):
    @staticmethod
    def _frame(payload):
        return bytes((KISS_DATA,)) + payload

    def test_round_trip_in_one_chunk(self):
        payload = bytes(range(256))
        parser = KissParser()
        self.assertEqual(
            parser.feed(kiss_encode(payload)),
            [self._frame(payload)],
        )

    def test_round_trip_byte_by_byte(self):
        payload = bytes((0x00, 0x41, FEND, FESC, 0x7E, 0xFF))
        wire = kiss_encode(payload)
        parser = KissParser()
        frames = []
        for byte in wire:
            frames.extend(parser.feed(bytes((byte,))))
        self.assertEqual(frames, [self._frame(payload)])

    def test_round_trip_across_every_chunk_boundary(self):
        payload = bytes((0x00, FEND, FESC, 0xFF, 0x41))
        wire = kiss_encode(payload)
        for split in range(len(wire) + 1):
            parser = KissParser()
            frames = parser.feed(wire[:split])
            frames.extend(parser.feed(wire[split:]))
            with self.subTest(split=split):
                self.assertEqual(frames, [self._frame(payload)])

    def test_multiple_frames_in_one_read(self):
        payload_a = b"first"
        payload_b = bytes((FEND, FESC, 0x00, 0xFF))
        wire = kiss_encode(payload_a) + kiss_encode(payload_b)
        parser = KissParser()
        self.assertEqual(
            parser.feed(wire),
            [self._frame(payload_a), self._frame(payload_b)],
        )

    def test_consecutive_fends_are_ignored(self):
        parser = KissParser()
        self.assertEqual(parser.feed(bytes((FEND, FEND, FEND))), [])
        payload = b"abc"
        self.assertEqual(
            parser.feed(kiss_encode(payload) + bytes((FEND, FEND))),
            [self._frame(payload)],
        )
        self.assertEqual(parser.feed(bytes((FEND, FEND))), [])

    def test_bytes_before_first_fend_are_ignored(self):
        parser = KissParser()
        junk = bytes((0x01, 0x02, 0x00, 0xFF, FESC, TFEND))
        self.assertEqual(parser.feed(junk), [])
        payload = b"ok"
        self.assertEqual(
            parser.feed(kiss_encode(payload)),
            [self._frame(payload)],
        )

    def test_invalid_escape_drops_frame_and_recovers(self):
        good_payload = b"good"
        good_wire = kiss_encode(good_payload)
        bad_frames = (
            bytes((FEND, KISS_DATA, 0x41, FESC, 0x01, 0x42, FEND)),
            bytes((FEND, KISS_DATA, 0x41, FESC, FEND)),
        )
        for index, bad in enumerate(bad_frames):
            with self.subTest(case=index):
                parser = KissParser()
                self.assertEqual(
                    parser.feed(bad + good_wire),
                    [self._frame(good_payload)],
                )

    def test_overlong_frame_is_dropped(self):
        parser = KissParser()
        max_payload = b"A" * KISS_MAX_FRAME
        max_frame = bytes((KISS_DATA,)) + max_payload
        max_wire = bytes((FEND,)) + max_frame + bytes((FEND,))
        self.assertEqual(parser.feed(max_wire), [max_frame])

        overlong_frame = (
            bytes((KISS_DATA,)) + b"B" * (KISS_MAX_FRAME + 1)
        )
        overlong_wire = (
            bytes((FEND,)) + overlong_frame + bytes((FEND,))
        )
        self.assertEqual(parser.feed(overlong_wire), [])

        good_payload = b"ok"
        self.assertEqual(
            parser.feed(kiss_encode(good_payload)),
            [self._frame(good_payload)],
        )

    def test_trailing_frame_waits_for_final_fend(self):
        payload = b"tail"
        wire = kiss_encode(payload)
        parser = KissParser()
        self.assertEqual(parser.feed(wire[:-1]), [])
        self.assertEqual(
            parser.feed(bytes((FEND,))),
            [self._frame(payload)],
        )


if __name__ == "__main__":
    unittest.main()

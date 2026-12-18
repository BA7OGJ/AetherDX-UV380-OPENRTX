#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Host-side tests for the KISS/APRS Tkinter GUI helpers."""

import errno
import os
import sys
import threading
import time
import unittest
from collections import namedtuple
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCRIPTS_DIR = REPO_ROOT / "scripts"
if str(SCRIPTS_DIR) not in sys.path:
    sys.path.insert(0, str(SCRIPTS_DIR))

try:
    import tkinter as tk
    import serial
except ImportError as exc:
    tk = None
    serial = None
    aprs_kiss = None
    gui = None
    GUI_IMPORT_ERROR = exc
else:
    try:
        import aprs_kiss
        import aprs_kiss_gui as gui
    except (ImportError, SystemExit) as exc:
        aprs_kiss = None
        gui = None
        GUI_IMPORT_ERROR = exc
    else:
        GUI_IMPORT_ERROR = None

GUI_AVAILABLE = gui is not None
GUI_SKIP_REASON = "aprs_kiss_gui unavailable: %r" % (GUI_IMPORT_ERROR,)

FakePortInfo = namedtuple("FakePortInfo", "device description vid pid")


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class PlatformHelperTests(unittest.TestCase):
    def test_platform_predicates(self):
        self.assertTrue(gui.is_windows("win32"))
        self.assertFalse(gui.is_windows("linux"))
        self.assertTrue(gui.is_linux("linux"))
        self.assertFalse(gui.is_linux("win32"))

    def test_port_example(self):
        self.assertEqual(gui.port_example("win32"), "COM8")
        self.assertEqual(gui.port_example("linux"), "/dev/ttyACM0")

    def test_monospace_font(self):
        self.assertEqual(gui.monospace_font("win32"), ("Consolas", 9))
        self.assertEqual(gui.monospace_font("linux"), "TkFixedFont")


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class SerialErrorHintTests(unittest.TestCase):
    PORT = "/dev/ttyACM0"

    def _assert_permission_hint(self, error):
        hint = gui.serial_open_error_hint(self.PORT, error, platform="linux")
        self.assertIn("dialout", hint)
        self.assertIn("udev", hint)
        self.assertIn("重新登录", hint)
        self.assertIn(self.PORT, hint)

    def _assert_busy_hint(self, error):
        hint = gui.serial_open_error_hint(self.PORT, error, platform="linux")
        self.assertIn("aprs_debug.py", hint)
        self.assertIn("ModemManager", hint)
        self.assertIn(self.PORT, hint)

    def test_linux_permission_hint_from_serial_exception(self):
        self._assert_permission_hint(
            serial.SerialException("Permission denied: '/dev/ttyACM0'"))

    def test_linux_permission_hint_from_oserror_eacces(self):
        self._assert_permission_hint(
            OSError(errno.EACCES, "Permission denied"))

    def test_linux_busy_hint_from_serial_exception(self):
        self._assert_busy_hint(
            serial.SerialException("Device or resource busy"))

    def test_linux_busy_hint_from_oserror_ebusy(self):
        self._assert_busy_hint(
            OSError(errno.EBUSY, "Device or resource busy"))

    def test_unknown_error_and_other_platform_have_no_hint(self):
        self.assertEqual(
            gui.serial_open_error_hint(
                self.PORT, serial.SerialException("unexpected failure"),
                platform="linux"),
            "",
        )
        self.assertEqual(
            gui.serial_open_error_hint(
                self.PORT, OSError(errno.EIO, "Input/output error"),
                platform="linux"),
            "",
        )
        self.assertEqual(
            gui.serial_open_error_hint(
                self.PORT, serial.SerialException("Permission denied"),
                platform="win32"),
            "",
        )
        self.assertEqual(
            gui.serial_open_error_hint(
                self.PORT, OSError(errno.EACCES, "Permission denied"),
                platform="win32"),
            "",
        )


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class ResolvePortTextTests(unittest.TestCase):
    def test_exact_label_mapping_wins(self):
        choices = {
            "COM8 — STM32 Virtual COM Port [STM32 CDC]": "COM8",
            "COM9 — Custom label": "COM9_DEVICE",
        }
        self.assertEqual(
            gui.resolve_port_text(
                "COM8 — STM32 Virtual COM Port [STM32 CDC]", choices),
            "COM8",
        )
        self.assertEqual(
            gui.resolve_port_text(
                "  COM8 — STM32 Virtual COM Port [STM32 CDC]  ", choices),
            "COM8",
        )
        # This label would strip to COM9 manually; the exact mapping wins.
        self.assertEqual(
            gui.resolve_port_text("COM9 — Custom label", choices),
            "COM9_DEVICE",
        )

    def test_manual_device_names_are_preserved(self):
        names = (
            "/dev/ttyACM0",
            "/dev/serial/by-id/usb-OpenRTX_AetherDX_If00",
            "/dev/serial/by-id/usb-OpenRTX AetherDX If00",
            "COM8",
        )
        for name in names:
            with self.subTest(name=name):
                self.assertEqual(gui.resolve_port_text(name, {}), name)

    def test_generated_suffixes_are_stripped(self):
        cases = {
            "/dev/ttyACM0 — STM32 Virtual COM Port": "/dev/ttyACM0",
            "/dev/ttyACM0 [STM32 CDC]": "/dev/ttyACM0",
            "/dev/ttyACM0 — STM32 Virtual COM Port [STM32 CDC]":
                "/dev/ttyACM0",
            "COM8 — STM32 Virtual COM Port": "COM8",
            "COM8 [STM32 CDC]": "COM8",
            "/dev/serial/by-id/usb-OpenRTX AetherDX If00 [STM32 CDC]":
                "/dev/serial/by-id/usb-OpenRTX AetherDX If00",
        }
        for text, expected in cases.items():
            with self.subTest(text=text):
                self.assertEqual(gui.resolve_port_text(text, {}), expected)

    def test_empty_text_returns_empty(self):
        self.assertEqual(gui.resolve_port_text("", {}), "")
        self.assertEqual(gui.resolve_port_text("   ", {}), "")


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class PortChoiceTests(unittest.TestCase):
    STM32 = FakePortInfo("/dev/ttyACM0", "STM32 Virtual COM Port",
                         0x0483, 0x5740)
    STM32_ALT = FakePortInfo("/dev/ttyACM1", "STM32 Virtual COM Port",
                             0x0483, 0x5740)

    def test_preferred_stm32_detection(self):
        self.assertTrue(gui.port_is_preferred(self.STM32))
        self.assertFalse(gui.port_is_preferred(
            FakePortInfo("/dev/ttyUSB0", "USB Serial", 0x0403, 0x6001)))
        self.assertFalse(gui.port_is_preferred(
            FakePortInfo("/dev/ttyACM0", "x", 0x0483, 0x5741)))
        self.assertFalse(gui.port_is_preferred(
            FakePortInfo("/dev/ttyACM0", "x", 0x0482, 0x5740)))
        self.assertFalse(gui.port_is_preferred(
            FakePortInfo("/dev/ttyACM0", "x", None, None)))

    def test_format_port_choice(self):
        self.assertEqual(
            gui.format_port_choice(self.STM32),
            "/dev/ttyACM0 — STM32 Virtual COM Port [STM32 CDC]",
        )
        self.assertEqual(
            gui.format_port_choice(
                FakePortInfo("/dev/ttyUSB0", "USB Serial", 0x0403, 0x6001)),
            "/dev/ttyUSB0 — USB Serial",
        )
        self.assertEqual(
            gui.format_port_choice(
                FakePortInfo("COM8", None, 0x0483, 0x5740)),
            "COM8 [STM32 CDC]",
        )
        self.assertEqual(
            gui.format_port_choice(
                FakePortInfo("COM8", " COM8 ", None, None)),
            "COM8",
        )

    def test_sort_prefers_stm32_port_first(self):
        ports = [
            FakePortInfo("/dev/ttyUSB0", "USB Serial", 0x0403, 0x6001),
            self.STM32_ALT,
            FakePortInfo("/dev/ttyS0", "Serial", None, None),
            self.STM32,
        ]
        ordered = sorted(ports, key=gui.port_sort_key)
        self.assertEqual(
            [info.device for info in ordered],
            ["/dev/ttyACM0", "/dev/ttyACM1", "/dev/ttyS0", "/dev/ttyUSB0"],
        )
        self.assertTrue(gui.port_is_preferred(ordered[0]))
        self.assertTrue(gui.port_is_preferred(ordered[1]))


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class ParseHexFrameTests(unittest.TestCase):
    def test_spaced_compact_comma_and_prefixed_forms(self):
        cases = {
            "82 A0": b"\x82\xa0",
            "82A0": b"\x82\xa0",
            "82,A0": b"\x82\xa0",
            "82, A0": b"\x82\xa0",
            "0x82 0xA0": b"\x82\xa0",
            "0X82,0XA0": b"\x82\xa0",
            "0x82A0": b"\x82\xa0",
        }
        for text, expected in cases.items():
            with self.subTest(text=text):
                self.assertEqual(gui.parse_hex_frame(text), expected)

    def test_single_digit_tokens_are_one_byte(self):
        cases = {
            "8 2": b"\x08\x02",
            "0": b"\x00",
            "A": b"\x0a",
            "8,0": b"\x08\x00",
        }
        for text, expected in cases.items():
            with self.subTest(text=text):
                self.assertEqual(gui.parse_hex_frame(text), expected)

    def test_invalid_tokens_raise(self):
        for text in ("ZZ", "8G", "0xZZ", "82 GZ"):
            with self.subTest(text=text):
                with self.assertRaises(ValueError):
                    gui.parse_hex_frame(text)

    def test_odd_length_tokens_raise(self):
        for text in ("ABC", "82 A0B"):
            with self.subTest(text=text):
                with self.assertRaises(ValueError):
                    gui.parse_hex_frame(text)

    def test_empty_input_raises(self):
        for text in ("", "   ", "0x", ","):
            with self.subTest(text=text):
                with self.assertRaises(ValueError):
                    gui.parse_hex_frame(text)


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class FormattingHelperTests(unittest.TestCase):
    def test_estimate_airtime_minimum_and_growth(self):
        self.assertEqual(gui.estimate_airtime(0), 1.5)
        self.assertEqual(gui.estimate_airtime(10), 1.5)
        self.assertGreater(gui.estimate_airtime(50), 1.5)
        self.assertGreater(
            gui.estimate_airtime(100), gui.estimate_airtime(50))
        self.assertGreater(
            gui.estimate_airtime(314), gui.estimate_airtime(100))
        self.assertAlmostEqual(gui.estimate_airtime(150), 2.2, places=6)

    def test_sanitize_text_escapes_control_characters(self):
        self.assertEqual(
            gui.sanitize_text("A\nB\r\t\x00\x1f\x7fZ"),
            "A\\x0aB\\x0d\\x09\\x00\\x1f\\x7fZ",
        )
        self.assertEqual(gui.sanitize_text("plain text"), "plain text")

    def test_format_hex_handles_empty_and_bytes(self):
        self.assertEqual(gui.format_hex(b""), "（空）")
        self.assertEqual(gui.format_hex(bytearray()), "（空）")
        self.assertEqual(
            gui.format_hex(b"\x82\xa0\x00\xff"), "82 A0 00 FF")


class FakeSerial:
    """Minimal pyserial replacement for the GUI integration test."""

    def __init__(self, port, baudrate=9600, timeout=None,
                 write_timeout=None, **kwargs):
        self.port = port
        self.baudrate = baudrate
        self.baud = baudrate
        self.timeout = timeout
        self.write_timeout = write_timeout
        self.pending = bytearray()
        self.writes = []
        self.closed = False
        self.close_calls = 0
        self._lock = threading.Lock()
        self._condition = threading.Condition(self._lock)

    @property
    def in_waiting(self):
        with self._lock:
            return len(self.pending)

    def inject(self, data):
        with self._condition:
            self.pending.extend(data)
            self._condition.notify_all()

    def read(self, size=1):
        with self._condition:
            if not self.pending:
                self._condition.wait(0.01)
            if not self.pending:
                return b""
            count = max(1, int(size))
            data = bytes(self.pending[:count])
            del self.pending[:count]
            return data

    def write(self, data):
        if self.closed:
            raise OSError("serial port is closed")
        data = bytes(data)
        self.writes.append(data)
        return len(data)

    def flush(self):
        pass

    def reset_input_buffer(self):
        with self._lock:
            self.pending.clear()

    def reset_output_buffer(self):
        pass

    def close(self):
        with self._condition:
            self.close_calls += 1
            self.closed = True
            self._condition.notify_all()


class _UnexpectedDialog:
    def __init__(self):
        self.calls = []

    def __call__(self, *args, **kwargs):
        self.calls.append((args, kwargs))
        raise AssertionError("unexpected GUI dialog: %r" % (args,))


@unittest.skipIf(not GUI_AVAILABLE, GUI_SKIP_REASON)
class GuiIntegrationTests(unittest.TestCase):
    @staticmethod
    def _button_disabled(button):
        return bool(button.instate(["disabled"]))

    def _wait_for_row(self, app, direction, timeout=5.0):
        deadline = time.monotonic() + timeout
        while time.monotonic() < deadline:
            app.update()
            for iid in app.tree.get_children():
                values = app.tree.item(iid, "values")
                if str(values[1]) == direction:
                    return iid, values
            time.sleep(0.02)
        self.fail("no %s row appeared within %.1f s" % (direction, timeout))

    def test_fake_serial_round_trip(self):
        if os.environ.get("KISS_RUN_GUI_TEST") != "1":
            self.skipTest(
                "set KISS_RUN_GUI_TEST=1 to run the Tk GUI integration test")

        original_serial = gui.serial.Serial
        original_comports = gui.list_ports.comports
        dialog_guard = _UnexpectedDialog()
        original_dialogs = {}
        for name in ("showwarning", "showinfo", "showerror"):
            original_dialogs[name] = getattr(gui.messagebox, name)
            setattr(gui.messagebox, name, dialog_guard)

        gui.serial.Serial = FakeSerial
        gui.list_ports.comports = lambda: []
        app = None
        try:
            try:
                app = gui.App()
            except tk.TclError as exc:
                self.skipTest(
                    "cannot create a Tk root (no display): %s" % exc)
            app.withdraw()

            app.port_var.set("COM_TEST")
            self.assertEqual(app._selected_port(), "COM_TEST")
            app._open_connection()
            self.assertTrue(app.connected)
            self.assertIsInstance(app.ser, FakeSerial)
            fake = app.ser
            self.assertEqual(fake.baudrate, 115200)
            self.assertEqual(app._open_port, "COM_TEST")
            reader_thread = app.reader_thread
            self.assertIsNotNone(reader_thread)
            self.assertTrue(reader_thread.is_alive())

            app.source_var.set("BA7OGJ-9")
            app.dest_var.set("APRS")
            app.path_var.set("WIDE1-1")
            app.info_var.set(">OpenRTX KISS test")
            payload = aprs_kiss.build_ui_frame(
                "BA7OGJ-9", "APRS", ("WIDE1-1",), ">OpenRTX KISS test")
            expected_wire = (
                bytes((aprs_kiss.FEND, aprs_kiss.KISS_DATA))
                + payload
                + bytes((aprs_kiss.FEND,))
            )
            app._send_aprs_frame()
            self.assertEqual(len(fake.writes), 1)
            self.assertEqual(fake.writes[0], expected_wire)
            self.assertTrue(self._button_disabled(app.aprs_send_btn))
            self.assertTrue(self._button_disabled(app.raw_send_btn))
            self.assertEqual(app.tx_count, 1)

            rx_source = "G7ABC-3"
            rx_dest = "APRS"
            rx_path = ("WIDE1-1",)
            rx_info = ">RX KISS test"
            rx_payload = aprs_kiss.build_ui_frame(
                rx_source, rx_dest, rx_path, rx_info)
            fake.inject(aprs_kiss.kiss_encode(rx_payload))
            rx_iid, rx_values = self._wait_for_row(app, "RX")
            self.assertEqual(str(rx_values[1]), "RX")
            self.assertEqual(str(rx_values[2]), str(len(rx_payload)))
            self.assertEqual(str(rx_values[3]), rx_source)
            self.assertEqual(str(rx_values[4]), rx_dest)
            self.assertEqual(str(rx_values[5]), ",".join(rx_path))
            self.assertEqual(str(rx_values[6]), rx_info)
            self.assertEqual(app.error_count, 0)

            app.tree.selection_set(rx_iid)
            app.tree.focus(rx_iid)
            app.update()
            app._on_tree_select()
            detail = app.detail_text.get("1.0", "end")
            for expected in (
                "方向: RX",
                "KISS 数据帧（端口 0，AX.25 解码成功）",
                "源呼号: %s" % rx_source,
                "目的呼号: %s" % rx_dest,
                "路径: %s" % ",".join(rx_path),
                "Control: 0x03    PID: 0xF0",
                "信息: %s" % rx_info,
            ):
                self.assertIn(expected, detail)
            self.assertIn(gui.format_hex(rx_payload), detail)
            self.assertIn(
                gui.format_hex(bytes((aprs_kiss.KISS_DATA,)) + rx_payload),
                detail,
            )

            app._cancel_cooldown()
            app._finish_cooldown()
            self.assertFalse(self._button_disabled(app.aprs_send_btn))
            self.assertFalse(self._button_disabled(app.raw_send_btn))

            raw_payload = aprs_kiss.build_ui_frame(
                "BA7OGJ-9", "APRS", (), ">raw KISS test")
            app.raw_text.delete("1.0", "end")
            app.raw_text.insert("1.0", gui.format_hex(raw_payload))
            app._send_raw_frame()
            self.assertEqual(len(fake.writes), 2)
            self.assertEqual(
                fake.writes[1], aprs_kiss.kiss_encode(raw_payload))
            self.assertEqual(fake.writes[1][0], aprs_kiss.FEND)
            self.assertEqual(fake.writes[1][1], aprs_kiss.KISS_DATA)
            self.assertEqual(fake.writes[1][-1], aprs_kiss.FEND)
            self.assertEqual(app.tx_count, 2)

            app._disconnect()
            self.assertFalse(app.connected)
            self.assertIsNone(app.ser)
            self.assertIsNone(app.reader_thread)
            self.assertTrue(fake.closed)
            self.assertGreaterEqual(fake.close_calls, 1)
            self.assertFalse(reader_thread.is_alive())
            self.assertEqual(app.error_count, 0)
        finally:
            try:
                if app is not None:
                    try:
                        app._on_close()
                    except tk.TclError:
                        pass
            finally:
                gui.serial.Serial = original_serial
                gui.list_ports.comports = original_comports
                for name, original in original_dialogs.items():
                    setattr(gui.messagebox, name, original)


if __name__ == "__main__":
    unittest.main()

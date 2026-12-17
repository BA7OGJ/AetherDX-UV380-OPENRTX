#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Tkinter/ttk test GUI for the AetherDX KISS TNC on the MD-UV380.

The GUI sends and receives KISS frames over the radio USB CDC port and uses
only the pure AX.25/KISS helpers from aprs_kiss.py.  Put the radio in FM mode
on the APRS frequency and enable APRS -> Settings -> KISS Port before use.
"""

import errno
import queue
import sys
import threading
import time
from collections import deque
from datetime import datetime

try:
    import tkinter as tk
    from tkinter import messagebox, ttk
except ImportError as exc:
    print(
        "缺少 tkinter，无法启动图形界面。请安装 Tk（Linux: Debian/Ubuntu "
        "`sudo apt install python3-tk`；Fedora `sudo dnf install "
        "python3-tkinter`；Arch `sudo pacman -S tk`；Windows 请在安装 Python "
        "时勾选 tcl/tk）。详情: %s" % exc,
        file=sys.stderr)
    raise SystemExit(1)

try:
    import serial
    from serial.tools import list_ports
except ImportError as exc:
    print(
        "缺少 pyserial，无法访问串口。请运行 `python3 -m pip install "
        "pyserial`（Windows: `python -m pip install pyserial`），或安装系统包 "
        "`python3-serial`（Debian/Ubuntu: `sudo apt install python3-serial`；"
        "Fedora: `sudo dnf install python3-pyserial`）。详情: %s" % exc,
        file=sys.stderr)
    raise SystemExit(1)

from aprs_kiss import (KISS_DATA, KISS_MAX_FRAME, KissParser, build_ui_frame,
                       decode_ax25, format_call, kiss_encode, parse_call)

IS_WINDOWS = sys.platform.startswith("win")
IS_LINUX = sys.platform.startswith("linux")

APP_TITLE = "AetherDX KISS/APRS 测试工具"
DEFAULT_BAUD = "115200"
POLL_MS = 50
MAX_LOG_ROWS = 1000
PREFERRED_VID = 0x0483
PREFERRED_PID = 0x5740
HEX_DIGITS = "0123456789abcdefABCDEF"

# Rough air-time estimate: 64 preamble flags plus TXDELAY, the AX.25 body at
# 1200 baud and some margin for the radio queue/tail.  The firmware queue is
# only two frames deep and silently drops frames when it is full.
AIR_BASE_S = 0.7
AIR_MARGIN_S = 0.5
AIR_MIN_S = 1.5
AIR_BITRATE = 1200.0

HINT_TEXT = ("使用前请确认：电台处于 FM 模式并调到 APRS 频率，"
             "APRS → Settings → KISS Port = On。KISS 模式下文本控制台命令"
             "（APRS? / APRSRST）不可用；串口 115200 8N1，USB CDC 无硬件流控。")
DETAIL_PLACEHOLDER = "选择一条日志查看详情（KISS 原始帧与 AX.25 载荷 HEX）。"

PORT_LABEL_SEPARATOR = " — "
PORT_PREFERRED_SUFFIX = " [STM32 CDC]"


def is_windows(platform=None):
    """Return True on Windows; *platform* optionally overrides the host."""
    if platform is None:
        return IS_WINDOWS
    return str(platform).lower().startswith("win")


def is_linux(platform=None):
    """Return True on Linux; *platform* optionally overrides the host."""
    if platform is None:
        return IS_LINUX
    return str(platform).lower().startswith("linux")


def port_example(platform=None):
    """Return the example serial port name used in user-facing messages."""
    return "COM8" if is_windows(platform) else "/dev/ttyACM0"


def monospace_font(platform=None):
    """Return the font spec for the raw HEX and detail text widgets.

    Windows keeps the original ("Consolas", 9) setting.  Other platforms use
    Tk's built-in fixed-width named font because Consolas is not available
    there; this also works on other POSIX systems.
    """
    if is_windows(platform):
        return ("Consolas", 9)
    return "TkFixedFont"


def serial_open_error_hint(port, error, platform=None):
    """Return a platform-specific hint for a serial open failure.

    *error* may be an exception or its message string, and *platform*
    overrides the host platform for testing.  Linux permission-denied
    (EACCES) and device-busy (EBUSY) failures get actionable hints; unknown
    failures and other platforms return an empty string so the caller shows
    only the generic error.
    """
    if not is_linux(platform):
        return ""
    if isinstance(error, BaseException):
        message = str(error)
        error_no = getattr(error, "errno", None)
    else:
        message = str(error)
        error_no = None
    lowered = message.lower()
    denied = (error_no == errno.EACCES
              or "permission denied" in lowered
              or "eacces" in lowered
              or "errno 13" in lowered)
    if denied:
        return ("Linux 权限提示: 当前用户可能无权访问 %s。请运行 "
                "`sudo usermod -aG dialout $USER` 后重新登录，或把 "
                "scripts/99-aetherdx-kiss.rules 安装到 /etc/udev/rules.d/ "
                "并重新插拔电台；也可用 `ls -l %s` 检查设备权限。"
                % (port, port))
    busy = (error_no == errno.EBUSY
            or "device or resource busy" in lowered
            or "ebusy" in lowered
            or "errno 16" in lowered)
    if busy:
        return ("Linux 占用提示: %s 正被其他程序占用。请关闭正在使用该串口的"
                "程序（例如 aprs_debug.py、其他 KISS 终端），并确认 "
                "ModemManager 未在探测该 CDC ACM 端口（可把 "
                "scripts/99-aetherdx-kiss.rules 安装到 /etc/udev/rules.d/ "
                "以忽略该设备）。" % port)
    return ""


def resolve_port_text(text, choices):
    """Resolve editable combobox text to a serial device name.

    An exact match against the current display labels in *choices* wins.
    Otherwise *text* is treated as a manually typed device name and returned
    without truncating at whitespace; only the display-label suffix generated
    by format_port_choice() (" — description" and/or " [STM32 CDC]") is
    removed when present.  This keeps Linux paths such as /dev/ttyACM0 and
    /dev/serial/by-id/... intact.
    """
    text = text.strip()
    if not text:
        return ""
    if text in choices:
        return choices[text]
    device = text
    if PORT_LABEL_SEPARATOR in device:
        device = device.split(PORT_LABEL_SEPARATOR, 1)[0]
    if device.endswith(PORT_PREFERRED_SUFFIX):
        device = device[:-len(PORT_PREFERRED_SUFFIX)]
    device = device.strip()
    return device or text


def estimate_airtime(payload_length):
    """Return a conservative estimate of the time to finish one TX frame."""
    seconds = (AIR_BASE_S + payload_length * 8.0 / AIR_BITRATE
               + AIR_MARGIN_S)
    return max(AIR_MIN_S, seconds)


def format_hex(data):
    """Format bytes as space-separated uppercase hex."""
    if not data:
        return "（空）"
    return " ".join("%02X" % byte for byte in data)


def sanitize_text(text):
    """Keep decoded text on one line and escape control characters."""
    chars = []
    for char in text:
        code = ord(char)
        if code < 0x20 or code == 0x7F:
            chars.append("\\x%02x" % code)
        else:
            chars.append(char)
    return "".join(chars)


def parse_hex_frame(text):
    """Parse hex bytes; whitespace, commas and 0x prefixes are accepted."""
    text = text.strip()
    if not text:
        raise ValueError("原始帧不能为空")
    cleaned = text.replace("0x", " ").replace("0X", " ")
    for separator in (",", ":", ";"):
        cleaned = cleaned.replace(separator, " ")
    data = bytearray()
    for token in cleaned.split():
        if any(char not in HEX_DIGITS for char in token):
            raise ValueError("无效的十六进制字节: %r（例如 82 A0 或 82A0）"
                             % token)
        if len(token) == 1:
            data.append(int(token, 16))
        elif len(token) % 2 == 0:
            data.extend(bytes.fromhex(token))
        else:
            raise ValueError("无效的十六进制字节: %r（每个字节为两位十六进制，"
                             "例如 82 A0）" % token)
    if not data:
        raise ValueError("原始帧不能为空")
    return bytes(data)


def port_is_preferred(info):
    """True for the STM32 USB CDC VID:PID used by the radio."""
    return info.vid == PREFERRED_VID and info.pid == PREFERRED_PID


def format_port_choice(info):
    """Build the combobox label for one serial port."""
    description = (info.description or "").strip()
    label = info.device
    if description and description != info.device:
        label += PORT_LABEL_SEPARATOR + description
    if port_is_preferred(info):
        label += PORT_PREFERRED_SUFFIX
    return label


def port_sort_key(info):
    """Sort the preferred STM32 CDC port before all other ports."""
    return (0 if port_is_preferred(info) else 1, info.device.upper())


class App(tk.Tk):
    """Main application window and KISS serial session."""

    def __init__(self):
        super().__init__()
        self.title(APP_TITLE)
        self.geometry("1080x760")
        self.minsize(900, 600)
        self.protocol("WM_DELETE_WINDOW", self._on_close)

        self.ser = None
        self._open_port = ""
        self._baud = 115200
        self.reader_thread = None
        self.stop_event = None
        self.events = queue.Queue()
        self.connected = False
        self._closing = False
        self._poll_after = None
        self._cooldown_after = None
        self._cooldown_until = 0.0
        self.tx_count = 0
        self.rx_count = 0
        self.error_count = 0
        self.port_choices = {}
        self.log_records = {}
        self.log_order = deque()

        self.port_var = tk.StringVar()
        self.baud_var = tk.StringVar(value=DEFAULT_BAUD)
        self.conn_status_var = tk.StringVar(value="未连接")
        self.status_var = tk.StringVar(value="未连接  |  TX: 0  RX: 0  错误: 0")
        self.source_var = tk.StringVar(value="BA7OGJ-9")
        self.dest_var = tk.StringVar(value="APRS")
        self.path_var = tk.StringVar(value="WIDE1-1")
        self.info_var = tk.StringVar(value=">OpenRTX KISS test")

        self._build_ui()
        self._refresh_ports()
        self._update_status_line()
        self._show_connected_status()
        self._set_detail(None)
        self._update_send_buttons()
        self._schedule_poll()

    # ------------------------------------------------------------------
    # Widget construction
    # ------------------------------------------------------------------
    def _build_ui(self):
        main = ttk.Frame(self, padding=8)
        main.pack(fill=tk.BOTH, expand=True)
        main.columnconfigure(0, weight=1)
        main.rowconfigure(3, weight=1)

        serial_bar = ttk.Frame(main)
        serial_bar.grid(row=0, column=0, sticky="ew")
        ttk.Label(serial_bar, text="串口:").pack(side=tk.LEFT)
        self.port_combo = ttk.Combobox(serial_bar, textvariable=self.port_var,
                                       width=40)
        self.port_combo.pack(side=tk.LEFT, padx=(4, 4))
        self.refresh_btn = ttk.Button(serial_bar, text="刷新", width=6,
                                      command=self._refresh_ports)
        self.refresh_btn.pack(side=tk.LEFT, padx=(0, 10))
        ttk.Label(serial_bar, text="波特率:").pack(side=tk.LEFT)
        self.baud_entry = ttk.Entry(serial_bar, textvariable=self.baud_var,
                                    width=8)
        self.baud_entry.pack(side=tk.LEFT, padx=(4, 10))
        self.connect_btn = ttk.Button(serial_bar, text="连接", width=8,
                                      command=self._toggle_connect)
        self.connect_btn.pack(side=tk.LEFT, padx=(0, 10))
        self.conn_status_label = ttk.Label(serial_bar,
                                            textvariable=self.conn_status_var)
        self.conn_status_label.pack(side=tk.LEFT)

        hint = ttk.Label(main, text=HINT_TEXT, wraplength=840,
                         justify=tk.LEFT)
        hint.grid(row=1, column=0, sticky="ew", pady=(8, 4))

        send_frame = ttk.LabelFrame(main, text="发送（KISS 端口 0，无 ACK/流控）",
                                    padding=6)
        send_frame.grid(row=2, column=0, sticky="ew", pady=(4, 6))
        send_frame.columnconfigure(0, weight=1)

        aprs_frame = ttk.LabelFrame(send_frame, text="APRS UI 帧", padding=6)
        aprs_frame.grid(row=0, column=0, sticky="ew")
        aprs_frame.columnconfigure(5, weight=1)
        ttk.Label(aprs_frame, text="源呼号:").grid(row=0, column=0,
                                                  sticky="w")
        ttk.Entry(aprs_frame, textvariable=self.source_var,
                  width=12).grid(row=0, column=1, sticky="w",
                                 padx=(4, 10))
        ttk.Label(aprs_frame, text="目的:").grid(row=0, column=2, sticky="w")
        ttk.Entry(aprs_frame, textvariable=self.dest_var,
                  width=10).grid(row=0, column=3, sticky="w", padx=(4, 10))
        ttk.Label(aprs_frame, text="路径（逗号分隔，留空为直连）:").grid(
            row=0, column=4, sticky="w")
        ttk.Entry(aprs_frame, textvariable=self.path_var,
                  width=28).grid(row=0, column=5, sticky="ew",
                                 padx=(4, 0))
        ttk.Label(aprs_frame, text="信息:").grid(row=1, column=0, sticky="w",
                                                pady=(4, 0))
        ttk.Entry(aprs_frame, textvariable=self.info_var).grid(
            row=1, column=1, columnspan=5, sticky="ew", padx=(4, 0),
            pady=(4, 0))
        self.aprs_send_btn = ttk.Button(aprs_frame, text="发送 APRS 帧",
                                        command=self._send_aprs_frame)
        self.aprs_send_btn.grid(row=1, column=6, sticky="e", padx=(10, 0),
                                pady=(4, 0))

        raw_frame = ttk.LabelFrame(
            send_frame, text="原始 AX.25 帧（HEX，不含 2 字节 FCS）",
            padding=6)
        raw_frame.grid(row=1, column=0, sticky="ew", pady=(6, 0))
        raw_frame.columnconfigure(0, weight=1)
        self.raw_text = tk.Text(raw_frame, height=3, wrap="char",
                                font=monospace_font())
        self.raw_text.grid(row=0, column=0, sticky="ew")
        raw_scroll = ttk.Scrollbar(raw_frame, orient=tk.VERTICAL,
                                   command=self.raw_text.yview)
        raw_scroll.grid(row=0, column=1, sticky="ns")
        self.raw_text.configure(yscrollcommand=raw_scroll.set)
        self.raw_send_btn = ttk.Button(raw_frame, text="发送原始帧",
                                       command=self._send_raw_frame)
        self.raw_send_btn.grid(row=0, column=2, sticky="ne", padx=(8, 0))

        log_frame = ttk.LabelFrame(main, text="收发日志", padding=6)
        log_frame.grid(row=3, column=0, sticky="nsew", pady=(0, 6))
        log_frame.columnconfigure(0, weight=1)
        log_frame.rowconfigure(0, weight=1)

        columns = ("time", "direction", "length", "source", "dest", "path",
                   "info")
        self.tree = ttk.Treeview(log_frame, columns=columns, show="headings",
                                 selectmode="browse", height=10)
        self.tree.heading("time", text="时间")
        self.tree.column("time", width=85, minwidth=80, stretch=False,
                         anchor="w")
        self.tree.heading("direction", text="方向")
        self.tree.column("direction", width=45, minwidth=45, stretch=False,
                         anchor="center")
        self.tree.heading("length", text="长度")
        self.tree.column("length", width=45, minwidth=45, stretch=False,
                         anchor="center")
        self.tree.heading("source", text="源")
        self.tree.column("source", width=98, minwidth=80, stretch=False,
                         anchor="w")
        self.tree.heading("dest", text="目的")
        self.tree.column("dest", width=88, minwidth=75, stretch=False,
                         anchor="w")
        self.tree.heading("path", text="路径")
        self.tree.column("path", width=135, minwidth=100, stretch=False,
                         anchor="w")
        self.tree.heading("info", text="信息/说明")
        self.tree.column("info", width=370, minwidth=200, stretch=True,
                         anchor="w")
        self.tree.tag_configure("tx", foreground="#0050b3")
        self.tree.tag_configure("rx", foreground="#187a2b")
        self.tree.tag_configure("error", foreground="#b00020")
        self.tree.tag_configure("control", foreground="#666666")
        self.tree.grid(row=0, column=0, sticky="nsew")
        yscroll = ttk.Scrollbar(log_frame, orient=tk.VERTICAL,
                                command=self.tree.yview)
        yscroll.grid(row=0, column=1, sticky="ns")
        xscroll = ttk.Scrollbar(log_frame, orient=tk.HORIZONTAL,
                                command=self.tree.xview)
        xscroll.grid(row=1, column=0, sticky="ew")
        self.tree.configure(yscrollcommand=yscroll.set,
                            xscrollcommand=xscroll.set)
        self.tree.bind("<<TreeviewSelect>>", self._on_tree_select)
        self.clear_btn = ttk.Button(log_frame, text="清空日志",
                                    command=self._clear_log)
        self.clear_btn.grid(row=2, column=0, columnspan=2, sticky="e",
                            pady=(4, 0))

        detail_frame = ttk.LabelFrame(
            main, text="详情（选中日志行后显示 KISS 原始帧与 AX.25 载荷 HEX）",
            padding=6)
        detail_frame.grid(row=4, column=0, sticky="ew", pady=(0, 6))
        detail_frame.columnconfigure(0, weight=1)
        self.detail_text = tk.Text(detail_frame, height=7, wrap="word",
                                   font=monospace_font(), state="disabled")
        self.detail_text.grid(row=0, column=0, sticky="ew")
        detail_scroll = ttk.Scrollbar(detail_frame, orient=tk.VERTICAL,
                                      command=self.detail_text.yview)
        detail_scroll.grid(row=0, column=1, sticky="ns")
        self.detail_text.configure(yscrollcommand=detail_scroll.set)

        status_bar = ttk.Frame(main)
        status_bar.grid(row=5, column=0, sticky="ew")
        status_bar.columnconfigure(0, weight=1)
        ttk.Label(status_bar, textvariable=self.status_var).grid(
            row=0, column=0, sticky="w")

    # ------------------------------------------------------------------
    # Serial port selection and lifecycle
    # ------------------------------------------------------------------
    def _refresh_ports(self):
        if self.connected:
            return
        current_text = self.port_var.get().strip()
        current_device = resolve_port_text(current_text, self.port_choices)
        try:
            infos = list(list_ports.comports())
        except (OSError, ValueError) as exc:
            self._add_error_row("枚举串口失败: %s" % exc)
            return
        infos.sort(key=port_sort_key)
        displays = []
        choices = {}
        for info in infos:
            label = format_port_choice(info)
            displays.append(label)
            choices[label] = info.device
        devices = set(choices.values())
        self.port_choices = choices
        self.port_combo.configure(values=displays)
        if current_text in choices:
            self.port_var.set(current_text)
        elif current_device in devices:
            for label, device in choices.items():
                if device == current_device:
                    self.port_var.set(label)
                    break
        elif not current_text and displays:
            self.port_var.set(displays[0])
        # Otherwise keep the typed text so manual entries survive refresh.

    def _selected_port(self):
        return resolve_port_text(self.port_var.get(), self.port_choices)

    def _toggle_connect(self):
        if self._closing:
            return
        if self.connected:
            self._disconnect()
        else:
            self._open_connection()

    def _open_connection(self):
        port = self._selected_port()
        if not port:
            self._report_input_error(
                "请选择或输入串口，例如 %s" % port_example(),
                title="连接失败")
            return
        baud_text = self.baud_var.get().strip()
        try:
            baud = int(baud_text, 10)
        except ValueError:
            baud = 0
        if baud <= 0:
            self._report_input_error(
                "波特率无效: %r（请输入正整数，默认 115200）" % baud_text,
                title="连接失败")
            return
        try:
            ser = serial.Serial(port, baud, timeout=0.1, write_timeout=1.0)
        except (serial.SerialException, OSError, ValueError) as exc:
            message = "无法打开串口 %s: %s" % (port, exc)
            hint = serial_open_error_hint(port, exc)
            if hint:
                message += "\n" + hint
            self._report_input_error(message, title="连接失败")
            return
        try:
            ser.reset_input_buffer()
            ser.reset_output_buffer()
        except (serial.SerialException, OSError) as exc:
            self._safe_close(ser)
            self._report_input_error("初始化串口 %s 失败: %s" % (port, exc),
                                     title="连接失败")
            return

        self.ser = ser
        self._open_port = port
        self._baud = baud
        self.stop_event = threading.Event()
        self.events = queue.Queue()
        parser = KissParser()
        self.reader_thread = threading.Thread(
            target=self._reader_loop,
            args=(ser, self.stop_event, self.events, parser),
            name="aprs-kiss-reader", daemon=True)
        self.connected = True
        self._cooldown_until = 0.0
        self.reader_thread.start()
        self._set_connected_ui(True)
        self._update_status_line()
        self._show_connected_status()
        self._log_system("已连接 %s @ %d（8N1；USB CDC 波特率为形式参数）"
                         % (port, baud))

    def _disconnect(self, log=True):
        was_connected = self.connected or self.ser is not None
        port_name = self._open_port
        self._cancel_cooldown()
        stop_event = self.stop_event
        if stop_event is not None:
            stop_event.set()
        if self.ser is not None:
            self._safe_close(self.ser)
        thread = self.reader_thread
        self.reader_thread = None
        if (thread is not None
                and thread is not threading.current_thread()):
            thread.join(timeout=0.5)
        self.ser = None
        self.stop_event = None
        self.events = queue.Queue()
        self.connected = False
        self._open_port = ""
        self._set_connected_ui(False)
        self._show_connected_status()
        self._update_status_line()
        if was_connected and log:
            suffix = (" " + port_name) if port_name else ""
            self._log_system("已断开%s" % suffix)

    @staticmethod
    def _safe_close(port):
        try:
            port.close()
        except (serial.SerialException, OSError):
            pass

    def _set_connected_ui(self, connected):
        state = "disabled" if connected else "normal"
        self.port_combo.configure(state=state)
        self.baud_entry.configure(state=state)
        self.refresh_btn.configure(state=state)
        self.connect_btn.configure(text="断开" if connected else "连接")
        self._update_send_buttons()

    def _reader_loop(self, ser, stop_event, events, parser):
        while not stop_event.is_set():
            try:
                data = ser.read(ser.in_waiting or 1)
            except (serial.SerialException, OSError, ValueError) as exc:
                if not stop_event.is_set():
                    events.put(("error", str(exc)))
                return
            if not data:
                continue
            for frame in parser.feed(data):
                events.put(("rx", frame))

    # ------------------------------------------------------------------
    # Queue polling and log handling
    # ------------------------------------------------------------------
    def _schedule_poll(self):
        if not self._closing:
            self._poll_after = self.after(POLL_MS, self._poll_events)

    def _poll_events(self):
        self._poll_after = None
        if self._closing:
            return
        try:
            while True:
                kind, value = self.events.get_nowait()
                if self._closing:
                    break
                if kind == "rx":
                    self._handle_rx(value)
                elif kind == "error":
                    self._handle_reader_error(value)
        except queue.Empty:
            pass
        if not self._closing:
            self._poll_after = self.after(POLL_MS, self._poll_events)

    def _handle_reader_error(self, message):
        self._add_error_row("串口读取错误: %s" % message)
        self._disconnect(log=False)
        self._log_system("串口连接已断开")

    def _handle_rx(self, frame):
        self.rx_count += 1
        if not frame:
            self._log_rx_error(b"", b"", None, "空 KISS 帧", "空的 KISS 帧")
            return
        command = frame[0]
        payload = frame[1:]
        port = command >> 4
        command_type = command & 0x0F
        if command_type != KISS_DATA:
            message = "KISS 非数据帧 command=0x%02X，HEX: %s" % (
                command, format_hex(payload))
            self._log_rx_error(
                frame, payload, command, message,
                "不支持的 KISS 命令（固件只发送端口 0 的数据帧）")
            return
        if port != 0:
            message = "KISS 端口 %d 非 0 command=0x%02X，HEX: %s" % (
                port, command, format_hex(payload))
            self._log_rx_error(frame, payload, command, message,
                               "KISS 端口非 0 的数据帧")
            return
        parsed = decode_ax25(payload)
        if parsed is None:
            message = "AX.25 解码失败（%d 字节），HEX: %s" % (
                len(payload), format_hex(payload))
            self._log_rx_error(frame, payload, command, message,
                               "KISS 数据帧但 AX.25 解析失败")
            return
        message = sanitize_text(parsed["info"])
        path = ",".join(parsed["path"]) if parsed["path"] else "-"
        if parsed["control"] != 0x03 or parsed["pid"] != 0xF0:
            message = "%s  [非 UI 帧 control=0x%02X pid=0x%02X]" % (
                message, parsed["control"], parsed["pid"])
        self._add_log_row("RX", str(len(payload)), parsed["source"],
                          parsed["dest"], path, message, "rx", "rx",
                          payload=payload, kiss=frame, parsed=parsed,
                          command=command)
        self._update_status_line()

    def _log_rx_error(self, frame, payload, command, message, note):
        self.error_count += 1
        self._add_log_row("RX", str(len(payload)), "-", "-", "-", message,
                          "error", "rx", payload=payload, kiss=frame,
                          command=command, note=note)
        self._update_status_line()

    def _add_log_row(self, direction, length, source, dest, path, message,
                     tag, kind, payload=None, kiss=None, parsed=None,
                     command=None, note=None):
        timestamp = datetime.now().strftime("%H:%M:%S.%f")[:-3]
        iid = self.tree.insert(
            "", "end",
            values=(timestamp, direction, length, source, dest, path,
                    message),
            tags=(tag,))
        self.log_records[iid] = {
            "time": timestamp,
            "direction": direction,
            "length": length,
            "source": source,
            "dest": dest,
            "path": path,
            "message": message,
            "kind": kind,
            "payload": payload,
            "kiss": kiss,
            "parsed": parsed,
            "command": command,
            "note": note,
        }
        self.log_order.append(iid)
        while len(self.log_order) > MAX_LOG_ROWS:
            old = self.log_order.popleft()
            self.log_records.pop(old, None)
            if old in self.tree.selection():
                self._set_detail(None)
            if self.tree.exists(old):
                self.tree.delete(old)
        return iid

    def _log_system(self, message):
        self._add_log_row("SYS", "-", "-", "-", "-", message, "control",
                          "sys", note=message)

    def _add_error_row(self, message):
        self.error_count += 1
        self._add_log_row("ERR", "-", "-", "-", "-", message, "error",
                          "error", note=message)
        self._update_status_line()

    def _report_input_error(self, message, title="无法发送"):
        log_message = " ".join(message.splitlines())
        self._add_error_row("%s: %s" % (title, log_message))
        messagebox.showwarning(title, message, parent=self)

    def _clear_log(self):
        for iid in self.tree.get_children():
            self.tree.delete(iid)
        self.log_records.clear()
        self.log_order.clear()
        self._set_detail(None)

    def _on_tree_select(self, event=None):
        selection = self.tree.selection()
        self._set_detail(selection[0] if selection else None)

    def _set_detail(self, iid):
        record = self.log_records.get(iid) if iid else None
        if record is None:
            text = DETAIL_PLACEHOLDER
        else:
            text = self._format_detail(record)
        self.detail_text.configure(state="normal")
        self.detail_text.delete("1.0", "end")
        self.detail_text.insert("1.0", text)
        self.detail_text.configure(state="disabled")

    def _format_detail(self, record):
        lines = [
            "时间: %s" % record["time"],
            "方向: %s" % record["direction"],
        ]
        kind = record["kind"]
        command = record.get("command")
        parsed = record.get("parsed")
        if kind == "rx" and command is not None:
            port = command >> 4
            command_type = command & 0x0F
            if command_type != KISS_DATA:
                lines.append("类型: KISS 非数据帧（command=0x%02X）" % command)
            elif port != 0:
                lines.append("类型: KISS 数据帧（端口 %d 非 0，command=0x%02X）"
                             % (port, command))
            elif parsed is not None:
                lines.append("类型: KISS 数据帧（端口 0，AX.25 解码成功）")
            else:
                lines.append("类型: KISS 数据帧（端口 0，AX.25 解码失败）")
        elif kind == "tx":
            lines.append("类型: TX 发送帧（KISS 端口 0）")
        elif kind == "sys":
            lines.append("类型: 系统消息")
        else:
            lines.append("类型: 错误/提示")
        if record.get("note"):
            lines.append("说明: %s" % record["note"])
        kiss = record.get("kiss")
        if kiss is not None:
            if kind == "tx":
                label = "KISS 发送帧（含 FEND/转义）"
            else:
                label = "KISS 接收帧（去 FEND/反转义，含命令字节）"
            lines.append("%s (%d 字节): %s"
                         % (label, len(kiss), format_hex(kiss)))
        payload = record.get("payload")
        if payload is not None:
            is_ax25 = (kind == "tx"
                       or (kind == "rx" and command is not None
                           and (command & 0x0F) == KISS_DATA
                           and (command >> 4) == 0))
            if is_ax25:
                lines.append("AX.25 载荷 (%d 字节，不含 FCS): %s"
                             % (len(payload), format_hex(payload)))
            else:
                lines.append("KISS 数据字节 (%d 字节): %s"
                             % (len(payload), format_hex(payload)))
        if parsed is not None:
            path = ",".join(parsed["path"]) if parsed["path"] else "（直连）"
            lines.extend([
                "源呼号: %s" % parsed["source"],
                "目的呼号: %s" % parsed["dest"],
                "路径: %s" % path,
                "Control: 0x%02X    PID: 0x%02X"
                % (parsed["control"], parsed["pid"]),
                "信息: %s" % sanitize_text(parsed["info"]),
            ])
            if parsed["control"] != 0x03 or parsed["pid"] != 0xF0:
                lines.append("注意: 该帧不是 AX.25 UI 帧"
                             "（control=0x03 / pid=0xF0），仍按原始帧显示。")
        return "\n".join(lines)

    # ------------------------------------------------------------------
    # Sending and air-time cooldown
    # ------------------------------------------------------------------
    def _check_call(self, text, label):
        try:
            return parse_call(text)
        except ValueError:
            raise ValueError(
                "%s无效: %r（呼号为 1-6 位 ASCII 字母/数字，SSID 为 0-15）"
                % (label, text)) from None

    def _build_aprs_payload(self):
        source = self.source_var.get().strip()
        dest = self.dest_var.get().strip()
        path_text = self.path_var.get().strip()
        info = self.info_var.get()
        if not source:
            raise ValueError("源呼号不能为空")
        if not dest:
            raise ValueError("目的呼号不能为空")
        source = format_call(*self._check_call(source, "源呼号"))
        dest = format_call(*self._check_call(dest, "目的呼号"))
        path = []
        for entry in path_text.split(","):
            entry = entry.strip()
            if not entry:
                continue
            path.append(format_call(*self._check_call(entry, "路径")))
        try:
            info.encode("ascii")
        except UnicodeEncodeError:
            raise ValueError(
                "信息只能包含 ASCII 字符，不能使用中文或其他非 ASCII 字符"
            ) from None
        try:
            payload = build_ui_frame(source, dest, tuple(path), info)
        except UnicodeEncodeError:
            raise ValueError(
                "信息只能包含 ASCII 字符，不能使用中文或其他非 ASCII 字符"
            ) from None
        except ValueError as exc:
            if "too long" in str(exc):
                raise ValueError(
                    "AX.25 帧过长（不含 FCS 最大 %d 字节），请缩短路径或信息"
                    % KISS_MAX_FRAME) from None
            raise ValueError("AX.25 字段无效: %s" % exc) from None
        return payload

    def _send_guard(self):
        if self._closing:
            return False
        if not self.connected or self.ser is None:
            self._report_input_error("未连接串口，请先连接电台")
            return False
        remaining = self._cooldown_until - time.monotonic()
        if remaining > 0:
            messagebox.showinfo(
                "请稍候", "上一帧仍在发射，约 %.1f 秒后再发送。" % remaining,
                parent=self)
            return False
        return True

    def _send_aprs_frame(self):
        if not self._send_guard():
            return
        try:
            payload = self._build_aprs_payload()
        except ValueError as exc:
            self._report_input_error(str(exc))
            return
        self._transmit(payload)

    def _send_raw_frame(self):
        if not self._send_guard():
            return
        try:
            payload = parse_hex_frame(self.raw_text.get("1.0", "end"))
        except ValueError as exc:
            self._report_input_error(str(exc))
            return
        if len(payload) > KISS_MAX_FRAME:
            self._report_input_error(
                "原始帧过长: %d 字节（不含 FCS 最大 %d 字节）"
                % (len(payload), KISS_MAX_FRAME))
            return
        self._transmit(payload)

    def _transmit(self, payload):
        try:
            packet = kiss_encode(payload)
        except ValueError as exc:
            self._report_input_error("帧编码失败: %s" % exc)
            return False
        ser = self.ser
        if ser is None:
            self._report_input_error("未连接串口，请先连接电台")
            return False
        try:
            ser.write(packet)
            ser.flush()
        except (serial.SerialException, OSError) as exc:
            self._add_error_row("串口写入失败: %s" % exc)
            self._disconnect(log=False)
            self._log_system("串口连接已断开")
            messagebox.showerror(
                "发送失败", "串口写入失败，连接已断开:\n%s" % exc, parent=self)
            return False
        self._record_tx(payload, packet)
        return True

    def _record_tx(self, payload, packet):
        self.tx_count += 1
        parsed = decode_ax25(payload)
        if parsed is not None:
            source = parsed["source"]
            dest = parsed["dest"]
            path = ",".join(parsed["path"]) if parsed["path"] else "-"
            message = sanitize_text(parsed["info"])
            if parsed["control"] != 0x03 or parsed["pid"] != 0xF0:
                message = "%s  [非 UI 帧 control=0x%02X pid=0x%02X]" % (
                    message, parsed["control"], parsed["pid"])
        else:
            source = dest = path = "-"
            message = "原始帧（未解析为 AX.25 UI），HEX: %s" % format_hex(payload)
        self._add_log_row("TX", str(len(payload)), source, dest, path,
                          message, "tx", "tx", payload=payload, kiss=packet,
                          parsed=parsed, command=KISS_DATA)
        delay = estimate_airtime(len(payload))
        self._cooldown_until = time.monotonic() + delay
        self._update_send_buttons()
        if self._cooldown_after is not None:
            try:
                self.after_cancel(self._cooldown_after)
            except tk.TclError:
                pass
        self._cooldown_after = self.after(int(delay * 1000) + 50,
                                         self._finish_cooldown)
        if self.connected:
            self.conn_status_var.set(
                "发送中/等待电台发完（约 %.1f 秒）" % delay)
        self._update_status_line()

    def _cancel_cooldown(self):
        if self._cooldown_after is not None:
            try:
                self.after_cancel(self._cooldown_after)
            except tk.TclError:
                pass
            self._cooldown_after = None
        self._cooldown_until = 0.0

    def _finish_cooldown(self):
        self._cooldown_after = None
        self._cooldown_until = 0.0
        if self._closing:
            return
        self._show_connected_status()
        self._update_send_buttons()

    def _update_send_buttons(self):
        can_send = (self.connected and not self._closing
                    and time.monotonic() >= self._cooldown_until)
        state = "normal" if can_send else "disabled"
        self.aprs_send_btn.configure(state=state)
        self.raw_send_btn.configure(state=state)

    # ------------------------------------------------------------------
    # Status and window lifetime
    # ------------------------------------------------------------------
    def _show_connected_status(self):
        if self.connected:
            self.conn_status_var.set("已连接 %s @ %d"
                                     % (self._open_port, self._baud))
        else:
            self.conn_status_var.set("未连接")

    def _update_status_line(self):
        if self.connected:
            connection = "已连接 %s @ %d" % (self._open_port, self._baud)
        else:
            connection = "未连接"
        self.status_var.set("%s  |  TX: %d  RX: %d  错误: %d" % (
            connection, self.tx_count, self.rx_count, self.error_count))

    def _on_close(self):
        if self._closing:
            return
        self._closing = True
        if self._poll_after is not None:
            try:
                self.after_cancel(self._poll_after)
            except tk.TclError:
                pass
            self._poll_after = None
        self._disconnect(log=False)
        self.destroy()


def main():
    app = App()
    app.mainloop()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

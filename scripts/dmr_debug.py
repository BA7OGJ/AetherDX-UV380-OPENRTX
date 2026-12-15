#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Query or monitor the AetherDX DMR receive engine over USB VCOM.

The script reads the firmware's `DMR?` snapshot command.  With --watch it
polls the snapshot periodically without requiring new firmware; --log writes
one JSON object per snapshot for offline analysis.
"""

import argparse
import json
import sys
import time
from datetime import datetime

try:
    import serial
except ImportError:
    print(
        "Error: pyserial is required. Install it with: "
        "python -m pip install pyserial",
        file=sys.stderr,
    )
    sys.exit(1)


# Snapshot fields that are numeric in the JSON log.  `lc` stays a hex string.
INT_FIELDS = {
    "running",
    "synced",
    "call_valid",
    "call_active",
    "color_code",
    "time_slot",
    "src",
    "dst",
    "ts_count",
    "sys_count",
    "lc_count",
    "crc_errors",
    "sync_errors",
    "last_update_ms",
}


def is_terminal(line: str) -> bool:
    """Return true for a complete multi-line DMR response."""
    return (line.startswith("DMR end=1") or
            line.startswith("DMR err=") or
            line.startswith("DMR rst=1"))


def is_prompt(line: str) -> bool:
    """Return true when the radio emitted an AetherDX shell prompt."""
    stripped = line.strip()
    return stripped.startswith("AetherDX") and stripped.endswith((">", "#"))


def read_response(port, timeout: float):
    """Collect one response and return (lines, received, complete)."""
    deadline = time.monotonic() + timeout
    lines = []
    received = False
    complete = False

    while time.monotonic() < deadline:
        raw = port.readline()
        if not raw:
            time.sleep(0.01)
            continue

        line = raw.decode("ascii", errors="replace").rstrip("\r\n")
        lines.append(line)
        received = True

        if is_terminal(line) or is_prompt(line):
            complete = True
            break

    return lines, received, complete


def transact(port, command: str, timeout: float):
    """Send one command and read the corresponding response."""
    port.reset_input_buffer()
    port.write((command + "\n").encode("ascii"))
    port.flush()
    return read_response(port, timeout)


def parse_fields(lines) -> dict:
    """Parse DMR key=value response lines into a dictionary."""
    fields = {}
    for line in lines:
        if not line.startswith("DMR "):
            continue
        body = line[4:]
        if "=" not in body:
            continue
        key, value = body.split("=", 1)
        fields[key] = value
    return fields


def make_record(fields: dict) -> dict:
    """Convert numeric snapshot fields and add a local timestamp."""
    record = {
        "time": datetime.now().astimezone().isoformat(timespec="milliseconds")
    }
    for key, value in fields.items():
        if key == "end":
            continue
        if key in INT_FIELDS:
            try:
                record[key] = int(value)
            except ValueError:
                record[key] = value
        else:
            record[key] = value
    return record


def format_compact(fields: dict) -> str:
    """Format one snapshot as a short human-readable console line."""
    def field(name: str) -> str:
        return fields.get(name, "?")

    return (
        "mode={}/{} run={} sync={} valid={} active={} type={} "
        "cc={} ts={} src={} dst={} lc={} ts_int={} sys_int={} crc={} syncerr={}"
    ).format(
        field("op_mode"),
        field("op_status"),
        field("running"),
        field("synced"),
        field("call_valid"),
        field("call_active"),
        field("call_type"),
        field("color_code"),
        field("time_slot"),
        field("src"),
        field("dst"),
        field("lc_count"),
        field("ts_count"),
        field("sys_count"),
        field("crc_errors"),
        field("sync_errors"),
    )


def open_log(path: str):
    """Open a JSON-lines log in text mode, or return None when disabled."""
    if path is None:
        return None
    return open(path, "w", encoding="utf-8", newline="\n")


def write_record(log, fields: dict) -> None:
    """Append one snapshot to a JSON-lines log."""
    if log is None:
        return
    log.write(json.dumps(make_record(fields), ensure_ascii=False) + "\n")
    log.flush()


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Read DMR receive engine diagnostics from the radio "
                    "VCOM port."
    )
    parser.add_argument(
        "port",
        help="serial port device, for example COM8 or /dev/ttyACM0",
    )
    parser.add_argument(
        "-b",
        "--baud",
        type=int,
        default=115200,
        help="serial baud rate (default: 115200)",
    )
    parser.add_argument(
        "-t",
        "--timeout",
        type=float,
        default=3.0,
        help="response timeout in seconds (default: 3.0)",
    )
    parser.add_argument(
        "-c",
        "--command",
        default="DMR?",
        help="command for one-shot mode (default: DMR?)",
    )
    parser.add_argument(
        "--rst",
        action="store_true",
        help="send DMRRST to clear the DMR engine statistics and call info",
    )
    parser.add_argument(
        "--watch",
        action="store_true",
        help="poll DMR? continuously instead of sending a single query",
    )
    parser.add_argument(
        "-i",
        "--interval",
        type=float,
        default=0.25,
        help="poll interval in seconds for --watch (default: 0.25)",
    )
    parser.add_argument(
        "-n",
        "--count",
        type=int,
        default=None,
        help="number of snapshots to read in --watch mode (default: infinite)",
    )
    parser.add_argument(
        "--log",
        metavar="FILE",
        default=None,
        help="write snapshots as JSON lines to FILE (overwrites the file)",
    )
    args = parser.parse_args()

    if args.watch and args.command != "DMR?":
        parser.error("--command cannot be combined with --watch")
    if args.watch and args.interval <= 0:
        parser.error("--interval must be greater than zero")
    if args.count is not None and args.count < 1:
        parser.error("--count must be at least one")

    command = "DMRRST" if args.rst else args.command.rstrip("\r\n")

    try:
        log = open_log(args.log)
    except OSError as error:
        print(f"Error: cannot open log file: {error}", file=sys.stderr)
        return 1

    try:
        with serial.Serial(
            args.port,
            args.baud,
            bytesize=serial.EIGHTBITS,
            parity=serial.PARITY_NONE,
            stopbits=serial.STOPBITS_ONE,
            timeout=0.2,
            write_timeout=1.0,
        ) as port:
            if args.watch:
                if args.rst:
                    lines, received, complete = transact(port, "DMRRST",
                                                        args.timeout)
                    for line in lines:
                        print(line)
                    if (not received) or (not complete):
                        print(
                            f"No complete DMRRST response from {args.port}",
                            file=sys.stderr,
                        )
                        return 1

                snapshot = 0
                while (args.count is None) or (snapshot < args.count):
                    started = time.monotonic()
                    lines, received, complete = transact(port, "DMR?",
                                                          args.timeout)
                    if (not received) or (not complete):
                        print(
                            f"No complete DMR? response from {args.port}; "
                            f"stopping after {snapshot} snapshot(s)",
                            file=sys.stderr,
                        )
                        return 1

                    fields = parse_fields(lines)
                    stamp = datetime.now().strftime("%H:%M:%S.%f")[:-3]
                    print(f"[{stamp}] {format_compact(fields)}")
                    write_record(log, fields)
                    snapshot += 1

                    elapsed = time.monotonic() - started
                    remaining = args.interval - elapsed
                    if remaining > 0:
                        time.sleep(remaining)
                return 0

            lines, received, complete = transact(port, command, args.timeout)
            for line in lines:
                print(line)

            if not received:
                print(
                    f"No response from {args.port} within "
                    f"{args.timeout:.1f} s",
                    file=sys.stderr,
                )
                return 1

            if not complete:
                print(
                    f"Incomplete response from {args.port}: no DMR end=1, "
                    f"error/result line, or AetherDX prompt within "
                    f"{args.timeout:.1f} s",
                    file=sys.stderr,
                )
                return 1

            if args.log is not None:
                write_record(log, parse_fields(lines))
    except (serial.SerialException, OSError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Interrupted", file=sys.stderr)
        return 130
    finally:
        if log is not None:
            log.close()

    return 0


if __name__ == "__main__":
    sys.exit(main())

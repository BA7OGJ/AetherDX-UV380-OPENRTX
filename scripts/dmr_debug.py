#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Query the AetherDX DMR receive engine debug interface over the radio USB
# VCOM port.

import argparse
import sys
import time

try:
    import serial
except ImportError:
    print(
        "Error: pyserial is required. Install it with: "
        "python -m pip install pyserial",
        file=sys.stderr,
    )
    sys.exit(1)


def is_terminal(line: str) -> bool:
    """Return true for a complete one-line or multi-line DMR response."""
    return (line.startswith("DMR end=1") or
            line.startswith("DMR err=") or
            line.startswith("DMR rst=1"))


def is_prompt(line: str) -> bool:
    """Return true when the radio emitted an AetherDX shell prompt."""
    stripped = line.strip()
    return stripped.startswith("AetherDX") and stripped.endswith((">", "#"))


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Read DMR receive engine diagnostics from the radio "
                    "VCOM port."
    )
    parser.add_argument(
        "port",
        help="serial port device, for example COM5 or /dev/ttyACM0",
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
        help="command to send without line ending (default: DMR?)",
    )
    parser.add_argument(
        "--rst",
        action="store_true",
        help="send DMRRST to clear the DMR engine statistics and call info",
    )
    args = parser.parse_args()

    command = "DMRRST" if args.rst else args.command.rstrip("\r\n")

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
            port.reset_input_buffer()
            port.write((command + "\n").encode("ascii"))
            port.flush()

            deadline = time.monotonic() + args.timeout
            received = False
            done = False

            while time.monotonic() < deadline:
                raw = port.readline()
                if not raw:
                    time.sleep(0.01)
                    continue

                line = raw.decode("ascii", errors="replace").rstrip("\r\n")
                print(line)
                received = True

                if is_terminal(line) or is_prompt(line):
                    done = True
                    break

            if not received:
                print(
                    f"No response from {args.port} within "
                    f"{args.timeout:.1f} s",
                    file=sys.stderr,
                )
                return 1

            if not done:
                print(
                    f"Incomplete response from {args.port}: no DMR end=1, "
                    f"error/result line, or AetherDX prompt within "
                    f"{args.timeout:.1f} s",
                    file=sys.stderr,
                )
                return 1
    except (serial.SerialException, OSError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1
    except KeyboardInterrupt:
        print("Interrupted", file=sys.stderr)
        return 130

    return 0


if __name__ == "__main__":
    sys.exit(main())

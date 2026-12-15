#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Query the AetherDX APRS receiver debug interface over the radio USB VCOM port.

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


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Read APRS receiver diagnostics from the radio VCOM port."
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
        default="APRS?",
        help="command to send without line ending (default: APRS?)",
    )
    parser.add_argument(
        "--rst",
        action="store_true",
        help="send APRSRST to clear the receive store and debug counters",
    )
    args = parser.parse_args()

    command = "APRSRST" if args.rst else args.command.rstrip("\r\n")

    try:
        with serial.Serial(args.port, args.baud, timeout=0.2,
                           write_timeout=1.0) as port:
            port.reset_input_buffer()
            port.write((command + "\n").encode("ascii"))
            port.flush()

            deadline = time.monotonic() + args.timeout
            received = False

            while time.monotonic() < deadline:
                raw = port.readline()
                if not raw:
                    time.sleep(0.01)
                    continue

                line = raw.decode("ascii", errors="replace").rstrip("\r\n")
                print(line)
                received = True

                if (line.startswith("APRS end=1") or
                        line.startswith("APRS err=") or
                        line.startswith("APRS rst=1")):
                    break

            if not received:
                print(
                    f"No response from {args.port} within "
                    f"{args.timeout:.1f} s",
                    file=sys.stderr,
                )
                return 1
    except (serial.SerialException, OSError) as error:
        print(f"Error: {error}", file=sys.stderr)
        return 1

    return 0


if __name__ == "__main__":
    sys.exit(main())

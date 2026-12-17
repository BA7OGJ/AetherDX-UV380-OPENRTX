#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Send and receive AX.25 frames through an AetherDX KISS TNC.

Enable APRS -> Settings -> KISS Port on the radio first, put the radio in FM
mode on the APRS frequency, and open the radio USB VCOM port from this script
or from any standard KISS APRS client.
"""

import argparse
import sys
import time

FEND = 0xC0
FESC = 0xDB
TFEND = 0xDC
TFESC = 0xDD
KISS_DATA = 0x00
KISS_MAX_FRAME = 314


def parse_call(text):
    """Split a callsign and optional SSID."""
    text = text.strip().upper()
    if "-" in text:
        call, ssid_text = text.split("-", 1)
        try:
            ssid = int(ssid_text, 10)
        except ValueError:
            raise ValueError("invalid callsign/SSID: %r" % text)
    else:
        call, ssid = text, 0
    valid_call = (1 <= len(call) <= 6 and call.isalnum()
                  and all(ord(char) < 128 for char in call))
    if not valid_call or not 0 <= ssid <= 15:
        raise ValueError("invalid callsign/SSID: %r" % text)
    return call, ssid


def decode_call(data, offset):
    """Decode one AX.25 address field from a raw frame."""
    raw = data[offset:offset + 7]
    if len(raw) != 7:
        return None, None, None, False
    call = "".join(chr((byte >> 1) & 0x7F) for byte in raw[:6]).rstrip()
    ssid = (raw[6] >> 1) & 0x0F
    has_h_bit = (raw[6] & 0x80) != 0
    last = (raw[6] & 0x01) != 0
    return call, ssid, has_h_bit, last


def format_call(call, ssid):
    """Format a callsign with its SSID when nonzero."""
    return call if ssid == 0 else "%s-%d" % (call, ssid)


def decode_ax25(frame):
    """Parse enough of an AX.25 frame for a readable summary."""
    addresses = []
    offset = 0
    while offset + 7 <= len(frame):
        call, ssid, has_h, last = decode_call(frame, offset)
        if not call:
            return None
        suffix = "*" if has_h else ""
        addresses.append(format_call(call, ssid) + suffix)
        offset += 7
        if last:
            break
    if len(addresses) < 2 or offset + 2 > len(frame):
        return None
    dest = addresses[0]
    source = addresses[1]
    path = addresses[2:]
    control = frame[offset]
    pid = frame[offset + 1]
    info = frame[offset + 2:]
    text = info.decode("ascii", errors="replace")
    return {
        "source": source,
        "dest": dest,
        "path": path,
        "control": control,
        "pid": pid,
        "info": text,
    }


def kiss_encode(payload, port=0):
    """Wrap one raw AX.25 frame in a KISS data frame."""
    if len(payload) > KISS_MAX_FRAME:
        raise ValueError("AX.25 frame is too long for KISS")
    out = bytearray([FEND, (port << 4) | KISS_DATA])
    for byte in payload:
        if byte == FEND:
            out.extend((FESC, TFEND))
        elif byte == FESC:
            out.extend((FESC, TFESC))
        else:
            out.append(byte)
    out.append(FEND)
    return bytes(out)


class KissParser:
    """Incremental parser for KISS frames received from the radio."""

    def __init__(self):
        self.in_frame = False
        self.escape = False
        self.overflow = False
        self.frame = bytearray()

    def feed(self, data):
        """Yield complete frames carried in one serial read."""
        frames = []
        for byte in data:
            if byte == FEND:
                if self.in_frame and not self.escape and not self.overflow:
                    if self.frame:
                        frames.append(bytes(self.frame))
                self.in_frame = True
                self.escape = False
                self.overflow = False
                self.frame.clear()
                continue
            if not self.in_frame:
                continue
            if self.escape:
                self.escape = False
                if byte == TFEND:
                    value = FEND
                elif byte == TFESC:
                    value = FESC
                else:
                    self.overflow = True
                    continue
                self.frame.append(value)
            elif byte == FESC:
                self.escape = True
            elif len(self.frame) < KISS_MAX_FRAME + 1:
                self.frame.append(byte)
            else:
                self.overflow = True
        return frames


def encode_address(call, ssid, last=False):
    """Encode one AX.25 address field (7 octets)."""
    padded = call.ljust(6)[:6]
    encoded = bytes(ord(char) << 1 for char in padded)
    ssid_byte = 0x60 | ((ssid & 0x0F) << 1)
    if last:
        ssid_byte |= 0x01
    return encoded + bytes([ssid_byte])


def crc16_x25(data):
    """Compute the AX.25 frame check sequence (CRC-16/X.25)."""
    crc = 0xFFFF
    for byte in data:
        crc ^= byte
        for _ in range(8):
            if crc & 1:
                crc = (crc >> 1) ^ 0x8408
            else:
                crc >>= 1
    return crc ^ 0xFFFF


def build_ax25_frame(source, dest, path, info):
    """Build one raw AX.25 UI frame body including its two-byte FCS."""
    src_call, src_ssid = parse_call(source)
    dst_call, dst_ssid = parse_call(dest)
    addresses = [encode_address(dst_call, dst_ssid)]
    if path:
        addresses.append(encode_address(src_call, src_ssid))
        for entry in path:
            call, ssid = parse_call(entry)
            addresses.append(encode_address(call, ssid))
        addresses[-1] = encode_address(*parse_call(path[-1]), last=True)
    else:
        addresses.append(encode_address(src_call, src_ssid, last=True))

    body = b"".join(addresses) + bytes([0x03, 0xF0]) + info.encode("ascii")
    fcs = crc16_x25(body)
    return body + bytes([fcs & 0xFF, (fcs >> 8) & 0xFF])


def build_ui_frame(source, dest, path, info):
    """Build one FCS-less AX.25 UI frame payload for KISS transmission."""
    payload = build_ax25_frame(source, dest, path, info)[:-2]
    if len(payload) > KISS_MAX_FRAME:
        raise ValueError("AX.25 UI frame too long for KISS: %d bytes (max %d)"
                         % (len(payload), KISS_MAX_FRAME))
    return payload


def build_test_frame(args):
    """Build a KISS payload using the raw AX.25 frame builder."""
    path = tuple(entry.strip() for entry in args.path.split(",")
                 if entry.strip())
    body = build_ax25_frame(args.source, args.dest, path, args.info)
    return body[:-2]


def send_test_frame(port, args):
    """Send one AX.25 UI frame over the KISS serial port."""
    payload = build_test_frame(args)
    packet = kiss_encode(payload)
    port.write(packet)
    port.flush()
    print("TX KISS frame: %d AX.25 bytes (%s -> %s via %s) info=%r" % (
        len(payload), args.source, args.dest, args.path or "direct",
        args.info))


def listen(port, seconds):
    """Print KISS data frames until the timeout or Ctrl+C."""
    parser = KissParser()
    deadline = None if seconds <= 0 else time.monotonic() + seconds
    frames = 0

    try:
        while deadline is None or time.monotonic() < deadline:
            data = port.read(port.in_waiting or 1)
            if not data:
                continue
            for frame in parser.feed(data):
                command = frame[0]
                payload = frame[1:]
                if (command & 0x0F) != KISS_DATA:
                    print("KISS control frame: command=0x%02X len=%d" % (
                        command, len(payload)))
                    continue
                if (command >> 4) != 0:
                    print("KISS frame for unsupported port %d" % (
                        command >> 4))
                    continue
                parsed = decode_ax25(payload)
                if parsed is None:
                    print("RX AX.25 %d bytes, malformed: %s" % (
                        len(payload), payload.hex()))
                else:
                    print("RX AX.25 %d bytes: %s > %s via %s %r" % (
                        len(payload), parsed["source"], parsed["dest"],
                        ",".join(parsed["path"]) or "direct",
                        parsed["info"]))
                frames += 1
    except KeyboardInterrupt:
        pass
    print("Received %d KISS data frames" % frames)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("port", nargs="?", default="COM8",
                        help="USB VCOM port (default: COM8)")
    parser.add_argument("--baud", type=int, default=115200)
    parser.add_argument("--send", action="store_true",
                        help="send one test APRS UI frame before listening")
    parser.add_argument("--no-listen", action="store_true",
                        help="exit after sending instead of listening")
    parser.add_argument("--seconds", type=float, default=20.0,
                        help="listen time in seconds, 0 means until Ctrl+C")
    parser.add_argument("--source", default="BA7OGJ-9")
    parser.add_argument("--dest", default="APRS")
    parser.add_argument("--path", default="WIDE1-1",
                        help="digipeater path separated by commas")
    parser.add_argument("--info", default=">OpenRTX KISS test")
    args = parser.parse_args()

    try:
        import serial
    except ImportError:
        print("pyserial is required: python -m pip install pyserial",
              file=sys.stderr)
        return 2

    with serial.Serial(args.port, args.baud, timeout=0.2) as port:
        print("Opened %s at %d baud" % (args.port, args.baud))
        if args.send:
            send_test_frame(port, args)
        if args.no_listen and args.send:
            return 0
        listen(port, args.seconds)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

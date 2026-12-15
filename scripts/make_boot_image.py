#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2020-2026 OpenRTX Contributors
# SPDX-License-Identifier: GPL-3.0-or-later
"""Convert a PNG/BMP image to an AetherDX MD-UV380 boot image asset.

This is a host-side preparation tool only.  No firmware in this repository
consumes the generated file yet and no image is included in the build.  The
proposed 160x128 asset layout is documented in
docs/aetherdx/自定义开机图片预留.md.

The default output is a self-describing AIMG v1 container.  With --raw the
pixel payload is written without the 20-byte header.

Pillow is used for PNG input, high-quality resizing and pal4 quantization.
When Pillow is unavailable an uncompressed 8/24/32-bit BMP can still be read
by the built-in fallback reader.
"""

from __future__ import annotations

import argparse
import struct
import sys
import zlib
from pathlib import Path

MAGIC = b"AIMG"
FORMAT_VERSION = 1
HEADER_SIZE = 20
DEFAULT_WIDTH = 160
DEFAULT_HEIGHT = 128
MAX_DIMENSION = 4096

FORMAT_RGB565 = 0
FORMAT_RGB332 = 1
FORMAT_PAL4 = 2
FORMAT_NAMES = {
    "rgb565": FORMAT_RGB565,
    "rgb332": FORMAT_RGB332,
    "pal4": FORMAT_PAL4,
}
FORMAT_LABELS = {value: name for name, value in FORMAT_NAMES.items()}
PALETTE_ENTRIES = 16


class BootImageError(Exception):
    """Expected, user-facing failure."""


class SourceImage:
    """Decoded image in row-major RGB888 plus an optional Pillow image."""

    def __init__(self, width, height, rgb, pil_image=None):
        self.width = width
        self.height = height
        self.rgb = rgb
        self.pil_image = pil_image


def import_pillow():
    """Return (Image, ImageDraw, ImageFont), or None when Pillow is absent."""
    try:
        from PIL import Image, ImageDraw, ImageFont
    except ImportError:
        return None
    return Image, ImageDraw, ImageFont


def parse_background(text):
    """Parse an RRGGBB or #RRGGBB color."""
    value = text.strip().lstrip("#")
    if len(value) != 6:
        raise BootImageError(
            "invalid background color '%s': expected RRGGBB" % text
        )
    try:
        color = int(value, 16)
    except ValueError as exc:
        raise BootImageError(
            "invalid background color '%s': expected RRGGBB" % text
        ) from exc
    return ((color >> 16) & 0xFF, (color >> 8) & 0xFF, color & 0xFF)


def _resample_lanczos(Image):
    resampling = getattr(Image, "Resampling", Image)
    return resampling.LANCZOS


def _pillow_prepare(img, background, Image):
    """Flatten alpha over the background and convert to RGB."""
    has_alpha = img.mode in ("RGBA", "LA") or "transparency" in img.info
    if has_alpha:
        rgba = img.convert("RGBA")
        canvas = Image.new("RGBA", rgba.size, background + (255,))
        img = Image.alpha_composite(canvas, rgba).convert("RGB")
    else:
        img = img.convert("RGB")
    return img


def _pillow_resize(img, width, height, mode, background, Image):
    resample = _resample_lanczos(Image)
    if mode == "none":
        if img.size != (width, height):
            raise BootImageError(
                "image is %dx%d but --resize none needs %dx%d"
                % (img.width, img.height, width, height)
            )
        return img
    if mode == "stretch":
        return img.resize((width, height), resample)

    scale = min(width / img.width, height / img.height)
    new_width = max(1, min(width, int(round(img.width * scale))))
    new_height = max(1, min(height, int(round(img.height * scale))))
    resized = img.resize((new_width, new_height), resample)
    canvas = Image.new("RGB", (width, height), background)
    canvas.paste(
        resized,
        ((width - new_width) // 2, (height - new_height) // 2),
    )
    return canvas


def load_with_pillow(path, args, background, pillow):
    Image = pillow[0]
    try:
        img = Image.open(path)
        img.load()
        img = _pillow_prepare(img, background, Image)
        img = _pillow_resize(
            img, args.width, args.height, args.resize, background, Image
        )
        copy = img.copy()
        img.close()
    except OSError as exc:
        raise BootImageError("cannot decode '%s': %s" % (path, exc)) from exc
    return SourceImage(copy.width, copy.height, copy.tobytes(), copy)


def _sample_font(ImageFont, size):
    for name in ("DejaVuSans-Bold.ttf", "arialbd.ttf"):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    try:
        return ImageFont.load_default(size=size)
    except TypeError:
        return ImageFont.load_default()


def make_sample_with_pillow(width, height, pillow):
    Image, ImageDraw, ImageFont = pillow
    img = Image.new("RGB", (width, height))
    pixels = img.load()
    span_x = max(1, width - 1)
    span_y = max(1, height - 1)
    span_xy = max(1, width + height - 2)

    for y in range(height):
        for x in range(width):
            red = (x * 120) // span_x
            green = (y * 80) // span_y
            blue = 80 + ((x + y) * 160) // span_xy
            pixels[x, y] = (red, green, blue)

    draw = ImageDraw.Draw(img)
    draw.rectangle((2, 2, width - 3, height - 3), outline=(255, 255, 255))
    draw.rectangle((0, height - 18, width - 1, height - 1), fill=(0, 0, 0))

    if width >= 100 and height >= 56:
        title_font = _sample_font(ImageFont, max(10, height // 8))
        small_font = _sample_font(ImageFont, max(8, height // 14))

        def centered(text, font, top, fill):
            bbox = draw.textbbox((0, 0), text, font=font)
            text_width = bbox[2] - bbox[0]
            x = (width - text_width) // 2 - bbox[0]
            draw.text((x, top - bbox[1]), text, font=font, fill=fill)

        centered("AetherDX", title_font, height // 3, (255, 220, 0))
        centered(
            "SAMPLE %dx%d" % (width, height),
            small_font,
            height - 14,
            (255, 255, 255),
        )

    return SourceImage(width, height, img.tobytes(), img)


def make_sample_without_pillow(width, height, background):
    rgb = bytearray(width * height * 3)
    span_x = max(1, width - 1)
    span_y = max(1, height - 1)
    span_xy = max(1, width + height - 2)

    for y in range(height):
        for x in range(width):
            if x < 2 or y < 2 or x >= width - 2 or y >= height - 2:
                red, green, blue = (255, 255, 255)
            elif y >= height - 18:
                red, green, blue = (0, 0, 0)
            else:
                red = (x * 120) // span_x
                green = (y * 80) // span_y
                blue = 80 + ((x + y) * 160) // span_xy
            offset = (y * width + x) * 3
            rgb[offset] = red
            rgb[offset + 1] = green
            rgb[offset + 2] = blue

    _ = background  # The fallback sample has no alpha or letterbox area.
    return SourceImage(width, height, bytes(rgb))


def read_bmp(path):
    """Read an uncompressed 8/24/32-bit BI_RGB BMP, ignoring 32-bit alpha."""
    try:
        data = Path(path).read_bytes()
    except OSError as exc:
        raise BootImageError("cannot read '%s': %s" % (path, exc)) from exc

    if len(data) < 54 or data[0:2] != b"BM":
        raise BootImageError("'%s' is not a BMP file" % path)

    pixel_offset = struct.unpack_from("<I", data, 10)[0]
    dib_size = struct.unpack_from("<I", data, 14)[0]
    if dib_size < 40:
        raise BootImageError("'%s': unsupported BMP header" % path)

    width, height = struct.unpack_from("<ii", data, 18)
    planes, bits = struct.unpack_from("<HH", data, 26)
    compression = struct.unpack_from("<I", data, 30)[0]

    if planes != 1:
        raise BootImageError("'%s': unsupported BMP plane count" % path)
    if width <= 0 or width > MAX_DIMENSION or height == 0:
        raise BootImageError("'%s': invalid BMP dimensions" % path)
    if abs(height) > MAX_DIMENSION:
        raise BootImageError("'%s': BMP image is too large" % path)
    if compression != 0:
        raise BootImageError(
            "'%s': only uncompressed BI_RGB BMP is supported" % path
        )
    if bits not in (8, 24, 32):
        raise BootImageError(
            "'%s': only 8/24/32-bit BMP is supported, got %d"
            % (path, bits)
        )

    top_down = height < 0
    height = abs(height)
    row_size = ((width * bits + 31) // 32) * 4
    if pixel_offset + row_size * height > len(data):
        raise BootImageError("'%s': truncated BMP pixel data" % path)

    palette = []
    if bits == 8:
        palette_offset = 14 + dib_size
        colors = max(0, min(256, (len(data) - palette_offset) // 4))
        for index in range(colors):
            start = palette_offset + index * 4
            blue, green, red, _ = data[start:start + 4]
            palette.append((red, green, blue))
        if not palette:
            raise BootImageError("'%s': missing BMP palette" % path)

    rgb = bytearray(width * height * 3)
    for y in range(height):
        source_y = y if top_down else height - 1 - y
        row = pixel_offset + source_y * row_size
        for x in range(width):
            if bits == 24:
                blue, green, red = data[row + x * 3:row + x * 3 + 3]
            elif bits == 32:
                blue, green, red, _ = data[row + x * 4:row + x * 4 + 4]
            else:
                index = data[row + x]
                if index >= len(palette):
                    red, green, blue = (0, 0, 0)
                else:
                    red, green, blue = palette[index]
            offset = (y * width + x) * 3
            rgb[offset] = red
            rgb[offset + 1] = green
            rgb[offset + 2] = blue

    return width, height, bytes(rgb)


def _resize_nearest(src, src_width, src_height, width, height):
    out = bytearray(width * height * 3)
    for y in range(height):
        source_y = min(src_height - 1, (y * src_height) // height)
        for x in range(width):
            source_x = min(src_width - 1, (x * src_width) // width)
            source = (source_y * src_width + source_x) * 3
            target = (y * width + x) * 3
            out[target:target + 3] = src[source:source + 3]
    return bytes(out)


def load_without_pillow(path, args, background):
    if Path(path).suffix.lower() != ".bmp":
        raise BootImageError(
            "Pillow is not available; only uncompressed .bmp input is "
            "supported (PNG requires Pillow)"
        )

    source_width, source_height, rgb = read_bmp(path)

    if args.resize == "none":
        if (source_width, source_height) != (args.width, args.height):
            raise BootImageError(
                "image is %dx%d but --resize none needs %dx%d"
                % (source_width, source_height, args.width, args.height)
            )
        return SourceImage(source_width, source_height, rgb)

    if args.resize == "stretch":
        rgb = _resize_nearest(
            rgb, source_width, source_height, args.width, args.height
        )
        return SourceImage(args.width, args.height, rgb)

    scale = min(args.width / source_width, args.height / source_height)
    new_width = max(1, min(args.width, int(round(source_width * scale))))
    new_height = max(1, min(args.height, int(round(source_height * scale))))
    resized = _resize_nearest(
        rgb, source_width, source_height, new_width, new_height
    )
    canvas = bytearray(bytes(background) * (args.width * args.height))
    x_offset = (args.width - new_width) // 2
    y_offset = (args.height - new_height) // 2
    for y in range(new_height):
        source = y * new_width * 3
        target = ((y + y_offset) * args.width + x_offset) * 3
        canvas[target:target + new_width * 3] = resized[source:source + new_width * 3]
    return SourceImage(args.width, args.height, bytes(canvas))


def _rgb565(red, green, blue):
    return ((red & 0xF8) << 8) | ((green & 0xFC) << 3) | (blue >> 3)


def encode_rgb565(source):
    out = bytearray(source.width * source.height * 2)
    rgb = source.rgb
    target = 0
    for offset in range(0, len(rgb), 3):
        value = _rgb565(rgb[offset], rgb[offset + 1], rgb[offset + 2])
        out[target] = value & 0xFF
        out[target + 1] = value >> 8
        target += 2
    return bytes(out)


def encode_rgb332(source):
    out = bytearray(source.width * source.height)
    rgb = source.rgb
    target = 0
    for offset in range(0, len(rgb), 3):
        out[target] = (
            ((rgb[offset] & 0xE0))
            | ((rgb[offset + 1] & 0xE0) >> 3)
            | ((rgb[offset + 2] & 0xC0) >> 6)
        )
        target += 1
    return bytes(out)


def encode_pal4(source, pillow):
    if pillow is None or source.pil_image is None:
        raise BootImageError(
            "pixel format 'pal4' requires Pillow (PIL); use rgb565 or "
            "rgb332 instead"
        )

    Image = pillow[0]
    dither = getattr(getattr(Image, "Dither", Image), "NONE")
    quantized = source.pil_image.convert("RGB").quantize(
        colors=PALETTE_ENTRIES, dither=dither
    )

    palette = quantized.getpalette() or []
    palette_bytes = bytearray(PALETTE_ENTRIES * 2)
    for index in range(PALETTE_ENTRIES):
        offset = index * 3
        if offset + 2 < len(palette):
            red, green, blue = palette[offset:offset + 3]
        else:
            red, green, blue = (0, 0, 0)
        value = _rgb565(red, green, blue)
        palette_bytes[index * 2] = value & 0xFF
        palette_bytes[index * 2 + 1] = value >> 8

    indices = quantized.tobytes()
    row_size = (source.width + 1) // 2
    packed = bytearray(row_size * source.height)
    for y in range(source.height):
        source_row = y * source.width
        target_row = y * row_size
        for x in range(source.width):
            value = indices[source_row + x] & 0x0F
            if x & 1:
                packed[target_row + x // 2] |= value
            else:
                packed[target_row + x // 2] = value << 4

    return bytes(palette_bytes) + bytes(packed)


def encode_payload(source, pixel_format, pillow):
    if pixel_format == FORMAT_RGB565:
        return encode_rgb565(source)
    if pixel_format == FORMAT_RGB332:
        return encode_rgb332(source)
    if pixel_format == FORMAT_PAL4:
        return encode_pal4(source, pillow)
    raise BootImageError("unknown pixel format")


def build_container(source, pixel_format, payload):
    header = struct.pack(
        "<4sHBBHHII",
        MAGIC,
        FORMAT_VERSION,
        pixel_format,
        0,
        source.width,
        source.height,
        len(payload),
        zlib.crc32(payload) & 0xFFFFFFFF,
    )
    if len(header) != HEADER_SIZE:
        raise AssertionError("unexpected AIMG header size")
    return header + payload


def build_parser():
    parser = argparse.ArgumentParser(
        description=(
            "Convert a PNG/BMP image into a 160x128 AetherDX boot image "
            "asset for a future firmware feature (not consumed yet)."
        ),
        epilog=(
            "AIMG v1 header (20 bytes, little-endian):\n"
            "  0  magic 'AIMG'     4  u16 version (1)\n"
            "  6  u8 pixel format  7  u8 flags (0)\n"
            "  8  u16 width       10  u16 height\n"
            " 12  u32 payload size 16 u32 CRC-32/IEEE of payload\n"
            "Pixel formats: rgb565 (2 B/px, LE), rgb332 (1 B/px),\n"
            "pal4 (16 RGB565 LE palette entries + 4 bpp indices, rows packed).\n"
            "Use --raw to omit the header.  See docs/aetherdx/ for details."
        ),
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "input",
        nargs="?",
        type=Path,
        help="input PNG or BMP image (omit with --sample)",
    )
    parser.add_argument(
        "-o",
        "--output",
        type=Path,
        help=(
            "output file (default: <input>.aimg, or <input>.raw with "
            "--raw; boot_image.aimg for --sample)"
        ),
    )
    parser.add_argument(
        "--format",
        choices=tuple(FORMAT_NAMES),
        default="rgb565",
        help="pixel format (default: rgb565)",
    )
    parser.add_argument(
        "--width",
        type=int,
        default=DEFAULT_WIDTH,
        help="output width in pixels (default: %d)" % DEFAULT_WIDTH,
    )
    parser.add_argument(
        "--height",
        type=int,
        default=DEFAULT_HEIGHT,
        help="output height in pixels (default: %d)" % DEFAULT_HEIGHT,
    )
    parser.add_argument(
        "--sample",
        action="store_true",
        help="generate a placeholder test pattern instead of reading input",
    )
    parser.add_argument(
        "--resize",
        choices=("stretch", "fit", "none"),
        default="stretch",
        help=(
            "resize mode: stretch (default), fit preserving aspect ratio, "
            "or none requiring an exact-size input"
        ),
    )
    parser.add_argument(
        "--background",
        default="000000",
        metavar="RRGGBB",
        help=(
            "background color for alpha flattening and fit letterboxing "
            "(default: 000000)"
        ),
    )
    parser.add_argument(
        "--raw",
        action="store_true",
        help="write only the pixel payload, without the AIMG header",
    )
    parser.add_argument(
        "--no-pillow",
        action="store_true",
        help=(
            "force the built-in BMP fallback even when Pillow is installed "
            "(useful for testing and constrained hosts)"
        ),
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="overwrite an existing output file",
    )
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)

    if args.sample and args.input is not None:
        parser.error("--sample cannot be combined with an input image")
    if not args.sample and args.input is None:
        parser.error("input image is required unless --sample is used")
    if not (1 <= args.width <= MAX_DIMENSION):
        parser.error("width must be between 1 and %d" % MAX_DIMENSION)
    if not (1 <= args.height <= MAX_DIMENSION):
        parser.error("height must be between 1 and %d" % MAX_DIMENSION)

    try:
        background = parse_background(args.background)
        pillow = None if args.no_pillow else import_pillow()

        if args.sample:
            if pillow is not None:
                source = make_sample_with_pillow(
                    args.width, args.height, pillow
                )
            else:
                source = make_sample_without_pillow(
                    args.width, args.height, background
                )
        elif pillow is not None:
            source = load_with_pillow(
                args.input, args, background, pillow
            )
        else:
            source = load_without_pillow(args.input, args, background)

        pixel_format = FORMAT_NAMES[args.format]
        payload = encode_payload(source, pixel_format, pillow)
        if args.raw:
            data = payload
        else:
            data = build_container(source, pixel_format, payload)

        if args.output is not None:
            output = args.output
        elif args.sample:
            output = Path("boot_image" + (".raw" if args.raw else ".aimg"))
        else:
            output = args.input.with_suffix(".raw" if args.raw else ".aimg")

        if args.input is not None and output.resolve() == args.input.resolve():
            raise BootImageError("refusing to overwrite the input image")
        if not output.parent.is_dir():
            raise BootImageError(
                "output directory does not exist: %s" % output.parent
            )
        if output.exists() and not args.force:
            raise BootImageError(
                "output file exists (use --force to overwrite): %s" % output
            )

        output.write_bytes(data)
    except BootImageError as exc:
        print("Error: %s" % exc, file=sys.stderr)
        return 1
    except OSError as exc:
        print("Error: %s" % exc, file=sys.stderr)
        return 1

    print("Wrote %s: %d bytes" % (output, len(data)))
    print("  image  : %dx%d" % (source.width, source.height))
    print(
        "  format : %s (%s)"
        % (args.format, "headerless raw" if args.raw else "AIMG v1 container")
    )
    if not args.raw:
        print(
            "  payload: %d bytes, crc32=0x%08x"
            % (len(payload), zlib.crc32(payload) & 0xFFFFFFFF)
        )
    print("  note   : preparation only; firmware does not consume this file yet")
    return 0


if __name__ == "__main__":
    sys.exit(main())

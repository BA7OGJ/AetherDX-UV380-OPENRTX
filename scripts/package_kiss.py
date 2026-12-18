#!/usr/bin/env python3
#
# SPDX-FileCopyrightText: Copyright 2026 OpenRTX Contributors
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
"""Package the AetherDX KISS host software into ZIP and tar.gz archives."""

import argparse
import datetime
import gzip
import io
import re
import sys
import tarfile
import zipfile
from pathlib import Path, PurePosixPath

REPO_ROOT = Path(__file__).resolve().parent.parent
ARCHIVE_PREFIX = "AetherDX-KISS-"
VERSION_PATTERN = re.compile(r"^[A-Za-z0-9._-]+$")

# Fixed metadata keeps repeated builds byte-for-byte stable.
FIXED_ZIP_DATE = (2026, 1, 1, 0, 0, 0)
FIXED_TAR_MTIME = int(
    datetime.datetime(2026, 1, 1, tzinfo=datetime.timezone.utc).timestamp())


class PackageError(Exception):
    """Raised when a source file or output operation is unusable."""


def parse_version(text):
    """Validate a version string for use in file and folder names."""
    if not VERSION_PATTERN.match(text):
        raise argparse.ArgumentTypeError(
            "version must match %s: %r" % (VERSION_PATTERN.pattern, text))
    return text


def build_readme(version):
    """Build the concise end-user README for the package."""
    return """# AetherDX KISS Host Software ({version})

Windows/Linux host tools for the AetherDX KISS TNC on the TYT MD-UV380.
`aprs_kiss_gui.py` is a Tkinter GUI; `aprs_kiss.py` is the command-line tool
and contains the pure-Python KISS/AX.25 helpers.

## Prerequisites

- Python 3.9 or newer
- pyserial (`requirements.txt`)
- Tkinter for the GUI (the CLI only needs pyserial)

## Windows quick start

```powershell
python -m pip install pyserial
python aprs_kiss_gui.py
```

Command line: `python aprs_kiss.py --help`.

## Linux quick start

```bash
sudo apt install python3-tk python3-serial
python3 aprs_kiss_gui.py
```

Optional udev rule, which grants the logged-in user access to the radio's USB
VCOM port and keeps ModemManager from probing it:

```bash
sudo cp 99-aetherdx-kiss.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

Replug the radio after installing the rule.

## Radio setup

1. Put the radio in FM mode on the APRS frequency.
2. Enable `APRS -> Settings -> KISS Port = On`.
3. Open the radio's USB VCOM port from the GUI or from `aprs_kiss.py`.

The KISS payload is a raw AX.25 frame without the FCS and is at most 314
bytes. Firmware and hardware support for the KISS TNC and the APRS module is
required; this package contains only the host software.

## Documentation

See `docs/APRS-KISS-TNC.md` for protocol and firmware details.

## License

GPL-3.0-or-later. See `LICENSE`.
""".format(version=version)


def collect_files(repo_root, version):
    """Read the package sources and generate the extra files."""
    sources = [
        ("aprs_kiss.py", repo_root / "scripts" / "aprs_kiss.py"),
        ("aprs_kiss_gui.py", repo_root / "scripts" / "aprs_kiss_gui.py"),
        ("99-aetherdx-kiss.rules",
         repo_root / "scripts" / "99-aetherdx-kiss.rules"),
        ("docs/APRS-KISS-TNC.md",
         repo_root / "docs" / "aetherdx" / "APRS-KISS与无DMR构建.md"),
        ("LICENSE", repo_root / "LICENSES" / "GPL-3.0-or-later.txt"),
    ]
    files = {}
    for arcname, source in sources:
        if not source.is_file():
            raise PackageError("required source file not found: %s" % source)
        files[arcname] = source.read_bytes()
    files["requirements.txt"] = b"pyserial>=3.5\n"
    files["README.md"] = build_readme(version).encode("utf-8")
    return files


def archive_directories(root, files):
    """List the directory entries needed below the archive root folder."""
    directories = {root + "/"}
    for arcname in files:
        parent = PurePosixPath(arcname).parent
        while str(parent) not in ("", "."):
            directories.add(root + "/" + str(parent) + "/")
            parent = parent.parent
    return sorted(directories)


def write_zip(path, root, files):
    """Write a deterministic ZIP archive with fixed timestamps and modes."""
    with zipfile.ZipFile(str(path), "w",
                         compression=zipfile.ZIP_DEFLATED,
                         compresslevel=9) as archive:
        for name in archive_directories(root, files):
            info = zipfile.ZipInfo(name, date_time=FIXED_ZIP_DATE)
            info.create_system = 3
            info.external_attr = (0o040755 << 16) | 0x10
            info.compress_type = zipfile.ZIP_STORED
            archive.writestr(info, b"")
        for arcname in sorted(files):
            info = zipfile.ZipInfo(root + "/" + arcname,
                                   date_time=FIXED_ZIP_DATE)
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            info.compress_type = zipfile.ZIP_DEFLATED
            archive.writestr(info, files[arcname])


def write_tar_gz(path, root, files):
    """Write a deterministic gzip-compressed tar archive."""
    with path.open("wb") as raw:
        # An empty gzip filename and mtime=0 keep the header deterministic.
        with gzip.GzipFile(filename="", mode="wb", fileobj=raw, mtime=0,
                           compresslevel=9) as gz:
            with tarfile.open(fileobj=gz, mode="w",
                              format=tarfile.USTAR_FORMAT) as archive:
                for name in archive_directories(root, files):
                    info = tarfile.TarInfo(name)
                    info.type = tarfile.DIRTYPE
                    info.mode = 0o755
                    info.uid = 0
                    info.gid = 0
                    info.uname = ""
                    info.gname = ""
                    info.mtime = FIXED_TAR_MTIME
                    archive.addfile(info)
                for arcname in sorted(files):
                    data = files[arcname]
                    info = tarfile.TarInfo(root + "/" + arcname)
                    info.type = tarfile.REGTYPE
                    info.mode = 0o644
                    info.size = len(data)
                    info.uid = 0
                    info.gid = 0
                    info.uname = ""
                    info.gname = ""
                    info.mtime = FIXED_TAR_MTIME
                    archive.addfile(info, io.BytesIO(data))


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Build the AetherDX KISS host software archives.")
    parser.add_argument("--version", default="dev", type=parse_version,
                        help="version placed in names and the README "
                             "(default: dev)")
    parser.add_argument("--output", default="dist",
                        help="output directory (default: dist)")
    args = parser.parse_args(argv)

    root = ARCHIVE_PREFIX + args.version
    output_dir = Path(args.output)

    try:
        files = collect_files(REPO_ROOT, args.version)
        output_dir.mkdir(parents=True, exist_ok=True)
        zip_path = output_dir / (root + ".zip")
        tar_path = output_dir / (root + ".tar.gz")
        write_zip(zip_path, root, files)
        write_tar_gz(tar_path, root, files)
    except (PackageError, OSError) as exc:
        print("error: %s" % exc, file=sys.stderr)
        return 1

    print("Created: %s" % zip_path)
    print("Created: %s" % tar_path)
    print("Included files:")
    for arcname in sorted(files):
        print("  %s/%s" % (root, arcname))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

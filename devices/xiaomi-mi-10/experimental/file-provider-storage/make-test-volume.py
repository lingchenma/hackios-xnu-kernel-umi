#!/usr/bin/env python3
"""Create the disposable Mi 10 APFS fixture and verify the native macOS control."""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import struct
import subprocess
import tempfile

MARKER = b"umi-fp-apfs-independent-v1\n"
SAMPLE = b"download contents after remount\n"
BLOCK_SIZE = 4096
SIZE = 8 * 1024 * 1024


def hdiutil(*args):
    subprocess.run(["hdiutil", *args], check=True, stdout=subprocess.DEVNULL)


def verify_macos_copy(image, work):
    control = work / "control.dmg"
    shutil.copyfile(image, control)
    mount = work / "mount"
    mount.mkdir()
    hdiutil("attach", "-nobrowse", "-readwrite", "-mountpoint", mount, control)
    try:
        if (mount / "fixture-id").read_bytes() != MARKER:
            raise ValueError("unexpected marker on the control volume")
        downloads = mount / "Downloads"
        downloads.mkdir()
        tmp = downloads / "sample.tmp"
        with tmp.open("xb") as sample:
            sample.write(SAMPLE)
            sample.flush()
            os.fsync(sample.fileno())
        tmp.rename(downloads / "sample.txt")
    finally:
        hdiutil("detach", mount)
    hdiutil("attach", "-nobrowse", "-readonly", "-mountpoint", mount, control)
    try:
        if tmp.exists() or (downloads / "sample.txt").read_bytes() != SAMPLE:
            raise ValueError("renamed file failed readback on the control volume")
    finally:
        hdiutil("detach", mount)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="new output image on the Mac")
    output = parser.parse_args().output.resolve()
    with tempfile.TemporaryDirectory(dir=output.parent) as tmp:
        work = Path(tmp)
        seed = work / "seed"
        seed.mkdir()
        marker = seed / "fixture-id"
        marker.write_bytes(MARKER)
        marker.chmod(0o644)
        image = work / "fixture.dmg"
        hdiutil("create", "-size", str(SIZE // (1024 * 1024)) + "m", "-fs", "APFS",
                "-volname", "UMIFilesTest", "-layout", "NONE", "-srcfolder", seed,
                "-format", "UDRW", image)
        data = image.read_bytes()
        if (len(data) != SIZE or data[32:36] != b"NXSB" or
                struct.unpack_from("<IQ", data, 36) != (BLOCK_SIZE, SIZE // BLOCK_SIZE)):
            raise ValueError("expected a single raw 8 MiB APFS container")
        verify_macos_copy(image, work)
        # A hard link publishes the original all at once and refuses an existing destination.
        os.link(image, output)
        print(f"macOS control passed. Seed image SHA-256 {hashlib.sha256(data).hexdigest()}")


if __name__ == "__main__":
    main()

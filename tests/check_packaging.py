#!/usr/bin/env python3
"""Check that the .3dsx is repacked when a file in romfs/ changes.

devkitARM is replaced by a one-rule stub, so no console toolchain is needed and
the packing itself is not covered.
"""
import os
import subprocess
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OLD, MIDDLE, NEW = 1_000_000_000, 1_100_000_000, 1_200_000_000

failures = 0


def check(name, passed):
    global failures
    print(("ok   " if passed else "FAIL ") + "packaging: " + name)
    failures += not passed


def write(path, text, when=None):
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text)
    if when:
        os.utime(path, (when, when))


with tempfile.TemporaryDirectory() as scratch:
    top = Path(scratch).resolve()
    write(top / "arm/3ds_rules", "%.3dsx: %.elf\n\t@echo packed > $@\n")
    (top / "build").mkdir()
    package = top / "indigo.3dsx"
    env = {k: v for k, v in os.environ.items()
           if k not in ("MAKEFLAGS", "MFLAGS", "MAKELEVEL", "TOPDIR")}

    def repack(content_time):
        write(top / "indigo.elf", "", OLD)
        write(package, "stale\n", MIDDLE)
        write(top / "romfs/cacert.pem", "bundle\n", content_time)
        result = subprocess.run(
            ["make", "-C", str(top / "build"), "-f", str(ROOT / "Makefile"),
             f"DEVKITARM={top}/arm", f"TOPDIR={top}", f"OUTPUT={top}/indigo",
             "OFILES=", "NO_SMDH=1", str(package)],
            env=env, capture_output=True, text=True)
        if result.returncode != 0:
            print(result.stderr)
            return None
        return package.read_text()

    check("a newer file in romfs/ repacks the .3dsx", repack(NEW) == "packed\n")
    check("an older one leaves it alone", repack(OLD) == "stale\n")

raise SystemExit(1 if failures else 0)

#!/usr/bin/env python3
"""Check each Mach-O slice against the advertised minimum macOS version."""

import re
import subprocess
import sys


def minimum_versions(metadata):
    # otool uses `minos` for LC_BUILD_VERSION, `version` for the older
    # LC_VERSION_MIN_MACOSX. Do not confuse these with dylib versions or SDKs.
    versions = []
    for block in re.split(r"Load command \d+", metadata):
        if not re.search(r"cmd LC_(?:BUILD_VERSION|VERSION_MIN_MACOSX)\b", block):
            continue
        match = re.search(r"^\s*(?:minos|version)\s+([0-9.]+)\s*$", block, re.M)
        if match:
            versions.append(tuple(int(part) for part in match[1].split(".")))
    return versions


def main():
    binary = sys.argv[1]
    for architecture, maximum in (("x86_64", (10, 15, 0)), ("arm64", (11, 0, 0))):
        metadata = subprocess.check_output(
            ["otool", "-arch", architecture, "-l", binary], text=True)
        versions = minimum_versions(metadata)
        if len(versions) != 1:
            raise SystemExit(f"Missing or ambiguous deployment target: {architecture}: {binary}")
        version = versions[0]
        padded = version + (0,) * max(0, 3 - len(version))
        if padded > maximum:
            raise SystemExit(f"Deployment target too new: {architecture}: {version}: {binary}")
        print(f"Deployment target OK: {architecture}: {version}: {binary}")


if __name__ == "__main__":
    main()

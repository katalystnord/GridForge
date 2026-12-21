#!/usr/bin/env python3
"""Does the CMake in use still carry the NSIS template ours follows?

cmake/nsis/NSIS.template.in is CMake's template for CPack's NSIS
installer with GridForge's changes (the all users or just me page), and
CPack takes it in place of its own. Its header names the sha256 of the
CMake template it follows. When the CMake that runs carries a different
one, CMake changed its template (18 times from 2019 to 2026, mostly
small fixes): this says so, as a warning in GitHub's annotations, and
which CMake it is, so the change can be brought into our copy. It never
fails the build: our copy still works, only without the change.

    tools/check-nsis-template.py [CMAKE]

CMAKE is the cmake program (default: the one on PATH); its template is
found beside it, in ../share/cmake-*/Modules/Internal/CPack.
"""

import hashlib
import pathlib
import re
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
OURS = ROOT / "cmake" / "nsis" / "NSIS.template.in"


def normalized_sha256(path: pathlib.Path) -> str:
    """The file's sha256 as UTF-8 without the BOM and with LF line ends."""
    data = path.read_bytes().removeprefix(b"\xef\xbb\xbf").replace(b"\r\n", b"\n")
    return hashlib.sha256(data).hexdigest()


def warn(message: str) -> None:
    # A workflow command: GitHub shows it on the run's summary page.
    print(f"::warning title=CMake's NSIS template is not the one ours follows::{message}")


def main() -> int:
    cmake = shutil.which(sys.argv[1] if len(sys.argv) > 1 else "cmake")
    if not cmake:
        warn("no cmake found to compare its NSIS template with ours")
        return 0
    version = subprocess.run([cmake, "--version"], capture_output=True, text=True).stdout.split("\n")[0]
    share = pathlib.Path(cmake).resolve().parent.parent / "share"
    found = sorted(share.glob("cmake-*/Modules/Internal/CPack/NSIS.template.in"))
    match = re.search(r"upstream-sha256: ([0-9a-f]{64})", OURS.read_text(encoding="utf-8-sig"))
    if not match:
        warn(f"{OURS.relative_to(ROOT)} names no upstream-sha256")
        return 0
    if len(found) != 1:
        warn(f"{version}: its NSIS template is not found under {share}")
        return 0
    theirs = normalized_sha256(found[0])
    if theirs != match.group(1):
        warn(f"{version} carries an NSIS template other than the one "
             f"{OURS.relative_to(ROOT)} follows (sha256 {theirs}): bring its changes "
             f"(git log Modules/Internal/CPack/NSIS.template.in in CMake) into our copy")
        return 0
    print(f"ok: {version} carries the NSIS template ours follows")
    return 0


if __name__ == "__main__":
    sys.exit(main())

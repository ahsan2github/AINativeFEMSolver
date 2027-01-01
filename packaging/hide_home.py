"""Blanks the Windows user name in the DLLs of <folder>: vcpkg's libraries contain the path they were built in, for messages and debuggers.

    python hide_home.py <folder>

The name is replaced by as many underscores, so nothing in the file moves. Called by cmake/package.cmake.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path


def main() -> None:
    home = Path.home()
    before, name = re.escape(str(home.parent)).replace(r"\\", r"[\\/]"), re.escape(home.name)
    pattern = re.compile(rf"({before}[\\/]){name}(?=[\\/])".encode(), re.IGNORECASE)
    changed = 0
    for file in Path(sys.argv[1]).rglob("*"):
        if file.suffix.lower() not in (".dll", ".exe", ".pyd"):
            continue
        data = file.read_bytes()
        clean = pattern.sub(lambda match: match[1] + b"_" * len(home.name.encode()), data)
        if clean != data:
            file.write_bytes(clean)
            changed += 1
    print(f"User name removed from {changed} files")


if __name__ == "__main__":
    main()

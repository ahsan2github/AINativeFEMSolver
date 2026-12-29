"""Log files of the solver process, for finding problems. Off unless the variable FEM3D_LOG_DIR names a folder.

The workbench sets it when it is started with --debug. All modules log to the logger "fem3d". While logging is off, Python
still writes its warnings and errors to stderr, and the workbench shows the last line if the process ends.
"""
from __future__ import annotations

import faulthandler
import logging
import logging.handlers
import os
import sys
from pathlib import Path

VARIABLE = "FEM3D_LOG_DIR"
_FORMAT = "%(asctime)s %(process)d %(threadName)s %(levelname)s %(message)s"
_crash_file = None                       # must stay open for faulthandler


def start() -> None:
    """Write solver.log, and solver_crash.log for crashes in C++ code, which Python cannot log."""
    global _crash_file
    if not (folder := os.environ.get(VARIABLE)):
        return
    log = logging.getLogger("fem3d")
    try:
        Path(folder).mkdir(parents=True, exist_ok=True)
        file = logging.handlers.RotatingFileHandler(Path(folder) / "solver.log", maxBytes=5_000_000, backupCount=2, encoding="utf-8")
        _crash_file = open(Path(folder) / "solver_crash.log", "a", encoding="utf-8")
    except OSError as error:             # the solver works without a log
        log.warning("no log: %s", error)
        return
    file.setFormatter(logging.Formatter(_FORMAT))
    console = logging.StreamHandler(sys.stderr)
    console.setLevel(logging.WARNING)
    log.addHandler(file)
    log.addHandler(console)
    log.setLevel(logging.DEBUG)
    faulthandler.enable(_crash_file)

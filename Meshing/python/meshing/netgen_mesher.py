"""Netgen backend. Netgen runs in a separate Python process (netgen_worker.py): a crash or an endless meshing run
cannot take the agent down."""
from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
import tempfile
import threading
import time
from dataclasses import asdict
from pathlib import Path

from .mesher import Mesher, MesherError, MeshOptions
from .msh_convert import convert_msh
from .part import Part

_WORKER = Path(__file__).with_name("netgen_worker.py")
# (factor for the element sizes, smallest size = size / this). Where elements are much larger than the walls, Netgen fails or
# crashes with the first pair. A smaller minimum helps, then smaller elements; both cost more elements, so they come later.
_ATTEMPTS = ((1, 5), (1, 20), (1, 100), (0.5, 20), (0.25, 20), (0.125, 20), (0.0625, 20))


class _Failed(MesherError):
    """Netgen failed or crashed; other sizes may work."""


class NetgenMesher(Mesher):
    name = "netgen"

    def __init__(self, python: str = sys.executable, timeout: float = 300):
        self._python = python
        self._timeout = timeout

    @staticmethod
    def available() -> bool:
        return importlib.util.find_spec("netgen") is not None

    def generate(self, part: Part, options: MeshOptions, output: str) -> None:
        job = {"task": "mesh", "path": part.path, "name": part.name, "options": asdict(options), "output": output}
        deadline = time.monotonic() + self._timeout
        first = None
        for attempt in _ATTEMPTS:
            try:
                return self._work({**job, "attempt": attempt}, self.cancelled, deadline)
            except _Failed as error:
                first = first or error
            except MesherError:
                if first is None or (self.cancelled is not None and self.cancelled.is_set()) or time.monotonic() >= deadline:
                    raise
                break                            # a later attempt had too many nodes: report why the first one failed
        raise first

    def write_shape(self, part: Part, path: str) -> None:
        self._work({"task": "shape", "path": part.path, "name": part.name, "output": path})

    def convert(self, path: str, scale: float, output: str) -> None:
        convert_msh(path, scale, output)         # only rewrites text: needs no Netgen and no process

    def _work(self, job: dict, cancelled: threading.Event | None = None, deadline: float | None = None) -> None:
        """Run one job in the worker process; it writes job["output"]."""
        with tempfile.TemporaryDirectory(prefix="fem3d_job_") as tmp:
            reply_file, job_file = (Path(tmp) / name for name in ("reply.json", "job.json"))
            job_file.write_text(json.dumps({**job, "reply": str(reply_file)}), encoding="utf-8")
            process = subprocess.Popen([self._python, str(_WORKER), str(job_file)], stdin=subprocess.DEVNULL,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
            stdout, stderr = self._wait(process, cancelled, deadline or time.monotonic() + self._timeout)
            if not reply_file.exists():      # crashed
                tail = (stderr or stdout).strip().splitlines()[-3:]
                raise _Failed(f"Netgen stopped unexpectedly (exit code {process.returncode}). Try another element_size. "
                              + " | ".join(tail))
            reply = json.loads(reply_file.read_text(encoding="utf-8"))
            if not reply["ok"]:
                raise (_Failed if reply.get("retry") else MesherError)(reply["error"])

    def _wait(self, process: subprocess.Popen, cancelled: threading.Event | None, deadline: float) -> tuple[str, str]:
        """Its output, once it has ended by itself."""
        try:
            while True:
                try:
                    return process.communicate(timeout=min(0.1, self._timeout))
                except subprocess.TimeoutExpired:
                    if cancelled is not None and cancelled.is_set():
                        raise MesherError("cancelled by the user") from None
                    if time.monotonic() >= deadline:
                        raise MesherError(f"meshing took longer than {self._timeout:.0f} s; use a larger element_size") from None
        finally:
            if process.poll() is None:
                process.kill()
                process.communicate()

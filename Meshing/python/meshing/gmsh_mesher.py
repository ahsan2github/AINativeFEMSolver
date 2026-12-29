"""Gmsh backend. Gmsh runs in a separate Python process (gmsh_worker.py): a crash or an endless meshing run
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
from .part import Part

_WORKER = Path(__file__).with_name("gmsh_worker.py")


class GmshMesher(Mesher):
    name = "gmsh"

    def __init__(self, python: str = sys.executable, timeout: float = 300):
        self._python = python
        self._timeout = timeout

    @staticmethod
    def available() -> bool:
        return importlib.util.find_spec("gmsh") is not None

    def generate(self, part: Part, options: MeshOptions, output: str) -> None:
        self._work({"task": "mesh", "operations": self._operations(part), "options": asdict(options), "output": output},
                   self.cancelled)

    def write_shape(self, part: Part, path: str) -> None:
        self._work({"task": "shape", "operations": self._operations(part), "output": path})

    def convert(self, path: str, scale: float, output: str) -> None:
        self._work({"task": "convert", "path": str(Path(path).resolve()), "scale": scale, "output": output}, self.cancelled)

    @staticmethod
    def _operations(part: Part) -> list[dict]:
        return [{"kind": op.kind, "name": op.name, "type": type(op.shape).__name__, **asdict(op.shape)}
                for op in part.operations]

    def _work(self, job: dict, cancelled: threading.Event | None = None) -> None:
        """Run one job in the worker process; it writes job["output"]."""
        with tempfile.TemporaryDirectory(prefix="fem3d_job_") as tmp:
            reply_file, job_file = (Path(tmp) / name for name in ("reply.json", "job.json"))
            job_file.write_text(json.dumps({**job, "reply": str(reply_file)}), encoding="utf-8")
            process = subprocess.Popen([self._python, str(_WORKER), str(job_file)], stdin=subprocess.DEVNULL,
                                       stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, errors="replace")
            stdout, stderr = self._wait(process, cancelled)
            if not reply_file.exists():      # crashed
                tail = (stderr or stdout).strip().splitlines()[-3:]
                raise MesherError("Gmsh stopped unexpectedly: " + (" | ".join(tail) or f"exit code {process.returncode}"))
            reply = json.loads(reply_file.read_text(encoding="utf-8"))
            if not reply["ok"]:
                raise MesherError(reply["error"])

    def _wait(self, process: subprocess.Popen, cancelled: threading.Event | None) -> tuple[str, str]:
        """Its output, once it has ended by itself."""
        deadline = time.monotonic() + self._timeout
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

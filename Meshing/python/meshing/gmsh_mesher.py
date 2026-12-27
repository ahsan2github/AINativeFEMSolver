"""Gmsh backend. Gmsh runs in a separate Python process (gmsh_worker.py): a crash or an endless meshing run
cannot take the agent down."""
from __future__ import annotations

import importlib.util
import json
import subprocess
import sys
import tempfile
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
        self._work({"task": "mesh", "operations": self._operations(part), "options": asdict(options), "output": output})

    def write_shape(self, part: Part, path: str) -> None:
        self._work({"task": "shape", "operations": self._operations(part), "output": path})

    def convert(self, path: str, scale: float, output: str) -> None:
        self._work({"task": "convert", "path": str(Path(path).resolve()), "scale": scale, "output": output})

    @staticmethod
    def _operations(part: Part) -> list[dict]:
        return [{"kind": op.kind, "name": op.name, "type": type(op.shape).__name__, **asdict(op.shape)}
                for op in part.operations]

    def _work(self, job: dict) -> None:
        """Run one job in the worker process; it writes job["output"]."""
        with tempfile.TemporaryDirectory(prefix="fem3d_job_") as tmp:
            reply_file, job_file = (Path(tmp) / name for name in ("reply.json", "job.json"))
            job_file.write_text(json.dumps({**job, "reply": str(reply_file)}), encoding="utf-8")
            try:
                process = subprocess.run([self._python, str(_WORKER), str(job_file)], capture_output=True, text=True,
                                   errors="replace", timeout=self._timeout, stdin=subprocess.DEVNULL)
            except subprocess.TimeoutExpired:
                raise MesherError(f"meshing took longer than {self._timeout:.0f} s; use a larger element_size") from None
            if not reply_file.exists():      # crashed
                tail = (process.stderr or process.stdout).strip().splitlines()[-3:]
                raise MesherError("Gmsh stopped unexpectedly: " + (" | ".join(tail) or f"exit code {process.returncode}"))
            reply = json.loads(reply_file.read_text(encoding="utf-8"))
            if not reply["ok"]:
                raise MesherError(reply["error"])

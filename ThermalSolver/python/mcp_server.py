"""MCP server for the FEM3D thermal solver (stdio transport, standard library only).

    python python/mcp_server.py            # normally started by an MCP client, not by hand

Every tool in schemas/api.json becomes an MCP tool; ToolRunner validates and executes it. The server speaks the
current protocol revision (2026-07-28: no handshake, metadata on every request) and also answers the 'initialize'
handshake of older clients.

The solver is stateful but MCP is not: a connection is not a session. So a client first calls new_model, and passes
the model_id it gets back to every other tool. Each model has its own ToolRunner (its own Session and part).

Threads: the main thread reads stdin and answers everything except tools/call, which a single worker thread runs in
order. So the server still answers while a long solve runs, and a queued call can be cancelled. A solve that has
already started cannot be interrupted; its reply is dropped.
"""
from __future__ import annotations

import copy
import json
import os
import queue
import shutil
import sys
import tempfile
import threading
import traceback
import uuid
from pathlib import Path
from typing import Any, Callable, TextIO

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import ToolRunner  # noqa: E402

MODERN = ["2026-07-28"]
LEGACY = ["2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"]
META = "io.modelcontextprotocol/"
MAX_MODELS = 16

PARSE_ERROR, INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, INTERNAL_ERROR = -32700, -32600, -32601, -32602, -32603
UNSUPPORTED_VERSION = -32022

_MODEL_ID = {"type": "string", "description": "Which model to work on: the model_id returned by new_model."}
_READ_ONLY = {"list_materials", "describe_model", "query_temperature", "query_heat_flow", "query_energy_balance"}


class RpcError(Exception):
    def __init__(self, code: int, message: str, data: Any = None):
        super().__init__(message)
        self.body = {"code": code, "message": message}
        if data is not None:
            self.body["data"] = data


class SolverTools:
    """The models and the tools that act on them. Knows nothing about JSON-RPC."""

    def __init__(self, make_runner: Callable[[], ToolRunner] = ToolRunner):
        self._make_runner = make_runner
        self._models: dict[str, ToolRunner] = {}
        self._tables: dict[str, dict[str, tuple[float, float]]] = {}   # model_id -> material -> range of its table, K
        self._template = make_runner()          # supplies the schema; also makes a broken build fail at start-up
        self.info = {"name": self._template.schema["name"], "version": self._template.schema["version"]}
        self.instructions = self._template.system_prompt()
        self._changes_geometry = {function["name"] for function in self._template.schema["functions"] if function["group"] == "geometry"}
        self._changes_geometry -= {"generate_mesh"}      # meshing a part does not change its shape
        self._revision: dict[str, int] = {}     # model_id -> how often its geometry was changed
        self._folder: Path | None = None        # for exported geometry
        self.definitions = self._define()

    def close(self) -> None:
        if self._folder is not None:
            shutil.rmtree(self._folder, ignore_errors=True)

    def _define(self) -> list[dict]:
        """The tool list. It never depends on the state of a model: MCP forbids that."""
        tools = [
            {"name": "new_model",
             "description": "Create an empty model and return its model_id. Call this first; every other tool needs "
                            "the model_id.",
             "inputSchema": {"type": "object", "properties": {}, "additionalProperties": False}},
            {"name": "delete_model", "description": "Delete a model and free its memory.",
             "inputSchema": {"type": "object", "properties": {"model_id": _MODEL_ID}, "required": ["model_id"]},
             "annotations": {"destructiveHint": True}},
            {"name": "export_geometry",
             "description": "For a program that draws the model, not for an assistant: writes the current geometry to a "
                            "temporary file in mm and returns its path (.brep: a part made of solids; .obj: the outer "
                            "surface of a voxel grid or a loaded mesh; null: nothing to show) and a revision. The file "
                            "is valid until the next export. With known_revision equal to the current revision nothing "
                            "is written and only the revision is returned.",
             "inputSchema": {"type": "object", "properties": {"model_id": _MODEL_ID, "known_revision": {"type": "integer"}},
                             "required": ["model_id"]},
             "annotations": {"readOnlyHint": True, "openWorldHint": False}},
        ]
        for tool in self._template.tools(with_surface_enums=False):
            function = tool["function"]
            schema = copy.deepcopy(function["parameters"])
            schema["properties"] = {"model_id": _MODEL_ID, **schema.get("properties", {})}
            schema["required"] = ["model_id", *schema.get("required", [])]
            tools.append({"name": function["name"], "description": function["description"], "inputSchema": schema,
                          "annotations": {"readOnlyHint": function["name"] in _READ_ONLY, "openWorldHint": False}})
        return tools

    def has(self, name: str) -> bool:
        return any(tool["name"] == name for tool in self.definitions)

    def call(self, name: str, arguments: dict) -> tuple[bool, dict]:
        """(ok, result or {"error": message})."""
        arguments = dict(arguments)
        if name == "new_model":
            if arguments:
                return False, {"error": "new_model takes no arguments"}
            if len(self._models) >= MAX_MODELS:
                return False, {"error": f"there are already {MAX_MODELS} models; call delete_model first"}
            model_id = "model_" + uuid.uuid4().hex[:8]
            self._models[model_id] = self._make_runner()
            return True, {"model_id": model_id}
        model_id = arguments.pop("model_id", None)
        if model_id not in self._models:
            return False, {"error": f"unknown model_id {model_id!r}; call new_model to get one"}
        if name == "delete_model":
            del self._models[model_id]
            self._tables.pop(model_id, None)
            self._revision.pop(model_id, None)
            return True, {"deleted": model_id}
        if name == "export_geometry":
            return self._export_geometry(model_id, arguments.get("known_revision"))
        if name in self._changes_geometry:      # also if it fails: it may have changed something before that
            self._revision[model_id] = self._revision.get(model_id, 0) + 1
        reply = self._models[model_id].call(name, arguments)
        if not reply["ok"]:
            return False, {"error": reply["error"]}
        result = reply["result"]
        result = result if isinstance(result, dict) else {"value": result}
        self._check_tables(model_id, name, arguments, result)
        return True, result

    def _export_geometry(self, model_id: str, known: int | None) -> tuple[bool, dict]:
        revision = self._revision.get(model_id, 0)
        if known == revision:
            return True, {"revision": revision}
        if self._folder is None:
            self._folder = Path(tempfile.mkdtemp(prefix="fem3d_view_"))
        for old in self._folder.glob(model_id + "_*"):
            try:
                old.unlink()
            except OSError:                     # still open in the viewer; close() removes it
                pass
        try:
            path = self._models[model_id].part.write_geometry(self._folder / f"{model_id}_{revision}")
        except (ValueError, RuntimeError) as error:
            return False, {"error": str(error)}
        return True, {"revision": revision, "path": path.as_posix() if path else None}

    def _check_tables(self, model_id: str, name: str, arguments: dict, result: dict) -> None:
        """Warn when a solve leaves the range of a material table: the solver silently holds the end value there."""
        tables = self._tables.setdefault(model_id, {})
        whole_part = not any(key in arguments for key in ("region_min", "region_max", "solid"))
        if name in ("create_voxel_grid", "create_part", "import_cad") or (name in ("set_material", "set_material_table", "assign_material") and whole_part):
            tables.clear()                      # new geometry, or a material that replaces all others
        if name == "set_material_table":
            tables[arguments["name"]] = (min(arguments["temperatures"]), max(arguments["temperatures"]))
        elif name in ("set_material", "assign_material"):
            tables.pop(arguments.get("name"), None)
        elif name in ("solve_steady", "solve_transient"):
            low, high = result.get("min_temperature"), result.get("max_temperature")
            if low is None or high is None:
                return
            for material, (first, last) in tables.items():
                if low < first - 0.5 or high > last + 0.5:
                    result.setdefault("warnings", []).append(
                        f"temperatures reach {low:g} to {high:g} K but the table of material '{material}' only covers "
                        f"{first:g} to {last:g} K; its end values were used beyond that, so the result may be wrong. "
                        "If the user gave a linear law, use set_material with its temperature coefficients.")


class McpServer:
    """JSON-RPC over two text streams."""

    def __init__(self, tools: SolverTools, reader: TextIO, writer: TextIO):
        self.tools = tools
        self._in, self._out = reader, writer
        self._write_lock = threading.Lock()
        self._jobs: queue.Queue = queue.Queue()
        self._cancelled: set = set()
        self._pending: set = set()
        self._state_lock = threading.Lock()
        self._legacy = False                    # True after an 'initialize' request

    def serve(self) -> None:
        worker = threading.Thread(target=self._work, daemon=True)
        worker.start()
        for line in self._in:
            if line.strip():
                self._receive(line)
        # stdin closed: the client is gone, so do not wait for a running solve.

    # ---------------------------------------------------------------- messages
    def _send(self, message: dict) -> None:
        text = json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False, allow_nan=False)
        with self._write_lock:
            self._out.write(text + "\n")
            self._out.flush()

    def _receive(self, line: str) -> None:
        try:
            msg = json.loads(line)
        except json.JSONDecodeError as error:
            self._send({"id": None, "error": {"code": PARSE_ERROR, "message": f"not valid JSON: {error}"}})
            return
        if not isinstance(msg, dict) or not isinstance(msg.get("method"), str):
            if isinstance(msg, dict) and ("result" in msg or "error" in msg):
                return                          # a response; this server never sends requests
            self._send({"id": msg.get("id") if isinstance(msg, dict) else None,
                        "error": {"code": INVALID_REQUEST, "message": "not a JSON-RPC request"}})
            return
        params = msg.get("params") or {}
        if "id" not in msg:
            self._notification(msg["method"], params)
            return
        try:
            result = self._request(msg["id"], msg["method"], params)
        except RpcError as error:
            self._send({"id": msg["id"], "error": error.body})
        else:
            if result is not None:              # None: the worker thread will answer
                self._reply(msg["id"], result)

    def _reply(self, request_id, result: dict) -> None:
        if not self._legacy:
            result = {"resultType": "complete", **result}
        self._send({"id": request_id, "result": result})

    def _notification(self, method: str, params: dict) -> None:
        if method == "notifications/cancelled":
            with self._state_lock:
                if params.get("requestId") in self._pending:
                    self._cancelled.add(params["requestId"])

    # ---------------------------------------------------------------- requests
    def _request(self, request_id, method: str, params: dict) -> dict | None:
        if not isinstance(params, dict):
            raise RpcError(INVALID_PARAMS, "params must be an object")
        if method == "initialize":
            return self._initialize(params)
        if method == "ping":
            return {}
        self._check_version(params)
        if method == "server/discover":
            return {"supportedVersions": MODERN, "capabilities": {"tools": {}},
                    "instructions": self.tools.instructions, "ttlMs": 3_600_000, "cacheScope": "public",
                    "_meta": {META + "serverInfo": self.tools.info}}
        if method == "tools/list":
            result = {"tools": self.tools.definitions}
            return result if self._legacy else {**result, "ttlMs": 3_600_000, "cacheScope": "public"}
        if method == "tools/call":
            name, arguments = params.get("name"), params.get("arguments") or {}
            if not isinstance(name, str) or not self.tools.has(name):
                raise RpcError(INVALID_PARAMS, f"unknown tool: {name}")
            if not isinstance(arguments, dict):
                raise RpcError(INVALID_PARAMS, "arguments must be an object")
            with self._state_lock:
                self._pending.add(request_id)
            self._jobs.put((request_id, name, arguments))
            return None
        raise RpcError(METHOD_NOT_FOUND, f"method not found: {method}")

    def _initialize(self, params: dict) -> dict:
        self._legacy = True
        wanted = params.get("protocolVersion")
        return {"protocolVersion": wanted if wanted in LEGACY else LEGACY[0], "capabilities": {"tools": {}},
                "serverInfo": self.tools.info, "instructions": self.tools.instructions}

    def _check_version(self, params: dict) -> None:
        version = (params.get("_meta") or {}).get(META + "protocolVersion")
        if version is None:
            if self._legacy:
                return
            raise RpcError(INVALID_PARAMS, f"_meta must carry {META}protocolVersion (supported: {', '.join(MODERN)}), "
                                           "or open with 'initialize'")
        if version not in MODERN:
            raise RpcError(UNSUPPORTED_VERSION, "Unsupported protocol version",
                           {"supported": MODERN, "requested": version})

    # ---------------------------------------------------------------- the worker thread
    def _work(self) -> None:
        while True:
            request_id, name, arguments = self._jobs.get()
            with self._state_lock:
                skip = request_id in self._cancelled
            result = error = None
            if not skip:
                try:
                    ok, body = self.tools.call(name, arguments)
                    result = {"content": [{"type": "text", "text": body["error"] if not ok
                                           else json.dumps(body, ensure_ascii=False)}], "isError": not ok}
                    if ok:
                        result["structuredContent"] = body
                except Exception as exception:                                           # a bug, not a bad argument
                    traceback.print_exc(file=sys.stderr)
                    error = {"code": INTERNAL_ERROR, "message": f"{type(exception).__name__}: {exception}"}
            with self._state_lock:
                self._pending.discard(request_id)
                skip = request_id in self._cancelled
                self._cancelled.discard(request_id)
            if skip:
                continue
            if error:
                self._send({"id": request_id, "error": error})
            else:
                self._reply(request_id, result)


def _private_stdout() -> TextIO:
    """Keep stdout for MCP messages only: anything else that prints (C++ code included) goes to stderr."""
    out = os.fdopen(os.dup(1), "w", encoding="utf-8", newline="\n")
    os.dup2(2, 1)
    sys.stdout = sys.stderr
    return out


def main() -> int:
    writer = _private_stdout()
    reader = open(0, encoding="utf-8", closefd=False)
    try:
        tools = SolverTools()
    except (ImportError, ValueError, OSError) as error:
        print(f"fem3d MCP server cannot start: {error}", file=sys.stderr)
        return 1
    print("fem3d MCP server ready", file=sys.stderr, flush=True)
    McpServer(tools, reader, writer).serve()
    writer.flush()
    tools.close()
    os._exit(0)                                 # a solve still running in the worker must not keep the process alive


if __name__ == "__main__":
    sys.exit(main())

"""MCP server for the FEMi3D thermal solver, for assistants other than the workbench (stdio transport, standard library only).

    python python/mcp_server.py            # normally started by an MCP client, not by hand

Every tool in schemas/api.json becomes an MCP tool; ToolRunner validates and executes it. One server process holds one
model; a client that wants two models starts two servers. The server speaks the current protocol revision (2026-07-28: no
handshake, metadata on every request) and also answers the 'initialize' handshake of older clients.

The main thread reads and answers everything except tools/call, which one worker thread runs in order. So a client can
cancel a running solve.
"""
from __future__ import annotations

import json
import os
import queue
import sys
import threading
import traceback
from pathlib import Path
from typing import Any, TextIO

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import READ_ONLY, ToolRunner  # noqa: E402
from server import private_stdout  # noqa: E402

MODERN = ["2026-07-28"]
LEGACY = ["2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"]
META = "io.modelcontextprotocol/"
PARSE_ERROR, INVALID_REQUEST, METHOD_NOT_FOUND, INVALID_PARAMS, INTERNAL_ERROR = -32700, -32600, -32601, -32602, -32603
UNSUPPORTED_VERSION = -32022


class RpcError(Exception):
    def __init__(self, code: int, message: str, data: Any = None):
        super().__init__(message)
        self.body = {"code": code, "message": message, **({"data": data} if data is not None else {})}


class McpServer:
    """JSON-RPC over two text streams."""

    def __init__(self, runner: ToolRunner, reader: TextIO, writer: TextIO):
        self._runner = runner
        self._in, self._out = reader, writer
        self._write_lock = threading.Lock()
        self._jobs: queue.Queue = queue.Queue()
        self._stops: dict[Any, threading.Event] = {}      # by request id, until the tool has ended
        self._legacy = False                              # True after an 'initialize' request
        self._info = {"name": runner.schema["name"], "version": runner.schema["version"]}
        # MCP forbids a tool list that depends on the model, so it has no names of surfaces.
        self._tools = [{"name": tool["function"]["name"], "description": tool["function"]["description"],
                        "inputSchema": tool["function"]["parameters"],
                        "annotations": {"readOnlyHint": tool["function"]["name"] in READ_ONLY, "openWorldHint": False}}
                       for tool in runner.tools(with_surface_enums=False)]

    def serve(self) -> None:
        threading.Thread(target=self._work, daemon=True).start()
        for line in self._in:
            if line.strip():
                self._receive(line)

    def _send(self, message: dict) -> None:
        text = json.dumps({"jsonrpc": "2.0", **message}, ensure_ascii=False, allow_nan=False)
        with self._write_lock:
            self._out.write(text + "\n")
            self._out.flush()

    def _reply(self, request_id, result: dict) -> None:
        self._send({"id": request_id, "result": result if self._legacy else {"resultType": "complete", **result}})

    def _receive(self, line: str) -> None:
        try:
            message = json.loads(line)
        except json.JSONDecodeError as error:
            self._send({"id": None, "error": {"code": PARSE_ERROR, "message": f"not valid JSON: {error}"}})
            return
        if not isinstance(message, dict) or not isinstance(message.get("method"), str):
            if not (isinstance(message, dict) and ("result" in message or "error" in message)):      # a response: ignored
                self._send({"id": message.get("id") if isinstance(message, dict) else None,
                            "error": {"code": INVALID_REQUEST, "message": "not a JSON-RPC request"}})
            return
        params = message.get("params") or {}
        if "id" not in message:
            if message["method"] == "notifications/cancelled" and (stop := self._stops.get(params.get("requestId"))):
                self._runner.cancel(stop)
            return
        try:
            result = self._request(message["id"], message["method"], params)
        except RpcError as error:
            self._send({"id": message["id"], "error": error.body})
        else:
            if result is not None:                        # None: the worker thread will answer
                self._reply(message["id"], result)

    def _request(self, request_id, method: str, params: dict) -> dict | None:
        if not isinstance(params, dict):
            raise RpcError(INVALID_PARAMS, "params must be an object")
        if method == "initialize":
            self._legacy = True
            wanted = params.get("protocolVersion")
            return {"protocolVersion": wanted if wanted in LEGACY else LEGACY[0], "capabilities": {"tools": {}},
                    "serverInfo": self._info, "instructions": self._runner.system_prompt()}
        if method == "ping":
            return {}
        self._check_version(params)
        cache = {} if self._legacy else {"ttlMs": 3_600_000, "cacheScope": "public"}
        if method == "server/discover":
            return {"supportedVersions": MODERN, "capabilities": {"tools": {}}, "instructions": self._runner.system_prompt(),
                    **cache, "_meta": {META + "serverInfo": self._info}}
        if method == "tools/list":
            return {"tools": self._tools, **cache}
        if method == "tools/call":
            name, arguments = params.get("name"), params.get("arguments") or {}
            if name not in self._runner.functions:
                raise RpcError(INVALID_PARAMS, f"unknown tool: {name}")
            if not isinstance(arguments, dict):
                raise RpcError(INVALID_PARAMS, "arguments must be an object")
            stop = self._stops[request_id] = threading.Event()
            self._jobs.put((request_id, name, arguments, stop))
            return None
        raise RpcError(METHOD_NOT_FOUND, f"method not found: {method}")

    def _check_version(self, params: dict) -> None:
        version = (params.get("_meta") or {}).get(META + "protocolVersion")
        if version is None:
            if self._legacy:
                return
            raise RpcError(INVALID_PARAMS, f"_meta must carry {META}protocolVersion (supported: {', '.join(MODERN)}), "
                                           "or open with 'initialize'")
        if version not in MODERN:
            raise RpcError(UNSUPPORTED_VERSION, "Unsupported protocol version", {"supported": MODERN, "requested": version})

    def _work(self) -> None:
        while True:
            request_id, name, arguments, stop = self._jobs.get()
            try:
                reply = self._runner.call(name, arguments, stop)
            except Exception as exception:                # a bug, not a bad argument
                traceback.print_exc(file=sys.stderr)
                self._send({"id": request_id, "error": {"code": INTERNAL_ERROR, "message": f"{type(exception).__name__}: {exception}"}})
                continue
            finally:
                self._stops.pop(request_id, None)
            if stop.is_set():
                continue                                  # MCP: no answer to a cancelled request
            if reply["ok"]:
                self._reply(request_id, {"content": [{"type": "text", "text": json.dumps(reply["result"], ensure_ascii=False)}],
                                         "structuredContent": reply["result"], "isError": False})
            else:
                self._reply(request_id, {"content": [{"type": "text", "text": reply["error"]}], "isError": True})


def main() -> int:
    writer = private_stdout()
    reader = open(0, encoding="utf-8", closefd=False)
    try:
        runner = ToolRunner()
    except (ImportError, ValueError, OSError) as error:
        print(f"fem3d MCP server cannot start: {error}", file=sys.stderr)
        return 1
    McpServer(runner, reader, writer).serve()
    os._exit(0)                                           # a solve still running in the worker must not keep the process alive


if __name__ == "__main__":
    sys.exit(main())

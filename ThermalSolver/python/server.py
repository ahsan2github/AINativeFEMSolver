"""The solver process of the workbench: runs tools and chats, and reports what happens. JSON lines over stdin and stdout.

    python python/server.py            # started by SolverClient (AppCore/src/solver_client.cpp), not by hand

From the workbench                                          What it does
  {"type": "call", "id", "name", "arguments"}               run a tool for a form; answered by "reply"
  {"type": "cancel", "id"}                                  end that call
  {"type": "chat", "chat", "text", "endpoint"}              answer a chat message; "chat" is a number for the events
  {"type": "stop"}                                          end the running chat, also the tool it is running
  {"type": "clear"}                                         forget the conversation, keep the model
  {"type": "restore", "calls", "history"}                   after a crash: rebuild the model and the conversation

To the workbench
  ready                                                     once, after the start
  model       tools, model or null, message                 before the reply to the tool that changed the model
  geometry    path or null, mesh_path or null, message      files for the 3D view, in mm; valid until the next one
  reply       id, ok, result or error
  progress    text, fraction or null                        of the running tool
  restored    errors
  text, thinking     chat, text                             pieces of the answer
  tool_started       chat, name, arguments (text)
  tool_finished      chat, name, arguments, ok, result or error
  message            chat, message                          the conversation has grown by this; the workbench keeps a copy
  chat_finished      chat, error                            empty: answered or stopped

Threads: the main thread only reads, so cancel and stop always get through. One thread runs the calls of forms, one the
chat. ToolRunner lets one tool run at a time, so forms still work between the tools of a chat.
"""
from __future__ import annotations

import json
import logging
import os
import queue
import shutil
import sys
import tempfile
import threading
from pathlib import Path
from typing import Callable, TextIO

sys.path.insert(0, str(Path(__file__).resolve().parent))
import debug_log  # noqa: E402
from fem3d_tools import READ_ONLY, ToolRunner  # noqa: E402
from orchestrator import ChatClient, Orchestrator  # noqa: E402

_log = logging.getLogger("fem3d")


class Server:
    def __init__(self, runner: ToolRunner, reader: TextIO, writer: TextIO):
        self._runner = runner
        self._in, self._out = reader, writer
        self._write_lock = threading.Lock()
        self._forms: queue.Queue[Callable[[], None]] = queue.Queue()
        self._chats: queue.Queue[Callable[[], None]] = queue.Queue()
        self._stops: dict[int, threading.Event] = {}       # by call id, until the reply is sent
        self._client: ChatClient | None = None             # of the newest chat
        self._chat = 0                                     # number of the running chat; only its thread uses it
        self._orchestrator = Orchestrator(runner, lambda kind, **data: self._send(kind, chat=self._chat, **data))
        self._folder = Path(tempfile.mkdtemp(prefix="fem3d_view_"))
        self._shapes = 0
        self._cached_part = None
        self._cached_shape_path: Path | None = None
        self._shape_wanted = threading.Event()
        self._restoring = False
        self._shape_tools = {function["name"] for function in runner.schema["functions"] if function["group"] == "geometry"}
        runner.on_progress = lambda text, fraction: self._send("progress", text=text, fraction=fraction)
        runner.on_change = self._changed

    def serve(self) -> None:
        for jobs in (self._forms, self._chats):
            threading.Thread(target=self._work, args=(jobs,), daemon=True).start()
        self._send_model()
        self._send("ready")
        for line in self._in:
            if line.strip():
                self._receive(json.loads(line))
        shutil.rmtree(self._folder, ignore_errors=True)    # stdin closed: the workbench is gone

    def _send(self, kind: str, **data) -> None:
        text = json.dumps({"type": kind, **data}, ensure_ascii=False, allow_nan=False)
        with self._write_lock:
            self._out.write(text + "\n")
            self._out.flush()

    @staticmethod
    def _work(jobs: queue.Queue) -> None:
        while True:
            job = jobs.get()
            try:
                job()
            except Exception:                              # a bug; the jobs report expected errors themselves
                _log.exception("a job failed")

    # ---------------------------------------------------------------- the main thread
    def _receive(self, message: dict) -> None:
        kind = message["type"]
        if kind == "call":
            stop = self._stops[message["id"]] = threading.Event()
            self._forms.put(lambda: self._run_call(message, stop))
        elif kind == "cancel":
            if stop := self._stops.get(message["id"]):
                self._runner.cancel(stop)
        elif kind == "chat":
            client = self._client = ChatClient(**message["endpoint"])
            self._chats.put(lambda: self._run_chat(message, client))
        elif kind == "stop":
            self._stop_chat()
        elif kind == "clear":
            self._stop_chat()
            self._chats.put(self._orchestrator.clear)
        elif kind == "restore":
            self._forms.put(lambda: self._restore(message))
        else:
            _log.warning("unknown message type %r", kind)

    def _stop_chat(self) -> None:
        if self._client:
            self._client.abort()
            self._runner.cancel(self._client.stop)

    # ---------------------------------------------------------------- jobs
    def _run_call(self, message: dict, stop: threading.Event) -> None:
        name, arguments = message["name"], message["arguments"]
        try:
            reply = self._runner.call(name, arguments, stop)
        except Exception as exception:                     # a bug: the form must not wait forever
            _log.exception("%s failed", name)
            reply = {"ok": False, "error": f"{type(exception).__name__}: {exception}"}
        if reply["ok"]:
            self._orchestrator.note_action(name, arguments)
        self._stops.pop(message["id"], None)
        self._send("reply", id=message["id"], **reply)

    def _run_chat(self, message: dict, client: ChatClient) -> None:
        self._chat = message["chat"]
        _log.info("chat %d: a message of %d characters", self._chat, len(message["text"]))     # the text itself is private
        try:
            error = self._orchestrator.send(client, message["text"])["error"]
        except Exception as exception:
            _log.exception("the chat failed")
            error = f"{type(exception).__name__}: {exception}"
        _log.info("chat %d: finished. %s", self._chat, error)
        self._send("chat_finished", chat=message["chat"], error=error)

    def _restore(self, message: dict) -> None:
        _log.info("restore: %d calls, %d messages", len(message["calls"]), len(message["history"]))
        self._orchestrator.restore(message["history"])
        self._restoring = True
        try:
            errors = self._runner.replay(message["calls"])
        except Exception as exception:
            _log.exception("the restore failed")
            errors = [f"{type(exception).__name__}: {exception}"]
        self._restoring = False
        _log.info("restored. %s", errors)
        self._send_model()
        self._want_shape()
        self._send("restored", errors=errors)

    # ---------------------------------------------------------------- what the workbench shows
    def _changed(self, tool: str) -> None:
        if self._restoring:
            return
        self._send_model()
        if tool in self._shape_tools:
            self._want_shape()

    def _send_model(self) -> None:
        self._send("model", **self._runner.describe(),
                   tools=[{**tool["function"], "read_only": tool["function"]["name"] in READ_ONLY} for tool in self._runner.tools()])

    def _want_shape(self) -> None:
        """Write the shape soon. Several changes in a row, as in a chat, need only one file."""
        if not self._shape_wanted.is_set():
            self._shape_wanted.set()
            self._forms.put(self._write_shape)

    def _write_shape(self) -> None:
        self._shape_wanted.clear()                         # first: a change from now on needs another file
        self._shapes += 1
        current_part = self._runner.current_part()
        try:
            if (current_part is not None and current_part == self._cached_part
                    and self._cached_shape_path is not None and self._cached_shape_path.is_file()):
                shape_path = self._cached_shape_path
            else:
                shape_path = self._runner.write_geometry(self._folder / f"shape_{self._shapes}")
                self._cached_part = current_part
                self._cached_shape_path = shape_path if current_part is not None else None
            mesh_path = self._runner.write_mesh_surface(self._folder / f"mesh_{self._shapes}")
        except (ValueError, RuntimeError) as error:
            _log.warning("no shape for the 3D view: %s", error)
            self._cached_part = None
            self._cached_shape_path = None
            self._send("geometry", path=None, mesh_path=None, message=str(error))
            return
        self._send("geometry",
                   path=shape_path.as_posix() if shape_path else None,
                   mesh_path=mesh_path.as_posix() if mesh_path else None,
                   message="")
        keep = {path for path in (shape_path, mesh_path) if path is not None}
        for old in self._folder.iterdir():
            if old not in keep:
                try:
                    old.unlink()
                except OSError:                            # still open in the viewer; removed at the end
                    pass


def private_stdout() -> TextIO:
    """Keep stdout for messages only: anything else that prints (C++ code included) goes to stderr."""
    out = os.fdopen(os.dup(1), "w", encoding="utf-8", newline="\n")
    os.dup2(2, 1)
    sys.stdout = sys.stderr
    return out


def main() -> int:
    writer = private_stdout()
    reader = open(0, encoding="utf-8", closefd=False)
    debug_log.start()
    _log.info("start, Python %s", sys.version)
    try:
        runner = ToolRunner(create_analysis_dir=True)
    except (ImportError, ValueError, OSError) as error:
        _log.error("the solver cannot start: %s", error)
        return 1
    Server(runner, reader, writer).serve()
    _log.info("end")
    os._exit(0)                                            # a running solve must not keep the process alive


if __name__ == "__main__":
    sys.exit(main())

"""The chat loop: a local LLM solves a plain-language heat problem by calling the FEMi3D tools.

The workbench uses Orchestrator through server.py. From the command line:
    python python/orchestrator.py "Import tests/python/data/welded-bracket.step ..."  # Jan on localhost:1337
    python python/orchestrator.py --base-url http://localhost:11434/v1 --model qwen3:8b "..."   # Ollama
    python python/orchestrator.py --list-models                                       # what the server offers
    python python/orchestrator.py --replay examples/bracket_steady.json "..."         # scripted model, no LLM

Works with any OpenAI-compatible chat endpoint (llama.cpp llama-server --jinja, Jan, Ollama, LM Studio).
Loop: user text -> model -> tool calls -> ToolRunner -> tool replies -> model ... until the model answers in text.
A run from the command line is saved as JSONL in runs/. Only the standard library is used for HTTP.
"""
from __future__ import annotations

import argparse
import datetime as dt
import http.client
import json
import logging
import os
import queue
import re
import socket
import sys
import threading
import time
import urllib.parse
from pathlib import Path
from typing import Any, Callable, Iterable, Iterator

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import ROOT, Cancelled, ToolRunner  # noqa: E402

DEFAULT_BASE_URL = "http://localhost:1337/v1"   # Jan's local API server
RUNS_DIR = ROOT / "runs"
MAX_TURNS = 40

INSTRUCTIONS = """You are a simulation engineer working inside a desktop application. You solve the user's problem ONLY by calling the FEMi3D tools; never estimate a result yourself.
Rules:
- Convert every quantity to SI before calling a tool (3 mm = 0.003 m, 20 degC = 293.15 K, 2 kW = 2000 W).
- Call the tools in the typical order. Geometry must come from an imported CAD file (import_cad + generate_mesh) or mesh file (load_mesh); custom geometry cannot be built from scratch. After meshing or loading a mesh, call describe_model to learn the exact surface names; use only those names.
- Directions: left = xmin, right = xmax (x axis); front = ymin, back = ymax (y axis); bottom = zmin, top = zmax (z axis). Use the name the user said.
- Before solving, compare the surfaces you used with the user's words. Correct a wrong condition with remove_condition.
- Read every reply. If a call failed, read the error message, fix the arguments and call again. If a result has warnings, check your input.
- Material properties: use assign_material for a named library material, or set_material with the values the user gave. Never make up property values; if you have neither, ask.
- If a property changes by a fixed percentage per K, use set_material with the temperature coefficients (0.12 % per K = 0.0012); do not work out a table. Use set_material_table only when the user lists values at several temperatures.
- If a solve warns about a material table, correct the material and solve again before you answer.
- If something else is missing (a coefficient, an ambient temperature), choose a reasonable value and say so.
- The user can also change the same model with the application's buttons. Such actions are listed at the start of their next message.
- Only thermal analysis is available. If asked for structural analysis or distortion compensation, say that this version has no solver for it.
- For the highest or lowest value over a whole transient run, use query_temperature with over_time = true and take the extreme of the history. A query with a time gives that moment only.
- Never say that something was done (an export, a solve) unless a tool call for it succeeded in this conversation.
- Before the final answer, go through the user's request item by item. If an item still needs a tool call, make the call first.
- When the tools have given everything the user asked for, answer in short plain text without Markdown: results with units (temperatures in K and degC), the boundary conditions, any assumptions, and the results_folder path returned by the solve so the user can find the saved files. Report only numbers that a tool returned."""

_log = logging.getLogger("fem3d")
_THINK_RE = re.compile(r"<think>(.*?)</think>", re.S)
_TOOL_CALL_RE = re.compile(r"<tool_call>\s*(\{.*?\})\s*</tool_call>", re.S)

Pieces = Callable[[str], None]


# --------------------------------------------------------------------------- model clients
class ChatError(RuntimeError):
    """The model server cannot be reached, refused the request, or broke off."""


class ChatClient:
    """Streaming client for an OpenAI-compatible /v1/chat/completions endpoint, for one conversation turn of the user.

    abort() ends the request in flight and all later ones; from any thread."""

    def __init__(self, base_url: str, model: str | None = None, api_key: str | None = None, temperature: float = 0.2,
                 max_tokens: int = 4096, thinking: bool = True, timeout: float = 900):
        url = urllib.parse.urlsplit(base_url)
        path = url.path.rstrip("/")
        self._path = path if path.endswith("/v1") else path + "/v1"
        self._connect = lambda: (http.client.HTTPSConnection if url.scheme == "https" else http.client.HTTPConnection)(
            url.netloc, timeout=timeout)
        self._url = base_url
        self._headers = {"Content-Type": "application/json", **({"Authorization": f"Bearer {api_key}"} if api_key else {})}
        self._options = {"temperature": temperature, "max_tokens": max_tokens, "cache_prompt": True}
        if model:
            self._options["model"] = model
        if not thinking:
            self._options["chat_template_kwargs"] = {"enable_thinking": False}
        self.model = model or "default"
        self.stop = threading.Event()
        self._lock = threading.Lock()
        self._socket: socket.socket | None = None

    def abort(self) -> None:
        with self._lock:
            self.stop.set()
            if self._socket:
                try:
                    self._socket.shutdown(socket.SHUT_RDWR)      # tells the server to stop generating
                except OSError:
                    pass

    def _request(self, method: str, path: str, body: dict | None, read: Callable[[http.client.HTTPResponse], Any]) -> Any:
        connection = self._connect()
        try:
            connection.connect()
            with self._lock:
                self._socket = connection.sock
                if self.stop.is_set():
                    raise Cancelled
            connection.request(method, self._path + path, json.dumps(body) if body is not None else None, self._headers)
            response = connection.getresponse()
            if response.status != 200:
                raise ChatError(self._error_text(response))
            return read(response)
        except (OSError, http.client.HTTPException) as error:
            if self.stop.is_set():
                raise Cancelled from None
            raise ChatError(f"no connection to the language model at {self._url}: {error}") from None
        finally:
            with self._lock:
                self._socket = None
            connection.close()

    @staticmethod
    def _error_text(response: http.client.HTTPResponse) -> str:
        text = response.read().decode("utf-8", "replace")
        try:
            return json.loads(text)["error"]["message"]
        except (ValueError, KeyError, TypeError):
            return f"HTTP status {response.status}: {text[:500]}"

    def models(self) -> list[str]:
        return [model["id"] for model in self._request("GET", "/models", None, lambda response: json.load(response)).get("data", [])]

    def chat(self, messages: list[dict], tools: list[dict], on_text: Pieces, on_thinking: Pieces) -> dict:
        """{"text", "calls": [{"id", "name", "arguments" (JSON text)}], "finish_reason"}"""
        body = {"messages": messages, "stream": True, "tools": tools, "tool_choice": "auto", **self._options}
        return self._read(self._stream(body), on_text, on_thinking)

    def _stream(self, body: dict) -> Iterator[bytes]:
        """The lines of the answer. A thread of its own reads them, because on Windows nothing wakes a thread that waits for
        a socket; so abort() works at once, also while the model is silent."""
        lines: queue.Queue = queue.Queue()

        def read(response: http.client.HTTPResponse) -> None:
            for line in response:
                lines.put(line)

        def fetch() -> None:
            end: Exception | None = None
            try:
                self._request("POST", "/chat/completions", body, read)
            except Exception as error:
                end = error
            lines.put(end)

        threading.Thread(target=fetch, daemon=True).start()
        while True:
            try:
                line = lines.get(timeout=0.1)
            except queue.Empty:
                line = b""
            if self.stop.is_set():
                raise Cancelled
            if line is None:
                return
            if isinstance(line, Exception):
                raise line
            yield line

    def _read(self, lines: Iterable[bytes], on_text: Pieces, on_thinking: Pieces) -> dict:
        text, calls, finish_reason = "", [], None
        for line in lines:
            if not line.startswith(b"data:"):
                continue
            data = line[5:].strip()
            if data == b"[DONE]":
                break
            event = json.loads(data)
            if "error" in event:
                error = event["error"]
                raise ChatError(error.get("message", "unknown error") if isinstance(error, dict) else str(error))
            if not event.get("choices"):
                continue
            choice = event["choices"][0]
            finish_reason = choice.get("finish_reason") or finish_reason
            delta = choice.get("delta") or {}
            if piece := delta.get("reasoning_content") or delta.get("reasoning"):
                on_thinking(piece)
            if piece := delta.get("content"):
                text += piece
                on_text(piece)
            for part in delta.get("tool_calls") or []:
                index = part.get("index", 0)
                while len(calls) <= index:
                    calls.append({"id": "", "name": "", "arguments": ""})
                function = part.get("function") or {}
                calls[index]["id"] = part.get("id") or calls[index]["id"]
                calls[index]["name"] += function.get("name") or ""
                calls[index]["arguments"] += function.get("arguments") or ""
        if finish_reason is None:
            raise ChatError("the model's reply was cut off")
        return {"text": text, "calls": calls, "finish_reason": finish_reason}


class ReplayClient:
    """Scripted 'model' that issues a fixed call list one call per turn, then a final answer.
    Tests the loop and the error path without an LLM."""

    def __init__(self, calls: list[dict], final: str = "Done (replay)."):
        self._calls = list(calls)
        self._final = final
        self.model = "replay"
        self.stop = threading.Event()
        self.requests: list[tuple[list[dict], list[dict]]] = []      # (messages, tools) of every turn

    def chat(self, messages: list[dict], tools: list[dict], on_text: Pieces, on_thinking: Pieces) -> dict:
        self.requests.append((list(messages), tools))
        if self._calls:
            call = self._calls.pop(0)
            arguments = call.get("arguments", {})
            return {"text": "", "finish_reason": "tool_calls", "calls": [
                {"id": "", "name": call["name"], "arguments": arguments if isinstance(arguments, str) else json.dumps(arguments)}]}
        on_text(self._final)
        return {"text": self._final, "calls": [], "finish_reason": "stop"}


# --------------------------------------------------------------------------- parsing helpers
def without_thinking(text: str) -> str:
    """A reply without <think> blocks, for servers that leave them in the text."""
    visible = _THINK_RE.sub("", text)
    return visible.split("</think>", 1)[-1].strip()          # some templates drop the opening tag


def calls_from_text(text: str) -> list[dict]:
    """Fallback for servers that leave tool calls in the text: <tool_call>{...}</tool_call>, a fenced
    ```json block, or a bare JSON object/list with 'name' and 'arguments'."""
    found = _TOOL_CALL_RE.findall(text)
    if not found:
        fenced = re.findall(r"```(?:json)?\s*(.*?)```", text, re.S)
        found = fenced or ([text.strip()] if text.strip()[:1] in "{[" else [])
    calls = []
    for blob in found:
        try:
            obj = json.loads(blob)
        except json.JSONDecodeError:
            continue
        for item in obj if isinstance(obj, list) else [obj]:
            if isinstance(item, dict) and isinstance(item.get("name"), str):
                calls.append({"id": "", "name": item["name"],
                              "arguments": json.dumps(item.get("arguments", item.get("parameters", {})))})
    return calls


def _is_object(text: str) -> bool:
    try:
        return isinstance(json.loads(text), dict)
    except json.JSONDecodeError:
        return False


# --------------------------------------------------------------------------- the loop
class Orchestrator:
    """One conversation about the model of one ToolRunner.

    emit(kind, **data) is told what happens: text and thinking (text), tool_started (name, arguments as text),
    tool_finished (name, arguments, ok, result or error) and message (message: the conversation has grown by it)."""

    def __init__(self, runner: ToolRunner, emit: Callable[..., None], max_turns: int = MAX_TURNS):
        self.runner = runner
        self.messages: list[dict] = []           # without the system prompt
        self._emit = emit
        self._max_turns = max_turns
        self._system = {"role": "system", "content": runner.system_prompt() + "\n\n" + INSTRUCTIONS}
        self._actions: list[str] = []            # of the user in the application, since the last message

    def note_action(self, tool: str, arguments: dict) -> None:
        self._actions.append(f"- {tool} {json.dumps(arguments, ensure_ascii=False)}\n")

    def clear(self) -> None:
        self.messages = []

    def restore(self, messages: list[dict]) -> None:
        """Continue a conversation whose process ended, perhaps in the middle of a tool."""
        self.messages = list(messages)
        self._answer_open_calls("the solver stopped unexpectedly and was restarted; earlier results are gone")

    def send(self, client, text: str) -> dict:
        """Answer one message of the user. {"answer", "error", "stopped", "turns", "tool_calls", "tool_errors"}: 'error' is
        empty if there is an answer or client.stop was set."""
        result = {"answer": "", "error": "", "stopped": False, "turns": 0, "tool_calls": 0, "tool_errors": 0}
        actions, self._actions = self._actions, []
        if actions:
            text = "[Done with the application's buttons since your last message:\n" + "".join(actions) + "]\n\n" + text
        self._append({"role": "user", "content": text})
        partial = ""

        def on_text(piece: str) -> None:
            nonlocal partial
            partial += piece
            self._emit("text", text=piece)

        nudged = False
        try:
            while result["turns"] < self._max_turns:
                result["turns"] += 1
                partial = ""
                reply = client.chat([self._system, *self.messages], self._tools(client.stop), on_text,
                                    lambda piece: self._emit("thinking", text=piece))
                partial = ""
                _log.debug("reply of the language model: %d characters, calls %s, %s", len(reply["text"]),
                           [call["name"] for call in reply["calls"]], reply["finish_reason"])
                visible = without_thinking(reply["text"])
                calls = reply["calls"] or calls_from_text(visible)
                if calls:
                    self._run_tools(calls, visible if reply["calls"] else "", client.stop, result)
                elif visible:
                    self._append({"role": "assistant", "content": visible})
                    result["answer"] = visible
                    if reply["finish_reason"] == "length":
                        result["error"] = "The answer was cut off: it reached the length limit."
                    return result
                elif nudged:
                    result["error"] = "The model gave no answer."
                    return result
                else:                            # some reasoning models put the whole answer in their thinking
                    nudged = True
                    self._append({"role": "user", "content": "Write your final answer now as plain text in the reply itself."})
            result["error"] = f"Stopped after {self._max_turns} steps without an answer."
        except Cancelled:
            if partial:
                self._append({"role": "assistant", "content": partial})
            result["stopped"] = True
        except ChatError as error:
            result["error"] = str(error)
        return result

    def _append(self, message: dict) -> None:
        self.messages.append(message)
        self._emit("message", message=message)

    def _run_tools(self, calls: list[dict], text: str, stop: threading.Event, result: dict) -> None:
        for index, call in enumerate(calls):
            call["id"] = call["id"] or f"call_{len(self.messages)}_{index}"
            call["arguments"] = call["arguments"] or "{}"
        # Chat templates parse the arguments again, so broken JSON in the history would break every later turn.
        self._append({"role": "assistant", "content": text, "tool_calls": [
            {"id": call["id"], "type": "function", "function": {
                "name": call["name"], "arguments": call["arguments"] if _is_object(call["arguments"]) else "{}"}}
            for call in calls]})
        for call in calls:
            if stop.is_set():
                break
            self._emit("tool_started", name=call["name"], arguments=call["arguments"])
            reply = self.runner.call(call["name"], call["arguments"], stop)
            result["tool_calls"] += 1
            result["tool_errors"] += not reply["ok"]
            reply = {key: value for key, value in reply.items() if key != "function"}
            self._append({"role": "tool", "tool_call_id": call["id"], "content": json.dumps(reply, ensure_ascii=False)})
            self._emit("tool_finished", name=call["name"],
                       arguments=json.loads(call["arguments"]) if _is_object(call["arguments"]) else {}, **reply)
        if stop.is_set():
            self._answer_open_calls("stopped by the user")
            raise Cancelled

    def _answer_open_calls(self, error: str) -> None:
        """Every tool call needs a reply, or the model cannot continue from this history."""
        answered = {message.get("tool_call_id") for message in self.messages}
        for message in list(self.messages):
            for call in message.get("tool_calls", []):
                if call["id"] not in answered:
                    self._append({"role": "tool", "tool_call_id": call["id"], "content": json.dumps({"ok": False, "error": error})})

    def _tools(self, stop: threading.Event) -> list[dict]:
        """The tools for this turn: the names of the surfaces follow the model, with their centres so that the LLM does not
        have to guess which is which."""
        tools = self.runner.tools(stop=stop)
        model = self.runner.describe(stop)["model"] or {}
        guide = "; ".join(surface["name"] + "".join(f" (also {alias})" for alias in surface["aliases"])
                          + f": center {json.dumps(surface['center'])}" for surface in model.get("surfaces", []))
        for tool in tools:
            parameters = tool["function"]["parameters"]
            parameters.pop("oneOf", None)        # grammar converters handle it badly; ToolRunner checks it anyway
            if guide and "surface" in parameters.get("properties", {}):
                parameters["properties"]["surface"]["description"] = "Surface name. Available: " + guide
        return tools


# --------------------------------------------------------------------------- command line
def short(text: str, limit: int = 240) -> str:
    return text if len(text) <= limit else text[:limit] + " ..."


def run_problem(client, problem: str, log_path: Path, max_turns: int = MAX_TURNS, verbose: bool = True,
                runner: ToolRunner | None = None) -> dict:
    """Solve one problem, print the steps and save them as JSONL. Returns what Orchestrator.send() returns."""
    runner = runner or ToolRunner()
    log_path.parent.mkdir(parents=True, exist_ok=True)
    started = time.monotonic()

    with open(log_path, "w", encoding="utf-8") as log:
        def emit(kind: str, **data) -> None:
            if kind in ("text", "thinking"):
                return                           # the whole message follows
            log.write(json.dumps({"type": kind, "t": round(time.monotonic() - started, 3), **data}, ensure_ascii=False) + "\n")
            log.flush()
            if verbose and kind == "tool_finished":
                print(f"{'ok ' if data['ok'] else 'ERR'} {data['name']}({short(json.dumps(data['arguments']), 160)})\n"
                      f"       -> {short(json.dumps(data.get('result', data.get('error')), ensure_ascii=False))}", flush=True)

        emit("start", model=client.model, problem=problem)
        result = Orchestrator(runner, emit, max_turns).send(client, problem)
        emit("final", **result)
    if verbose:
        print(f"\n{result['answer'] or '(no answer)'}")
        if result["error"]:
            print(result["error"])
        print(f"\n{result['tool_calls']} tool calls, {result['tool_errors']} errors, {result['turns']} turns, "
              f"{time.monotonic() - started:.1f} s")
    return result


def main(argv: list[str] | None = None) -> int:
    for stream in (sys.stdout, sys.stderr):
        try:
            stream.reconfigure(encoding="utf-8")
        except (AttributeError, ValueError):
            pass
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("problem", nargs="?", help="problem text, or @file.txt to read it from a file")
    parser.add_argument("--base-url", default=os.environ.get("FEM3D_BASE_URL", DEFAULT_BASE_URL))
    parser.add_argument("--model", default=os.environ.get("FEM3D_MODEL"))
    parser.add_argument("--api-key", default=os.environ.get("FEM3D_API_KEY", os.environ.get("OPENAI_API_KEY")))
    parser.add_argument("--temperature", type=float, default=0.2)
    parser.add_argument("--max-tokens", type=int, default=4096, help="per model reply (thinking included)")
    parser.add_argument("--max-turns", type=int, default=MAX_TURNS)
    parser.add_argument("--no-think", action="store_true", help="ask the model server to switch thinking off")
    parser.add_argument("--replay", metavar="CALLS.json", help="scripted model from a call list (no LLM)")
    parser.add_argument("--list-models", action="store_true")
    parser.add_argument("--quiet", action="store_true")
    options = parser.parse_args(argv)

    try:
        if options.list_models:
            print("\n".join(ChatClient(options.base_url, api_key=options.api_key).models()))
            return 0
        if not options.problem:
            parser.error("give the problem text")
        problem = Path(options.problem[1:]).read_text(encoding="utf-8") if options.problem.startswith("@") else options.problem
        if options.replay:
            client = ReplayClient(json.loads(Path(options.replay).read_text(encoding="utf-8")))
        else:
            model = options.model
            if not model:
                offered = ChatClient(options.base_url, api_key=options.api_key).models()
                if len(offered) != 1:
                    raise SystemExit(f"pass --model; the server offers: {offered or 'no models (load one first)'}")
                model = offered[0]
            client = ChatClient(options.base_url, model, options.api_key, options.temperature, options.max_tokens, not options.no_think)
    except ChatError as error:
        raise SystemExit(str(error)) from None
    safe_model = re.sub(r"[^A-Za-z0-9._-]+", "_", client.model)
    log_path = RUNS_DIR / f"{dt.datetime.now():%Y%m%d-%H%M%S}-{safe_model}.jsonl"
    result = run_problem(client, problem, log_path, options.max_turns, not options.quiet)
    print(f"log: {log_path}")
    return 0 if result["answer"] and not result["error"] else 1


if __name__ == "__main__":
    sys.exit(main())

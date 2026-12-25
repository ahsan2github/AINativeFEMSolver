"""Agent loop: a local LLM solves a plain-language heat problem by calling the FEM3D tools.

    python python/agent.py "A 20 x 10 x 3 mm steel plate ..."                  # Jan on localhost:1337
    python python/agent.py --base-url http://localhost:11434/v1 --model qwen3:8b "..."   # Ollama
    python python/agent.py --list-models                                       # what the server offers
    python python/agent.py --replay examples/plate_laser.json "..."            # scripted model, no LLM

Works with any OpenAI-compatible chat endpoint (Jan, Ollama, llama.cpp llama-server --jinja, LM Studio).
Loop: system prompt + problem -> model -> tool calls -> ToolRunner -> tool replies -> model ... until the
model answers in text or --max-turns is reached. Every run is saved as JSONL in runs/.
Only the Python standard library is used for HTTP, so nothing beyond fem3d_tools' needs is required.
"""
from __future__ import annotations

import argparse
import copy
import datetime as dt
import json
import os
import re
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any

sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import ROOT, ToolRunner  # noqa: E402

DEFAULT_BASE_URL = "http://localhost:1337/v1"   # Jan's local API server
RUNS_DIR = ROOT / "runs"

INSTRUCTIONS = """You are a simulation engineer. You solve the user's heat-transfer problem ONLY by calling the
FEM3D tools; never estimate a result yourself.
Rules:
- Convert every quantity to SI before calling a tool (3 mm = 0.003 m, 20 degC = 293.15 K, 2 kW = 2000 W).
- Call the tools in the typical order. After create_voxel_grid and any subtract_* call, or after
  generate_mesh, call describe_model to learn the exact surface names; use only those names.
- Read every reply. If it has "ok": false, read the error message, fix the arguments and call again.
  If a result has warnings, check whether your input was wrong (for example units) and fix it.
- Material properties: use assign_material for a named library material, or set_material with the values the
  user gave. Never make up property values; if you have neither, say so and stop.
- If the problem leaves something else out (a coefficient, an ambient temperature), choose a reasonable value
  and say so in the answer.
- When the tools have given every number the user asked for, stop calling tools and answer in plain text:
  the results with units (temperatures in K and degC), the boundary conditions you applied, and any
  assumptions. Report only numbers that a tool returned."""

_THINK_RE = re.compile(r"<think>(.*?)</think>", re.S)
_TOOL_CALL_RE = re.compile(r"<tool_call>\s*(\{.*?\})\s*</tool_call>", re.S)


# --------------------------------------------------------------------------- model clients
class ChatClient:
    """Minimal OpenAI-compatible /chat/completions client (standard library only)."""

    def __init__(self, base_url: str, model: str | None, api_key: str | None, temperature: float,
                 max_tokens: int, timeout: float = 900):
        self.base_url = base_url.rstrip("/")
        self.api_key = api_key
        self.temperature = temperature
        self.max_tokens = max_tokens
        self.timeout = timeout
        self.model = model or self._only_model()

    def _request(self, path: str, body: dict | None = None) -> dict:
        headers = {"Content-Type": "application/json"}
        if self.api_key:
            headers["Authorization"] = f"Bearer {self.api_key}"
        data = json.dumps(body).encode() if body is not None else None
        req = urllib.request.Request(self.base_url + path, data=data, headers=headers,
                                     method="POST" if body is not None else "GET")
        try:
            with urllib.request.urlopen(req, timeout=self.timeout) as response:
                return json.loads(response.read().decode("utf-8"))
        except urllib.error.HTTPError as error:
            detail = error.read().decode("utf-8", "replace")[:2000]
            raise RuntimeError(f"HTTP {error.code} from {self.base_url}{path}: {detail}") from None
        except urllib.error.URLError as error:
            raise RuntimeError(f"cannot reach {self.base_url}{path}: {error.reason}. Is the local server "
                               "running (Jan: Settings > Local API Server > Start)?") from None

    def models(self) -> list[str]:
        return [model["id"] for model in self._request("/models").get("data", [])]

    def _only_model(self) -> str:
        ids = self.models()
        if len(ids) == 1:
            return ids[0]
        raise SystemExit(f"pass --model; the server offers: {ids or 'no models (load one first)'}")

    def chat(self, messages: list[dict], tools: list[dict]) -> dict:
        body = {"model": self.model, "messages": messages, "tools": tools, "tool_choice": "auto",
                "temperature": self.temperature, "max_tokens": self.max_tokens, "stream": False}
        resp = self._request("/chat/completions", body)
        choice = resp["choices"][0]
        return {"message": choice["message"], "finish_reason": choice.get("finish_reason"),
                "usage": resp.get("usage", {})}


class ReplayClient:
    """Scripted 'model' that issues a fixed call list one call per turn, then a final answer.
    Tests the loop, the logging and the error path without an LLM."""

    def __init__(self, calls: list[dict], final: str = "Done (replay)."):
        self.calls = list(calls)
        self.final = final
        self.model = "replay"
        self.index = 0

    def chat(self, messages: list[dict], tools: list[dict]) -> dict:
        if self.index < len(self.calls):
            call = self.calls[self.index]
            self.index += 1
            msg = {"role": "assistant", "content": None, "tool_calls": [{
                "id": f"call_{self.index}", "type": "function",
                "function": {"name": call["name"], "arguments": json.dumps(call.get("arguments", {}))}}]}
            return {"message": msg, "finish_reason": "tool_calls", "usage": {}}
        return {"message": {"role": "assistant", "content": self.final}, "finish_reason": "stop", "usage": {}}


# --------------------------------------------------------------------------- parsing helpers
def split_thinking(content: str | None) -> tuple[str, str]:
    """Return (visible text, thinking) from a reply that may hold <think> blocks (Qwen3)."""
    if not content:
        return "", ""
    thinking = "\n".join(thought.strip() for thought in _THINK_RE.findall(content))
    visible = _THINK_RE.sub("", content)
    if "</think>" in visible:                  # some templates drop the opening tag
        thinking_part, visible = visible.split("</think>", 1)
        thinking = (thinking + "\n" + thinking_part).strip()
    return visible.strip(), thinking.strip()


def calls_from_text(text: str) -> list[dict]:
    """Fallback for servers that leave tool calls in the text: <tool_call>{...}</tool_call>, a fenced
    ```json block, or a bare JSON object/list with 'name' and 'arguments'."""
    found = [match for match in _TOOL_CALL_RE.findall(text)]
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
                calls.append({"name": item["name"], "arguments": item.get("arguments", item.get("parameters", {}))})
    return calls


def strip_one_of(tools: list[dict]) -> list[dict]:
    """Remove 'oneOf' blocks for chat templates / grammar converters that reject them (Session checks anyway)."""
    tools = copy.deepcopy(tools)
    for tool in tools:
        tool["function"]["parameters"].pop("oneOf", None)
    return tools


def short(obj: Any, limit: int = 240) -> str:
    text = json.dumps(obj, ensure_ascii=False)
    return text if len(text) <= limit else text[:limit] + " ..."


# --------------------------------------------------------------------------- the loop
class Agent:
    def __init__(self, client, runner: ToolRunner | None = None, max_turns: int = 30,
                 no_oneof: bool = False, no_think: bool = False, log_path: Path | None = None,
                 verbose: bool = True):
        self.client = client
        self.runner = runner or ToolRunner()
        self.max_turns = max_turns
        self.no_oneof = no_oneof
        self.no_think = no_think
        self.verbose = verbose
        self.log_path = log_path
        self._log_file = None

    def _say(self, text: str) -> None:
        if self.verbose:
            print(text, flush=True)

    def _event(self, **event) -> None:
        if self._log_file:
            event["t"] = round(time.time() - self._t0, 3)
            self._log_file.write(json.dumps(event, ensure_ascii=False) + "\n")
            self._log_file.flush()

    def tools(self) -> list[dict]:
        tools = self.runner.tools()            # rebuilt each turn: surface enums follow the geometry
        return strip_one_of(tools) if self.no_oneof else tools

    def run(self, problem: str) -> dict:
        self._t0 = time.time()
        if self.log_path:
            self.log_path.parent.mkdir(parents=True, exist_ok=True)
            self._log_file = open(self.log_path, "w", encoding="utf-8")
        system = self.runner.system_prompt() + "\n\n" + INSTRUCTIONS
        user = problem + (" /no_think" if self.no_think else "")
        messages = [{"role": "system", "content": system}, {"role": "user", "content": user}]
        tools = self.tools()
        approx = (len(system) + len(json.dumps(tools))) // 4
        self._event(type="start", model=self.client.model, problem=problem, system=system,
                    prompt_tokens_estimate=approx)
        self._say(f"model: {self.client.model}   (system prompt + tools ~ {approx} tokens)")

        stats = {"turns": 0, "tool_calls": 0, "errors": 0, "text_fallbacks": 0, "model_seconds": 0.0,
                 "tool_seconds": 0.0}
        answer, stop = None, "max_turns"
        nudged = False
        stats["answer_source"] = None
        for turn in range(1, self.max_turns + 1):
            stats["turns"] = turn
            started = time.time()
            response = self.client.chat(messages, self.tools())
            dt_model = time.time() - started
            stats["model_seconds"] += dt_model
            msg = response["message"]
            visible, thinking = split_thinking(msg.get("content"))
            thinking = (msg.get("reasoning_content") or msg.get("reasoning") or "") + thinking
            calls = [{"id": tc.get("id") or f"call_{turn}_{index}", "name": tc["function"]["name"],
                      "arguments": tc["function"].get("arguments", {})}
                     for index, tc in enumerate(msg.get("tool_calls") or [])]
            if not calls and visible:
                calls = [{"id": f"call_{turn}_{index}", **call} for index, call in enumerate(calls_from_text(visible))]
                if calls:
                    stats["text_fallbacks"] += 1
                    visible = ""
            self._event(type="model", turn=turn, seconds=round(dt_model, 3), content=visible,
                        thinking=thinking, tool_calls=calls, finish_reason=response.get("finish_reason"),
                        usage=response.get("usage"))

            if not calls:                                   # plain text = final answer
                if visible:
                    answer, stop = visible, "answer"
                    stats["answer_source"] = "content"
                    break
                # Empty reply: Qwen3 behind Jan sometimes writes the whole answer inside its thinking
                # (returned as reasoning_content). Ask once for the answer as plain text...
                if not nudged:
                    nudged = True
                    self._say(f"[{turn:2d}] empty reply (answer was only in thinking); asking for a plain-text answer")
                    self._event(type="nudge", turn=turn)
                    messages.append({"role": "user", "content": "Write your final answer now as plain text in "
                                     "the reply itself, not in your reasoning. Do not call any more tools."
                                     + (" /no_think" if self.no_think else "")})
                    continue
                # ...then fall back to the thinking text so the run still ends with an answer.
                answer, stop = thinking.strip() or None, "answer" if thinking.strip() else "empty"
                stats["answer_source"] = "thinking" if answer else None
                break

            # History keeps the calls but not the thinking (Qwen's recommendation; saves context).
            messages.append({"role": "assistant", "content": visible or None, "tool_calls": [
                {"id": call["id"], "type": "function", "function": {
                    "name": call["name"], "arguments": call["arguments"] if isinstance(call["arguments"], str)
                    else json.dumps(call["arguments"])}} for call in calls]})
            for call in calls:
                started = time.time()
                reply = self.runner.call(call["name"], call["arguments"])
                dt_tool = time.time() - started
                stats["tool_seconds"] += dt_tool
                stats["tool_calls"] += 1
                stats["errors"] += not reply["ok"]
                mark = "ok " if reply["ok"] else "ERR"
                shown = call["arguments"]
                if isinstance(shown, str):
                    try:
                        shown = json.loads(shown) if shown.strip() else {}
                    except json.JSONDecodeError:
                        pass
                self._say(f"[{turn:2d}] {mark} {call['name']}({short(shown, 160)})")
                self._say("       -> " + short(reply.get("result", reply.get("error"))))
                self._event(type="tool", turn=turn, name=call["name"], arguments=call["arguments"], reply=reply,
                            seconds=round(dt_tool, 3))
                messages.append({"role": "tool", "tool_call_id": call["id"], "name": call["name"],
                                 "content": json.dumps(reply, ensure_ascii=False)})

        stats["wall_seconds"] = round(time.time() - self._t0, 2)
        stats["model_seconds"] = round(stats["model_seconds"], 2)
        stats["tool_seconds"] = round(stats["tool_seconds"], 2)
        result = {"answer": answer, "stop": stop, **stats}
        self._event(type="final", **result)
        if self._log_file:
            self._log_file.close()
            self._log_file = None
        if answer:
            note = "  (taken from the model's thinking; it never wrote a plain reply)" \
                if stats["answer_source"] == "thinking" else ""
            self._say("\n" + answer + ("\n" + note if note else ""))
        elif stop == "max_turns":
            self._say(f"\n(no answer: stopped after {self.max_turns} turns)")
        else:
            self._say("\n(no answer: the model's last reply was empty)")
        self._say(f"\n{stats['tool_calls']} tool calls, {stats['errors']} errors, {stats['turns']} turns, "
                  f"{stats['wall_seconds']} s (model {stats['model_seconds']} s, solver {stats['tool_seconds']} s)")
        return result


# --------------------------------------------------------------------------- CLI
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
    parser.add_argument("--max-turns", type=int, default=30)
    parser.add_argument("--no-oneof", action="store_true", help="strip oneOf from tool schemas")
    parser.add_argument("--no-think", action="store_true", help="append /no_think (Qwen3 soft switch)")
    parser.add_argument("--replay", metavar="CALLS.json", help="scripted model from a call list (no LLM)")
    parser.add_argument("--list-models", action="store_true")
    parser.add_argument("--quiet", action="store_true")
    options = parser.parse_args(argv)

    if options.list_models:
        print("\n".join(ChatClient(options.base_url, "x", options.api_key, 0, 0).models()))
        return 0
    if not options.problem:
        parser.error("give the problem text")
    problem = Path(options.problem[1:]).read_text(encoding="utf-8") if options.problem.startswith("@") else options.problem

    if options.replay:
        client = ReplayClient(json.loads(Path(options.replay).read_text(encoding="utf-8")))
    else:
        client = ChatClient(options.base_url, options.model, options.api_key, options.temperature, options.max_tokens)
    stamp = dt.datetime.now().strftime("%Y%m%d-%H%M%S")
    safe_model = re.sub(r"[^A-Za-z0-9._-]+", "_", client.model)
    log_path = RUNS_DIR / f"{stamp}-{safe_model}.jsonl"
    agent = Agent(client, max_turns=options.max_turns, no_oneof=options.no_oneof, no_think=options.no_think,
                  log_path=log_path, verbose=not options.quiet)
    result = agent.run(problem)
    print(f"log: {log_path}")
    return 0 if result["stop"] == "answer" else 1


if __name__ == "__main__":
    sys.exit(main())

"""The chat loop with scripted models, and the chat client with a small fake model server (no LLM needed)."""
import json
import sys
import threading
import time
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import Cancelled, ToolRunner  # noqa: E402
from mesh_fixtures import write_hex_msh  # noqa: E402
from orchestrator import (ChatClient, ChatError, Orchestrator, ReplayClient, calls_from_text, run_problem,  # noqa: E402
                          without_thinking)


def bar_calls(mesh_path: str) -> list[dict]:
    return [
        {"name": "load_mesh", "arguments": {"path": mesh_path}},
        {"name": "set_material", "arguments": {"name": "copper", "conductivity": 400, "density": 8960, "specific_heat": 385}},
        {"name": "fix_temperature", "arguments": {"surface": "left", "temperature": 373.15}},
        {"name": "fix_temperature", "arguments": {"surface": "right", "temperature": 293.15}},
        {"name": "solve_steady", "arguments": {}},
        {"name": "query_temperature", "arguments": {"stat": "max"}},
    ]


class Recorder(list):
    def __call__(self, kind, **data):
        self.append({"type": kind, **data})

    def of(self, kind):
        return [event for event in self if event["type"] == kind]


def make(**options):
    events = Recorder()
    return Orchestrator(ToolRunner(), events, **options), events


@pytest.fixture
def bar_mesh(tmp_path):
    return write_hex_msh(tmp_path / "bar.msh", (0.01, 0.002, 0.002), (10, 2, 2))


def test_a_chat_runs_the_tools_and_answers(bar_mesh):
    calls = bar_calls(bar_mesh)
    chat, events = make()
    result = chat.send(ReplayClient(calls, "bar done"), "copper bar")
    assert result["answer"] == "bar done" and not result["error"] and result["tool_calls"] == len(calls) and result["tool_errors"] == 0
    assert events.of("tool_finished")[-1]["result"]["value"] == pytest.approx(373.15)
    assert [event["message"] for event in events.of("message")] == chat.messages
    assert "".join(event["text"] for event in events.of("text")) == "bar done"


def test_run_problem_writes_a_log(tmp_path, bar_mesh):
    result = run_problem(ReplayClient(bar_calls(bar_mesh)), "copper bar", tmp_path / "run.jsonl", verbose=False)
    log = [json.loads(line) for line in (tmp_path / "run.jsonl").read_text(encoding="utf-8").splitlines()]
    assert log[0]["type"] == "start" and log[-1]["answer"] == result["answer"]


def test_errors_reach_the_model(bar_mesh):
    calls = bar_calls(bar_mesh)
    chat, _ = make()
    client = ReplayClient([calls[0], {"name": "fix_temperature", "arguments": {"surface": "nowhere", "temperature": 300}},
                           {"name": "fix_temperature", "arguments": '{"surf'}])
    result = chat.send(client, "bar with bad calls")
    assert result["tool_errors"] == 2 and result["answer"]
    replies = [message["content"] for message in chat.messages if message["role"] == "tool"]
    assert "Available" in replies[1] and "not valid JSON" in replies[2]
    assert chat.messages[-3]["tool_calls"][0]["function"]["arguments"] == "{}"          # the history stays valid


def test_the_tools_follow_the_model(bar_mesh):
    chat, _ = make()
    client = ReplayClient(bar_calls(bar_mesh)[:1])
    chat.send(client, "x")
    before, after = ({tool["function"]["name"]: tool["function"]["parameters"] for tool in tools} for _, tools in client.requests)
    assert "enum" not in before["fix_temperature"]["properties"]["surface"]
    assert "xmin" in after["fix_temperature"]["properties"]["surface"]["enum"]
    assert "xmin (also left): center [0" in after["fix_temperature"]["properties"]["surface"]["description"]
    assert "oneOf" not in after["add_heat_flux"]


def test_actions_of_the_user_are_told_once():
    chat, _ = make()
    chat.note_action("import_cad", {"path": "part.step"})
    chat.send(ReplayClient([]), "first")
    chat.send(ReplayClient([]), "second")
    asked = [message["content"] for message in chat.messages if message["role"] == "user"]
    assert '- import_cad {"path": "part.step"}' in asked[0] and asked[0].endswith("first") and asked[1] == "second"


def test_max_turns_stops(bar_mesh):
    chat, _ = make(max_turns=2)
    result = chat.send(ReplayClient(bar_calls(bar_mesh)), "x")
    assert not result["answer"] and "2 steps" in result["error"]


def test_stop_during_a_solve_leaves_a_history_to_continue_from(tmp_path, bar_mesh):
    block = write_hex_msh(tmp_path / "block.msh", (0.05, 0.05, 0.05), (10, 10, 10))
    calls = bar_calls(bar_mesh)
    chat, events = make()
    client = ReplayClient([{"name": "load_mesh", "arguments": {"path": block}}, calls[1],
                           {"name": "solve_transient", "arguments": {"end_time": 90000, "time_step": 1}}])
    chat.runner.on_progress = lambda text, fraction: fraction and chat.runner.cancel(client.stop)
    started = time.monotonic()
    result = chat.send(client, "long")
    assert result["stopped"] and not result["error"] and time.monotonic() - started < 20
    assert "cancelled by the user" in chat.messages[-1]["content"]
    assert events.of("tool_finished")[-1]["ok"] is False
    assert chat.send(ReplayClient([calls[0]]), "again")["answer"]


def test_restore_answers_the_call_that_crashed():
    chat, events = make()
    chat.restore([{"role": "user", "content": "x"}, {"role": "assistant", "content": "", "tool_calls": [
        {"id": "a", "type": "function", "function": {"name": "solve_steady", "arguments": "{}"}}]}])
    assert chat.messages[-1]["tool_call_id"] == "a" and "restarted" in chat.messages[-1]["content"]
    assert len(events.of("message")) == 1                       # the workbench's copy gets it too


def test_text_fallbacks():
    tagged = 'ok <tool_call>{"name": "describe_model", "arguments": {}}</tool_call>'
    assert calls_from_text(tagged) == [{"id": "", "name": "describe_model", "arguments": "{}"}]
    assert calls_from_text('```json\n{"name": "solve_steady", "arguments": {}}\n```')[0]["name"] == "solve_steady"
    assert calls_from_text("The maximum temperature is 373 K.") == []
    assert without_thinking("<think>hmm</think>Answer") == without_thinking("hmm</think>Answer") == "Answer"


# ---------------------------------------------------------------- the client
@pytest.fixture
def model_server():
    """Answers each request with the next entry of 'replies': a list of deltas, or (status, body), or "hang"."""
    class Handler(BaseHTTPRequestHandler):
        def log_message(self, *_):
            pass

        def do_POST(self):
            server.requests.append((self.path, dict(self.headers), json.loads(self.rfile.read(int(self.headers["Content-Length"])))))
            reply = server.replies.pop(0)
            if isinstance(reply, tuple):
                self.send_response(reply[0])
                self.end_headers()
                self.wfile.write(reply[1].encode())
                return
            self.send_response(200)
            self.end_headers()
            for delta, finish in reply if reply != "hang" else [({"content": "partial"}, None)]:
                event = {"choices": [{"delta": delta, "finish_reason": finish}]}
                self.wfile.write(f"data: {json.dumps(event)}\n\n".encode())
                self.wfile.flush()
            if reply == "hang":
                server.released.wait(20)

    server = ThreadingHTTPServer(("127.0.0.1", 0), Handler)
    server.replies, server.requests, server.released = [], [], threading.Event()
    server.url = f"http://127.0.0.1:{server.server_port}"
    threading.Thread(target=server.serve_forever, daemon=True).start()
    yield server
    server.released.set()
    server.shutdown()
    server.server_close()


def ask(client, on_text=lambda piece: None):
    return client.chat([{"role": "user", "content": "x"}], [], on_text, lambda piece: None)


def test_client_puts_a_streamed_call_together(model_server):
    model_server.replies = [[({"reasoning_content": "hm"}, None),
                             ({"tool_calls": [{"index": 0, "id": "c1", "function": {"name": "fix", "arguments": '{"a":'}}]}, None),
                             ({"tool_calls": [{"index": 0, "function": {"arguments": "1}"}}]}, None), ({}, "tool_calls")]]
    reply = ask(ChatClient(model_server.url, api_key="secret", thinking=False))
    assert reply["calls"] == [{"id": "c1", "name": "fix", "arguments": '{"a":1}'}]
    path, headers, body = model_server.requests[0]
    assert path == "/v1/chat/completions" and headers["Authorization"] == "Bearer secret"
    assert body["stream"] and body["chat_template_kwargs"] == {"enable_thinking": False}


def test_client_errors(model_server):
    model_server.replies = [(400, '{"error": {"message": "context too long"}}'), [({"content": "half"}, None)]]
    with pytest.raises(ChatError, match="context too long"):
        ask(ChatClient(model_server.url))
    with pytest.raises(ChatError, match="cut off"):
        ask(ChatClient(model_server.url + "/v1"))
    with pytest.raises(ChatError, match="no connection"):
        ask(ChatClient("http://127.0.0.1:1"))


def test_abort_ends_a_reply_that_hangs(model_server):
    model_server.replies = ["hang"]
    chat, _ = make()
    client = ChatClient(model_server.url)
    threading.Timer(1, client.abort).start()
    started = time.monotonic()
    result = chat.send(client, "x")
    assert result["stopped"] and time.monotonic() - started < 5
    assert chat.messages[-1] == {"role": "assistant", "content": "partial"}
    with pytest.raises(Cancelled):
        ask(client)

"""Agent loop tests with scripted models (no LLM needed)."""
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))

from agent import Agent, ReplayClient, calls_from_text, split_thinking, strip_one_of  # noqa: E402

BAR = [
    {"name": "create_voxel_grid", "arguments": {"size": [0.01, 0.002, 0.002], "voxel_size": 0.001}},
    {"name": "set_material", "arguments": {"name": "copper", "conductivity": 400, "density": 8960,
                                           "specific_heat": 385}},
    {"name": "fix_temperature", "arguments": {"surface": "left", "temperature": 373.15}},
    {"name": "fix_temperature", "arguments": {"surface": "right", "temperature": 293.15}},
    {"name": "solve_steady", "arguments": {}},
    {"name": "query_temperature", "arguments": {"stat": "max"}},
]


def test_replay_runs_and_logs(tmp_path):
    log = tmp_path / "run.jsonl"
    result = Agent(ReplayClient(BAR, "bar done"), log_path=log, verbose=False).run("copper bar")
    assert result["stop"] == "answer" and result["answer"] == "bar done"
    assert result["tool_calls"] == len(BAR) and result["errors"] == 0
    events = [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines()]
    assert events[0]["type"] == "start" and events[-1]["type"] == "final"
    tools = [event for event in events if event["type"] == "tool"]
    assert abs(tools[-1]["reply"]["result"]["value"] - 373.15) < 1e-6


def test_error_reply_reaches_the_model():
    bad = [{"name": "fix_temperature", "arguments": {"surface": "nowhere", "temperature": 300}}]
    client = ReplayClient(BAR[:1] + bad + BAR[1:])
    seen = []
    orig = client.chat

    def spy(messages, tools):
        seen.append(messages[-1])
        return orig(messages, tools)

    client.chat = spy
    result = Agent(client, verbose=False).run("bar with a bad call")
    assert result["errors"] == 1 and result["stop"] == "answer"
    tool_msgs = [message for message in seen if message.get("role") == "tool"]
    assert any('"ok": false' in message["content"] for message in tool_msgs)


def test_max_turns_stops():
    result = Agent(ReplayClient(BAR), max_turns=2, verbose=False).run("x")
    assert result["stop"] == "max_turns" and result["answer"] is None


def test_text_fallback_parsers():
    tagged = 'ok <tool_call>{"name": "describe_model", "arguments": {}}</tool_call>'
    assert calls_from_text(tagged) == [{"name": "describe_model", "arguments": {}}]
    fenced = '```json\n{"name": "solve_steady", "arguments": {}}\n```'
    assert calls_from_text(fenced)[0]["name"] == "solve_steady"
    assert calls_from_text("The maximum temperature is 373 K.") == []


def test_split_thinking():
    assert split_thinking("<think>hmm</think>Answer") == ("Answer", "hmm")
    assert split_thinking("hmm</think>Answer") == ("Answer", "hmm")
    assert split_thinking(None) == ("", "")


def test_strip_one_of():
    tools = [{"function": {"parameters": {"type": "object", "oneOf": [{}]}}}]
    assert "oneOf" not in strip_one_of(tools)[0]["function"]["parameters"]
    assert "oneOf" in tools[0]["function"]["parameters"]

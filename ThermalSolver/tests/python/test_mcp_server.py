"""The MCP server, tested the way a client sees it: a child process and JSON lines."""
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(Path(__file__).resolve().parent))
from mesh_fixtures import write_hex_msh  # noqa: E402

META = {"io.modelcontextprotocol/protocolVersion": "2026-07-28",
        "io.modelcontextprotocol/clientInfo": {"name": "test", "version": "1"},
        "io.modelcontextprotocol/clientCapabilities": {}}


class Client:
    def __init__(self):
        self.process = subprocess.Popen([sys.executable, str(ROOT / "python" / "mcp_server.py")], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8")
        self.count = 0

    def send(self, message):
        self.process.stdin.write(json.dumps({"jsonrpc": "2.0", **message}) + "\n")
        self.process.stdin.flush()

    def ask(self, method, params=None, meta=META):
        self.count += 1
        self.send({"id": self.count, "method": method, "params": {**(params or {}), **({"_meta": meta} if meta else {})}})

    def request(self, method, params=None, meta=META):
        self.ask(method, params, meta)
        reply = json.loads(self.process.stdout.readline())
        assert reply["id"] == self.count
        return reply

    def tool(self, tool_name, /, **arguments):
        return self.request("tools/call", {"name": tool_name, "arguments": arguments})["result"]


@pytest.fixture
def client():
    connection = Client()
    yield connection
    connection.process.stdin.close()
    assert connection.process.wait(timeout=10) == 0            # closing stdin must end the server


def test_discover_and_list(client):
    description = client.request("server/discover")["result"]
    assert description["resultType"] == "complete" and "2026-07-28" in description["supportedVersions"] and "Units" in description["instructions"]
    tools = {tool["name"]: tool for tool in client.request("tools/list")["result"]["tools"]}
    names = {function["name"] for function in json.loads((ROOT / "schemas" / "api.json").read_text(encoding="utf-8"))["functions"]}
    assert set(tools) == names
    assert tools["describe_model"]["annotations"]["readOnlyHint"] and not tools["solve_steady"]["annotations"]["readOnlyHint"]


def test_version_errors(client):
    error = client.request("tools/list", meta={"io.modelcontextprotocol/protocolVersion": "1900-01-01"})["error"]
    assert error["code"] == -32022 and error["data"]["supported"] == ["2026-07-28"]
    assert client.request("tools/list", meta=None)["error"]["code"] == -32602
    assert client.request("no/such")["error"]["code"] == -32601


def test_legacy_handshake(client):
    reply = client.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}}, meta=None)["result"]
    assert reply["protocolVersion"] == "2025-06-18"
    client.send({"method": "notifications/initialized"})
    assert client.request("tools/list", meta=None)["result"]["tools"]


def test_steady_bar(client, tmp_path):
    bar = write_hex_msh(tmp_path / "bar.msh", (0.1, 0.01, 0.01), (20, 2, 2))
    assert client.tool("describe_model")["isError"]                          # no model yet
    client.tool("load_mesh", path=bar)
    client.tool("set_material", name="steel", conductivity=50)
    client.tool("fix_temperature", surface="left", temperature=400)
    client.tool("fix_temperature", surface="right", temperature=300)
    assert not client.tool("solve_steady")["isError"]
    flow = client.tool("query_heat_flow", surface="left")["structuredContent"]
    assert flow["heat_flow"] == pytest.approx(5, abs=1e-3)                   # k A dT / L = 50 * 1e-4 * 100 / 0.1 W


def test_tool_errors_are_results_not_protocol_errors(client, tmp_path):
    bar = write_hex_msh(tmp_path / "bar.msh", (0.1, 0.01, 0.01), (20, 2, 2))
    client.tool("load_mesh", path=bar)
    reply = client.tool("fix_temperature", surface="left", temperature=-5)
    assert reply["isError"] and "temperature" in reply["content"][0]["text"]


def test_a_running_solve_can_be_cancelled(client, tmp_path):
    block = write_hex_msh(tmp_path / "block.msh", (0.05, 0.05, 0.05), (10, 10, 10))
    client.tool("load_mesh", path=block)
    client.tool("set_material", name="steel", conductivity=50, density=7900, specific_heat=480)
    client.ask("tools/call", {"name": "solve_transient", "arguments": {"end_time": 90000, "time_step": 1}})
    client.send({"method": "notifications/cancelled", "params": {"requestId": client.count}})
    assert not client.tool("describe_model")["isError"]                      # the next answer is not that of the solve

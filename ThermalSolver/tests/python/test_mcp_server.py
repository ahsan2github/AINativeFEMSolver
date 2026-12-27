"""The MCP server, tested the way a client sees it: a child process and JSON lines."""
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT.parent / "Meshing" / "python"))
from meshing.gmsh_mesher import GmshMesher  # noqa: E402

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

    def request(self, method, params=None, meta=META):
        self.count += 1
        self.send({"id": self.count, "method": method, "params": {**(params or {}), **({"_meta": meta} if meta else {})}})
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
    assert set(tools) == names | {"new_model", "delete_model", "export_geometry"}
    assert all("model_id" in tools[name]["inputSchema"]["required"] for name in names)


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


def test_steady_bar_and_separate_models(client):
    model_id = client.tool("new_model")["structuredContent"]["model_id"]
    other = client.tool("new_model")["structuredContent"]["model_id"]
    client.tool("create_voxel_grid", model_id=model_id, size=[0.1, 0.01, 0.01], voxel_size=0.005)
    assert client.tool("describe_model", model_id=other)["isError"]          # the other model is still empty
    client.tool("set_material", model_id=model_id, name="steel", conductivity=50)
    client.tool("fix_temperature", model_id=model_id, surface="left", temperature=400)
    client.tool("fix_temperature", model_id=model_id, surface="right", temperature=300)
    assert not client.tool("solve_steady", model_id=model_id)["isError"]
    flow = client.tool("query_heat_flow", model_id=model_id, surface="left")["structuredContent"]
    # k A dT / L = 50 * 1e-4 * 100 / 0.1 = 5 W
    assert any(isinstance(value, float) and abs(value - 5) < 1e-3 for value in flow.values()), flow


def test_warns_when_a_solve_leaves_the_material_table(client):
    model_id = client.tool("new_model")["structuredContent"]["model_id"]
    client.tool("create_voxel_grid", model_id=model_id, size=[0.1, 0.01, 0.01], voxel_size=0.005)
    client.tool("fix_temperature", model_id=model_id, surface="left", temperature=900)
    client.tool("fix_temperature", model_id=model_id, surface="right", temperature=300)

    def warnings(last):
        reply = client.tool("set_material_table", model_id=model_id, name="steel", temperatures=[293.15, last], conductivity=[14, 16])
        assert not reply["isError"], reply
        reply = client.tool("solve_steady", model_id=model_id)
        assert not reply["isError"], reply
        return [warning for warning in reply["structuredContent"].get("warnings", []) if "table of material" in warning]

    assert len(warnings(400)) == 1
    assert warnings(1000) == []


def test_tool_errors_are_results_not_protocol_errors(client):
    reply = client.tool("solve_steady", model_id="nope")
    assert reply["isError"] and "new_model" in reply["content"][0]["text"]
    model_id = client.tool("new_model")["structuredContent"]["model_id"]
    reply = client.tool("fix_temperature", model_id=model_id, surface="left", temperature=-5)
    assert reply["isError"] and "temperature" in reply["content"][0]["text"]


def test_export_geometry(client):
    model_id = client.tool("new_model")["structuredContent"]["model_id"]

    def export(**known):
        reply = client.tool("export_geometry", model_id=model_id, **known)
        assert not reply["isError"], reply
        return reply["structuredContent"]

    assert export()["path"] is None                                          # nothing to show yet
    client.tool("create_voxel_grid", model_id=model_id, size=[0.1, 0.01, 0.01], voxel_size=0.005)
    grid = export()
    lines = Path(grid["path"]).read_text().splitlines()
    corners = [tuple(map(float, line.split()[1:])) for line in lines if line.startswith("v ")]
    assert max(corner[0] for corner in corners) == 100 and min(corner[0] for corner in corners) == 0      # mm
    assert sum(line.startswith("f ") for line in lines) == 2 * (20 * 2 + 20 * 2 + 2 * 2)
    assert "path" not in export(known_revision=grid["revision"])
    client.tool("set_material", model_id=model_id, name="steel", conductivity=50)
    assert export()["revision"] == grid["revision"]                          # a material does not change the shape
    client.tool("subtract_box", model_id=model_id, name="slot", min=[0, 0, 0], max=[0.05, 0.005, 0.01])
    assert export()["revision"] > grid["revision"]


@pytest.mark.skipif(not GmshMesher.available(), reason="gmsh is not installed")
def test_export_part_before_meshing(client):
    model_id = client.tool("new_model")["structuredContent"]["model_id"]
    client.tool("create_part", model_id=model_id)
    client.tool("add_box", model_id=model_id, name="plate", min=[0, 0, 0], max=[0.02, 0.01, 0.003])
    client.tool("subtract_cylinder", model_id=model_id, name="hole", center=[0.01, 0.005, 0], axis="z", radius=0.002)
    reply = client.tool("export_geometry", model_id=model_id)["structuredContent"]
    assert reply["path"].endswith(".brep") and "CASCADE Topology" in Path(reply["path"]).read_text()[:300]

"""The MCP server, tested the way a client sees it: a child process and JSON lines."""
import json
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
from meshing.gmsh_mesher import GmshMesher  # noqa: E402

META = {"io.modelcontextprotocol/protocolVersion": "2026-07-28",
        "io.modelcontextprotocol/clientInfo": {"name": "test", "version": "1"},
        "io.modelcontextprotocol/clientCapabilities": {}}


class Client:
    def __init__(self):
        self.p = subprocess.Popen([sys.executable, str(ROOT / "python" / "mcp_server.py")], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8")
        self.n = 0

    def send(self, message):
        self.p.stdin.write(json.dumps({"jsonrpc": "2.0", **message}) + "\n")
        self.p.stdin.flush()

    def request(self, method, params=None, meta=META):
        self.n += 1
        self.send({"id": self.n, "method": method, "params": {**(params or {}), **({"_meta": meta} if meta else {})}})
        reply = json.loads(self.p.stdout.readline())
        assert reply["id"] == self.n
        return reply

    def tool(self, tool_name, /, **arguments):
        return self.request("tools/call", {"name": tool_name, "arguments": arguments})["result"]


@pytest.fixture
def client():
    c = Client()
    yield c
    c.p.stdin.close()
    assert c.p.wait(timeout=10) == 0            # closing stdin must end the server


def test_discover_and_list(client):
    d = client.request("server/discover")["result"]
    assert d["resultType"] == "complete" and "2026-07-28" in d["supportedVersions"] and "Units" in d["instructions"]
    tools = {t["name"]: t for t in client.request("tools/list")["result"]["tools"]}
    names = {f["name"] for f in json.loads((ROOT / "schemas" / "api.json").read_text(encoding="utf-8"))["functions"]}
    assert set(tools) == names | {"new_model", "delete_model", "export_geometry"}
    assert all("model_id" in tools[n]["inputSchema"]["required"] for n in names)


def test_version_errors(client):
    e = client.request("tools/list", meta={"io.modelcontextprotocol/protocolVersion": "1900-01-01"})["error"]
    assert e["code"] == -32022 and e["data"]["supported"] == ["2026-07-28"]
    assert client.request("tools/list", meta=None)["error"]["code"] == -32602
    assert client.request("no/such")["error"]["code"] == -32601


def test_legacy_handshake(client):
    r = client.request("initialize", {"protocolVersion": "2025-06-18", "capabilities": {}}, meta=None)["result"]
    assert r["protocolVersion"] == "2025-06-18"
    client.send({"method": "notifications/initialized"})
    assert client.request("tools/list", meta=None)["result"]["tools"]


def test_steady_bar_and_separate_models(client):
    m = client.tool("new_model")["structuredContent"]["model_id"]
    other = client.tool("new_model")["structuredContent"]["model_id"]
    client.tool("create_voxel_grid", model_id=m, size=[0.1, 0.01, 0.01], voxel_size=0.005)
    assert client.tool("describe_model", model_id=other)["isError"]          # the other model is still empty
    client.tool("set_material", model_id=m, name="steel", conductivity=50)
    client.tool("fix_temperature", model_id=m, surface="left", temperature=400)
    client.tool("fix_temperature", model_id=m, surface="right", temperature=300)
    assert not client.tool("solve_steady", model_id=m)["isError"]
    q = client.tool("query_heat_flow", model_id=m, surface="left")["structuredContent"]
    # k A dT / L = 50 * 1e-4 * 100 / 0.1 = 5 W
    assert any(isinstance(v, float) and abs(v - 5) < 1e-3 for v in q.values()), q


def test_warns_when_a_solve_leaves_the_material_table(client):
    m = client.tool("new_model")["structuredContent"]["model_id"]
    client.tool("create_voxel_grid", model_id=m, size=[0.1, 0.01, 0.01], voxel_size=0.005)
    client.tool("fix_temperature", model_id=m, surface="left", temperature=900)
    client.tool("fix_temperature", model_id=m, surface="right", temperature=300)

    def warnings(last):
        r = client.tool("set_material_table", model_id=m, name="steel", temperatures=[293.15, last], conductivity=[14, 16])
        assert not r["isError"], r
        r = client.tool("solve_steady", model_id=m)
        assert not r["isError"], r
        return [w for w in r["structuredContent"].get("warnings", []) if "table of material" in w]

    assert len(warnings(400)) == 1
    assert warnings(1000) == []


def test_tool_errors_are_results_not_protocol_errors(client):
    r = client.tool("solve_steady", model_id="nope")
    assert r["isError"] and "new_model" in r["content"][0]["text"]
    m = client.tool("new_model")["structuredContent"]["model_id"]
    r = client.tool("fix_temperature", model_id=m, surface="left", temperature=-5)
    assert r["isError"] and "temperature" in r["content"][0]["text"]


def test_export_geometry(client):
    m = client.tool("new_model")["structuredContent"]["model_id"]

    def export(**known):
        r = client.tool("export_geometry", model_id=m, **known)
        assert not r["isError"], r
        return r["structuredContent"]

    assert export()["path"] is None                                          # nothing to show yet
    client.tool("create_voxel_grid", model_id=m, size=[0.1, 0.01, 0.01], voxel_size=0.005)
    grid = export()
    lines = Path(grid["path"]).read_text().splitlines()
    corners = [tuple(map(float, x.split()[1:])) for x in lines if x.startswith("v ")]
    assert max(c[0] for c in corners) == 100 and min(c[0] for c in corners) == 0      # mm
    assert sum(x.startswith("f ") for x in lines) == 2 * (20 * 2 + 20 * 2 + 2 * 2)
    assert "path" not in export(known_revision=grid["revision"])
    client.tool("set_material", model_id=m, name="steel", conductivity=50)
    assert export()["revision"] == grid["revision"]                          # a material does not change the shape
    client.tool("subtract_box", model_id=m, name="slot", min=[0, 0, 0], max=[0.05, 0.005, 0.01])
    assert export()["revision"] > grid["revision"]


@pytest.mark.skipif(not GmshMesher.available(), reason="gmsh is not installed")
def test_export_part_before_meshing(client):
    m = client.tool("new_model")["structuredContent"]["model_id"]
    client.tool("create_part", model_id=m)
    client.tool("add_box", model_id=m, name="plate", min=[0, 0, 0], max=[0.02, 0.01, 0.003])
    client.tool("subtract_cylinder", model_id=m, name="hole", center=[0.01, 0.005, 0], axis="z", radius=0.002)
    r = client.tool("export_geometry", model_id=m)["structuredContent"]
    assert r["path"].endswith(".brep") and "CASCADE Topology" in Path(r["path"]).read_text()[:300]

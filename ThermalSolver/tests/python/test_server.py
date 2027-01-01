"""The solver process as the workbench sees it: a child process and JSON lines."""
import json
import queue
import subprocess
import sys
import threading
import time
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT.parent / "Meshing" / "python"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from mesh_fixtures import write_hex_msh  # noqa: E402
from meshing.netgen_mesher import NetgenMesher  # noqa: E402

needs_netgen = pytest.mark.skipif(not NetgenMesher.available(), reason="netgen is not installed")
STEEL = {"name": "steel", "conductivity": 50, "density": 7900, "specific_heat": 480}
BRACKET_STEP = ROOT / "tests" / "python" / "data" / "welded-bracket.step"


class Workbench:
    def __init__(self):
        self.process = subprocess.Popen([sys.executable, str(ROOT / "python" / "server.py")], stdin=subprocess.PIPE,
                                        stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True, encoding="utf-8")
        self.seen = []
        self._lines = queue.Queue()
        self._id = 0
        threading.Thread(target=lambda: [self._lines.put(json.loads(line)) for line in self.process.stdout], daemon=True).start()

    def send(self, kind, **data):
        self.process.stdin.write(json.dumps({"type": kind, **data}) + "\n")
        self.process.stdin.flush()

    def wait(self, kind, seconds=30, **expected):
        """The next message of this kind with these values; all messages up to it are added to 'seen'."""
        end = time.monotonic() + seconds
        while True:
            message = self._lines.get(timeout=max(0.01, end - time.monotonic()))
            self.seen.append(message)
            if message["type"] == kind and expected.items() <= message.items():
                return message

    def ask(self, tool, /, **arguments):
        self._id += 1
        self.send("call", id=self._id, name=tool, arguments=arguments)
        return self._id

    def call(self, tool, /, **arguments):
        return self.wait("reply", id=self.ask(tool, **arguments))


@pytest.fixture
def bench():
    workbench = Workbench()
    workbench.wait("ready")
    yield workbench
    workbench.process.stdin.close()
    assert workbench.process.wait(timeout=10) == 0             # closing stdin must end the process


@pytest.fixture
def block_mesh(tmp_path):
    return write_hex_msh(tmp_path / "block.msh", (0.05, 0.05, 0.05), (10, 10, 10))


def test_start_sends_the_tools(bench):
    model = bench.seen[0]
    names = {function["name"] for function in json.loads((ROOT / "schemas" / "api.json").read_text(encoding="utf-8"))["functions"]}
    assert model["type"] == "model" and model["model"] is None and "import_cad" in model["message"]
    assert {tool["name"] for tool in model["tools"]} == names


def test_the_model_arrives_before_the_reply(bench, block_mesh):
    bench.seen.clear()
    assert bench.call("load_mesh", path=block_mesh)["ok"]
    model = next(message for message in bench.seen if message["type"] == "model")
    assert model["model"]["nodes"] == 11 ** 3
    tool = next(tool for tool in model["tools"] if tool["name"] == "fix_temperature")
    assert "xmin" in tool["parameters"]["properties"]["surface"]["enum"]
    reply = bench.call("fix_temperature", surface="nowhere", temperature=300)
    assert not reply["ok"] and "Available" in reply["error"]


def test_geometry_of_loaded_mesh(bench, tmp_path):
    bar = write_hex_msh(tmp_path / "bar.msh", (0.1, 0.01, 0.01), (20, 2, 2))
    other = write_hex_msh(tmp_path / "other.msh", (0.05, 0.01, 0.01), (10, 2, 2))
    bench.call("load_mesh", path=bar)
    lines = Path(bench.wait("geometry")["path"]).read_text().splitlines()
    corners = [float(line.split()[1]) for line in lines if line.startswith("v ")]
    assert min(corners) == 0 and max(corners) == 100                                       # mm
    assert sum(line.startswith("f ") for line in lines) == 2 * (20 * 2 + 20 * 2 + 2 * 2)
    bench.seen.clear()
    bench.call("set_material", **STEEL)
    bench.call("load_mesh", path=other)
    bench.wait("geometry")
    assert sum(message["type"] == "geometry" for message in bench.seen) == 1               # a material does not change the shape


@needs_netgen
def test_geometry_of_imported_cad_before_meshing(bench):
    assert bench.call("import_cad", path=str(BRACKET_STEP))["ok"]
    first = bench.wait("geometry")
    path = first["path"]
    assert path.endswith(".brep") and "CASCADE Topology" in Path(path).read_text()[:300]
    assert first["mesh_path"] is None

    # After generate_mesh, the CAD .brep is kept and a surface mesh .obj is sent for overlay.
    assert bench.call("generate_mesh", element_size=0.012)["ok"]
    meshed = bench.wait("geometry")
    assert meshed["path"] == path
    assert meshed["mesh_path"] and meshed["mesh_path"].endswith(".obj")
    lines = Path(meshed["mesh_path"]).read_text().splitlines()
    assert any(line.startswith("v ") for line in lines) and any(line.startswith("f ") for line in lines)


def test_progress_and_cancel_of_a_solve(bench, block_mesh):
    bench.call("load_mesh", path=block_mesh)
    bench.call("set_material", **STEEL)
    solve = bench.ask("solve_transient", end_time=90000, time_step=1)
    waiting = bench.ask("describe_model")
    progress = bench.wait("progress")
    assert 0 < progress["fraction"] < 1 and "of 9e+04 s" in progress["text"]
    bench.send("cancel", id=waiting)                           # a call that waits
    bench.send("cancel", id=solve)                             # the running one
    assert bench.wait("reply", 10, id=solve)["error"] == "cancelled by the user"
    assert bench.wait("reply", 10, id=waiting)["error"] == "cancelled by the user"
    assert bench.call("describe_model")["ok"]                  # the model is still there, and an old cancel does no harm


@needs_netgen
def test_cancel_of_a_mesh(bench):
    bench.call("import_cad", path=str(BRACKET_STEP))
    mesh = bench.ask("generate_mesh", element_size=0.001)
    assert bench.wait("progress")["text"] == "Meshing"
    bench.send("cancel", id=mesh)
    assert bench.wait("reply", 10, id=mesh)["error"] == "cancelled by the user"
    assert bench.call("generate_mesh", element_size=0.01)["ok"]


def test_restore_rebuilds_the_model(bench, tmp_path, block_mesh):
    first = write_hex_msh(tmp_path / "first.msh", (1.0, 1.0, 1.0), (2, 2, 2))
    calls = [("load_mesh", {"path": first}), ("set_solver_options", {"method": "picard"}),
             ("load_mesh", {"path": block_mesh}), ("set_material", STEEL), ("fix_temperature", {"surface": "left", "temperature": 400}),
             ("solve_steady", {})]
    bench.seen.clear()
    bench.send("restore", history=[{"role": "user", "content": "x"}],
               calls=[{"name": name, "arguments": arguments} for name, arguments in calls])
    assert bench.wait("restored")["errors"] == []
    models = [message["model"] for message in bench.seen if message["type"] == "model"]
    assert len(models) == 1 and models[0]["nodes"] == 11 ** 3 and len(models[0]["boundary_conditions"]) == 1
    assert models[0]["results"] == "none"


def test_a_chat_that_cannot_reach_its_model(bench):
    bench.send("chat", chat=7, text="hello", endpoint={"base_url": "http://127.0.0.1:1"})
    assert "no connection" in bench.wait("chat_finished", chat=7)["error"]

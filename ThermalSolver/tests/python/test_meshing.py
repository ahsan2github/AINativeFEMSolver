"""Meshing through the tools: the mesher interface with a stand-in mesher, and the Gmsh backend."""
import json
import math
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
from fem3d_tools import ToolRunner  # noqa: E402
from meshing import Box, Mesher, MesherError, register_mesher  # noqa: E402
from meshing.gmsh_mesher import GmshMesher  # noqa: E402

needs_gmsh = pytest.mark.skipif(not GmshMesher.available(), reason="gmsh is not installed")


def ok(reply):
    assert reply["ok"], reply.get("error")
    return reply["result"]


def error(reply):
    assert not reply["ok"], reply
    return reply["error"]


class BrickMesher(Mesher):
    """A complete second mesher: one box-shaped solid, filled with hexahedra."""
    name = "brick"

    def __init__(self, pyfem3d):
        self._pyfem3d = pyfem3d

    def generate(self, part, options):
        if len(part.operations) != 1 or not isinstance(part.operations[0].shape, Box):
            raise MesherError("the brick mesher can only mesh a single box")
        op = part.operations[0]
        n = [max(1, round((b - a) / options.element_size)) for a, b in zip(op.shape.min, op.shape.max)]
        nodes = [tuple(a + (b - a) * i / m for a, b, i, m in zip(op.shape.min, op.shape.max, ijk, n))
                 for ijk in ((i, j, k) for k in range(n[2] + 1) for j in range(n[1] + 1) for i in range(n[0] + 1))]

        def node(i, j, k):
            return (k * (n[1] + 1) + j) * (n[0] + 1) + i

        corners = ((0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1))
        ids = [node(i + a, j + b, k + c) for k in range(n[2]) for j in range(n[1]) for i in range(n[0]) for a, b, c in corners]
        return self._pyfem3d.MeshData(self.name, nodes, [self._pyfem3d.CellBlock("hex8", op.name, ids)])


register_mesher("brick", BrickMesher)

BAR = [
    ("create_part", {}),
    ("add_box", {"name": "bar", "min": [0, 0, 0], "max": [0.1, 0.01, 0.01]}),
    ("generate_mesh", {"element_size": 0.005}),
    ("set_material", {"name": "m", "conductivity": 200, "solid": "bar"}),
    ("fix_temperature", {"surface": "left", "temperature": 373.15}),
    ("fix_temperature", {"surface": "right", "temperature": 293.15}),
    ("solve_steady", {}),
]


@pytest.mark.parametrize("mesher", ["brick", pytest.param("gmsh", marks=needs_gmsh)])
def test_the_same_tool_calls_work_with_any_mesher(mesher):
    r = ToolRunner(mesher=mesher)
    replies = [ok(r.call(*c)) for c in BAR]
    assert replies[2]["source"] == mesher
    assert ok(r.call("query_heat_flow", {"surface": "left"}))["heat_flow"] == pytest.approx(16, rel=1e-6)
    names = {t["function"]["name"]: t["function"]["parameters"]["properties"] for t in r.tools()}
    assert names["assign_material"]["solid"]["enum"] == ["bar"]


def test_errors_from_the_mesher_reach_the_model():
    r = ToolRunner(mesher="brick")
    ok(r.call("create_part"))
    ok(r.call("add_sphere", {"name": "ball", "center": [0, 0, 0], "radius": 0.01}))
    assert "single box" in error(r.call("generate_mesh", {"element_size": 0.005}))
    with pytest.raises(ValueError, match="unknown mesher 'netgen'. Available: gmsh, brick"):
        ToolRunner(mesher="netgen").part.mesher


def test_part_workflow_errors():
    r = ToolRunner(mesher="brick")
    box = {"min": [0, 0, 0], "max": [0.01, 0.01, 0.01]}
    assert "create_part first" in error(r.call("add_box", {"name": "a", **box}))
    assert "create_part first" in error(r.call("generate_mesh", {"element_size": 0.005}))
    ok(r.call("create_part"))
    assert "add a solid first" in error(r.call("generate_mesh", {"element_size": 0.005}))
    assert "add a solid first" in error(r.call("subtract_box", {"name": "a", **box}))
    ok(r.call("add_box", {"name": "a", **box}))
    assert "already has" in error(r.call("add_box", {"name": "a", **box}))
    assert "built-in" in error(r.call("add_box", {"name": "top", **box}))
    assert "min" in error(r.call("add_box", {"name": "b", "min": [0, 0, 0], "max": [0, 1, 1]}))
    assert "generate_mesh first" in error(r.call("set_material", {"name": "m", "conductivity": 1}))
    assert "all three" in error(r.call("generate_mesh", {"element_size": 0.005, "fine_size": 0.001}))
    ok(r.call("generate_mesh", {"element_size": 0.005}))
    ok(r.call("set_material", {"name": "m", "conductivity": 1}))
    ok(r.call("subtract_box", {"name": "slot", "min": [0, 0, 0.005], "max": [0.005, 0.01, 0.01]}))   # mesh is now old
    assert "generate_mesh first" in error(r.call("describe_model"))
    # A voxel grid closes the part, and subtract_* works on voxels again.
    ok(r.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}))
    assert ok(r.call("subtract_box", {"name": "slot", **box, "max": [0.005, 0.01, 0.005]}))["removed_voxels"] == 250


@needs_gmsh
def test_gmsh_pipe_wall_matches_the_analytic_solution():
    r1, r2, L, k = 0.005, 0.01, 0.02, 15.0
    r = ToolRunner()
    ok(r.call("create_part"))
    ok(r.call("add_cylinder", {"name": "pipe", "center": [0, 0, 0], "axis": "z", "radius": r2, "length": L}))
    ok(r.call("subtract_cylinder", {"name": "bore", "center": [0, 0, 0], "axis": "z", "radius": r1}))
    m = ok(r.call("generate_mesh", {"element_size": 0.0025}))
    assert {"bore", "pipe_side", "zmax", "zmin"} <= set(m["surfaces"]) and "xmin" not in m["surfaces"]
    assert m["solids"][0]["volume"] == pytest.approx(math.pi * (r2**2 - r1**2) * L, rel=1e-3)
    surfaces = {s["name"]: s for s in ok(r.call("describe_model"))["surfaces"]}
    assert surfaces["bore"]["area"] == pytest.approx(2 * math.pi * r1 * L, rel=1e-3)
    assert surfaces["pipe_side"]["area"] == pytest.approx(2 * math.pi * r2 * L, rel=1e-3)
    ok(r.call("set_material", {"name": "m", "conductivity": k}))
    ok(r.call("fix_temperature", {"surface": "bore", "temperature": 400}))
    ok(r.call("fix_temperature", {"surface": "pipe_side", "temperature": 300}))
    ok(r.call("solve_steady"))
    q = 2 * math.pi * k * L * 100 / math.log(r2 / r1)
    assert ok(r.call("query_heat_flow", {"surface": "bore"}))["heat_flow"] == pytest.approx(q, rel=2e-3)


@needs_gmsh
def test_gmsh_overlap_cut_order_and_remeshing():
    r = ToolRunner()
    cube = {"min": [0, 0, 0], "max": [0.01, 0.01, 0.01]}
    ok(r.call("create_part"))
    ok(r.call("add_box", {"name": "body", **cube}))
    ok(r.call("subtract_sphere", {"name": "dimple", "center": [0.005, 0.005, 0.01], "radius": 0.002}))
    ok(r.call("add_box", {"name": "insert", "min": [0, 0, 0], "max": [0.01, 0.01, 0.004]}))        # takes the overlap
    m = ok(r.call("generate_mesh", {"element_size": 0.003}))
    volume = {s["name"]: s["volume"] for s in m["solids"]}
    assert volume["insert"] == pytest.approx(4e-7, rel=1e-9)
    assert volume["body"] == pytest.approx(6e-7 - 2 / 3 * math.pi * 0.002**3, rel=2e-3)
    assert {"dimple", "body", "insert"} <= set(m["surfaces"])
    ok(r.call("set_material", {"name": "a", "conductivity": 10}))
    ok(r.call("set_material", {"name": "b", "conductivity": 100, "solid": "insert"}))
    ok(r.call("fix_temperature", {"surface": "bottom", "temperature": 300}))
    ok(r.call("add_heat_flux", {"surface": "dimple", "power": 2}))
    ok(r.call("solve_steady"))
    assert ok(r.call("query_heat_flow", {"surface": "bottom"}))["heat_flow"] == pytest.approx(-2, rel=1e-6)
    # Refine near the dimple: more nodes, same model.
    fine = ok(r.call("generate_mesh", {"element_size": 0.003, "fine_size": 0.0006, "fine_min": [0.002, 0.002, 0.007],
                                       "fine_max": [0.008, 0.008, 0.01]}))
    assert fine["nodes"] > 2 * m["nodes"] and "warnings" not in fine
    ok(r.call("solve_steady"))
    assert ok(r.call("query_heat_flow", {"surface": "bottom"}))["heat_flow"] == pytest.approx(-2, rel=1e-6)
    # A cut that misses the part, and sizes that give a huge mesh.
    ok(r.call("subtract_sphere", {"name": "miss", "center": [1, 1, 1], "radius": 0.001}))
    assert "'miss' leaves no surface" in ok(r.call("generate_mesh", {"element_size": 0.003}))["warnings"][0]
    assert "more than the limit" in error(r.call("generate_mesh", {"element_size": 0.0001}))
    ok(r.call("subtract_box", {"name": "all", "min": [-1, -1, -1], "max": [1, 1, 1]}))
    assert "remove all of it" in error(r.call("generate_mesh", {"element_size": 0.003}))


@needs_gmsh
def test_gmsh_cad_and_mesh_files(tmp_path):
    script = f"""
import gmsh
gmsh.initialize(); gmsh.option.setNumber("General.Terminal", 0)
gmsh.option.setString("Geometry.OCCTargetUnit", "MM")
gmsh.model.occ.addBox(0, 0, 0, 20, 10, 5); gmsh.model.occ.synchronize()
gmsh.write({str(tmp_path / 'block.step')!r})
gmsh.model.addPhysicalGroup(3, [1], name="Block"); gmsh.model.addPhysicalGroup(2, [6], name="heated")
gmsh.option.setNumber("Mesh.MeshSizeMax", 4); gmsh.model.mesh.generate(3)
gmsh.option.setNumber("Mesh.MshFileVersion", 4.1); gmsh.write({str(tmp_path / 'v41.msh')!r})
gmsh.option.setNumber("Mesh.MshFileVersion", 2.2); gmsh.write({str(tmp_path / 'v22.msh')!r})
"""
    subprocess.run([sys.executable, "-c", script], check=True)
    r = ToolRunner()
    for name in ("v41.msh", "v22.msh"):                       # 2.2 goes through Gmsh
        m = ok(r.call("load_mesh", {"path": str(tmp_path / name), "scale": 0.001}))
        assert m["solids"][0]["name"] == "block" and m["solids"][0]["volume"] == pytest.approx(1e-6, rel=1e-9)
        assert "heated" in m["surfaces"]
    assert "scale 0.001" in ok(r.call("load_mesh", {"path": str(tmp_path / "v41.msh")}))["warnings"][0]
    ok(r.call("create_part"))
    ok(r.call("import_cad", {"name": "block", "path": str(tmp_path / "block.step")}))
    ok(r.call("subtract_cylinder", {"name": "hole", "center": [0.01, 0.005, 0], "axis": "z", "radius": 0.002}))
    m = ok(r.call("generate_mesh", {"element_size": 0.003}))
    assert m["solids"][0]["volume"] == pytest.approx(1e-6 - math.pi * 0.002**2 * 0.005, rel=1e-3)
    assert {"hole", "face_1", "face_7", "zmax"} <= set(m["surfaces"])
    assert "no file" in error(r.call("import_cad", {"name": "x", "path": "nowhere.step"}))
    (tmp_path / "bad.step").write_text("not a CAD file")
    ok(r.call("import_cad", {"name": "bad", "path": str(tmp_path / "bad.step")}))
    assert "CAD file" in error(r.call("generate_mesh", {"element_size": 0.003}))
    (tmp_path / "bad.msh").write_text("hello")
    assert "not a Gmsh mesh file" in error(r.call("load_mesh", {"path": str(tmp_path / "bad.msh")}))


@needs_gmsh
def test_gmsh_timeout_is_reported():
    r = ToolRunner()
    r.part = type(r.part)(r.session, r.pyfem3d, GmshMesher(r.pyfem3d, timeout=0.01))
    ok(r.call("create_part"))
    ok(r.call("add_sphere", {"name": "ball", "center": [0, 0, 0], "radius": 0.01}))
    assert "took longer" in error(r.call("generate_mesh", {"element_size": 0.005}))


@needs_gmsh
def test_example_heat_sink_runs(tmp_path):
    calls = json.loads((ROOT / "examples" / "heat_sink_gmsh.json").read_text())
    for c in calls:
        if c["name"] == "export_vtk":
            c["arguments"]["path"] = str(tmp_path / "heat_sink")
    r = ToolRunner()
    replies = {c["name"]: ok(r.call(c["name"], c["arguments"])) for c in calls}
    assert replies["query_energy_balance"]["relative_imbalance"] < 1e-9
    assert replies["query_energy_balance"]["generated"] == pytest.approx(5)

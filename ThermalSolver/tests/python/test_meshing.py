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

    def generate(self, part, options, output):
        if len(part.operations) != 1 or not isinstance(part.operations[0].shape, Box):
            raise MesherError("the brick mesher can only mesh a single box")
        op = part.operations[0]
        counts = [max(1, round((b - a) / options.element_size)) for a, b in zip(op.shape.min, op.shape.max)]
        nodes = [tuple(a + (b - a) * i / m for a, b, i, m in zip(op.shape.min, op.shape.max, ijk, counts))
                 for ijk in ((i, j, k) for k in range(counts[2] + 1) for j in range(counts[1] + 1) for i in range(counts[0] + 1))]

        def node(i, j, k):
            return (k * (counts[1] + 1) + j) * (counts[0] + 1) + i

        corners = ((0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1))
        ids = [node(i + a, j + b, k + call) for k in range(counts[2]) for j in range(counts[1]) for i in range(counts[0]) for a, b, call in corners]
        cells = [ids[start:start + 8] for start in range(0, len(ids), 8)]
        # One volume entity (dimension 3, tag 1) in physical group 1; Gmsh element type 5 is the hexahedron.
        bounds = " ".join(map(str, (*op.shape.min, *op.shape.max)))
        lines = ["$MeshFormat", "4.1 0 8", "$EndMeshFormat", "$PhysicalNames", "1", f'3 1 "{op.name}"', "$EndPhysicalNames",
                 "$Entities", "0 0 0 1", f"1 {bounds} 1 1 0", "$EndEntities",
                 "$Nodes", f"1 {len(nodes)} 1 {len(nodes)}", f"3 1 0 {len(nodes)}", *(str(tag + 1) for tag in range(len(nodes))),
                 *(" ".join(map(str, point)) for point in nodes), "$EndNodes",
                 "$Elements", f"1 {len(cells)} 1 {len(cells)}", f"3 1 5 {len(cells)}",
                 *(" ".join(map(str, (tag, *(corner + 1 for corner in cell)))) for tag, cell in enumerate(cells, 1)), "$EndElements"]
        Path(output).write_text("\n".join(lines) + "\n", encoding="utf-8")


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
    runner = ToolRunner(mesher=mesher)
    replies = [ok(runner.call(*call)) for call in BAR]
    assert replies[2]["source"] == mesher
    assert ok(runner.call("query_heat_flow", {"surface": "left"}))["heat_flow"] == pytest.approx(16, rel=1e-6)
    names = {tool["function"]["name"]: tool["function"]["parameters"]["properties"] for tool in runner.tools()}
    assert names["assign_material"]["solid"]["enum"] == ["bar"]


def test_errors_from_the_mesher_reach_the_model():
    runner = ToolRunner(mesher="brick")
    ok(runner.call("create_part"))
    ok(runner.call("add_sphere", {"name": "ball", "center": [0, 0, 0], "radius": 0.01}))
    assert "single box" in error(runner.call("generate_mesh", {"element_size": 0.005}))
    with pytest.raises(ValueError, match="unknown mesher 'netgen'. Available: gmsh, brick"):
        ToolRunner(mesher="netgen").part.mesher


def test_part_workflow_errors():
    runner = ToolRunner(mesher="brick")
    box = {"min": [0, 0, 0], "max": [0.01, 0.01, 0.01]}
    assert "create_part first" in error(runner.call("add_box", {"name": "a", **box}))
    assert "create_part first" in error(runner.call("generate_mesh", {"element_size": 0.005}))
    ok(runner.call("create_part"))
    assert "add a solid first" in error(runner.call("generate_mesh", {"element_size": 0.005}))
    assert "add a solid first" in error(runner.call("subtract_box", {"name": "a", **box}))
    ok(runner.call("add_box", {"name": "a", **box}))
    assert "already has" in error(runner.call("add_box", {"name": "a", **box}))
    assert "built-in" in error(runner.call("add_box", {"name": "top", **box}))
    assert "min" in error(runner.call("add_box", {"name": "b", "min": [0, 0, 0], "max": [0, 1, 1]}))
    assert "generate_mesh first" in error(runner.call("set_material", {"name": "m", "conductivity": 1}))
    assert "all three" in error(runner.call("generate_mesh", {"element_size": 0.005, "fine_size": 0.001}))
    ok(runner.call("generate_mesh", {"element_size": 0.005}))
    ok(runner.call("set_material", {"name": "m", "conductivity": 1}))
    ok(runner.call("subtract_box", {"name": "slot", "min": [0, 0, 0.005], "max": [0.005, 0.01, 0.01]}))   # mesh is now old
    assert "generate_mesh first" in error(runner.call("describe_model"))
    # A voxel grid closes the part, and subtract_* works on voxels again.
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}))
    assert ok(runner.call("subtract_box", {"name": "slot", **box, "max": [0.005, 0.01, 0.005]}))["removed_voxels"] == 250


@needs_gmsh
def test_gmsh_pipe_wall_matches_the_analytic_solution():
    r1, r2, L, k = 0.005, 0.01, 0.02, 15.0
    runner = ToolRunner()
    ok(runner.call("create_part"))
    ok(runner.call("add_cylinder", {"name": "pipe", "center": [0, 0, 0], "axis": "z", "radius": r2, "length": L}))
    ok(runner.call("subtract_cylinder", {"name": "bore", "center": [0, 0, 0], "axis": "z", "radius": r1}))
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.0025}))
    assert {"bore", "pipe_side", "zmax", "zmin"} <= set(mesh["surfaces"]) and "xmin" not in mesh["surfaces"]
    assert mesh["solids"][0]["volume"] == pytest.approx(math.pi * (r2**2 - r1**2) * L, rel=1e-3)
    surfaces = {surface["name"]: surface for surface in ok(runner.call("describe_model"))["surfaces"]}
    assert surfaces["bore"]["area"] == pytest.approx(2 * math.pi * r1 * L, rel=1e-3)
    assert surfaces["pipe_side"]["area"] == pytest.approx(2 * math.pi * r2 * L, rel=1e-3)
    ok(runner.call("set_material", {"name": "m", "conductivity": k}))
    ok(runner.call("fix_temperature", {"surface": "bore", "temperature": 400}))
    ok(runner.call("fix_temperature", {"surface": "pipe_side", "temperature": 300}))
    ok(runner.call("solve_steady"))
    q = 2 * math.pi * k * L * 100 / math.log(r2 / r1)
    assert ok(runner.call("query_heat_flow", {"surface": "bore"}))["heat_flow"] == pytest.approx(q, rel=2e-3)


@needs_gmsh
def test_gmsh_overlap_cut_order_and_remeshing():
    runner = ToolRunner()
    cube = {"min": [0, 0, 0], "max": [0.01, 0.01, 0.01]}
    ok(runner.call("create_part"))
    ok(runner.call("add_box", {"name": "body", **cube}))
    ok(runner.call("subtract_sphere", {"name": "dimple", "center": [0.005, 0.005, 0.01], "radius": 0.002}))
    ok(runner.call("add_box", {"name": "insert", "min": [0, 0, 0], "max": [0.01, 0.01, 0.004]}))        # takes the overlap
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.003}))
    volume = {solid["name"]: solid["volume"] for solid in mesh["solids"]}
    assert volume["insert"] == pytest.approx(4e-7, rel=1e-9)
    assert volume["body"] == pytest.approx(6e-7 - 2 / 3 * math.pi * 0.002**3, rel=2e-3)
    assert {"dimple", "body", "insert"} <= set(mesh["surfaces"])
    ok(runner.call("set_material", {"name": "a", "conductivity": 10}))
    ok(runner.call("set_material", {"name": "b", "conductivity": 100, "solid": "insert"}))
    ok(runner.call("fix_temperature", {"surface": "bottom", "temperature": 300}))
    ok(runner.call("add_heat_flux", {"surface": "dimple", "power": 2}))
    ok(runner.call("solve_steady"))
    assert ok(runner.call("query_heat_flow", {"surface": "bottom"}))["heat_flow"] == pytest.approx(-2, rel=1e-6)
    # Refine near the dimple: more nodes, same model.
    fine = ok(runner.call("generate_mesh", {"element_size": 0.003, "fine_size": 0.0006, "fine_min": [0.002, 0.002, 0.007],
                                       "fine_max": [0.008, 0.008, 0.01]}))
    assert fine["nodes"] > 2 * mesh["nodes"] and "warnings" not in fine
    ok(runner.call("solve_steady"))
    assert ok(runner.call("query_heat_flow", {"surface": "bottom"}))["heat_flow"] == pytest.approx(-2, rel=1e-6)
    # A cut that misses the part, and sizes that give a huge mesh.
    ok(runner.call("subtract_sphere", {"name": "miss", "center": [1, 1, 1], "radius": 0.001}))
    assert "'miss' leaves no surface" in ok(runner.call("generate_mesh", {"element_size": 0.003}))["warnings"][0]
    assert "more than the limit" in error(runner.call("generate_mesh", {"element_size": 0.0001}))
    ok(runner.call("subtract_box", {"name": "all", "min": [-1, -1, -1], "max": [1, 1, 1]}))
    assert "remove all of it" in error(runner.call("generate_mesh", {"element_size": 0.003}))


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
    runner = ToolRunner()
    for name in ("v41.msh", "v22.msh"):                       # 2.2 goes through Gmsh
        mesh = ok(runner.call("load_mesh", {"path": str(tmp_path / name), "scale": 0.001}))
        assert mesh["solids"][0]["name"] == "block" and mesh["solids"][0]["volume"] == pytest.approx(1e-6, rel=1e-9)
        assert "heated" in mesh["surfaces"]
    assert "scale 0.001" in ok(runner.call("load_mesh", {"path": str(tmp_path / "v41.msh")}))["warnings"][0]
    ok(runner.call("create_part"))
    ok(runner.call("import_cad", {"name": "block", "path": str(tmp_path / "block.step")}))
    ok(runner.call("subtract_cylinder", {"name": "hole", "center": [0.01, 0.005, 0], "axis": "z", "radius": 0.002}))
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.003}))
    assert mesh["solids"][0]["volume"] == pytest.approx(1e-6 - math.pi * 0.002**2 * 0.005, rel=1e-3)
    assert {"hole", "face_1", "face_7", "zmax"} <= set(mesh["surfaces"])
    assert "no file" in error(runner.call("import_cad", {"name": "x", "path": "nowhere.step"}))
    (tmp_path / "bad.step").write_text("not a CAD file")
    ok(runner.call("import_cad", {"name": "bad", "path": str(tmp_path / "bad.step")}))
    assert "CAD file" in error(runner.call("generate_mesh", {"element_size": 0.003}))
    (tmp_path / "bad.msh").write_text("hello")
    assert "not a Gmsh mesh file" in error(runner.call("load_mesh", {"path": str(tmp_path / "bad.msh")}))


@needs_gmsh
def test_cad_bracket_mesh_and_solve():
    """A real STEP file in mm: a plate with four bolt holes, an upright with a pin hole, and two triangular ribs."""
    runner = ToolRunner()
    ok(runner.call("create_part"))
    ok(runner.call("import_cad", {"name": "bracket", "path": str(ROOT / "tests" / "python" / "data" / "welded-bracket.step")}))
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.006}))
    plate, upright, ribs = 100 * 60 * 8, 60 * 72 * 8, 2 * (30 * 30 / 2) * 6
    holes = 4 * math.pi * 4.5**2 * 8 + math.pi * 7**2 * 8
    assert [solid["name"] for solid in mesh["solids"]] == ["bracket"]
    assert mesh["solids"][0]["volume"] == pytest.approx((plate + upright + ribs - holes) * 1e-9, rel=1e-4)

    model = ok(runner.call("describe_model"))
    assert model["bounding_box_min"] == pytest.approx([-0.05, -0.03, 0], abs=1e-9)
    assert model["bounding_box_max"] == pytest.approx([0.05, 0.03, 0.08], abs=1e-9)
    faces = [surface for surface in model["surfaces"] if surface["name"].startswith("face_")]
    assert len(faces) == 21

    def face_at(*center):                                     # by position: the numbers are up to Gmsh
        found = [face for face in faces if math.dist(face["center"], center) < 1e-4]
        assert len(found) == 1, (center, found)
        return found[0]

    for x in (-0.038, 0.038):
        for y in (-0.02, 0.02):
            assert face_at(x, y, 0.004)["area"] == pytest.approx(2 * math.pi * 0.0045 * 0.008, rel=1e-3)
    pin_hole = face_at(0, 0, 0.06)
    assert pin_hole["area"] == pytest.approx(2 * math.pi * 0.007 * 0.008, rel=1e-3)

    # 10 W enter at the pin hole and leave through the bottom of the plate.
    ok(runner.call("set_material", {"name": "metal", "conductivity": 200}))
    ok(runner.call("add_heat_flux", {"surface": pin_hole["name"], "power": 10}))
    ok(runner.call("fix_temperature", {"surface": "zmin", "temperature": 300}))
    ok(runner.call("solve_steady"))
    assert ok(runner.call("query_heat_flow", {"surface": "zmin"}))["heat_flow"] == pytest.approx(-10, rel=1e-6)
    assert ok(runner.call("query_energy_balance"))["relative_imbalance"] < 1e-9
    hottest = ok(runner.call("query_temperature", {"stat": "max"}))
    assert math.dist(hottest["location"], (0, hottest["location"][1], 0.06)) == pytest.approx(0.007, rel=1e-3)   # on the pin hole
    # Hand estimate: a 60 x 8 mm strip from the pin hole down to the plate, 52 mm long.
    assert hottest["value"] - 300 == pytest.approx(10 * 0.052 / (200 * 0.06 * 0.008), rel=0.3)


@needs_gmsh
def test_gmsh_timeout_is_reported():
    runner = ToolRunner()
    runner.part = type(runner.part)(runner.session, runner.pyfem3d, GmshMesher(timeout=0.01))
    ok(runner.call("create_part"))
    ok(runner.call("add_sphere", {"name": "ball", "center": [0, 0, 0], "radius": 0.01}))
    assert "took longer" in error(runner.call("generate_mesh", {"element_size": 0.005}))


@needs_gmsh
def test_example_heat_sink_runs(tmp_path):
    calls = json.loads((ROOT / "examples" / "heat_sink_gmsh.json").read_text())
    for call in calls:
        if call["name"] == "export_vtk":
            call["arguments"]["path"] = str(tmp_path / "heat_sink")
    runner = ToolRunner()
    replies = {call["name"]: ok(runner.call(call["name"], call["arguments"])) for call in calls}
    assert replies["query_energy_balance"]["relative_imbalance"] < 1e-9
    assert replies["query_energy_balance"]["generated"] == pytest.approx(5)

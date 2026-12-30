"""Meshing through the tools: the mesher interface with a stand-in mesher, and the Gmsh backend."""
import json
import math
import subprocess
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import ToolRunner  # noqa: E402
from mesh_fixtures import write_hex_msh  # noqa: E402
from meshing import Mesher, MesherError, register_mesher  # noqa: E402
from meshing.gmsh_mesher import GmshMesher  # noqa: E402

needs_gmsh = pytest.mark.skipif(not GmshMesher.available(), reason="gmsh is not installed")
BRACKET_STEP = ROOT / "tests" / "python" / "data" / "welded-bracket.step"


def ok(reply):
    assert reply["ok"], reply.get("error")
    return reply["result"]


def error(reply):
    assert not reply["ok"], reply
    return reply["error"]


class BrickMesher(Mesher):
    """A complete second mesher: meshes a 0.1 x 0.01 x 0.01 m bar with hexahedra."""
    name = "brick"

    def generate(self, part, options, output):
        if not part.path.endswith(".step"):
            raise MesherError("the brick mesher only accepts .step files")
        size = (0.1, 0.01, 0.01)
        counts = tuple(max(1, round(length / options.element_size)) for length in size)
        write_hex_msh(Path(output), size, counts, solid=part.name)


register_mesher("brick", BrickMesher)


def make_bar_step(path: Path) -> Path:
    script = f"""
import gmsh
gmsh.initialize(readConfigFiles=False)
gmsh.option.setNumber("General.Terminal", 0)
gmsh.option.setString("Geometry.OCCTargetUnit", "MM")
gmsh.model.occ.addBox(0, 0, 0, 100, 10, 10)
gmsh.model.occ.synchronize()
gmsh.write({str(path)!r})
gmsh.finalize()
"""
    subprocess.run([sys.executable, "-c", script], check=True)
    return path


@pytest.mark.parametrize("mesher", ["brick", pytest.param("gmsh", marks=needs_gmsh)])
def test_the_same_tool_calls_work_with_any_mesher(mesher, tmp_path):
    cad_file = tmp_path / "bar.step"
    if mesher == "gmsh":
        make_bar_step(cad_file)
    else:
        cad_file.write_text("dummy", encoding="utf-8")
    calls = [
        ("import_cad", {"path": str(cad_file)}),
        ("generate_mesh", {"element_size": 0.005}),
        ("set_material", {"name": "m", "conductivity": 200, "solid": "bar"}),
        ("fix_temperature", {"surface": "left", "temperature": 373.15}),
        ("fix_temperature", {"surface": "right", "temperature": 293.15}),
        ("solve_steady", {}),
    ]
    runner = ToolRunner(mesher=mesher)
    replies = [ok(runner.call(*call)) for call in calls]
    assert replies[1]["source"] == mesher
    assert ok(runner.call("query_heat_flow", {"surface": "left"}))["heat_flow"] == pytest.approx(16, rel=1e-6)
    names = {tool["function"]["name"]: tool["function"]["parameters"]["properties"] for tool in runner.tools()}
    assert names["assign_material"]["solid"]["enum"] == ["bar"]


def test_errors_from_the_mesher_reach_the_model(tmp_path):
    runner = ToolRunner(mesher="brick")
    iges = tmp_path / "part.iges"
    iges.write_text("dummy", encoding="utf-8")
    ok(runner.call("import_cad", {"path": str(iges)}))
    assert "only accepts .step" in error(runner.call("generate_mesh", {"element_size": 0.005}))
    with pytest.raises(ValueError, match="unknown mesher 'netgen'. Available: gmsh, brick"):
        ToolRunner(mesher="netgen").part.mesher


def test_import_and_mesh_workflow_errors(tmp_path):
    runner = ToolRunner(mesher="brick")
    assert "import_cad first" in error(runner.call("generate_mesh", {"element_size": 0.005}))
    assert "no file" in error(runner.call("import_cad", {"path": "nowhere.step"}))
    cad = tmp_path / "top.step"                                # reserved surface name gets renamed safely
    cad.write_text("dummy", encoding="utf-8")
    ok(runner.call("import_cad", {"path": str(cad)}))
    assert "generate_mesh first" in error(runner.call("set_material", {"name": "m", "conductivity": 1}))
    assert "all three" in error(runner.call("generate_mesh", {"element_size": 0.005, "fine_size": 0.001}))
    assert "smaller than element_size" in error(runner.call("generate_mesh", {
        "element_size": 0.005, "fine_size": 0.005, "fine_min": [0, 0, 0], "fine_max": [0.01, 0.01, 0.01]}))
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.005}))
    assert mesh["solids"][0]["name"] == "top_part"


@needs_gmsh
def test_gmsh_cad_remeshing_and_mesh_files(tmp_path):
    script = f"""
import gmsh
gmsh.initialize(readConfigFiles=False); gmsh.option.setNumber("General.Terminal", 0)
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

    ok(runner.call("import_cad", {"path": str(tmp_path / "block.step")}))
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.004}))
    assert mesh["solids"][0]["volume"] == pytest.approx(1e-6, rel=1e-6)
    assert {"face_1", "face_6", "zmax"} <= set(mesh["surfaces"])
    ok(runner.call("set_material", {"name": "m", "conductivity": 100}))
    ok(runner.call("fix_temperature", {"surface": "bottom", "temperature": 300}))
    ok(runner.call("add_heat_flux", {"surface": "top", "power": 2}))
    ok(runner.call("solve_steady"))
    assert ok(runner.call("query_heat_flow", {"surface": "bottom"}))["heat_flow"] == pytest.approx(-2, rel=1e-6)

    # Refine near the top: more nodes, same conditions kept.
    fine = ok(runner.call("generate_mesh", {
        "element_size": 0.004, "fine_size": 0.0012, "fine_min": [0, 0, 0.003], "fine_max": [0.02, 0.01, 0.005]}))
    assert fine["nodes"] > mesh["nodes"] and "warnings" not in fine
    ok(runner.call("solve_steady"))
    assert ok(runner.call("query_heat_flow", {"surface": "bottom"}))["heat_flow"] == pytest.approx(-2, rel=1e-6)
    assert "more than the limit" in error(runner.call("generate_mesh", {"element_size": 0.0001}))

    (tmp_path / "bad.step").write_text("not a CAD file")
    ok(runner.call("import_cad", {"path": str(tmp_path / "bad.step")}))
    assert "CAD file" in error(runner.call("generate_mesh", {"element_size": 0.003}))
    (tmp_path / "bad.msh").write_text("hello")
    assert "not a Gmsh mesh file" in error(runner.call("load_mesh", {"path": str(tmp_path / "bad.msh")}))


@needs_gmsh
def test_cad_bracket_mesh_and_solve():
    """A real STEP file in mm: a plate with four bolt holes, an upright with a pin hole, and two triangular ribs."""
    runner = ToolRunner()
    ok(runner.call("import_cad", {"path": str(BRACKET_STEP)}))
    mesh = ok(runner.call("generate_mesh", {"element_size": 0.006}))
    plate, upright, ribs = 100 * 60 * 8, 60 * 72 * 8, 2 * (30 * 30 / 2) * 6
    holes = 4 * math.pi * 4.5**2 * 8 + math.pi * 7**2 * 8
    assert [solid["name"] for solid in mesh["solids"]] == ["welded_bracket"]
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
    ok(runner.call("import_cad", {"path": str(BRACKET_STEP)}))
    assert "took longer" in error(runner.call("generate_mesh", {"element_size": 0.005}))


@needs_gmsh
def test_example_bracket_runs(tmp_path):
    calls = json.loads((ROOT / "examples" / "bracket_steady.json").read_text())
    for call in calls:
        if call["name"] == "import_cad":
            call["arguments"]["path"] = str(ROOT / call["arguments"]["path"])
        if call["name"] == "export_vtk":
            call["arguments"]["path"] = str(tmp_path / "bracket")
    runner = ToolRunner()
    replies = {call["name"]: ok(runner.call(call["name"], call["arguments"])) for call in calls}
    assert replies["query_energy_balance"]["relative_imbalance"] < 1e-9
    assert replies["query_heat_flow"]["heat_flow"] < 0


@needs_gmsh
def test_define_surface_by_cad_faces_before_and_after_meshing():
    runner = ToolRunner()
    ok(runner.call("import_cad", {"path": str(BRACKET_STEP)}))
    # Naming a surface from CAD face ids right after import_cad (before meshing) succeeds and is applied on generate_mesh.
    pre = ok(runner.call("define_surface", {"name": "picked_before", "by": "cad_faces", "cad_faces": [1, 2]}))
    assert pre["name"] == "picked_before" and pre["faces"] == 2
    assert "already exists" in error(runner.call("define_surface", {"name": "picked_before", "by": "cad_faces", "cad_faces": [3]}))

    mesh = ok(runner.call("generate_mesh", {"element_size": 0.012}))
    assert "picked_before" in mesh["surfaces"]
    # Internal __cad_face_* groups must never leak into the user-visible surface list.
    assert not any(name.startswith("__cad_face") for name in mesh["surfaces"])

    # Naming another surface after meshing works immediately without re-meshing and computes exact area.
    post = ok(runner.call("define_surface", {"name": "picked_after", "by": "cad_faces", "cad_faces": [3, 4]}))
    assert post["name"] == "picked_after" and post["area"] > 0 and post["faces"] > 0

    # Remeshing preserves both user-named CAD surfaces.
    remeshed = ok(runner.call("generate_mesh", {"element_size": 0.009}))
    assert {"picked_before", "picked_after"} <= set(remeshed["surfaces"])
    assert "not an exterior face" in error(runner.call("define_surface", {"name": "bad_face", "by": "cad_faces", "cad_faces": [999]}))

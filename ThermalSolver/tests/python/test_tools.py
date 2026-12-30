"""Tests of the JSON tool layer (python/fem3d_tools.py): run with  pytest tests/python"""
import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
sys.path.insert(0, str(Path(__file__).resolve().parent))
from fem3d_tools import ToolRunner  # noqa: E402
from mesh_fixtures import write_hex_msh  # noqa: E402


@pytest.fixture
def runner():
    return ToolRunner()


@pytest.fixture
def cube_mesh(tmp_path):
    return write_hex_msh(tmp_path / "cube.msh", (0.01, 0.01, 0.01), (2, 2, 2))


def ok(reply):
    assert reply["ok"], reply.get("error")
    return reply["result"]


def test_every_schema_function_exists_in_the_module(runner):
    for name in runner.functions:
        assert hasattr(runner.handler(name), name), f"no method for the tool {name}"


def test_convection_bar_through_json(runner, tmp_path):
    L, k, h, T0, Tinf, A = 0.2, 4.0, 25.0, 400.0, 300.0, 1e-4
    bar_mesh = write_hex_msh(tmp_path / "bar.msh", (L, 0.01, 0.01), (20, 1, 1))
    calls = [
        {"name": "load_mesh", "arguments": {"path": bar_mesh}},
        {"name": "set_material", "arguments": {"name": "m", "conductivity": k}},
        {"name": "fix_temperature", "arguments": {"surface": "left", "temperature": T0}},
        {"name": "add_convection", "arguments": {"surface": "right", "h": h, "ambient_temperature": Tinf}},
        {"name": "solve_steady", "arguments": {}},
        {"name": "query_heat_flow", "arguments": {"surface": "left"}},
    ]
    replies = runner.run(calls)
    assert all(reply["ok"] for reply in replies), [reply.get("error") for reply in replies]
    q = (T0 - Tinf) / (L / k + 1 / h)
    assert replies[-1]["result"]["heat_flow"] == pytest.approx(q * A, rel=1e-5)


def test_arguments_as_json_string_are_accepted(runner, cube_mesh):
    ok(runner.call("load_mesh", json.dumps({"path": cube_mesh})))


def test_schema_errors_are_readable(runner, cube_mesh):
    reply = runner.call("load_mesh", {"path": cube_mesh, "scale": -1})
    assert not reply["ok"] and "scale" in reply["error"]
    reply = runner.call("load_mesh", {"path": cube_mesh, "units": "mm"})
    assert not reply["ok"] and "unknown argument" in reply["error"] and "scale" in reply["error"]
    reply = runner.call("make_mesh", {})
    assert not reply["ok"] and "import_cad" in reply["error"]
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    reply = runner.call("add_heat_flux", {"surface": "top", "flux": 1e4, "power": 3})
    assert not reply["ok"] and "exactly one of" in reply["error"]
    reply = runner.call("define_surface", {"name": "mid", "by": "plane", "axis": "w", "coordinate": 0})
    assert not reply["ok"] and "axis" in reply["error"]


def test_solver_errors_come_back_as_messages(runner, cube_mesh):
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    reply = runner.call("fix_temperature", {"surface": "topp", "temperature": 300})
    assert not reply["ok"] and "Available:" in reply["error"] and "zmax (bottom, top)" not in reply["error"]
    reply = runner.call("solve_steady", {})
    assert not reply["ok"] and "set_material" in reply["error"]


def test_surface_enum_follows_the_model(runner, cube_mesh):
    before = {tool["function"]["name"]: tool["function"] for tool in runner.tools()}
    assert "enum" not in before["fix_temperature"]["parameters"]["properties"]["surface"]
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    ok(runner.call("define_surface", {"name": "patch", "by": "box", "from_surface": "top",
                                      "min": [0, 0, 0], "max": [0.006, 0.01, 0.02]}))
    tools = {tool["function"]["name"]: tool["function"] for tool in runner.tools()}
    names = tools["fix_temperature"]["parameters"]["properties"]["surface"]["enum"]
    assert {"patch", "top", "zmax", "exterior"} <= set(names)
    assert "enum" not in tools["define_surface"]["parameters"]["properties"]["name"]


def test_log_records_calls(runner):
    runner.call("describe_model", {})
    assert runner.log[-1]["name"] == "describe_model" and not runner.log[-1]["reply"]["ok"]


def test_material_library_through_json(runner, cube_mesh):
    materials = ok(runner.call("list_materials"))["materials"]
    steel = next(material for material in materials if material["name"] == "aisi_304")
    assert steel["conductivity"] == pytest.approx(14.7, abs=0.1) and steel["temperature_dependent"]
    tools = {tool["function"]["name"]: tool["function"] for tool in runner.tools()}
    names = tools["assign_material"]["parameters"]["properties"]["name"]["enum"]
    assert {"aisi_304", "stainless_steel_304", "copper"} <= set(names)
    assert "enum" not in tools["set_material"]["parameters"]["properties"]["name"]
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    assert ok(runner.call("assign_material", {"name": "stainless_steel_304"}))["name"] == "aisi_304"
    reply = runner.call("assign_material", {"name": "vibranium"})
    assert not reply["ok"] and "Available: aisi_304" in reply["error"]


def test_new_material_needs_only_a_json_entry(tmp_path, cube_mesh):
    path = tmp_path / "materials.json"
    path.write_text(json.dumps({"materials": [{"name": "my_alloy", "conductivity": 12.5}]}))
    runner = ToolRunner(materials_path=path)
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    assert ok(runner.call("assign_material", {"name": "my_alloy"}))["elements_assigned"] == 8
    path.write_text(json.dumps({"materials": [{"name": "my_alloy", "conductivity": 0}]}))
    with pytest.raises(ValueError, match="my_alloy.*conductivity"):
        ToolRunner(materials_path=path)


def test_library_material_matches_manual_properties(tmp_path):
    """demo_steel holds the same linear steel properties as a manual set_material call."""
    plate = write_hex_msh(tmp_path / "plate.msh", (0.02, 0.01, 0.003), (8, 4, 2))
    base = [
        {"name": "load_mesh", "arguments": {"path": plate}},
        {"name": "set_material", "arguments": {
            "name": "steel", "conductivity": 14, "density": 7900, "specific_heat": 480,
            "conductivity_temperature_coefficient": 0.0012, "specific_heat_temperature_coefficient": 0.0004,
            "reference_temperature": 293.15}},
        {"name": "fix_temperature", "arguments": {"surface": "bottom", "temperature": 293.15}},
        {"name": "add_heat_flux", "arguments": {"surface": "top", "power": 10}},
        {"name": "set_initial_temperature", "arguments": {"temperature": 293.15}},
        {"name": "solve_transient", "arguments": {"end_time": 0.2, "time_step": 0.05}},
        {"name": "query_temperature", "arguments": {"stat": "max"}},
        {"name": "query_heat_flow", "arguments": {"surface": "bottom"}},
    ]
    library = [{"name": "assign_material", "arguments": {"name": "demo_steel"}} if call["name"] == "set_material" else call
               for call in base]
    skip = {"set_material", "assign_material", "solve_transient"}   # different reply name, wall time
    given, stored = ([reply for reply in ToolRunner().run(calls) if reply["function"] not in skip] for calls in (base, library))
    assert all(reply["ok"] for reply in given) and given == stored


def test_pardiso_is_offered_only_if_built_in(runner, cube_mesh):
    solver = next(tool["function"] for tool in runner.tools() if tool["function"]["name"] == "set_solver_options")
    assert ("pardiso" in solver["parameters"]["properties"]["linear_solver"]["enum"]) == runner.pyfem3d.has_pardiso()
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    reply = runner.call("set_solver_options", {"linear_solver": "pardiso"})
    assert reply["ok"] == runner.pyfem3d.has_pardiso()


def test_solve_runs_in_temp_folder_and_reports_it(runner, cube_mesh):
    ok(runner.call("load_mesh", {"path": cube_mesh}))
    ok(runner.call("set_material", {"name": "steel", "conductivity": 50}))
    ok(runner.call("fix_temperature", {"surface": "left", "temperature": 400}))
    ok(runner.call("fix_temperature", {"surface": "right", "temperature": 300}))
    solved = ok(runner.call("solve_steady", {}))
    folder = Path(solved["results_folder"])
    assert folder.is_dir() and "fem3d_analysis_" in folder.name
    assert "results.pvd" in solved["result_files"]
    assert (folder / "results.pvd").is_file() and (folder / "results_0000.vtu").is_file()
    # Relative export_vtk paths resolve inside the temporary analysis folder, not the repo folder.
    exported = ok(runner.call("export_vtk", {"path": "custom_out"}))
    assert Path(exported["results_folder"]) == folder
    assert (folder / "custom_out.pvd").is_file()

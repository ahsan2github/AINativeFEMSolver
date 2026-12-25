"""Tests of the JSON tool layer (python/fem3d_tools.py): run with  pytest tests/python"""
import json
import sys
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "python"))
from fem3d_tools import ToolRunner  # noqa: E402


@pytest.fixture
def runner():
    return ToolRunner()


def ok(reply):
    assert reply["ok"], reply.get("error")
    return reply["result"]


def test_every_schema_function_exists_in_the_module(runner):
    for name in runner.functions:
        assert hasattr(runner.handler(name), name), f"no method for the tool {name}"


def test_convection_bar_through_json(runner):
    L, k, h, T0, Tinf, A = 0.2, 4.0, 25.0, 400.0, 300.0, 1e-4
    calls = [
        {"name": "create_voxel_grid", "arguments": {"size": [L, 0.01, 0.01], "voxel_size": 0.01}},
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


def test_arguments_as_json_string_are_accepted(runner):
    ok(runner.call("create_voxel_grid", '{"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}'))


def test_schema_errors_are_readable(runner):
    reply = runner.call("create_voxel_grid", {"size": [0.01, 0.01], "voxel_size": 0.001})
    assert not reply["ok"] and "size" in reply["error"]
    reply = runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001, "units": "mm"})
    assert not reply["ok"] and "unknown argument" in reply["error"] and "voxel_size" in reply["error"]
    reply = runner.call("make_mesh", {})
    assert not reply["ok"] and "create_voxel_grid" in reply["error"]
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}))
    reply = runner.call("add_heat_flux", {"surface": "top", "flux": 1e4, "power": 3})
    assert not reply["ok"] and "exactly one of" in reply["error"]
    reply = runner.call("subtract_cylinder", {"name": "hole", "center": [0, 0, 0], "axis": "w", "radius": 0.001})
    assert not reply["ok"] and "axis" in reply["error"]


def test_solver_errors_come_back_as_messages(runner):
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}))
    reply = runner.call("fix_temperature", {"surface": "topp", "temperature": 300})
    assert not reply["ok"] and "Available:" in reply["error"] and "zmax (bottom, top)" not in reply["error"]
    reply = runner.call("solve_steady", {})
    assert not reply["ok"] and "set_material" in reply["error"]


def test_surface_enum_follows_the_model(runner):
    before = {tool["function"]["name"]: tool["function"] for tool in runner.tools()}
    assert "enum" not in before["fix_temperature"]["parameters"]["properties"]["surface"]
    ok(runner.call("create_voxel_grid", {"size": [0.02, 0.01, 0.003], "voxel_size": 0.0005}))
    ok(runner.call("subtract_cylinder", {"name": "bolt_hole", "center": [0.017, 0.005, 0], "axis": "z", "radius": 0.0025}))
    tools = {tool["function"]["name"]: tool["function"] for tool in runner.tools()}
    names = tools["fix_temperature"]["parameters"]["properties"]["surface"]["enum"]
    assert {"bolt_hole", "top", "zmax", "exterior"} <= set(names)
    assert "enum" not in tools["define_surface"]["parameters"]["properties"]["name"]


def test_example_plate_runs(runner, tmp_path):
    calls = json.loads((ROOT / "examples" / "plate_laser.json").read_text())
    for call in calls:   # keep the test output out of the source tree
        if call["name"] == "export_vtk":
            call["arguments"]["path"] = str(tmp_path / "plate")
    replies = runner.run(calls)
    assert all(reply["ok"] for reply in replies), [reply.get("error") for reply in replies]
    balance = next(reply for reply in replies if reply["function"] == "query_energy_balance")["result"]
    assert balance["relative_imbalance"] < 1e-6


def test_log_records_calls(runner):
    runner.call("describe_model", {})
    assert runner.log[-1]["name"] == "describe_model" and not runner.log[-1]["reply"]["ok"]


def test_material_library_through_json(runner):
    materials = ok(runner.call("list_materials"))["materials"]
    steel = next(material for material in materials if material["name"] == "aisi_304")
    assert steel["conductivity"] == pytest.approx(14.7, abs=0.1) and steel["temperature_dependent"]
    tools = {tool["function"]["name"]: tool["function"] for tool in runner.tools()}
    names = tools["assign_material"]["parameters"]["properties"]["name"]["enum"]
    assert {"aisi_304", "stainless_steel_304", "copper"} <= set(names)
    assert "enum" not in tools["set_material"]["parameters"]["properties"]["name"]
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.005}))
    assert ok(runner.call("assign_material", {"name": "stainless_steel_304"}))["name"] == "aisi_304"
    reply = runner.call("assign_material", {"name": "vibranium"})
    assert not reply["ok"] and "Available: aisi_304" in reply["error"]


def test_new_material_needs_only_a_json_entry(tmp_path):
    path = tmp_path / "materials.json"
    path.write_text(json.dumps({"materials": [{"name": "my_alloy", "conductivity": 12.5}]}))
    runner = ToolRunner(materials_path=path)
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.005}))
    assert ok(runner.call("assign_material", {"name": "my_alloy"}))["elements_assigned"] == 8
    path.write_text(json.dumps({"materials": [{"name": "my_alloy", "conductivity": 0}]}))
    with pytest.raises(ValueError, match="my_alloy.*conductivity"):
        ToolRunner(materials_path=path)


def test_library_material_reproduces_the_example():
    """demo_steel holds the values that plate_laser.json gives to set_material."""
    calls = json.loads((ROOT / "examples" / "plate_laser.json").read_text())
    calls = [call for call in calls if call["name"] not in ("export_vtk", "describe_model")]
    for call in calls:
        if call["name"] == "solve_transient":
            call["arguments"]["end_time"] = 0.2
        if call["name"].startswith("query"):
            call["arguments"].pop("time", None)
    library = [{"name": "assign_material", "arguments": {"name": "demo_steel"}} if call["name"] == "set_material" else call
               for call in calls]
    skip = {"set_material", "assign_material", "solve_transient"}   # different reply name, wall time
    given, stored = ([reply for reply in ToolRunner().run(call) if reply["function"] not in skip] for call in (calls, library))
    assert all(reply["ok"] for reply in given) and given == stored


def test_pardiso_is_offered_only_if_built_in(runner):
    solver = next(tool["function"] for tool in runner.tools() if tool["function"]["name"] == "set_solver_options")
    assert ("pardiso" in solver["parameters"]["properties"]["linear_solver"]["enum"]) == runner.pyfem3d.has_pardiso()
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.005}))
    reply = runner.call("set_solver_options", {"linear_solver": "pardiso"})
    assert reply["ok"] == runner.pyfem3d.has_pardiso()

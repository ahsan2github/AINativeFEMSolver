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
        assert hasattr(runner.session, name), f"Session has no method {name}"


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
    assert all(r["ok"] for r in replies), [r.get("error") for r in replies]
    q = (T0 - Tinf) / (L / k + 1 / h)
    assert replies[-1]["result"]["heat_flow"] == pytest.approx(q * A, rel=1e-5)


def test_arguments_as_json_string_are_accepted(runner):
    ok(runner.call("create_voxel_grid", '{"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}'))


def test_schema_errors_are_readable(runner):
    r = runner.call("create_voxel_grid", {"size": [0.01, 0.01], "voxel_size": 0.001})
    assert not r["ok"] and "size" in r["error"]
    r = runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001, "units": "mm"})
    assert not r["ok"] and "unknown argument" in r["error"] and "voxel_size" in r["error"]
    r = runner.call("make_mesh", {})
    assert not r["ok"] and "create_voxel_grid" in r["error"]
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}))
    r = runner.call("add_heat_flux", {"surface": "top", "flux": 1e4, "power": 3})
    assert not r["ok"] and "exactly one of" in r["error"]
    r = runner.call("subtract_cylinder", {"name": "hole", "center": [0, 0, 0], "axis": "w", "radius": 0.001})
    assert not r["ok"] and "axis" in r["error"]


def test_solver_errors_come_back_as_messages(runner):
    ok(runner.call("create_voxel_grid", {"size": [0.01, 0.01, 0.01], "voxel_size": 0.001}))
    r = runner.call("fix_temperature", {"surface": "topp", "temperature": 300})
    assert not r["ok"] and "Available:" in r["error"] and "zmax (bottom, top)" not in r["error"]
    r = runner.call("solve_steady", {})
    assert not r["ok"] and "set_material" in r["error"]


def test_surface_enum_follows_the_model(runner):
    before = {t["function"]["name"]: t["function"] for t in runner.tools()}
    assert "enum" not in before["fix_temperature"]["parameters"]["properties"]["surface"]
    ok(runner.call("create_voxel_grid", {"size": [0.02, 0.01, 0.003], "voxel_size": 0.0005}))
    ok(runner.call("subtract_cylinder", {"name": "bolt_hole", "center": [0.017, 0.005, 0], "axis": "z", "radius": 0.0025}))
    tools = {t["function"]["name"]: t["function"] for t in runner.tools()}
    names = tools["fix_temperature"]["parameters"]["properties"]["surface"]["enum"]
    assert {"bolt_hole", "top", "zmax", "exterior"} <= set(names)
    assert "enum" not in tools["define_surface"]["parameters"]["properties"]["name"]


def test_example_plate_runs(runner, tmp_path):
    calls = json.loads((ROOT / "examples" / "plate_laser.json").read_text())
    for c in calls:   # keep the test output out of the source tree
        if c["name"] == "export_vtk":
            c["arguments"]["path"] = str(tmp_path / "plate")
    replies = runner.run(calls)
    assert all(r["ok"] for r in replies), [r.get("error") for r in replies]
    balance = next(r for r in replies if r["function"] == "query_energy_balance")["result"]
    assert balance["relative_imbalance"] < 1e-6


def test_log_records_calls(runner):
    runner.call("describe_model", {})
    assert runner.log[-1]["name"] == "describe_model" and not runner.log[-1]["reply"]["ok"]

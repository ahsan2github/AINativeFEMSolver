"""JSON tool layer between an LLM and the fem3d solver.

    runner = ToolRunner()
    tools = runner.tools()                         # OpenAI-style tool list for the model's prompt
    reply = runner.call("fix_temperature", {"surface": "bottom", "temperature": 293.15})
    # -> {"ok": True, "function": "fix_temperature", "result": {...}}
    # -> {"ok": False, "function": ..., "error": "...readable message the model can act on..."}

Every call is validated against schemas/api.json, then executed on one pyfem3d.Session, or on PartTools
(part_tools.py) for the tools that build and mesh a part. Errors never raise: they come back as {"ok": False, ...} so the agent loop can show
them to the model, which corrects the call and retries.

Command line:  python fem3d_tools.py calls.json     (a JSON list of {"name": ..., "arguments": ...})
"""
from __future__ import annotations

import copy
import json
import math
import os
import sys
from pathlib import Path
from typing import Any

import jsonschema

from part_tools import PartTools

ROOT = Path(__file__).resolve().parent.parent
SCHEMA_PATH = ROOT / "schemas" / "api.json"
MATERIALS_PATH = ROOT / "materials" / "materials.json"

# Functions whose 'surface' argument must name an existing surface (gets an enum at run time).
_SURFACE_ARGS = {
    "fix_temperature": ["surface"],
    "add_heat_flux": ["surface"],
    "add_convection": ["surface"],
    "define_surface": ["from_surface"],
    "query_temperature": ["surface"],
    "query_heat_flow": ["surface"],
}


def _import_pyfem3d():
    """Import the compiled module, looking in the usual CMake build folders if it is not installed."""
    try:
        import pyfem3d  # noqa: F401
        return pyfem3d
    except ImportError:
        pass
    candidates = [os.environ.get("PYFEM3D_PATH", "")]
    for build in (ROOT / "build", ROOT.parent / "FEM3D-build", ROOT.parent / "build", Path.home() / "build"):
        candidates += [build / "src", build / "src" / "Release", build / "src" / "RelWithDebInfo", build / "src" / "Debug"]
    # Match only the compiled module itself: MSVC also leaves a 'pyfem3d.dir' folder of object files
    # in build/src, which a bare "pyfem3d*" glob would pick before build/src/Release.
    tag = f"cp{sys.version_info.major}{sys.version_info.minor}"
    found_other = []
    for candidate in candidates:
        if not candidate or not Path(candidate).is_dir():
            continue
        modules = [module for module in Path(candidate).glob("pyfem3d*") if module.is_file() and module.suffix in (".pyd", ".so")]
        if not modules:
            continue
        if not any(tag in module.name or module.name in ("pyfem3d.pyd", "pyfem3d.so") for module in modules):
            found_other += [str(module) for module in modules]
            continue
        sys.path.insert(0, str(candidate))
        import pyfem3d
        return pyfem3d
    if found_other:
        raise ImportError(f"pyfem3d was built for another Python version ({', '.join(found_other)}), but this is "
                          f"Python {sys.version_info.major}.{sys.version_info.minor} ({sys.executable}). Run with "
                          "the Python it was built for, or rebuild with -DPython_EXECUTABLE=<this python.exe>")
    raise ImportError("pyfem3d not found: build the project (cmake --build build) or set PYFEM3D_PATH "
                      "to the folder that contains pyfem3d*.pyd / pyfem3d*.so")


def to_plain(obj: Any, digits: int = 6) -> Any:
    """Convert pybind result objects to JSON-ready values: drop None and empty warnings, round floats."""
    if obj is None or isinstance(obj, (bool, int, str)):
        return obj
    if isinstance(obj, float):
        if not math.isfinite(obj):
            return str(obj)
        return float(f"{obj:.{digits}g}")
    if isinstance(obj, dict):
        return {str(key): to_plain(value, digits) for key, value in obj.items()}
    if isinstance(obj, (list, tuple)):
        return [to_plain(value, digits) for value in obj]
    out = {}
    for name in dir(obj):
        if name.startswith("_"):
            continue
        value = getattr(obj, name)
        if callable(value) or value is None or (name in ("warnings", "history") and not value):
            continue
        out[name] = to_plain(value, digits)
    return out


def _describe_validation_error(err: jsonschema.ValidationError) -> str:
    where = ".".join(str(part) for part in err.absolute_path)
    if err.validator == "oneOf":
        options = [schema.get("required", []) for schema in err.validator_value]
        return "give exactly one of: " + ", ".join("/".join(option) for option in options)
    return f"argument '{where}': {err.message}" if where else err.message


class ToolRunner:
    def __init__(self, schema_path: str | Path = SCHEMA_PATH, materials_path: str | Path = MATERIALS_PATH,
                 mesher="gmsh"):
        """mesher: a name registered in Meshing/python/meshing, or a Mesher object."""
        self.pyfem3d = _import_pyfem3d()
        with open(schema_path, encoding="utf-8") as file:
            self.schema = json.load(file)
        self.functions = {fn["name"]: fn for fn in self.schema["functions"]}
        # The schemas only use Draft-7 features, so older jsonschema releases work too.
        validator = getattr(jsonschema, "Draft202012Validator", jsonschema.Draft7Validator)
        self._validators = {name: validator(fn["parameters"]) for name, fn in self.functions.items()}
        self.session = self.pyfem3d.Session()
        self.session.load_material_library(str(materials_path))   # ValueError says which entry is wrong
        self.part = PartTools(self.session, self.pyfem3d, mesher)
        self.log: list[dict] = []          # every call and its reply, for transcripts and training data

    # ---------------------------------------------------------------- model-facing tool list
    def surface_names(self) -> list[str]:
        """Names (and aliases) of the current surfaces; empty while there is no voxel grid or mesh."""
        try:
            description = self.session.describe_model()
        except ValueError:
            return []
        names = []
        for surface in description.surfaces:
            names.append(surface.name)
            names.extend(surface.aliases)
        return names

    def material_names(self) -> list[str]:
        """Names (and aliases) of the library materials."""
        return [name for material in self.session.list_materials().materials for name in (material.name, *material.aliases)]

    def tools(self, with_surface_enums: bool = True) -> list[dict]:
        """OpenAI-style tool definitions. With a model present, surface arguments become enums of the
        current names, so the model cannot invent a surface that does not exist. The same is done for
        the library material names."""
        materials = self.material_names()
        solids = self.session.solid_names()
        surfaces = self.surface_names() if with_surface_enums else []
        tools = []
        for name, fn in self.functions.items():
            params = copy.deepcopy(fn["parameters"])
            if surfaces:
                for arg in _SURFACE_ARGS.get(name, []):
                    if arg in params.get("properties", {}):
                        params["properties"][arg]["enum"] = surfaces
            if solids and "solid" in params.get("properties", {}):
                params["properties"]["solid"]["enum"] = solids
            if name == "set_solver_options" and not self.pyfem3d.has_pardiso():
                params["properties"]["linear_solver"]["enum"].remove("pardiso")
            if name == "assign_material" and materials:
                params["properties"]["name"]["enum"] = materials
            tools.append({"type": "function",
                          "function": {"name": name, "description": fn["description"], "parameters": params}})
        return tools

    def system_prompt(self) -> str:
        """Units and conventions block for the model's system prompt."""
        schema = self.schema
        lines = [schema["description"], "", "Units: " + ", ".join(f"{key} in {value}" for key, value in schema["units"].items()) + "."]
        lines += ["", "Conventions:"] + [f"- {convention}" for convention in schema["conventions"]]
        lines += ["", "Typical order: " + " -> ".join(schema["workflow"]), "", schema["errors"]["description"]]
        return "\n".join(lines)

    # ---------------------------------------------------------------- execution
    def handler(self, name: str):
        """The object whose method 'name' runs this tool."""
        if hasattr(PartTools, name) and (name not in PartTools.SHARED or self.part.part is not None):
            return self.part
        return self.session

    def call(self, name: str, arguments: dict | str | None = None) -> dict:
        reply = self._call(name, arguments)
        self.log.append({"name": name, "arguments": arguments, "reply": reply})
        return reply

    def _call(self, name: str, arguments: dict | str | None) -> dict:
        def error(msg: str) -> dict:
            return {"ok": False, "function": name, "error": msg}

        if name not in self.functions:
            return error(f"unknown function '{name}'. Available: {', '.join(self.functions)}")
        if arguments is None:
            arguments = {}
        if isinstance(arguments, str):                     # some models send arguments as a JSON string
            try:
                arguments = json.loads(arguments) if arguments.strip() else {}
            except json.JSONDecodeError as exception:
                return error(f"arguments are not valid JSON: {exception}")
        if not isinstance(arguments, dict):
            return error("arguments must be a JSON object")
        allowed = self.functions[name]["parameters"].get("properties", {})
        unknown = [key for key in arguments if key not in allowed]
        if unknown:
            return error(f"unknown argument(s) {unknown}. '{name}' accepts: {', '.join(allowed) or 'no arguments'}")
        errors = sorted(self._validators[name].iter_errors(arguments), key=lambda err: list(err.absolute_path))
        if errors:
            return error("; ".join(_describe_validation_error(err) for err in errors[:3]))
        try:
            result = getattr(self.handler(name), name)(**arguments)
            if name == "create_voxel_grid":
                self.part.close()
        except (ValueError, RuntimeError, TypeError) as exception:
            return error(str(exception))
        return {"ok": True, "function": name, "result": to_plain(result)}

    def run(self, calls: list[dict], stop_on_error: bool = False) -> list[dict]:
        """Execute a list of {"name": ..., "arguments": ...} in order."""
        replies = []
        for call in calls:
            reply = self.call(call.get("name", ""), call.get("arguments"))
            replies.append(reply)
            if stop_on_error and not reply["ok"]:
                break
        return replies


def main(argv: list[str]) -> int:
    if len(argv) != 2:
        print(__doc__)
        return 2
    with open(argv[1], encoding="utf-8") as file:
        calls = json.load(file)
    runner = ToolRunner()
    ok = True
    for call, reply in zip(calls, runner.run(calls)):
        ok &= reply["ok"]
        print(f">>> {call['name']}({json.dumps(call.get('arguments', {}))})")
        print("    " + json.dumps(reply.get("result", reply.get("error")), indent=None))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))

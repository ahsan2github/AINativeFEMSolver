"""Tools that build a part from solids and mesh it. One method per tool in schemas/api.json, like Session.

This is the only link between the Meshing folder and the solver: a mesher writes a .msh file, and pyfem3d reads it.
The part (Meshing/python/meshing/part.py) lives here; the solver only ever sees finished meshes. subtract_* exist both here and
in Session: ToolRunner sends them here while a part is open and to the voxel grid otherwise.
"""
from __future__ import annotations

import re
import sys
import tempfile
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Meshing" / "python"))
from meshing import Box, CadFile, Cylinder, Mesher, MeshOptions, Part, Sphere, get_mesher  # noqa: E402

_NEEDS_MESH = "the part has no mesh for its current shape; call generate_mesh first"
_NAME = re.compile(r"[a-z][a-z0-9_]*")
_RESERVED = {"exterior", "xmin", "xmax", "ymin", "ymax", "zmin", "zmax", "left", "right", "front", "back", "bottom", "top"}


class PartTools:
    # Handled by the voxel grid when no part is open.
    SHARED = ("subtract_box", "subtract_cylinder", "subtract_sphere")

    def __init__(self, session, pyfem3d, mesher: str | Mesher = "gmsh"):
        self._session = session
        self._pyfem3d = pyfem3d
        self._mesher = mesher
        self.part: Part | None = None
        self.cancelled = threading.Event()      # stops a running mesher

    @property
    def mesher(self) -> Mesher:
        if isinstance(self._mesher, str):
            self._mesher = get_mesher(self._mesher)
        self._mesher.cancelled = self.cancelled
        return self._mesher

    def close(self) -> None:
        """Another kind of model was started."""
        self.part = None

    # ---------------------------------------------------------------- geometry
    def create_part(self) -> dict:
        self.part = Part()
        self._session.clear_model("the part has no mesh yet; add solids, then call generate_mesh")
        return {"message": "empty part; add solids, subtract cuts, then call generate_mesh"}

    def add_box(self, name, min, max):                                      # noqa: A002  tool argument names
        return self._change("add", name, Box(min, max))

    def add_cylinder(self, name, center, axis, radius, length):
        return self._change("add", name, Cylinder(center, axis, radius, length))

    def add_sphere(self, name, center, radius):
        return self._change("add", name, Sphere(center, radius))

    def import_cad(self, name, path):
        if not Path(path).is_file():
            raise ValueError(f"there is no file '{path}'")
        return self._change("add", name, CadFile(str(Path(path).resolve())))

    def subtract_box(self, name, min, max):                                 # noqa: A002
        return self._change("subtract", name, Box(min, max))

    def subtract_cylinder(self, name, center, axis, radius):
        return self._change("subtract", name, Cylinder(center, axis, radius))

    def subtract_sphere(self, name, center, radius):
        return self._change("subtract", name, Sphere(center, radius))

    def _change(self, kind: str, name: str, shape) -> dict:
        if self.part is None:
            raise ValueError("there is no part; call create_part first")
        if not _NAME.fullmatch(name):
            raise ValueError(f"name '{name}' must start with a lowercase letter and use only a-z, 0-9 and _")
        if name in _RESERVED:
            raise ValueError(f"'{name}' is a built-in surface name; choose another name")
        (self.part.add if kind == "add" else self.part.subtract)(name, shape)
        self._session.discard_mesh(_NEEDS_MESH)
        return {"solids": self.part.solids(), "cuts": [cut.name for cut in self.part.cuts()]}

    def write_shape(self, part: Part, stem: Path) -> Path | None:
        """For display, not a tool: a part as BREP, in mm. None if it is empty."""
        if not part.solids():
            return None
        path = stem.with_suffix(".brep")
        self.mesher.write_shape(part, str(path))
        return path

    def write_surface(self, stem: Path) -> Path | None:
        """For display, not a tool: the outer surface of a voxel grid or loaded mesh as OBJ, in mm. None without a model."""
        try:
            self._session.describe_model()
        except ValueError:                        # no model yet
            return None
        path = stem.with_suffix(".obj")
        self._session.write_surface(str(path), 1000.0)
        return path

    # ---------------------------------------------------------------- mesh
    def generate_mesh(self, element_size, quadratic=True, fine_size=None, fine_min=None, fine_max=None):
        if self.part is None:
            raise ValueError("there is no part to mesh; call create_part first (a voxel grid needs no mesh)")
        if not self.part.solids():
            raise ValueError("the part is empty; add a solid first")
        if len({value is None for value in (fine_size, fine_min, fine_max)}) != 1:
            raise ValueError("fine_size, fine_min and fine_max go together; give all three or none")
        if fine_size is not None and fine_size >= element_size:
            raise ValueError("fine_size must be smaller than element_size")
        options = MeshOptions(
            element_size, quadratic, fine_size, Box(fine_min, fine_max) if fine_size is not None else None,
            max_nodes=200_000 if self._pyfem3d.has_pardiso() else 60_000)
        data = self._read_output(lambda output: self.mesher.generate(self.part, options, output))
        data.source = self.mesher.name
        data.shapes = [self._surface_of(cut) for cut in self.part.cuts()] + [
            self._pyfem3d.ShapeSurface(op.name + "_side", "cylinder_side", op.shape.center, axis="xyz".index(op.shape.axis),
                                       radius=op.shape.radius, length=op.shape.length)
            for op in self.part.operations if op.kind == "add" and isinstance(op.shape, Cylinder)]
        return self._session.set_mesh(data, keep_conditions=True)

    def load_mesh(self, path, scale=1.0):
        if not Path(path).is_file():
            raise ValueError(f"there is no file '{path}'")
        try:
            data = self._pyfem3d.read_msh(str(path), scale)
        except ValueError as own:                 # another format or version: the mesher may know it
            try:
                data = self._read_output(lambda output: self.mesher.convert(str(path), scale, output))
            except (RuntimeError, ValueError):
                raise own from None
            data.source = f"mesh file {Path(path).name}"
        result = self._session.set_mesh(data, keep_conditions=False)
        self.close()
        return result

    def _read_output(self, write):
        """The MeshData in the .msh file that write(path) makes."""
        with tempfile.TemporaryDirectory(prefix="fem3d_mesh_") as folder:
            output = str(Path(folder) / "part.msh")
            write(output)
            return self._pyfem3d.read_msh(output)

    def _surface_of(self, op):
        """The surface a cut leaves, as geometry, so it does not depend on the mesher."""
        geometry, shape = op.shape, self._pyfem3d.ShapeSurface
        if isinstance(geometry, Box):
            return shape(op.name, "box", geometry.min, geometry.max)
        if isinstance(geometry, Sphere):
            return shape(op.name, "sphere", geometry.center, radius=geometry.radius)
        return shape(op.name, "cylinder", geometry.center, axis="xyz".index(geometry.axis), radius=geometry.radius, length=geometry.length or 0.0)

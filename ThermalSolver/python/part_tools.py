"""Tools that import a CAD file or mesh file and mesh a CAD part. One method per tool in schemas/api.json, like Session.

This is the only link between the Meshing folder and the solver: a mesher writes a .msh file, and pyfem3d reads it.
The imported CAD part (Meshing/python/meshing/part.py) lives here; the solver only ever sees finished meshes.
"""
from __future__ import annotations

import re
import sys
import tempfile
import threading
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "Meshing" / "python"))
from meshing import Box, Mesher, MeshOptions, Part, get_mesher  # noqa: E402

_NEEDS_MESH = "the imported CAD file has no mesh yet; call generate_mesh first"
_RESERVED = {"exterior", "xmin", "xmax", "ymin", "ymax", "zmin", "zmax", "left", "right", "front", "back", "bottom", "top"}


def _clean_solid_name(stem: str) -> str:
    cleaned = re.sub(r"[^a-z0-9_]", "_", stem.lower()).strip("_")
    if not cleaned or not cleaned[0].isalpha():
        cleaned = f"part_{cleaned}" if cleaned else "part"
    if cleaned in _RESERVED:
        cleaned = f"{cleaned}_part"
    return cleaned


class PartTools:
    def __init__(self, session, pyfem3d, mesher: str | Mesher = "netgen"):
        self._session = session
        self._pyfem3d = pyfem3d
        self._mesher = mesher
        self.part: Part | None = None
        self._has_mesh = False
        self._pending_surfaces: dict[str, list[int]] = {}
        self.cancelled = threading.Event()      # stops a running mesher

    @property
    def mesher(self) -> Mesher:
        if isinstance(self._mesher, str):
            self._mesher = get_mesher(self._mesher)
        self._mesher.cancelled = self.cancelled
        return self._mesher

    def close(self) -> None:
        """A mesh file was loaded directly instead of an imported CAD part."""
        self.part = None
        self._pending_surfaces.clear()

    def pending_surfaces(self) -> list[dict]:
        """CAD surfaces defined before meshing, to display in the UI until generate_mesh applies them."""
        out = []
        for name, face_ids in self._pending_surfaces.items():
            ids_text = ", ".join(f"#{face}" for face in face_ids)
            out.append({
                "name": name,
                "faces": len(face_ids),
                "cad_faces": list(face_ids),
                "description": f"CAD {'face' if len(face_ids) == 1 else 'faces'} {ids_text} (applied when meshed)",
            })
        return out

    # ---------------------------------------------------------------- geometry
    def import_cad(self, path):
        file_path = Path(path)
        if not file_path.is_file():
            raise ValueError(f"there is no file '{path}'")
        resolved = file_path.resolve()
        self.part = Part(str(resolved), _clean_solid_name(resolved.stem))
        self._has_mesh = False
        self._pending_surfaces.clear()
        self._session.clear_model(_NEEDS_MESH)
        return {"file": resolved.name, "message": "CAD imported; call generate_mesh to mesh it"}

    def write_shape(self, part: Part, stem: Path) -> Path | None:
        """For display, not a tool: an imported CAD part as BREP, in mm."""
        path = stem.with_suffix(".brep")
        self.mesher.write_shape(part, str(path))
        return path

    def write_surface(self, stem: Path) -> Path | None:
        """For display, not a tool: the outer surface of a meshed model as OBJ, in mm. None without a mesh."""
        try:
            self._session.describe_model()
        except ValueError:                        # no mesh yet
            return None
        path = stem.with_suffix(".obj")
        self._session.write_surface(str(path), 1000.0)
        return path

    # ---------------------------------------------------------------- surfaces
    def define_surface(self, name, by, from_surface="exterior", min=None, max=None, axis=None, coordinate=None,
                       direction=None, angle_tolerance=1.0, point=None, radius=None, cad_faces=None):
        if by == "cad_faces" and self.part is not None and not self._has_mesh:
            if not re.match(r"^[a-z][a-z0-9_]*$", name):
                raise ValueError(f"define_surface: name '{name}' must start with a lowercase letter and use only a-z, 0-9 and _")
            if name in _RESERVED or name in self._pending_surfaces:
                raise ValueError(f"define_surface: a surface named '{name}' already exists; choose another name")
            if not cad_faces:
                raise ValueError("define_surface: by='cad_faces' needs cad_faces")
            face_ids = sorted({int(face) for face in cad_faces})
            if any(face < 1 for face in face_ids):
                raise ValueError("define_surface: cad_faces must contain positive face numbers")
            self._pending_surfaces[name] = face_ids
            count = len(face_ids)
            return {
                "name": name,
                "faces": count,
                "description": f"user surface from {count} CAD {'face' if count == 1 else 'faces'} (applied when meshed)",
            }
        return self._session.define_surface(
            name=name, by=by, from_surface=from_surface, min=min, max=max, axis=axis, coordinate=coordinate,
            direction=direction, angle_tolerance=angle_tolerance, point=point, radius=radius, cad_faces=cad_faces)

    # ---------------------------------------------------------------- mesh
    def generate_mesh(self, element_size, quadratic=True, fine_size=None, fine_min=None, fine_max=None):
        if self.part is None:
            raise ValueError("there is no imported CAD file to mesh; call import_cad first")
        if len({value is None for value in (fine_size, fine_min, fine_max)}) != 1:
            raise ValueError("fine_size, fine_min and fine_max go together; give all three or none")
        if fine_size is not None and fine_size >= element_size:
            raise ValueError("fine_size must be smaller than element_size")
        options = MeshOptions(
            element_size, quadratic, fine_size, Box(fine_min, fine_max) if fine_size is not None else None,
            max_nodes=200_000 if self._pyfem3d.has_pardiso() else 60_000)
        data = self._read_output(lambda output: self.mesher.generate(self.part, options, output))
        data.source = self.mesher.name
        result = self._session.set_mesh(data, keep_conditions=True)
        self._has_mesh = True
        if self._pending_surfaces:
            pending = list(self._pending_surfaces.items())
            self._pending_surfaces.clear()
            extra_warnings = []
            for surface_name, face_ids in pending:
                try:
                    self._session.define_surface(name=surface_name, by="cad_faces", cad_faces=face_ids)
                except ValueError as error:
                    extra_warnings.append(str(error))
            model = self._session.describe_model()
            out = {
                "source": result.source,
                "element_types": result.element_types,
                "elements": result.elements,
                "nodes": result.nodes,
                "solids": result.solids,
                "surfaces": [surface.name for surface in model.surfaces],
            }
            warnings = list(result.warnings) + extra_warnings
            if warnings:
                out["warnings"] = warnings
            return out
        return result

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
        self._has_mesh = True
        return result

    def _read_output(self, write):
        """The MeshData in the .msh file that write(path) makes."""
        with tempfile.TemporaryDirectory(prefix="fem3d_mesh_") as folder:
            output = str(Path(folder) / "part.msh")
            write(output)
            return self._pyfem3d.read_msh(output)

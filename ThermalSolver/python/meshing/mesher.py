"""The interface every mesher implements, and the registry that picks one by name."""
from __future__ import annotations

from abc import ABC, abstractmethod
from dataclasses import dataclass
from typing import Callable

from .part import Box, Part


class MesherError(RuntimeError):
    """Meshing failed. The message goes to the LLM, so it should say what to change."""


@dataclass(frozen=True)
class MeshOptions:
    element_size: float            # target edge length, m
    quadratic: bool = True         # quadratic elements (nodes at the edge midpoints) or linear ones
    fine_size: float | None = None     # smaller edge length inside fine_box
    fine_box: Box | None = None
    max_nodes: int = 60_000        # refuse larger meshes (part_tools.py sets it for the solver at hand)


class Mesher(ABC):
    """Makes a volume mesh of a Part.

    A backend must return a pyfem3d.MeshData with
      nodes    in m,
      cells    CellBlock(type, solid, node ids): types tet4, tet10, hex8, prism6, pyramid5 in VTK node order,
               'solid' = the name of the Part operation the elements belong to,
      surfaces (optional) FacetSet(name, faces) for surfaces only the mesher knows, e.g. faces of a CAD file.
    Neighbouring elements must share whole faces, also between solids. A backend does not name the surfaces of
    cuts, find the exterior or check the elements: the caller and C++ (importMesh) do that for every mesher.
    """

    name: str = "mesher"

    @abstractmethod
    def generate(self, part: Part, options: MeshOptions):
        """Returns pyfem3d.MeshData; raises MesherError with advice if it cannot."""

    def write_shape(self, part: Part, path: str) -> None:
        """Write the exact shape of the part, before any meshing, as a BREP file in mm. Optional."""
        raise MesherError(f"the mesher '{self.name}' cannot export the shape of a part")

    def read_file(self, path: str, scale: float):
        """Mesh file formats this mesher can read, as MeshData. Optional."""
        raise MesherError(f"the mesher '{self.name}' cannot read '{path}'")


_FACTORIES: dict[str, Callable[[object], Mesher]] = {}


def register_mesher(name: str, factory: Callable[[object], Mesher]) -> None:
    """factory(pyfem3d) -> Mesher. It runs when the mesher is first used, so imports in it can be lazy."""
    _FACTORIES[name] = factory


def get_mesher(name: str, pyfem3d) -> Mesher:
    if name not in _FACTORIES:
        raise ValueError(f"unknown mesher '{name}'. Available: {', '.join(_FACTORIES)}")
    return _FACTORIES[name](pyfem3d)

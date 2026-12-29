"""The interface every mesher implements, and the registry that picks one by name."""
from __future__ import annotations

import threading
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
    max_nodes: int = 60_000        # refuse larger meshes (the caller sets it for the solver at hand)


class Mesher(ABC):
    """Makes a volume mesh of a Part, as a file.

    A backend must write a Gmsh file, ASCII format 4.1 (https://gmsh.info/doc/texinfo/gmsh.html#MSH-file-format), with
      nodes              in m: the format has no unit, so this is a rule for every mesher,
      elements           linear tetrahedra, hexahedra, prisms or pyramids, or quadratic tetrahedra, in Gmsh node order,
      physical volumes   one per solid, with the name of the Part operation the elements belong to,
      physical surfaces  (optional) for surfaces only the mesher knows, e.g. faces of a CAD file.
    Neighbouring elements must share whole faces, also between solids. A backend does not name the surfaces of
    cuts, find the exterior or check the elements: the solver does that for every mesher.
    """

    name: str = "mesher"
    # Set by the caller, from another thread, to stop generate() or convert(), which then raise MesherError. A mesher that
    # takes long should look at it.
    cancelled: threading.Event | None = None

    @abstractmethod
    def generate(self, part: Part, options: MeshOptions, output: str) -> None:
        """Write the mesh to the .msh file 'output'; raise MesherError with advice if it cannot."""

    def write_shape(self, part: Part, path: str) -> None:
        """Write the exact shape of the part, before any meshing, as a BREP file in mm. Optional."""
        raise MesherError(f"the mesher '{self.name}' cannot export the shape of a part")

    def convert(self, path: str, scale: float, output: str) -> None:
        """Write a mesh file in another format this mesher can read as a .msh file like that of generate().
        'scale' turns the length unit of 'path' into m. Optional."""
        raise MesherError(f"the mesher '{self.name}' cannot read '{path}'")


_FACTORIES: dict[str, Callable[[], Mesher]] = {}


def register_mesher(name: str, factory: Callable[[], Mesher]) -> None:
    """factory() -> Mesher. It runs when the mesher is first used, so imports in it can be lazy."""
    _FACTORIES[name] = factory


def get_mesher(name: str) -> Mesher:
    if name not in _FACTORIES:
        raise ValueError(f"unknown mesher '{name}'. Available: {', '.join(_FACTORIES)}")
    return _FACTORIES[name]()

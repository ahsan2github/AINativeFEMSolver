"""Meshing behind one interface, so the mesher can be replaced.

    part = Part()                                   # what to mesh: named solids and cuts (part.py)
    part.add("plate", Box((0, 0, 0), (0.02, 0.01, 0.003)))
    part.subtract("hole", Cylinder((0.01, 0.005, 0), "z", 0.002))
    get_mesher("gmsh").generate(part, MeshOptions(element_size=0.001), "plate.msh")

The result is a file, so this package knows nothing about solvers, and any solver that reads .msh can use it.
To use another mesher: subclass Mesher (mesher.py), and register it with register_mesher(). The tools,
the LLM's schema and the C++ solver see only Part, MeshOptions and the file, so they do not change.
"""
from .mesher import MeshOptions, Mesher, MesherError, get_mesher, register_mesher
from .part import Box, CadFile, Cylinder, Part, Sphere

__all__ = ["Box", "CadFile", "Cylinder", "MeshOptions", "Mesher", "MesherError", "Part", "Sphere", "get_mesher",
           "register_mesher"]


def _gmsh():
    from .gmsh_mesher import GmshMesher
    return GmshMesher()


register_mesher("gmsh", _gmsh)

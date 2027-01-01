"""Meshing behind one interface, so the mesher can be replaced.

    part = Part("bracket.step", name="bracket")
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.005), "bracket.msh")

The result is a file, so this package knows nothing about solvers, and any solver that reads .msh can use it.
To use another mesher: subclass Mesher (mesher.py), and register it with register_mesher(). The tools,
the LLM's schema and the C++ solver see only Part, MeshOptions and the file, so they do not change.
"""
from .mesher import MeshOptions, Mesher, MesherError, get_mesher, register_mesher
from .part import Box, Part

__all__ = ["Box", "MeshOptions", "Mesher", "MesherError", "Part", "get_mesher", "register_mesher"]


def _netgen():
    from .netgen_mesher import NetgenMesher
    return NetgenMesher()


register_mesher("netgen", _netgen)

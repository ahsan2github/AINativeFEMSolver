"""Mesher-neutral geometry inputs: an imported CAD part and an optional refinement box. Lengths are in m."""
from __future__ import annotations

import math
from dataclasses import dataclass

Vec = tuple[float, float, float]


def _vec(what: str, values) -> Vec:
    values = tuple(float(value) for value in values)
    if len(values) != 3 or not all(math.isfinite(value) for value in values):
        raise ValueError(f"{what} must be three finite numbers [x, y, z]")
    return values


@dataclass(frozen=True)
class Box:
    """Axis-aligned box [min, max] in m, used for local mesh refinement."""
    min: Vec
    max: Vec

    def __post_init__(self):
        object.__setattr__(self, "min", _vec("min", self.min))
        object.__setattr__(self, "max", _vec("max", self.max))
        if any(a >= b for a, b in zip(self.min, self.max)):
            raise ValueError(f"min {list(self.min)} must be < max {list(self.max)} in every component")


@dataclass(frozen=True)
class Part:
    """Solids of a STEP, IGES or BREP file. The mesher converts the file's length unit to m."""
    path: str
    name: str = "part"

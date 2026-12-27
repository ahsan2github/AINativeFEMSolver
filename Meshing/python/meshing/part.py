"""Part: a mesher-neutral description of geometry, as an ordered list of named solids and cuts.

The order matters, as in CAD: a later solid takes the space where it overlaps earlier ones, and a cut removes
material only from the solids before it. Solids that touch stay separate (each can have its own material) but
must share nodes on the common face. Lengths are in m.
"""
from __future__ import annotations

import math
from dataclasses import dataclass, field

Vec = tuple[float, float, float]


def _vec(what: str, values) -> Vec:
    values = tuple(float(value) for value in values)
    if len(values) != 3 or not all(math.isfinite(value) for value in values):
        raise ValueError(f"{what} must be three finite numbers [x, y, z]")
    return values


def _positive(what: str, value) -> float:
    if not (math.isfinite(value) and value > 0):
        raise ValueError(f"{what} must be a positive number, got {value}")
    return float(value)


@dataclass(frozen=True)
class Box:
    min: Vec
    max: Vec

    def __post_init__(self):
        object.__setattr__(self, "min", _vec("min", self.min))
        object.__setattr__(self, "max", _vec("max", self.max))
        if any(a >= b for a, b in zip(self.min, self.max)):
            raise ValueError(f"min {list(self.min)} must be < max {list(self.max)} in every component")


@dataclass(frozen=True)
class Cylinder:
    """From 'center' (middle of the base) along +axis over 'length'; endless in both directions if length is None."""
    center: Vec
    axis: str
    radius: float
    length: float | None = None

    def __post_init__(self):
        object.__setattr__(self, "center", _vec("center", self.center))
        _positive("radius", self.radius)
        if self.axis not in ("x", "y", "z"):
            raise ValueError(f"axis must be 'x', 'y' or 'z', got '{self.axis}'")
        if self.length is not None:
            _positive("length", self.length)


@dataclass(frozen=True)
class Sphere:
    center: Vec
    radius: float

    def __post_init__(self):
        object.__setattr__(self, "center", _vec("center", self.center))
        _positive("radius", self.radius)


@dataclass(frozen=True)
class CadFile:
    """Solids of a STEP, IGES or BREP file. The mesher converts the file's length unit to m."""
    path: str


Shape = Box | Cylinder | Sphere | CadFile


@dataclass(frozen=True)
class Operation:
    kind: str      # "add" or "subtract"
    name: str      # of the solid, or of the cut and the surface it makes
    shape: Shape


@dataclass
class Part:
    operations: list[Operation] = field(default_factory=list)

    def _append(self, kind: str, name: str, shape: Shape) -> None:
        if any(op.name == name for op in self.operations):
            raise ValueError(f"the part already has a solid or cut named '{name}'; choose another name")
        self.operations.append(Operation(kind, name, shape))

    def add(self, name: str, shape: Shape) -> None:
        self._append("add", name, shape)

    def subtract(self, name: str, shape: Shape) -> None:
        if isinstance(shape, CadFile):
            raise ValueError("a CAD file cannot be used as a cut")
        if not self.solids():
            raise ValueError("there is nothing to cut yet; add a solid first")
        self._append("subtract", name, shape)

    def solids(self) -> list[str]:
        return [op.name for op in self.operations if op.kind == "add"]

    def cuts(self) -> list[Operation]:
        return [op for op in self.operations if op.kind == "subtract"]

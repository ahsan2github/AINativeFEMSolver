"""Small mesh-file builders for Python tests (ASCII Gmsh 4.1 Hex8 meshes, no Gmsh dependency)."""
from __future__ import annotations

from pathlib import Path


def write_hex_msh(path: Path, size: tuple[float, float, float], counts: tuple[int, int, int],
                  solid: str = "part", origin: tuple[float, float, float] = (0.0, 0.0, 0.0)) -> str:
    """Write a structured Hex8 mesh of a box in Gmsh ASCII 4.1 format and return its path as a string."""
    nx, ny, nz = counts
    ox, oy, oz = origin
    lx, ly, lz = size
    nodes = [
        (ox + lx * i / nx, oy + ly * j / ny, oz + lz * k / nz)
        for k in range(nz + 1)
        for j in range(ny + 1)
        for i in range(nx + 1)
    ]

    def node(i: int, j: int, k: int) -> int:
        return (k * (ny + 1) + j) * (nx + 1) + i + 1

    corners = ((0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1))
    cells = [
        [node(i + dx, j + dy, k + dz) for dx, dy, dz in corners]
        for k in range(nz)
        for j in range(ny)
        for i in range(nx)
    ]
    bounds = f"{ox} {oy} {oz} {ox + lx} {oy + ly} {oz + lz}"
    lines = [
        "$MeshFormat",
        "4.1 0 8",
        "$EndMeshFormat",
        "$PhysicalNames",
        "1",
        f'3 1 "{solid}"',
        "$EndPhysicalNames",
        "$Entities",
        "0 0 0 1",
        f"1 {bounds} 1 1 0",
        "$EndEntities",
        "$Nodes",
        f"1 {len(nodes)} 1 {len(nodes)}",
        f"3 1 0 {len(nodes)}",
        *(str(tag) for tag in range(1, len(nodes) + 1)),
        *(f"{x} {y} {z}" for x, y, z in nodes),
        "$EndNodes",
        "$Elements",
        f"1 {len(cells)} 1 {len(cells)}",
        f"3 1 5 {len(cells)}",
        *(f"{tag} " + " ".join(map(str, cell)) for tag, cell in enumerate(cells, 1)),
        "$EndElements",
    ]
    path.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return str(path)

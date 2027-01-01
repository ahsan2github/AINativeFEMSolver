"""Rewrites .msh files of other versions as ASCII 4.1, the only one the solver reads. Plain Python, no mesher needed.

Understood: ASCII 2.x (written by many programs) and ASCII 4.2. Not binary files, not 4.0.
"""
from __future__ import annotations

from itertools import islice
from pathlib import Path

from .mesher import MesherError

_DIMENSION = {15: 0, 1: 1, 8: 1, 2: 2, 3: 2, 9: 2, 10: 2, 16: 2, 4: 3, 5: 3, 6: 3, 7: 3, 11: 3}      # element types of the format


def convert_msh(path: str, scale: float, output: str) -> None:
    """Write 'path' to 'output' as ASCII 4.1, with all coordinates multiplied by 'scale'."""
    try:
        sections = _sections(Path(path).read_text(encoding="utf-8", errors="replace"))
        version = _version(sections, path)
        if version.startswith("2"):
            text = _from_2(sections, scale)
        elif version in ("4.1", "4.2"):
            text = _from_4(sections, scale)
        else:
            raise MesherError(f"'{path}' is .msh format {version}; only ASCII 2.x, 4.1 and 4.2 can be read")
    except (KeyError, ValueError, IndexError, StopIteration) as error:
        raise MesherError(f"'{path}' is not a complete .msh file: {error!r}") from None
    Path(output).write_text(text, encoding="utf-8")


def _sections(text: str) -> dict[str, list[str]]:
    sections: dict[str, list[str]] = {}
    lines = None
    for line in text.splitlines():
        if line.startswith("$End"):
            lines = None
        elif line.startswith("$"):
            lines = sections[line[1:].strip()] = []
        elif lines is not None and line.strip():
            lines.append(line)
    if lines is not None:
        raise ValueError("the last section has no end")
    return sections


def _version(sections: dict[str, list[str]], path: str) -> str:
    if not sections.get("MeshFormat"):
        raise MesherError(f"'{path}' is not a .msh file")
    version, binary = sections["MeshFormat"][0].split()[:2]
    if binary != "0":
        raise MesherError(f"'{path}' is a binary .msh file; save it as ASCII")
    return version


def _write(names: list[str] | None, entities: list[str], nodes: list[str], elements: list[str]) -> str:
    parts = [("MeshFormat", ["4.1 0 8"]), ("PhysicalNames", names), ("Entities", entities), ("Nodes", nodes), ("Elements", elements)]
    return "".join(f"${name}\n" + "\n".join(lines) + f"\n$End{name}\n" for name, lines in parts if lines)


def _scaled(line: str, scale: float) -> str:
    return " ".join(repr(float(value) * scale) for value in line.split()[:3])


def _from_4(sections: dict[str, list[str]], scale: float) -> str:
    """4.2 differs from 4.1 in the entities only. Of these, just the physical tags are kept: nothing else matters here."""
    lines = iter(sections["Entities"])
    counts = [int(value) for value in next(lines).split()]
    entities = [" ".join(map(str, counts))]
    for dim, count in enumerate(counts):
        box = 3 if dim == 0 else 6               # a position or a bounding box
        for line in islice(lines, count):
            words = line.split()
            physical = words[box + 1:box + 2 + int(words[box + 1])]
            position = [repr(float(value) * scale) for value in words[1:box + 1]]
            entities.append(" ".join([words[0], *position, *physical] + ([] if dim == 0 else ["0"])))
    lines = iter(sections["Nodes"])
    nodes = [next(lines)]
    for header in lines:
        _, _, parametric, count = (int(value) for value in header.split())
        nodes.append(" ".join([*header.split()[:2], "0", str(count)]))      # the parameters of parametric nodes are dropped
        nodes += islice(lines, count)
        nodes += [_scaled(line, scale) for line in islice(lines, count)]
    return _write(sections.get("PhysicalNames"), entities, nodes, sections["Elements"])


def _from_2(sections: dict[str, list[str]], scale: float) -> str:
    """Elements of 2.x name their physical group themselves: each group becomes an entity. If there are physical
    groups, elements outside of them are left out."""
    rows = [[int(word) for word in line.split()] for line in sections["Elements"][1:]]
    physical = {id(row): row[3] if row[2] > 0 else 0 for row in rows}
    grouped = any(physical.values())
    blocks: dict[tuple[int, int, int], list[list[int]]] = {}        # (dimension, physical tag, type) -> [id, nodes...]
    volumes = set()                                                 # an element in two groups is in the file twice
    for row in rows:
        kind, tag = row[1], physical[id(row)]
        if kind not in _DIMENSION:
            raise MesherError(f"element type {kind} is not supported; use linear elements or quadratic tetrahedra")
        dim, corners = _DIMENSION[kind], row[3 + row[2]:]
        if dim < 2 or (grouped and tag == 0):
            continue
        if dim == 3:
            if tuple(corners) in volumes:
                continue
            volumes.add(tuple(corners))
        blocks.setdefault((dim, tag, kind), []).append([row[0], *corners])

    used = sorted({(dim, tag) for dim, tag, _ in blocks})
    faces, solids = (sum(dim == wanted for dim, _ in used) for wanted in (2, 3))
    # Entity tags must be positive, so group 0 (none) becomes entity 1; it is then the only one.
    entities = [f"0 0 {faces} {solids}"]
    entities += [f"{tag or 1} 0 0 0 0 0 0 {f'1 {tag}' if tag else '0'} 0" for _, tag in used]
    points = [line.split() for line in sections["Nodes"][1:]]
    ids = [int(words[0]) for words in points]
    home = used[-1] if used else (3, 1)
    nodes = [f"1 {len(ids)} {min(ids)} {max(ids)}", f"{home[0]} {home[1] or 1} 0 {len(ids)}", *map(str, ids)]
    nodes += [_scaled(" ".join(words[1:]), scale) for words in points]
    numbers = [element[0] for block in blocks.values() for element in block]
    if not numbers:
        raise MesherError("the .msh file has no faces or volumes")
    elements = [f"{len(blocks)} {len(numbers)} {min(numbers)} {max(numbers)}"]
    for (dim, tag, kind), block in blocks.items():
        elements.append(f"{dim} {tag or 1} {kind} {len(block)}")
        elements += [" ".join(map(str, element)) for element in block]
    return _write(sections.get("PhysicalNames"), entities, nodes, elements)

"""Runs one Netgen job in its own process:  python netgen_worker.py job.json   (written by netgen_mesher.py).

Everything specific to Netgen is in this file. It works in mm, because CAD kernels have absolute tolerances made for that
scale. It writes the .msh file described in mesher.py, in m, or a .brep file, in mm, plus a small JSON reply:
{"ok": true} or {"ok": false, "error": "...", "retry": true if other sizes may work}.
"""
import json
import math
import shutil
import sys
from pathlib import Path

MM = 1000.0
MAX_VOLUME_ERROR = 0.005  # of a quadratic mesh, relative to the CAD file
MAX_CAD_FACES = 30        # name the faces of a CAD file only if the list stays readable for the LLM
FORMATS = {".step": ".step", ".stp": ".step", ".iges": ".iges", ".igs": ".iges", ".brep": ".brep"}

# Netgen's tetrahedra have the opposite orientation to those of the .msh format, and another order of the edge midpoints. These are the
# positions of the format's nodes in Netgen's list: corners, then the midpoints of 01, 12, 02, 03, 23, 13.
TET = [0, 2, 1, 3, 5, 7, 4, 6, 8, 9]
TRIANGLE = [0, 1, 2, 5, 3, 4]                       # Netgen: midpoints opposite to corner 0, 1, 2; format: of 01, 12, 20
TET_EDGES = [(0, 1), (1, 2), (0, 2), (0, 3), (2, 3), (1, 3)]


class JobError(Exception):
    """A problem the user of the tool can fix."""


def import_cad(occ, job, folder):
    """The solids of a CAD file as one shape, non-overlapping, with shared faces where bodies touch. Each solid has its name
    as material, which Netgen keeps when it splits a solid."""
    path = Path(job["path"])
    suffix = FORMATS.get(path.suffix.lower())
    if suffix is None:
        raise JobError(f"cannot read the CAD file '{path}'. Supported: {', '.join(FORMATS)}")
    copy = folder / f"part{suffix}"                 # Netgen knows the format only by a lower-case extension
    shutil.copyfile(path, copy)
    try:
        solids = list(occ.OCCGeometry(str(copy)).shape.solids)
    except Exception as error:
        raise JobError(f"cannot read the CAD file '{path}': {error}. Supported: {', '.join(FORMATS)}") from None
    if not solids:
        raise JobError(f"the CAD file '{path}' has no solid (only surfaces or curves)")
    if len(solids) == 1:
        solids[0].mat(job["name"])
        return solids[0]
    for i, solid in enumerate(solids, 1):
        solid.mat(f"{job['name']}_{i}")
    return occ.Glue(solids)                         # bodies may overlap: the first one keeps the common part


class MeshingFailed(JobError):
    """Netgen could not do it with these sizes; others may work."""


def mesh_sizes(opt, attempt, shape, folder):
    """Netgen's size parameters. Refuses a mesh that would be too large."""
    factor, divisor = attempt
    h = opt["element_size"] * MM * factor
    fine = opt["fine_size"] * MM * factor if opt["fine_size"] else None
    volume = sum(solid.mass for solid in shape.solids)
    # Rough estimate, measured on a few parts: 5.5 V / h^3 tetrahedra, 0.24 nodes per linear and 1.6 per quadratic one.
    tets = 5.5 * volume / h**3
    if fine:
        # Only the part of the box that is inside the bounding box of the shape.
        low, high = (tuple(corner) for corner in shape.bounding_box)
        low = [max(a, b * MM) for a, b in zip(low, opt["fine_box"]["min"])]
        high = [min(a, b * MM) for a, b in zip(high, opt["fine_box"]["max"])]
        size = [max(0.0, b - a) for a, b in zip(low, high)]
        tets += 5.5 * min(volume, math.prod(size)) / fine**3
    nodes = tets * (1.6 if opt["quadratic"] else 0.24)
    if nodes > opt["max_nodes"]:
        advice = "Use larger sizes" + (" or quadratic=false" if opt["quadratic"] else "")
        raise JobError(f"this mesh would have about {nodes:.2g} nodes, more than the limit of {opt['max_nodes']}. {advice}. "
                       "Lengths are in metres (1 mm = 0.001)")
    # curvaturesafety: elements per radius of a curved face, here about 16 per full circle, down to minh.
    sizes = {"maxh": h, "minh": min(h, fine or h) / divisor, "curvaturesafety": 2.5}
    if fine and all(b >= a for a, b in zip(low, high)):
        # Netgen has no size boxes, but reads sizes at points: a grid of them, as dense as the elements will be.
        axes = []
        for a, length in zip(low, size):
            steps = max(1, math.ceil(length / fine))
            axes.append([a + length * i / steps for i in range(steps + 1)])
        file = folder / "sizes.txt"
        with open(file, "w", encoding="ascii") as out:
            out.write(f"{math.prod(len(axis) for axis in axes)}\n")
            out.writelines(f"{x} {y} {z} {fine}\n" for x in axes[0] for y in axes[1] for z in axes[2])
            out.write("0\n")                        # no edges
        sizes["meshsizefilename"] = str(file)
    return sizes


def jacobians(np, points, tets, at):
    """Determinant of every quadratic tetrahedron at one place, given in barycentric coordinates."""
    grad = np.array([[-1, -1, -1], [1, 0, 0], [0, 1, 0], [0, 0, 1]], float)       # of the barycentric coordinates
    dN = [(4 * at[a] - 1) * grad[a] for a in range(4)] + [4 * (at[a] * grad[b] + at[b] * grad[a]) for a, b in TET_EDGES]
    return np.linalg.det(np.einsum("ai,eaj->eij", np.array(dN), points[tets]))


def untangle(np, points, tets):
    """Curved surfaces can fold a quadratic element. Straightens the edges of such elements; the midpoints of these edges then
    lie on a chord, not on the surface."""
    corners = np.eye(4)
    samples = [*corners, *((corners[a] + corners[b]) / 2 for a, b in TET_EDGES), np.full(4, 0.25)]
    while True:
        folded = np.zeros(len(tets), bool)
        for at in samples:
            folded |= jacobians(np, points, tets, at) <= 0
        changed = False
        for m, (a, b) in enumerate(TET_EDGES, 4):
            nodes = tets[folded]
            middle = (points[nodes[:, a]] + points[nodes[:, b]]) / 2
            changed = changed or not np.array_equal(points[nodes[:, m]], middle)
            points[nodes[:, m]] = middle
        if not changed:                             # nothing folded, or already straight
            return


def check_volume(np, points, tets, exact):
    """Where a wall is thin and curved, large elements cut through it: a valid mesh of another shape."""
    volume = -4 / 5 / 6 * jacobians(np, points, tets, np.full(4, 0.25)).sum()       # a rule that is exact for cubic functions
    for corner in np.eye(4):
        volume += 9 / 20 / 6 * jacobians(np, points, tets, 1 / 6 + corner / 3).sum()
    if abs(volume / exact - 1) > MAX_VOLUME_ERROR:
        raise MeshingFailed(f"the volume of the mesh differs by {100 * abs(volume / exact - 1):.1f} % from that of the CAD file, because "
                            "the elements are too large for a thin or curved wall. Use a smaller element_size")


def write_msh(np, mesh, quadratic, volume, output):
    """ASCII .msh 4.1: one physical volume per solid name and physical surfaces for the exterior CAD faces."""
    points = np.array([tuple(point.p) for point in mesh.Points()], float)
    first = 1                                       # Netgen counts points from 1
    tet_order, triangle_order = (TET, TRIANGLE) if quadratic else (TET[:4], TRIANGLE[:3])
    tets, domains = [], []
    for element in mesh.Elements3D():
        nodes = element.points
        tets.append([nodes[i].nr - first for i in tet_order])
        domains.append(element.index)
    count = mesh.GetNDomains()
    missing = [mesh.GetMaterial(domain) for domain in range(1, count + 1) if domain not in set(domains)]
    if missing or not tets:
        raise MeshingFailed(f"Netgen made no elements in {', '.join(missing) or 'the part'}. Try another element_size, or check for "
                            "very thin walls")
    tets, domains = np.array(tets), np.array(domains)
    if quadratic:
        untangle(np, points, tets)
        check_volume(np, points, tets, volume)
    points /= MM

    triangles = {}
    for element in mesh.Elements2D():
        nodes = element.points
        triangles.setdefault(element.index, []).append([nodes[i].nr - first for i in triangle_order])
    # The number of a CAD face is its position in the BREP (TopExp order), as in the 3D view. Only exterior faces get names.
    exterior = []
    for index in sorted(triangles):
        face = mesh.FaceDescriptor(index)
        if face.domin == 0 or face.domout == 0:
            exterior.append((face.surfnr, index))
    exterior.sort()

    names, groups = [], {}                          # physical names; face index -> physical tags
    solids = list(dict.fromkeys(mesh.GetMaterial(domain) for domain in range(1, count + 1)))
    for face_id, index in exterior:
        names.append(f'2 {len(names) + 1} "__cad_face_{face_id}"')
        groups[index] = [len(names)]
    if len(exterior) <= MAX_CAD_FACES:
        for i, (_, index) in enumerate(exterior, 1):
            names.append(f'2 {len(names) + 1} "face_{i}"')
            groups[index].append(len(names))
    names += [f'3 {tag} "{name}"' for tag, name in enumerate(solids, 1)]

    def entity(tag, nodes, physical):
        used = points[np.unique(nodes)]
        box = " ".join(repr(float(value)) for value in (*used.min(axis=0), *used.max(axis=0)))
        return f"{tag} {box} {len(physical)} {' '.join(map(str, physical))} 0\n"

    with open(output, "w", encoding="utf-8") as out:
        out.write(f"$MeshFormat\n4.1 0 8\n$EndMeshFormat\n$PhysicalNames\n{len(names)}\n" + "\n".join(names) + "\n$EndPhysicalNames\n")
        out.write(f"$Entities\n0 0 {len(exterior)} {count}\n")
        out.writelines(entity(index, triangles[index], groups[index]) for _, index in exterior)
        out.writelines(entity(domain, tets[domains == domain], [solids.index(mesh.GetMaterial(domain)) + 1])
                       for domain in range(1, count + 1))
        out.write(f"$EndEntities\n$Nodes\n1 {len(points)} 1 {len(points)}\n3 1 0 {len(points)}\n")
        out.writelines(f"{i}\n" for i in range(1, len(points) + 1))
        out.writelines(f"{x!r} {y!r} {z!r}\n" for x, y, z in points.tolist())
        blocks = [(2, index, 9 if quadratic else 2, triangles[index]) for _, index in exterior]
        blocks += [(3, domain, 11 if quadratic else 4, tets[domains == domain].tolist()) for domain in range(1, count + 1)]
        total = sum(len(block[3]) for block in blocks)
        out.write(f"$EndNodes\n$Elements\n{len(blocks)} {total} 1 {total}\n")
        number = 0
        for dim, tag, kind, elements in blocks:
            out.write(f"{dim} {tag} {kind} {len(elements)}\n")
            for nodes in elements:
                number += 1
                out.write(f"{number} {' '.join(str(node + 1) for node in nodes)}\n")
        out.write("$EndElements\n")


def make_mesh(np, occ, job, folder):
    shape = import_cad(occ, job, folder)
    sizes = mesh_sizes(job["options"], job["attempt"], shape, folder)
    quadratic = job["options"]["quadratic"]
    try:
        mesh = occ.OCCGeometry(shape).GenerateMesh(**sizes)
        if quadratic:
            mesh.SecondOrder()                      # puts the midpoints on the curved faces
    except Exception as error:
        raise MeshingFailed(f"Netgen could not mesh the part: {error}. Try another element_size, or check for very thin walls") from None
    write_msh(np, mesh, quadratic, sum(solid.mass for solid in shape.solids), job["output"])


def main():
    job_file = Path(sys.argv[1])
    job = json.loads(job_file.read_text(encoding="utf-8"))
    reply = {"ok": True}
    try:
        try:
            import numpy as np
            from netgen import occ
        except (ImportError, OSError) as error:
            raise JobError(f"Netgen is not installed for {sys.executable} (pip install -r requirements.txt): {error}") from None
        if job["task"] == "mesh":
            make_mesh(np, occ, job, job_file.parent)
        else:                                       # "shape": the output is a .brep file
            import_cad(occ, job, job_file.parent).WriteBrep(job["output"], withTriangles=False)
    except JobError as error:
        reply = {"ok": False, "error": str(error), "retry": isinstance(error, MeshingFailed)}
    except Exception as error:                        # noqa: BLE001  report it instead of a stack trace
        reply = {"ok": False, "error": f"Netgen failed: {error}"}
    Path(job["reply"]).write_text(json.dumps(reply), encoding="utf-8")


if __name__ == "__main__":
    main()

"""Runs one Gmsh job in its own process:  python gmsh_worker.py job.json   (written by gmsh_mesher.py).

Everything specific to Gmsh is in this file. It works in mm and writes a .msh file (format 4.1) whose physical
volumes are the solids of the part, plus a small JSON reply: {"ok": true} or {"ok": false, "error": "..."}.
"""
import json
import math
import sys

MM = 1000.0
MAX_CAD_FACES = 30        # name the faces of a CAD file only if the list stays readable for the LLM


class JobError(Exception):
    """A problem the user of the tool can fix."""


def bounds(gmsh, volumes):
    boxes = [gmsh.model.occ.getBoundingBox(3, v) for v in volumes]
    return [min(b[i] for b in boxes) for i in range(3)], [max(b[i] for b in boxes) for i in range(3, 6)]


def make_shape(gmsh, op, solids):
    """Volumes of one operation."""
    occ = gmsh.model.occ
    kind = op["type"]
    if kind == "Box":
        a, b = [x * MM for x in op["min"]], [x * MM for x in op["max"]]
        return [occ.addBox(*a, *(q - p for p, q in zip(a, b)))]
    if kind == "Sphere":
        return [occ.addSphere(*(x * MM for x in op["center"]), op["radius"] * MM)]
    if kind == "Cylinder":
        d = "xyz".index(op["axis"])
        base, axis = [x * MM for x in op["center"]], [0.0, 0.0, 0.0]
        if op["length"] is None:                 # endless: past the part on both sides
            lo, hi = bounds(gmsh, [v for vs in solids.values() for v in vs])
            margin = 1 + 0.1 * (hi[d] - lo[d])
            base[d], axis[d] = lo[d] - margin, hi[d] - lo[d] + 2 * margin
        else:
            axis[d] = op["length"] * MM
        return [occ.addCylinder(*base, *axis, op["radius"] * MM)]
    if kind == "CadFile":
        gmsh.option.setString("Geometry.OCCTargetUnit", "MM")
        try:
            tags = occ.importShapes(op["path"])
        except Exception as e:
            raise JobError(f"cannot read the CAD file '{op['path']}': {e}. Supported: .step, .stp, .iges, .igs, .brep") from None
        volumes = [t for d, t in tags if d == 3]
        if not volumes:
            raise JobError(f"the CAD file '{op['path']}' has no solid (only surfaces or curves)")
        return volumes
    raise JobError(f"unknown shape '{kind}'")


def cut(gmsh, volumes, tool):
    """volumes minus tool; the tool stays."""
    if not volumes:
        return []
    out, _ = gmsh.model.occ.cut([(3, v) for v in volumes], [(3, t) for t in tool], removeObject=True, removeTool=False)
    return [t for d, t in out if d == 3]


def build(gmsh, operations):
    """{solid name: volumes}, non-overlapping, with shared faces where solids touch."""
    occ = gmsh.model.occ
    solids = {}
    for op in operations:
        tool = make_shape(gmsh, op, solids)
        for name in solids:                      # a cut, or a later solid that takes the overlap
            solids[name] = cut(gmsh, solids[name], tool)
        if op["kind"] == "subtract":
            occ.remove([(3, t) for t in tool], recursive=True)
        elif len(tool) == 1:
            solids[op["name"]] = tool
        else:                                    # CAD file with several bodies
            for i, t in enumerate(tool, 1):
                solids[f"{op['name']}_{i}"] = [t]
    solids = {n: vs for n, vs in solids.items() if vs}
    if not solids:
        raise JobError("nothing is left of the part: the cuts remove all of it")
    flat = [(n, v) for n, vs in solids.items() for v in vs]
    if len(flat) > 1:                            # split common faces so that neighbours share nodes
        _, parts = occ.fragment([(3, flat[0][1])], [(3, v) for _, v in flat[1:]])
        owner = {}
        for (name, _), pieces in zip(flat, parts):
            for d, t in pieces:
                if d == 3:
                    owner.setdefault(t, name)    # bodies of a CAD file may overlap: the first one keeps it
        solids = {}
        for t, name in owner.items():
            solids.setdefault(name, []).append(t)
    occ.synchronize()
    return solids


def set_sizes(gmsh, opt, solids):
    h = opt["element_size"] * MM
    fine = opt["fine_size"] * MM if opt["fine_size"] else None
    volume = sum(gmsh.model.occ.getMass(3, v) for vs in solids.values() for v in vs)
    # Rough estimate, measured on a few parts: 5.5 V / h^3 tetrahedra, 0.24 nodes per linear and 1.6 per quadratic one.
    tets = 5.5 * volume / h**3
    if fine:
        box = [(b - a) * MM for a, b in zip(opt["fine_box"]["min"], opt["fine_box"]["max"])]
        tets += 5.5 * min(volume, math.prod(box)) / fine**3
    nodes = tets * (1.6 if opt["quadratic"] else 0.24)
    if nodes > opt["max_nodes"]:
        advice = "Use larger sizes" + (" or quadratic=false" if opt["quadratic"] else "")
        raise JobError(f"this mesh would have about {nodes:.2g} nodes, more than the limit of {opt['max_nodes']}. {advice}. "
                       "Lengths are in metres (1 mm = 0.001)")
    opts = gmsh.option.setNumber
    opts("Mesh.MeshSizeMax", h)
    opts("Mesh.MeshSizeMin", min(h, fine or h) / 5)
    opts("Mesh.MeshSizeFromCurvature", 16)       # elements per full circle, down to MeshSizeMin
    if fine:
        f = gmsh.model.mesh.field.add("Box")
        for key, value in {"VIn": fine, "VOut": h, "Thickness": 3 * h}.items():
            gmsh.model.mesh.field.setNumber(f, key, value)
        for d, axis in enumerate("XYZ"):
            gmsh.model.mesh.field.setNumber(f, axis + "Min", opt["fine_box"]["min"][d] * MM)
            gmsh.model.mesh.field.setNumber(f, axis + "Max", opt["fine_box"]["max"][d] * MM)
        gmsh.model.mesh.field.setAsBackgroundMesh(f)


def mesh(gmsh, job):
    solids = build(gmsh, job["operations"])
    set_sizes(gmsh, job["options"], solids)
    for name, volumes in solids.items():
        gmsh.model.addPhysicalGroup(3, volumes, name=name)
    if any(op["type"] == "CadFile" for op in job["operations"]):
        faces = gmsh.model.getBoundary([(3, v) for vs in solids.values() for v in vs], combined=True, oriented=False)
        if len(faces) <= MAX_CAD_FACES:
            for i, (_, t) in enumerate(faces, 1):
                gmsh.model.addPhysicalGroup(2, [t], name=f"face_{i}")
    try:
        gmsh.model.mesh.generate(3)
        if job["options"]["quadratic"]:
            gmsh.model.mesh.setOrder(2)
            gmsh.model.mesh.optimize("HighOrder")   # untangles elements bent by curved surfaces
    except Exception as e:
        raise JobError(f"Gmsh could not mesh the part: {e}. Try another element_size, or check for very thin walls") from None


def main():
    with open(sys.argv[1], encoding="utf-8") as f:
        job = json.load(f)
    reply = {"ok": True}
    try:
        try:
            import gmsh
        except (ImportError, OSError) as e:
            raise JobError(f"Gmsh is not installed for {sys.executable} (pip install gmsh): {e}. "
                           "Use create_voxel_grid instead") from None
        gmsh.initialize(readConfigFiles=False)
        gmsh.option.setNumber("General.Terminal", 0)
        if job["task"] == "mesh":
            mesh(gmsh, job)
        elif job["task"] == "shape":              # the output is a .brep file
            build(gmsh, job["operations"])
        else:
            try:
                gmsh.open(job["path"])
            except Exception as e:
                raise JobError(f"Gmsh cannot read '{job['path']}': {e}") from None
        gmsh.option.setNumber("Mesh.MshFileVersion", 4.1)
        gmsh.option.setNumber("Mesh.Binary", 0)
        gmsh.write(job["output"])
        gmsh.finalize()
    except JobError as e:
        reply = {"ok": False, "error": str(e)}
    except Exception as e:                        # noqa: BLE001  report it instead of a stack trace
        reply = {"ok": False, "error": f"Gmsh failed: {e}"}
    with open(job["reply"], "w", encoding="utf-8") as f:
        json.dump(reply, f)


if __name__ == "__main__":
    main()

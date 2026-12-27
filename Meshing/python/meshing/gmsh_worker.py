"""Runs one Gmsh job in its own process:  python gmsh_worker.py job.json   (written by gmsh_mesher.py).

Everything specific to Gmsh is in this file. It works in mm, because CAD kernels have absolute tolerances made for that
scale. It writes the .msh file described in mesher.py, in m, or a .brep file, in mm, plus a small JSON reply:
{"ok": true} or {"ok": false, "error": "..."}.
"""
import json
import math
import sys

MM = 1000.0
MAX_CAD_FACES = 30        # name the faces of a CAD file only if the list stays readable for the LLM


class JobError(Exception):
    """A problem the user of the tool can fix."""


def bounds(gmsh, volumes):
    boxes = [gmsh.model.occ.getBoundingBox(3, volume) for volume in volumes]
    return [min(box[i] for box in boxes) for i in range(3)], [max(box[i] for box in boxes) for i in range(3, 6)]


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
        direction = "xyz".index(op["axis"])
        base, axis = [x * MM for x in op["center"]], [0.0, 0.0, 0.0]
        if op["length"] is None:                 # endless: past the part on both sides
            lo, hi = bounds(gmsh, [volume for vs in solids.values() for volume in vs])
            margin = 1 + 0.1 * (hi[direction] - lo[direction])
            base[direction], axis[direction] = lo[direction] - margin, hi[direction] - lo[direction] + 2 * margin
        else:
            axis[direction] = op["length"] * MM
        return [occ.addCylinder(*base, *axis, op["radius"] * MM)]
    if kind == "CadFile":
        gmsh.option.setString("Geometry.OCCTargetUnit", "MM")
        try:
            tags = occ.importShapes(op["path"])
        except Exception as error:
            raise JobError(f"cannot read the CAD file '{op['path']}': {error}. Supported: .step, .stp, .iges, .igs, .brep") from None
        volumes = [tag for dim, tag in tags if dim == 3]
        if not volumes:
            raise JobError(f"the CAD file '{op['path']}' has no solid (only surfaces or curves)")
        return volumes
    raise JobError(f"unknown shape '{kind}'")


def cut(gmsh, volumes, tool):
    """volumes minus tool; the tool stays."""
    if not volumes:
        return []
    out, _ = gmsh.model.occ.cut([(3, tag) for tag in volumes], [(3, tag) for tag in tool], removeObject=True, removeTool=False)
    return [tag for dim, tag in out if dim == 3]


def build(gmsh, operations):
    """{solid name: volumes}, non-overlapping, with shared faces where solids touch."""
    occ = gmsh.model.occ
    solids = {}
    for op in operations:
        tool = make_shape(gmsh, op, solids)
        for name in solids:                      # a cut, or a later solid that takes the overlap
            solids[name] = cut(gmsh, solids[name], tool)
        if op["kind"] == "subtract":
            occ.remove([(3, tag) for tag in tool], recursive=True)
        elif len(tool) == 1:
            solids[op["name"]] = tool
        else:                                    # CAD file with several bodies
            for i, tag in enumerate(tool, 1):
                solids[f"{op['name']}_{i}"] = [tag]
    solids = {name: vs for name, vs in solids.items() if vs}
    if not solids:
        raise JobError("nothing is left of the part: the cuts remove all of it")
    flat = [(name, volume) for name, vs in solids.items() for volume in vs]
    if len(flat) > 1:                            # split common faces so that neighbours share nodes
        _, parts = occ.fragment([(3, flat[0][1])], [(3, volume) for _, volume in flat[1:]])
        owner = {}
        for (name, _), pieces in zip(flat, parts):
            for dim, tag in pieces:
                if dim == 3:
                    owner.setdefault(tag, name)    # bodies of a CAD file may overlap: the first one keeps it
        solids = {}
        for tag, name in owner.items():
            solids.setdefault(name, []).append(tag)
    occ.synchronize()
    return solids


def set_sizes(gmsh, opt, solids):
    h = opt["element_size"] * MM
    fine = opt["fine_size"] * MM if opt["fine_size"] else None
    volume = sum(gmsh.model.occ.getMass(3, volume) for vs in solids.values() for volume in vs)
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
        field = gmsh.model.mesh.field.add("Box")
        for key, value in {"VIn": fine, "VOut": h, "Thickness": 3 * h}.items():
            gmsh.model.mesh.field.setNumber(field, key, value)
        for direction, axis in enumerate("XYZ"):
            gmsh.model.mesh.field.setNumber(field, axis + "Min", opt["fine_box"]["min"][direction] * MM)
            gmsh.model.mesh.field.setNumber(field, axis + "Max", opt["fine_box"]["max"][direction] * MM)
        gmsh.model.mesh.field.setAsBackgroundMesh(field)


def mesh(gmsh, job):
    solids = build(gmsh, job["operations"])
    set_sizes(gmsh, job["options"], solids)
    for name, volumes in solids.items():
        gmsh.model.addPhysicalGroup(3, volumes, name=name)
    if any(op["type"] == "CadFile" for op in job["operations"]):
        faces = gmsh.model.getBoundary([(3, volume) for vs in solids.values() for volume in vs], combined=True, oriented=False)
        if len(faces) <= MAX_CAD_FACES:
            for i, (_, tag) in enumerate(faces, 1):
                gmsh.model.addPhysicalGroup(2, [tag], name=f"face_{i}")
    try:
        gmsh.model.mesh.generate(3)
        if job["options"]["quadratic"]:
            gmsh.model.mesh.setOrder(2)
            gmsh.model.mesh.optimize("HighOrder")   # untangles elements bent by curved surfaces
    except Exception as error:
        raise JobError(f"Gmsh could not mesh the part: {error}. Try another element_size, or check for very thin walls") from None


def main():
    with open(sys.argv[1], encoding="utf-8") as file:
        job = json.load(file)
    reply = {"ok": True}
    try:
        try:
            import gmsh
        except (ImportError, OSError) as error:
            raise JobError(f"Gmsh is not installed for {sys.executable} (pip install gmsh): {error}. "
                           "Use create_voxel_grid instead") from None
        gmsh.initialize(readConfigFiles=False)
        gmsh.option.setNumber("General.Terminal", 0)
        if job["task"] == "mesh":
            mesh(gmsh, job)
            gmsh.option.setNumber("Mesh.ScalingFactor", 1 / MM)      # applied to the nodes when the file is written
        elif job["task"] == "shape":              # the output is a .brep file
            build(gmsh, job["operations"])
        else:
            try:
                gmsh.open(job["path"])
            except Exception as error:
                raise JobError(f"Gmsh cannot read '{job['path']}': {error}") from None
            gmsh.option.setNumber("Mesh.ScalingFactor", job["scale"])
        gmsh.option.setNumber("Mesh.MshFileVersion", 4.1)
        gmsh.option.setNumber("Mesh.Binary", 0)
        gmsh.write(job["output"])
        gmsh.finalize()
    except JobError as error:
        reply = {"ok": False, "error": str(error)}
    except Exception as error:                        # noqa: BLE001  report it instead of a stack trace
        reply = {"ok": False, "error": f"Gmsh failed: {error}"}
    with open(job["reply"], "w", encoding="utf-8") as file:
        json.dump(reply, file)


if __name__ == "__main__":
    main()

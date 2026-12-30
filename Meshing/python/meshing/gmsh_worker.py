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


def import_cad(gmsh, path, base_name):
    """Import a CAD file as {solid name: volumes}, non-overlapping, with shared faces where bodies touch."""
    occ = gmsh.model.occ
    gmsh.option.setString("Geometry.OCCTargetUnit", "MM")
    try:
        tags = occ.importShapes(path)
    except Exception as error:
        raise JobError(f"cannot read the CAD file '{path}': {error}. Supported: .step, .stp, .iges, .igs, .brep") from None
    volumes = [tag for dim, tag in tags if dim == 3]
    if not volumes:
        raise JobError(f"the CAD file '{path}' has no solid (only surfaces or curves)")
    if len(volumes) == 1:
        solids = {base_name: volumes}
    else:                                        # CAD file with several bodies: split common faces so neighbours share nodes
        flat = [(f"{base_name}_{i}", volume) for i, volume in enumerate(volumes, 1)]
        _, parts = occ.fragment([(3, flat[0][1])], [(3, volume) for _, volume in flat[1:]])
        owner = {}
        for (name, _), pieces in zip(flat, parts):
            for dim, tag in pieces:
                if dim == 3:
                    owner.setdefault(tag, name)  # bodies of a CAD file may overlap: the first one keeps it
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
    solids = import_cad(gmsh, job["path"], job["name"])
    set_sizes(gmsh, job["options"], solids)
    for name, volumes in solids.items():
        gmsh.model.addPhysicalGroup(3, volumes, name=name)
    all_faces = [tag for _, tag in gmsh.model.getEntities(2)]
    boundary_tags = {tag for _, tag in gmsh.model.getBoundary(
        [(3, volume) for vs in solids.values() for volume in vs], combined=True, oriented=False)}
    exterior = [(face_id, tag) for face_id, tag in enumerate(all_faces, 1) if tag in boundary_tags]
    # Private per-CAD-face groups indexed in BREP TopExp order so visual face picks map 1:1 even with > MAX_CAD_FACES.
    for face_id, tag in exterior:
        gmsh.model.addPhysicalGroup(2, [tag], name=f"__cad_face_{face_id}")
    if len(exterior) <= MAX_CAD_FACES:
        for i, (_, tag) in enumerate(exterior, 1):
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
            raise JobError(f"Gmsh is not installed for {sys.executable} (pip install gmsh): {error}") from None
        gmsh.initialize(readConfigFiles=False)
        gmsh.option.setNumber("General.Terminal", 0)
        if job["task"] == "mesh":
            mesh(gmsh, job)
            gmsh.option.setNumber("Mesh.ScalingFactor", 1 / MM)      # applied to the nodes when the file is written
        elif job["task"] == "shape":              # the output is a .brep file
            import_cad(gmsh, job["path"], job["name"])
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

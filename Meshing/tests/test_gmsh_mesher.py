"""The mesher on its own, without the solver: what it writes is what mesher.py promises."""
import re
import subprocess
import sys
from pathlib import Path

import pytest

PYTHON_FOLDER = Path(__file__).resolve().parents[1] / "python"
sys.path.insert(0, str(PYTHON_FOLDER))
from meshing import MesherError, MeshOptions, Part, get_mesher  # noqa: E402
from meshing.gmsh_mesher import GmshMesher  # noqa: E402

needs_gmsh = pytest.mark.skipif(not GmshMesher.available(), reason="gmsh is not installed")


def node_bounds(path):
    """Smallest and largest node coordinates in a .msh 4.1 file."""
    lines = iter(path.read_text().split("$Nodes\n")[1].split("$EndNodes")[0].splitlines())
    points = []
    for _ in range(int(next(lines).split()[0])):
        count = int(next(lines).split()[3])
        for _ in range(count):
            next(lines)
        points += [[float(value) for value in next(lines).split()[:3]] for _ in range(count)]
    return [min(axis) for axis in zip(*points)], [max(axis) for axis in zip(*points)]


def write_plate_step(path: Path) -> Part:
    """Create a 20 x 10 x 3 mm STEP file with a 2 mm radius through-hole for testing."""
    script = f"""
import gmsh
gmsh.initialize(readConfigFiles=False)
gmsh.option.setNumber("General.Terminal", 0)
gmsh.option.setString("Geometry.OCCTargetUnit", "MM")
plate = gmsh.model.occ.addBox(0, 0, 0, 20, 10, 3)
hole = gmsh.model.occ.addCylinder(10, 5, -1, 0, 0, 5, 2)
gmsh.model.occ.cut([(3, plate)], [(3, hole)])
gmsh.model.occ.synchronize()
gmsh.write({str(path)!r})
gmsh.finalize()
"""
    subprocess.run([sys.executable, "-c", script], check=True)
    return Part(str(path), "plate")


@needs_gmsh
def test_generate_writes_an_ascii_41_file_in_metres_with_named_solids(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    output = tmp_path / "plate.msh"
    get_mesher("gmsh").generate(part, MeshOptions(element_size=0.002), str(output))
    text = output.read_text()
    assert re.match(r"\$MeshFormat\s+4\.1 0 8", text) and '"plate"' in text
    low, high = node_bounds(output)
    assert low == pytest.approx([0, 0, 0], abs=1e-9) and high == pytest.approx([0.02, 0.01, 0.003], rel=1e-9)


@needs_gmsh
def test_write_shape_writes_a_brep_file(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    output = tmp_path / "plate.brep"
    get_mesher("gmsh").write_shape(part, str(output))
    assert "CASCADE Topology" in output.read_text()[:300]


@needs_gmsh
def test_convert_scales_to_metres(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    source, output = tmp_path / "metres.msh", tmp_path / "scaled.msh"
    get_mesher("gmsh").generate(part, MeshOptions(element_size=0.002), str(source))
    get_mesher("gmsh").convert(str(source), 0.5, str(output))
    assert node_bounds(output)[1] == pytest.approx([0.01, 0.005, 0.0015], rel=1e-9)
    assert '"plate"' in output.read_text()


@needs_gmsh
def test_an_impossible_job_raises_and_writes_no_file(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    output = tmp_path / "plate.msh"
    with pytest.raises(MesherError, match="more than the limit"):
        get_mesher("gmsh").generate(part, MeshOptions(element_size=0.002, max_nodes=10), str(output))
    assert not output.exists()


def test_the_package_does_not_load_the_solver():
    script = "import sys, meshing, meshing.gmsh_mesher; sys.exit('pyfem3d' in sys.modules or 'gmsh' in sys.modules)"
    subprocess.run([sys.executable, "-c", script], cwd=PYTHON_FOLDER, check=True)

"""The mesher on its own, without the solver: what it writes is what mesher.py promises."""
import re
import subprocess
import sys
from pathlib import Path

import pytest

PYTHON_FOLDER = Path(__file__).resolve().parents[1] / "python"
sys.path.insert(0, str(PYTHON_FOLDER))
from meshing import MesherError, MeshOptions, Part, get_mesher  # noqa: E402
from meshing.netgen_mesher import NetgenMesher  # noqa: E402

needs_netgen = pytest.mark.skipif(not NetgenMesher.available(), reason="netgen is not installed")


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
from netgen.occ import Box, Cylinder, Z
(Box((0, 0, 0), (20, 10, 3)) - Cylinder((10, 5, -1), Z, r=2, h=5)).WriteStep({str(path)!r})
"""
    subprocess.run([sys.executable, "-c", script], check=True)
    return Part(str(path), "plate")


@needs_netgen
def test_generate_writes_an_ascii_41_file_in_metres_with_named_solids(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    output = tmp_path / "plate.msh"
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.002), str(output))
    text = output.read_text()
    assert re.match(r"\$MeshFormat\s+4\.1 0 8", text) and '"plate"' in text
    low, high = node_bounds(output)
    assert low == pytest.approx([0, 0, 0], abs=1e-9) and high == pytest.approx([0.02, 0.01, 0.003], rel=1e-9)


@needs_netgen
def test_write_shape_writes_a_brep_file(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    output = tmp_path / "plate.brep"
    get_mesher("netgen").write_shape(part, str(output))
    assert "CASCADE Topology" in output.read_text()[:300]


@needs_netgen
def test_convert_scales_to_metres(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    source, output = tmp_path / "metres.msh", tmp_path / "scaled.msh"
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.002), str(source))
    get_mesher("netgen").convert(str(source), 0.5, str(output))
    assert node_bounds(output)[1] == pytest.approx([0.01, 0.005, 0.0015], rel=1e-9)
    assert '"plate"' in output.read_text()


@needs_netgen
def test_an_impossible_job_raises_and_writes_no_file(tmp_path):
    part = write_plate_step(tmp_path / "plate.step")
    output = tmp_path / "plate.msh"
    with pytest.raises(MesherError, match="more than the limit"):
        get_mesher("netgen").generate(part, MeshOptions(element_size=0.002, max_nodes=10), str(output))
    assert not output.exists()


def write_step(path: Path, shape: str) -> Part:
    """A STEP file of a shape in netgen.occ's language."""
    script = f"from netgen.occ import *\n({shape}).WriteStep({str(path)!r})"
    subprocess.run([sys.executable, "-c", script], check=True)
    return Part(str(path), "part")


@needs_netgen
def test_touching_bodies_get_names_and_share_nodes(tmp_path):
    part = write_step(tmp_path / "two.STEP", "Compound([Box((0, 0, 0), (10, 10, 10)), Box((10, 0, 0), (20, 10, 10))])")
    output = tmp_path / "two.msh"
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.005, quadratic=False), str(output))
    text = output.read_text()
    assert '"part_1"' in text and '"part_2"' in text
    assert '"face_10"' in text and '"face_11"' not in text              # 12 faces, but the common one is not outside
    nodes = text.split("$Nodes\n")[1].split("$EndNodes")[0].splitlines()[1:]
    count = int(nodes[0].split()[3])
    points = nodes[1 + count:]
    assert len(set(points)) == len(points)


@needs_netgen
def test_elements_much_larger_than_the_walls(tmp_path):
    """Netgen fails with the first minimum size here, so this also tests the next attempt."""
    part = write_step(tmp_path / "thin.step", "Box((0, 0, 0), (100, 60, 1)) - Cylinder((50, 30, -1), Z, r=5, h=4)")
    output = tmp_path / "thin.msh"
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.1), str(output))
    assert node_bounds(output)[1] == pytest.approx([0.1, 0.06, 0.001], rel=1e-9)


@needs_netgen
def test_a_thin_curved_wall_keeps_its_volume(tmp_path):
    """Large elements cut through this wall. Without a check the mesh had 38 % too much volume."""
    part = write_step(tmp_path / "tube.step", "Cylinder((0, 0, 0), Z, r=10, h=20) - Cylinder((0, 0, -1), Z, r=9.7, h=22)")
    output = tmp_path / "tube.msh"
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.02), str(output))
    nodes = int(output.read_text().split("$Nodes\n")[1].split()[1])
    assert nodes > 2000                                                  # finer than the first attempt, which made 900
    with pytest.raises(MesherError, match="volume of the mesh differs|could not mesh|stopped unexpectedly"):
        get_mesher("netgen").generate(part, MeshOptions(element_size=0.02, max_nodes=100), str(output))


@needs_netgen
def test_numbers_of_cad_faces_match_the_brep(tmp_path):
    """The 3D view numbers the faces of the .brep file; the mesh must use the same numbers."""
    part = write_step(tmp_path / "plate.step", "Box((0, 0, 0), (20, 10, 3)) - Cylinder((10, 5, -1), Z, r=2, h=5)")
    brep, output = tmp_path / "plate.brep", tmp_path / "plate.msh"
    get_mesher("netgen").write_shape(part, str(brep))
    get_mesher("netgen").generate(part, MeshOptions(element_size=0.002), str(output))
    script = f"from netgen.occ import *\nfor f in OCCGeometry({str(brep)!r}).shape.faces: print(*f.bounding_box[0], *f.bounding_box[1])"
    printed = subprocess.run([sys.executable, "-c", script], check=True, capture_output=True, text=True).stdout
    faces = [[float(word) for word in line.split()] for line in printed.splitlines() if len(line.split()) == 6]
    text = output.read_text()
    tags = {int(tag): int(face) for tag, face in re.findall(r'2 (\d+) "__cad_face_(\d+)"', text)}
    entities = text.split("$Entities\n")[1].split("$EndEntities")[0].splitlines()
    assert len(faces) == int(entities[0].split()[2]) == 7
    for line in entities[1:8]:
        words = line.split()
        face = next(tags[int(tag)] for tag in words[8:] if int(tag) in tags)
        assert [float(word) * 1000 for word in words[1:7]] == pytest.approx(faces[face - 1], abs=0.01)


# One tetrahedron in the group "Block" with one face in "heated"; 2.2 also has a stray line element.
MSH_22 = """$MeshFormat
2.2 0 8
$EndMeshFormat
$PhysicalNames
2
2 2 "heated"
3 1 "Block"
$EndPhysicalNames
$Nodes
4
1 0 0 0
2 1 0 0
3 0 1 0
7 0 0 1
$EndNodes
$Elements
3
1 1 2 0 1 1 2
2 2 2 2 6 1 3 2
3 4 2 1 1 1 2 3 7
$EndElements
"""
MSH_42 = """$MeshFormat
4.2 0 8
$EndMeshFormat
$PhysicalNames
2
2 2 "heated"
3 1 "Block"
$EndPhysicalNames
$Entities
1 1 1 1
1 0 0 0 0
1 0 0 0 1 0 0 0 2 1 -1 0
6 0 0 0 1 1 0 1 2 1 1 0
1 0 0 0 1 1 1 1 1 1 6 0
$EndEntities
$Nodes
1 4 1 7
3 1 0 4
1
2
3
7
0 0 0
1 0 0
0 1 0
0 0 1
$EndNodes
$Elements
2 2 2 3
2 6 2 1
2 1 3 2
3 1 4 1
3 1 2 3 7
$EndElements
"""


@pytest.mark.parametrize("text", [MSH_22, MSH_42, MSH_42.replace("4.2 0 8", "4.1 0 8").replace("-1 0\n", "-1\n")])
def test_convert_reads_other_versions(text, tmp_path):
    source, output = tmp_path / "source.msh", tmp_path / "out.msh"
    source.write_text(text)
    get_mesher("netgen").convert(str(source), 0.001, str(output))
    result = output.read_text()
    assert result.startswith("$MeshFormat\n4.1 0 8\n") and '3 1 "Block"' in result and "3 1 4 1\n3 1 2 3 7\n" in result
    assert node_bounds(output) == ([0, 0, 0], [0.001, 0.001, 0.001])


@pytest.mark.parametrize("text, message", [("hello", "not a .msh file"), (MSH_22.replace("2.2 0", "2.2 1"), "binary"),
                                           (MSH_22.replace("2.2 0", "4 0"), "format 4;"), (MSH_42[:300], "not a complete")])
def test_convert_explains_what_it_cannot_read(text, message, tmp_path):
    (tmp_path / "bad.msh").write_text(text)
    with pytest.raises(MesherError, match=re.escape(message)):
        get_mesher("netgen").convert(str(tmp_path / "bad.msh"), 1.0, str(tmp_path / "out.msh"))


def test_the_package_does_not_load_the_solver():
    script = "import sys, meshing, meshing.netgen_mesher; sys.exit('pyfem3d' in sys.modules or 'netgen' in sys.modules)"
    subprocess.run([sys.executable, "-c", script], cwd=PYTHON_FOLDER, check=True)

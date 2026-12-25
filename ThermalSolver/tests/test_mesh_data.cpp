// importMesh (what every mesher's result goes through), the .msh reader, and Session on an imported mesh.
#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

#include "session.h"
#include "test_meshes.h"

using namespace fem3d;
using namespace fem3d::test;

namespace {

template <class F>
void expectError(F&& call, const std::string& text) {
  try {
    call();
    ADD_FAILURE() << "no exception; expected one containing '" << text << "'";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find(text), std::string::npos) << "message was: " << e.what();
  }
}

// The unit cube from test_meshes.h as mesher output, split into the solids 'a' (x < 0.5) and 'b'.
MeshData cubeData(int n, Cells kind) {
  const Mesh m = cubeMesh(n, kind);
  MeshData d;
  d.source = "test";
  d.nodes.push_back({9, 9, 9});   // unused node: must disappear
  for (const Vec3& x : m.nodes) d.nodes.push_back({x[0], x[1], x[2]});
  for (Index e = 0; e < m.numElems(); ++e) {
    std::string type = m.elem(e).name();
    type[0] = static_cast<char>(type[0] - 'A' + 'a');
    Real x = 0;
    CellBlock b{type, "", {}};
    for (int a = 0; a < m.nen(e); ++a) {
      b.nodes.push_back(m.elemNodes(e)[a] + 1);
      x += m.nodes[m.elemNodes(e)[a]].x() / m.nen(e);
    }
    b.solid = x < 0.5 ? "a" : "b";
    d.cells.push_back(b);
  }
  return d;
}

// Two tetrahedra in two volumes sharing the face 2-3-4, as Gmsh writes them (node tags with gaps).
const char* kTwoTets = R"($MeshFormat
4.1 0 8
$EndMeshFormat
$PhysicalNames
3
2 7 "Hot Face"
3 1 "steel part"
3 2 "copper"
$EndPhysicalNames
$Entities
0 0 1 2
5 0 0 0 1 1 0 1 7 0
1 0 0 0 1 1 1 1 1 1 5
2 0 0 0 1 1 1 1 2 0
$EndEntities
$Nodes
1 5 10 50
3 1 0 5
10
20
30
40
50
0 0 0
1000 0 0
0 1000 0
0 0 1000
1000 1000 1000
$EndNodes
$Elements
3 3 1 3
2 5 2 1
1 10 30 20
3 1 4 1
2 10 20 30 40
3 2 4 1
3 20 30 40 50
$EndElements
)";

std::string tempFile(const std::string& name, const std::string& text) {
  const auto path = std::filesystem::temp_directory_path() / name;
  std::ofstream(path) << text;
  return path.string();
}

}  // namespace

TEST(MeshImport, BuildsSolidsAndSurfaces) {
  for (Cells kind : {Cells::Hex, Cells::Tet, Cells::TetQuadratic, Cells::Mixed}) {
    const ImportedMesh im = importMesh(cubeData(4, kind));
    EXPECT_EQ(im.solids, (std::vector<std::string>{"a", "b"}));
    EXPECT_NEAR(im.solidVolume[0], 0.5, 1e-12);
    EXPECT_NEAR(im.solidVolume[1], 0.5, 1e-12);
    for (const Vec3& x : im.mesh.nodes) EXPECT_LT(x.maxCoeff(), 1.001);   // the unused node is gone
    for (const char* face : {"xmin", "right", "ymin", "back", "zmin", "top"}) EXPECT_NEAR(im.mesh.faceSetInfo(face).area, 1, 1e-12);
    EXPECT_NEAR(im.mesh.faceSetInfo("a").area, 3, 1e-12);   // without the interface to b
  }
}

TEST(MeshImport, NamesSurfacesOfShapes) {
  MeshData d = cubeData(4, Cells::Tet);
  d.shapes.push_back({"corner", "box", {0.5, 0.5, 0.5}, {2, 2, 1}, 2, 0, 0});   // its top lies on z = 1
  d.shapes.push_back({"nowhere", "sphere", {5, 5, 5}, {}, 2, 1, 0});
  const ImportedMesh im = importMesh(d);
  EXPECT_NEAR(im.mesh.faceSetInfo("corner").area, 0.25, 1e-12);
  ASSERT_EQ(im.warnings.size(), 1u);
  EXPECT_NE(im.warnings[0].find("nowhere"), std::string::npos);
}

TEST(MeshImport, RejectsUnusableData) {
  MeshData d = cubeData(1, Cells::Tet);
  std::swap(d.cells[0].nodes[0], d.cells[0].nodes[1]);
  expectError([&] { importMesh(d); }, "1 of 6 elements are inverted");
  d = cubeData(1, Cells::Tet);
  d.cells[0].nodes[0] = 999;
  expectError([&] { importMesh(d); }, "node id 999 does not exist");
  d.cells[0].nodes.pop_back();
  expectError([&] { importMesh(d); }, "not a multiple of 4");
  d.cells[0].type = "tet7";
  expectError([&] { importMesh(d); }, "'tet7' is not supported");
  d.cells.clear();
  expectError([&] { importMesh(d); }, "no volume elements");
}

TEST(MshReader, ReadsPhysicalGroupsAndScales) {
  const std::string path = tempFile("fem3d_two_tets.msh", kTwoTets);
  const ImportedMesh im = importMesh(readMsh(path, 0.001));
  EXPECT_EQ(im.solids, (std::vector<std::string>{"steel_part", "copper"}));
  EXPECT_EQ(im.mesh.numNodes(), 5);
  EXPECT_NEAR(im.solidVolume[0], 1.0 / 6, 1e-14);
  EXPECT_NEAR(im.solidVolume[1], 1.0 / 3, 1e-14);
  const FaceSetInfo hot = im.mesh.faceSetInfo("hot_face");
  EXPECT_NEAR(hot.area, 0.5, 1e-14);
  EXPECT_NEAR(hot.meanNormal.z(), -1, 1e-14);   // outward, whatever the orientation in the file
}

TEST(MshReader, ExplainsWhatIsWrong) {
  auto read = [](std::string text, const std::string& from, const std::string& to) {
    text.replace(text.find(from), from.size(), to);
    readMsh(tempFile("fem3d_bad.msh", text));
  };
  expectError([&] { read(kTwoTets, "4.1 0 8", "2.2 0 8"); }, "format 2.2; this reader needs ASCII format 4.1");
  expectError([&] { read(kTwoTets, "3 20 30 40 50", "3 20 30 40 51"); }, "node 51, which is not in the file");
  expectError([&] { read(kTwoTets, "1000 1000 1000\n$EndNodes", ""); }, "$Nodes is damaged");
  expectError([&] { read(kTwoTets, "$MeshFormat\n4.1 0 8", "solid x"); }, "not a Gmsh mesh file");
  expectError([] { readMsh("no_such_file.msh"); }, "cannot open");
}

TEST(SessionMesh, SolidsInSeriesMatchTheHandSolution) {
  for (Cells kind : {Cells::Tet, Cells::TetQuadratic, Cells::Mixed}) {
    Session s;
    const MeshResult r = s.set_mesh(cubeData(4, kind));
    EXPECT_TRUE(r.warnings.empty());
    s.set_material("m1", 10);
    s.set_material("m2", 1, {}, {}, 0, 0, 293.15, {}, {}, "b");
    s.add_convection("left", 20, 400);
    s.fix_temperature("right", 300);
    s.solve_steady();
    const Real q = 100 / (1 / 20.0 + 0.5 / 10 + 0.5 / 1);
    EXPECT_NEAR(s.query_heat_flow("left").heat_flow, q, 1e-8);
    EXPECT_NEAR(*s.query_temperature("at_point", {}, Point{0.5, 0.4, 0.6}).value, 300 + q * 0.5, 1e-8);
    EXPECT_LT(s.query_energy_balance().relative_imbalance, 1e-10);
    expectError([&] { s.assign_material("m1"); }, "library");
    expectError([&] { s.set_material("m1", 1, {}, {}, 0, 0, 293.15, {}, {}, "c"); }, "Available: a, b");
    expectError([&] { s.subtract_sphere("hole", {0, 0, 0}, 1); }, "cannot be cut");
  }
}

TEST(SessionMesh, RemeshingKeepsConditionsAndDropsResults) {
  Session s;
  s.set_mesh(cubeData(2, Cells::Tet));
  s.set_material("m1", 10);
  s.set_material("m2", 1, {}, {}, 0, 0, 293.15, {}, {}, "b");
  s.define_surface("corner", "box", "top", Point{0, 0, 1}, Point{0.5, 0.5, 1});
  s.fix_temperature("left", 400);
  s.add_heat_flux("corner", {}, 10.0);
  s.add_volume_heat_source("chip", {}, 5.0, {}, {}, 0, {}, "b");
  s.solve_steady();
  const Real before = s.query_heat_flow("left").heat_flow;
  EXPECT_NEAR(before, -15, 1e-9);

  s.discard_mesh("call generate_mesh first");
  expectError([&] { s.solve_steady(); }, "call generate_mesh first");
  EXPECT_TRUE(s.set_mesh(cubeData(4, Cells::TetQuadratic), true).warnings.empty());
  expectError([&] { s.query_temperature("max"); }, "query_temperature");
  s.solve_steady();
  EXPECT_NEAR(s.query_heat_flow("left").heat_flow, -15, 1e-9);
  EXPECT_NEAR(s.query_heat_flow("corner").heat_flow, 10, 1e-9);

  s.set_mesh(cubeData(2, Cells::Hex));   // a new model: nothing is kept
  EXPECT_EQ(s.describe_model().boundary_conditions[0].substr(0, 4), "none");
  expectError([&] { s.solve_steady(); }, "no material defined");
  s.create_voxel_grid({1, 1, 1}, 0.5);
  EXPECT_TRUE(s.solid_names().empty());
  EXPECT_EQ(s.set_material("m1", 1).elements_assigned, 8);
}

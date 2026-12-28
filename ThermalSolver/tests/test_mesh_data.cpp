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
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find(text), std::string::npos) << "message was: " << error.what();
  }
}

// The unit cube from test_meshes.h as mesher output, split into the solids 'a' (x < 0.5) and 'b'.
MeshData cubeData(int n, Cells kind) {
  const Mesh mesh = cubeMesh(n, kind);
  MeshData data;
  data.m_source = "test";
  data.m_nodes.push_back({9, 9, 9});  // unused node: must disappear
  for (const Vec3& x : mesh.m_nodes) data.m_nodes.push_back({x[0], x[1], x[2]});
  for (Index e = 0; e < mesh.numElems(); ++e) {
    std::string type = mesh.elem(e).name();
    type[0] = static_cast<char>(type[0] - 'A' + 'a');
    Real x = 0;
    CellBlock block{type, "", {}};
    for (int a = 0; a < mesh.nen(e); ++a) {
      block.m_nodes.push_back(mesh.elemNodes(e)[a] + 1);
      x += mesh.m_nodes[mesh.elemNodes(e)[a]].x() / mesh.nen(e);
    }
    block.m_solid = x < 0.5 ? "a" : "b";
    data.m_cells.push_back(block);
  }
  return data;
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
    EXPECT_EQ(im.m_solids, (std::vector<std::string>{"a", "b"}));
    EXPECT_NEAR(im.m_solidVolume[0], 0.5, 1e-12);
    EXPECT_NEAR(im.m_solidVolume[1], 0.5, 1e-12);
    for (const Vec3& x : im.m_mesh.m_nodes) EXPECT_LT(x.maxCoeff(), 1.001);  // the unused node is gone
    for (const char* face : {"xmin", "right", "ymin", "back", "zmin", "top"}) EXPECT_NEAR(im.m_mesh.faceSetInfo(face).m_area, 1, 1e-12);
    EXPECT_NEAR(im.m_mesh.faceSetInfo("a").m_area, 3, 1e-12);  // without the interface to b
  }
}

TEST(MeshImport, NamesSurfacesOfShapes) {
  MeshData data = cubeData(4, Cells::Tet);
  data.m_shapes.push_back({"corner", "box", {0.5, 0.5, 0.5}, {2, 2, 1}, 2, 0, 0});  // its top lies on z = 1
  data.m_shapes.push_back({"nowhere", "sphere", {5, 5, 5}, {}, 2, 1, 0});
  const ImportedMesh im = importMesh(data);
  EXPECT_NEAR(im.m_mesh.faceSetInfo("corner").m_area, 0.25, 1e-12);
  ASSERT_EQ(im.m_warnings.size(), 1u);
  EXPECT_NE(im.m_warnings[0].find("nowhere"), std::string::npos);
}

TEST(MeshImport, RejectsUnusableData) {
  MeshData data = cubeData(1, Cells::Tet);
  std::swap(data.m_cells[0].m_nodes[0], data.m_cells[0].m_nodes[1]);
  expectError([&] { importMesh(data); }, "1 of 6 elements are inverted");
  data = cubeData(1, Cells::Tet);
  data.m_cells[0].m_nodes[0] = 999;
  expectError([&] { importMesh(data); }, "node id 999 does not exist");
  data.m_cells[0].m_nodes.pop_back();
  expectError([&] { importMesh(data); }, "not a multiple of 4");
  data.m_cells[0].m_type = "tet7";
  expectError([&] { importMesh(data); }, "'tet7' is not supported");
  data.m_cells.clear();
  expectError([&] { importMesh(data); }, "no volume elements");
}

TEST(MshReader, ReadsPhysicalGroupsAndScales) {
  const std::string path = tempFile("fem3d_two_tets.msh", kTwoTets);
  const ImportedMesh im = importMesh(readMsh(path, 0.001));
  EXPECT_EQ(im.m_solids, (std::vector<std::string>{"steel_part", "copper"}));
  EXPECT_EQ(im.m_mesh.numNodes(), 5);
  EXPECT_NEAR(im.m_solidVolume[0], 1.0 / 6, 1e-14);
  EXPECT_NEAR(im.m_solidVolume[1], 1.0 / 3, 1e-14);
  const FaceSetInfo hot = im.m_mesh.faceSetInfo("hot_face");
  EXPECT_NEAR(hot.m_area, 0.5, 1e-14);
  EXPECT_NEAR(hot.m_meanNormal.z(), -1, 1e-14);  // outward, whatever the orientation in the file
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
    Session session;
    const MeshResult result = session.set_mesh(cubeData(4, kind));
    EXPECT_TRUE(result.m_warnings.empty());
    session.set_material("m1", 10);
    session.set_material("m2", 1, {}, {}, 0, 0, 293.15, {}, {}, "b");
    session.add_convection("left", 20, 400);
    session.fix_temperature("right", 300);
    session.solve_steady();
    const Real q = 100 / (1 / 20.0 + 0.5 / 10 + 0.5 / 1);
    EXPECT_NEAR(session.query_heat_flow("left").m_heatFlow, q, 1e-8);
    EXPECT_NEAR(*session.query_temperature("at_point", {}, Point{0.5, 0.4, 0.6}).m_value, 300 + q * 0.5, 1e-8);
    EXPECT_LT(session.query_energy_balance().m_relativeImbalance, 1e-10);
    expectError([&] { session.assign_material("m1"); }, "library");
    expectError([&] { session.set_material("m1", 1, {}, {}, 0, 0, 293.15, {}, {}, "c"); }, "Available: a, b");
    expectError([&] { session.subtract_sphere("hole", {0, 0, 0}, 1); }, "cannot be cut");
  }
}

TEST(SessionMesh, RemeshingKeepsConditionsAndDropsResults) {
  Session session;
  session.set_mesh(cubeData(2, Cells::Tet));
  session.set_material("m1", 10);
  session.set_material("m2", 1, {}, {}, 0, 0, 293.15, {}, {}, "b");
  session.define_surface("corner", "box", "top", Point{0, 0, 1}, Point{0.5, 0.5, 1});
  session.fix_temperature("left", 400);
  session.add_heat_flux("corner", {}, 10.0);
  session.add_volume_heat_source("chip", {}, 5.0, {}, {}, 0, {}, "b");
  session.solve_steady();
  const Real before = session.query_heat_flow("left").m_heatFlow;
  EXPECT_NEAR(before, -15, 1e-9);

  session.discard_mesh("call generate_mesh first");
  expectError([&] { session.solve_steady(); }, "call generate_mesh first");
  EXPECT_TRUE(session.set_mesh(cubeData(4, Cells::TetQuadratic), true).m_warnings.empty());
  expectError([&] { session.query_temperature("max"); }, "query_temperature");
  session.solve_steady();
  EXPECT_NEAR(session.query_heat_flow("left").m_heatFlow, -15, 1e-9);
  EXPECT_NEAR(session.query_heat_flow("corner").m_heatFlow, 10, 1e-9);

  session.set_mesh(cubeData(2, Cells::Hex));   // a new model: nothing is kept
  EXPECT_EQ(session.describe_model().m_boundaryConditions[0].substr(0, 4), "none");
  expectError([&] { session.solve_steady(); }, "no material defined");
  session.create_voxel_grid({1, 1, 1}, 0.5);
  EXPECT_TRUE(session.solid_names().empty());
  EXPECT_EQ(session.set_material("m1", 1).m_elementsAssigned, 8);
}

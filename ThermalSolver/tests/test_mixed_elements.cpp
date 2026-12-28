// Tet4, Tet10, Prism6, Pyramid5 and meshes that mix element types.
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

#include "test_helpers.h"
#include "test_meshes.h"

using namespace fem3d;
using namespace fem3d::test;

namespace {

const Cells kAll[] = {Cells::Hex, Cells::Prism, Cells::Pyramid, Cells::Tet, Cells::TetQuadratic, Cells::Mixed};
const char* label(Cells cells) {
  static const char* names[] = {"Hex8", "Prism6", "Pyramid5", "Tet4", "Tet10", "mixed"};
  return names[static_cast<int>(cells)];
}

Problem heat(Mesh mesh, Real k = 2, bool lumped = false) {
  Problem problem;
  problem.m_mesh = std::move(mesh);
  problem.m_materials = {makeMaterial("m", constant(k), 3.0, constant(5.0))};
  problem.addHeatKernels(lumped);
  return problem;
}

template <class F>
void expectError(F&& call, const std::string& text) {
  try {
    call();
    ADD_FAILURE() << "no exception; expected one containing '" << text << "'";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find(text), std::string::npos) << "message was: " << error.what();
  }
}

Real monomial(const Vec3& x, int a, int b, int c) { return std::pow(x[0], a) * std::pow(x[1], b) * std::pow(x[2], c); }
Real factorial(int n) { return std::tgamma(n + 1.0); }

Real exactT(const Vec3& x) { return std::sin(kPi * x[0]) * std::sin(kPi * x[1]) * std::sin(kPi * x[2]); }

Real mmsError(Cells kind, int n) {
  Problem problem = heat(cubeMesh(n, kind));
  problem.m_kernels.push_back(std::make_shared<SourceKernel>([](const Vec3& x, Real) { return 6 * kPi * kPi * exactT(x); }));
  problem.m_dirichlet.push_back({"exterior", value(0)});
  SolverOptions options;
  options.m_method = NonlinearMethod::Picard;  // linear problem: symmetric solver
  const VecX T = HeatSolver(problem, options).solveSteady().m_T;
  Real l2 = 0;
  ElemVec N;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < problem.m_mesh.numElems(); ++e) {
    const Element& el = problem.m_mesh.elem(e);
    const QuadRule rule = el.numNodes() == 8 ? gaussHex(4) : el.volumeRule();
    problem.m_mesh.elementCoords(e, Xe);
    for (int g = 0; g < rule.size(); ++g) {
      el.shape(rule.m_points[g], N, dN);
      Real d = -exactT(Xe.transpose() * N);
      for (int a = 0; a < el.numNodes(); ++a) d += N[a] * T[problem.m_mesh.elemNodes(e)[a]];
      l2 += d * d * (dN.transpose() * Xe).determinant() * rule.m_weights[g];
    }
  }
  return std::sqrt(l2);
}

}  // namespace

TEST(Quadrature, TriangleAndTetrahedronRulesAreExactToTheirDegree) {
  for (int degree : {2, 4}) {
    const QuadRule rule = triRule(degree);
    for (int a = 0; a <= degree; ++a)
      for (int b = 0; a + b <= degree; ++b) {
        Real s = 0;
        for (int g = 0; g < rule.size(); ++g) s += rule.m_weights[g] * monomial(rule.m_points[g], a, b, 0);
        EXPECT_NEAR(s, factorial(a) * factorial(b) / factorial(a + b + 2), 1e-14) << degree << ": " << a << b;
      }
  }
  for (int degree : {2, 5}) {
    const QuadRule rule = tetRule(degree);
    for (int a = 0; a <= degree; ++a)
      for (int b = 0; a + b <= degree; ++b)
        for (int c = 0; a + b + c <= degree; ++c) {
          Real s = 0;
          for (int g = 0; g < rule.size(); ++g) s += rule.m_weights[g] * monomial(rule.m_points[g], a, b, c);
          EXPECT_NEAR(s, factorial(a) * factorial(b) * factorial(c) / factorial(a + b + c + 3), 1e-15)
              << degree << ": " << a << b << c;
        }
  }
}

TEST(Elements, ShapeFunctionsAndTheirDerivatives) {
  for (const Element* el : {&hex8(), &prism6(), &pyramid5(), &tet4(), &tet10()}) {
    ElemVec N, Np, Nm;
    ShapeGrad dN, unused;
    const Vec3 xi = el->center() + Vec3(0.03, -0.02, 0.05);
    ASSERT_TRUE(el->inside(xi, 0));
    EXPECT_FALSE(el->inside(Vec3(1.1, 1.1, 1.1), 1e-8)) << el->name();
    el->shape(xi, N, dN);
    ASSERT_EQ(N.size(), el->numNodes());
    EXPECT_NEAR(N.sum(), 1, 1e-14) << el->name();
    for (int i = 0; i < 3; ++i) {
      Vec3 d = Vec3::Zero();
      d[i] = 1e-6;
      el->shape(xi + d, Np, unused);
      el->shape(xi - d, Nm, unused);
      EXPECT_LT(((Np - Nm) / 2e-6 - dN.col(i)).norm(), 1e-8) << el->name() << " d/dxi_" << i;
    }
    // Every face, also with different face types on one element.
    for (int f = 0; f < el->numFaces(); ++f) {
      const Vec2 st = el->faceCenter(f) + Vec2(0.1, -0.05);
      FaceGrad dF, unusedF;
      el->faceShape(f, st, N, dF);
      ASSERT_EQ(N.size(), static_cast<Index>(el->faceNodes(f).size()));
      EXPECT_NEAR(N.sum(), 1, 1e-14);
      for (int i = 0; i < 2; ++i) {
        Vec2 d = Vec2::Zero();
        d[i] = 1e-6;
        el->faceShape(f, st + d, Np, unusedF);
        el->faceShape(f, st - d, Nm, unusedF);
        EXPECT_LT(((Np - Nm) / 2e-6 - dF.col(i)).norm(), 1e-8) << el->name() << " face " << f;
      }
    }
  }
}

TEST(MixedMesh, HasAllTypesAndAClosedSurface) {
  const Mesh meshRef = cubeMesh(4, Cells::Mixed, 0.1);
  std::map<std::string, int> count;
  for (Index e = 0; e < meshRef.numElems(); ++e) ++count[meshRef.elem(e).name()];
  EXPECT_EQ(meshRef.types().size(), 4u);
  EXPECT_EQ(count["Prism6"], 32);
  EXPECT_EQ(count["Hex8"], 16);
  EXPECT_EQ(count["Pyramid5"], 16);
  EXPECT_EQ(count["Tet4"], 16 * 10 + 16 * 6);
  for (Cells cells : kAll) {
    const Mesh mesh = cubeMesh(4, cells, 0.1);
    Vec3 closed = Vec3::Zero();
    for (const Face& face : mesh.faceSet("exterior")) closed += mesh.faceArea(face) * mesh.faceNormal(face);
    EXPECT_LT(closed.norm(), 1e-13) << label(cells);
    EXPECT_NEAR(mesh.faceSetInfo("exterior").m_area, 6, 1e-12) << label(cells);
    EXPECT_NEAR(nodalCapacity(heat(mesh), VecX::Zero(mesh.numNodes())).sum(), 15, 1e-11) << label(cells);   // rho c V
  }
}

TEST(MixedMesh, LinearFieldIsReproducedOnDistortedElements) {
  auto exact = [](const Vec3& x, Real) { return 300 + 3 * x[0] - 2 * x[1] + 5 * x[2]; };
  for (Cells cells : kAll) {
    Problem problem = heat(cubeMesh(4, cells, 0.1));
    problem.m_dirichlet.push_back({"exterior", exact});
    const VecX T = HeatSolver(problem).solveSteady().m_T;
    Real err = 0;
    for (Index i = 0; i < T.size(); ++i) err = std::max(err, std::abs(T[i] - exact(problem.m_mesh.m_nodes[i], 0)));
    EXPECT_LT(err, 1e-10) << label(cells);
    for (int i = 0; i < 200; ++i) {   // points spread over the cube, in every kind of element
      const Vec3 x(std::fmod(0.05 + 0.618034 * i, 1), std::fmod(0.11 + 0.754878 * i, 1), std::fmod(0.17 + 0.569840 * i, 1));
      EXPECT_NEAR(interpolateAt(problem.m_mesh, T, x), exact(x, 0), 1e-6) << label(cells) << " at " << x.transpose();
    }
    const MatX q = elementHeatFlux(problem, T);
    EXPECT_LT((q.rowwise() - Eigen::RowVector3d(-6, 4, -10)).cwiseAbs().maxCoeff(), 1e-9) << label(cells);
  }
}

TEST(MixedMesh, FluxAndConvectionOnTrianglesAndQuadrilaterals) {
  // 1D slab: flux q in at x = 0 (prism faces), convection at x = 1 (tetrahedron faces in the mixed mesh).
  const Real k = 2, q = 100, h = 25, Tinf = 300;
  for (Cells cells : kAll) {
    Problem problem = heat(cubeMesh(4, cells, 0.1), k);
    problem.m_boundary.push_back({"xmin", std::make_shared<FluxBC>([q](const Vec3&, Real) { return q; })});
    problem.m_boundary.push_back({"xmax", std::make_shared<ConvectionBC>(h, Tinf)});
    const VecX T = HeatSolver(problem).solveSteady().m_T;
    Real err = 0;
    for (Index i = 0; i < T.size(); ++i)
      err = std::max(err, std::abs(T[i] - (Tinf + q / h + q / k * (1 - problem.m_mesh.m_nodes[i].x()))));
    EXPECT_LT(err, 1e-9) << label(cells);
  }
}

TEST(MixedMesh, ConvergesAtTheExpectedOrder) {
  std::printf("\n  L2 error of the manufactured solution   n = 4       n = 8       n = 16   order\n");
  for (Cells cells : kAll) {
    const bool quadratic = cells == Cells::TetQuadratic;   // n = 2, 4, 8: already as many nodes
    Real e[3];
    for (int i = 0; i < 3; ++i) e[i] = mmsError(cells, (quadratic ? 2 : 4) << i);
    const Real order = std::log2(e[1] / e[2]);
    std::printf("  %-36s %10.3e  %10.3e  %10.3e   %.2f%s\n", label(cells), e[0], e[1], e[2], order, quadratic ? "  (n = 2, 4, 8)" : "");
    EXPECT_NEAR(order, quadratic ? 3 : 2, 0.25) << label(cells);
  }
}

TEST(MixedMesh, TransientStoresTheHeatThatFlowsIn) {
  for (Cells cells : kAll) {
    Problem problem = heat(cubeMesh(4, cells, 0.1));
    problem.m_boundary.push_back({"xmin", std::make_shared<FluxBC>([](const Vec3&, Real) { return 100.0; })});
    TransientOptions opt;
    opt.m_dt = 0.1;
    opt.m_tEnd = 1;
    const VecX T = HeatSolver(problem).solveTransient(opt).m_T;
    EXPECT_NEAR(nodalCapacity(problem, T).dot(T), 100, 1e-8) << label(cells);   // q A t = sum rho c T V
  }
}

TEST(MixedMesh, LumpedCapacityIsRejectedOnlyForQuadraticTetrahedra) {
  EXPECT_NO_THROW(heat(cubeMesh(4, Cells::Mixed), 2, true).validate());
  EXPECT_NO_THROW(heat(cubeMesh(2, Cells::TetQuadratic), 2, false).validate());
  expectError([] { heat(cubeMesh(2, Cells::TetQuadratic), 2, true).validate(); }, "Tet10");
}

TEST(MixedMesh, NonMatchingNeighboursAreReported) {
  Mesh mesh;
  mesh.m_nodes = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}, {2, 0, 0}};
  const Index hex[8] = {0, 1, 2, 3, 4, 5, 6, 7}, tet[4] = {1, 8, 2, 6};   // triangle 1-2-6 on the quad 1-2-6-5
  mesh.addElement(hex8(), hex);
  EXPECT_EQ(mesh.exteriorFaces().size(), 6u);
  mesh.addElement(tet4(), tet);
  expectError([&] { mesh.exteriorFaces(); }, "put pyramids between");

  Mesh tetMesh = cubeMesh(1, Cells::TetQuadratic);
  tetMesh.m_nodes.push_back(Vec3(2, 0.5, 0.5));
  const Face face = tetMesh.faceSet("xmax")[0];
  const auto& fn = tetMesh.elem(face.m_elem).faceNodes(face.m_local);
  const Index* nodes = tetMesh.elemNodes(face.m_elem);
  const Index linear[4] = {nodes[fn[0]], nodes[fn[2]], nodes[fn[1]], tetMesh.numNodes() - 1};
  tetMesh.addElement(tet4(), linear);
  expectError([&] { tetMesh.exteriorFaces(); }, "do not mix linear and quadratic");
}

TEST(MixedMesh, VtuHasOneOffsetAndTypePerElement) {
  const Mesh mesh = cubeMesh(4, Cells::Mixed);
  const auto path = std::filesystem::temp_directory_path() / "fem3d_mixed.vtu";
  writeVtu(path.string(), mesh, {{"x", VecX::Zero(mesh.numNodes())}}, {});
  std::stringstream stream;
  stream << std::ifstream(path).rdbuf();
  std::filesystem::remove(path);
  auto block = [&](const std::string& name) {
    const std::string text = stream.str();
    const size_t a = text.find('>', text.find("Name=\"" + name + "\"")) + 1;
    std::istringstream is(text.substr(a, text.find('<', a) - a));
    return std::vector<int>(std::istream_iterator<int>(is), {});
  };
  const auto offsets = block("offsets"), types = block("types");
  ASSERT_EQ(offsets.size(), static_cast<size_t>(mesh.numElems()));
  EXPECT_EQ(offsets.back(), static_cast<int>(block("connectivity").size()));
  EXPECT_EQ(std::set<int>(types.begin(), types.end()), (std::set<int>{10, 12, 13, 14}));
}

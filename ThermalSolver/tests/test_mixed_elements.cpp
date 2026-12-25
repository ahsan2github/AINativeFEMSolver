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
const char* label(Cells c) {
  static const char* names[] = {"Hex8", "Prism6", "Pyramid5", "Tet4", "Tet10", "mixed"};
  return names[static_cast<int>(c)];
}

Problem heat(Mesh mesh, Real k = 2, bool lumped = false) {
  Problem p;
  p.mesh = std::move(mesh);
  p.materials = {makeMaterial("m", constant(k), 3.0, constant(5.0))};
  p.addHeatKernels(lumped);
  return p;
}

template <class F>
void expectError(F&& call, const std::string& text) {
  try {
    call();
    ADD_FAILURE() << "no exception; expected one containing '" << text << "'";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find(text), std::string::npos) << "message was: " << e.what();
  }
}

Real monomial(const Vec3& x, int a, int b, int c) { return std::pow(x[0], a) * std::pow(x[1], b) * std::pow(x[2], c); }
Real factorial(int n) { return std::tgamma(n + 1.0); }

Real exactT(const Vec3& x) { return std::sin(kPi * x[0]) * std::sin(kPi * x[1]) * std::sin(kPi * x[2]); }

Real mmsError(Cells kind, int n) {
  Problem p = heat(cubeMesh(n, kind));
  p.kernels.push_back(std::make_shared<SourceKernel>([](const Vec3& x, Real) { return 6 * kPi * kPi * exactT(x); }));
  p.dirichlet.push_back({"exterior", value(0)});
  SolverOptions o;
  o.method = NonlinearMethod::Picard;   // linear problem: symmetric solver
  const VecX T = HeatSolver(p, o).solveSteady().T;
  Real l2 = 0;
  ElemVec N;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < p.mesh.numElems(); ++e) {
    const Element& el = p.mesh.elem(e);
    const QuadRule rule = el.numNodes() == 8 ? gaussHex(4) : el.volumeRule();
    p.mesh.elementCoords(e, Xe);
    for (int g = 0; g < rule.size(); ++g) {
      el.shape(rule.points[g], N, dN);
      Real d = -exactT(Xe.transpose() * N);
      for (int a = 0; a < el.numNodes(); ++a) d += N[a] * T[p.mesh.elemNodes(e)[a]];
      l2 += d * d * (dN.transpose() * Xe).determinant() * rule.weights[g];
    }
  }
  return std::sqrt(l2);
}

}  // namespace

TEST(Quadrature, TriangleAndTetrahedronRulesAreExactToTheirDegree) {
  for (int degree : {2, 4}) {
    const QuadRule r = triRule(degree);
    for (int a = 0; a <= degree; ++a)
      for (int b = 0; a + b <= degree; ++b) {
        Real s = 0;
        for (int g = 0; g < r.size(); ++g) s += r.weights[g] * monomial(r.points[g], a, b, 0);
        EXPECT_NEAR(s, factorial(a) * factorial(b) / factorial(a + b + 2), 1e-14) << degree << ": " << a << b;
      }
  }
  for (int degree : {2, 5}) {
    const QuadRule r = tetRule(degree);
    for (int a = 0; a <= degree; ++a)
      for (int b = 0; a + b <= degree; ++b)
        for (int c = 0; a + b + c <= degree; ++c) {
          Real s = 0;
          for (int g = 0; g < r.size(); ++g) s += r.weights[g] * monomial(r.points[g], a, b, c);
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
  const Mesh m = cubeMesh(4, Cells::Mixed, 0.1);
  std::map<std::string, int> count;
  for (Index e = 0; e < m.numElems(); ++e) ++count[m.elem(e).name()];
  EXPECT_EQ(m.types().size(), 4u);
  EXPECT_EQ(count["Prism6"], 32);
  EXPECT_EQ(count["Hex8"], 16);
  EXPECT_EQ(count["Pyramid5"], 16);
  EXPECT_EQ(count["Tet4"], 16 * 10 + 16 * 6);
  for (Cells c : kAll) {
    const Mesh mesh = cubeMesh(4, c, 0.1);
    Vec3 closed = Vec3::Zero();
    for (const Face& f : mesh.faceSet("exterior")) closed += mesh.faceArea(f) * mesh.faceNormal(f);
    EXPECT_LT(closed.norm(), 1e-13) << label(c);
    EXPECT_NEAR(mesh.faceSetInfo("exterior").area, 6, 1e-12) << label(c);
    EXPECT_NEAR(nodalCapacity(heat(mesh), VecX::Zero(mesh.numNodes())).sum(), 15, 1e-11) << label(c);   // rho c V
  }
}

TEST(MixedMesh, LinearFieldIsReproducedOnDistortedElements) {
  auto exact = [](const Vec3& x, Real) { return 300 + 3 * x[0] - 2 * x[1] + 5 * x[2]; };
  for (Cells c : kAll) {
    Problem p = heat(cubeMesh(4, c, 0.1));
    p.dirichlet.push_back({"exterior", exact});
    const VecX T = HeatSolver(p).solveSteady().T;
    Real err = 0;
    for (Index i = 0; i < T.size(); ++i) err = std::max(err, std::abs(T[i] - exact(p.mesh.nodes[i], 0)));
    EXPECT_LT(err, 1e-10) << label(c);
    for (int i = 0; i < 200; ++i) {   // points spread over the cube, in every kind of element
      const Vec3 x(std::fmod(0.05 + 0.618034 * i, 1), std::fmod(0.11 + 0.754878 * i, 1), std::fmod(0.17 + 0.569840 * i, 1));
      EXPECT_NEAR(interpolateAt(p.mesh, T, x), exact(x, 0), 1e-6) << label(c) << " at " << x.transpose();
    }
    const MatX q = elementHeatFlux(p, T);
    EXPECT_LT((q.rowwise() - Eigen::RowVector3d(-6, 4, -10)).cwiseAbs().maxCoeff(), 1e-9) << label(c);
  }
}

TEST(MixedMesh, FluxAndConvectionOnTrianglesAndQuadrilaterals) {
  // 1D slab: flux q in at x = 0 (prism faces), convection at x = 1 (tetrahedron faces in the mixed mesh).
  const Real k = 2, q = 100, h = 25, Tinf = 300;
  for (Cells c : kAll) {
    Problem p = heat(cubeMesh(4, c, 0.1), k);
    p.boundary.push_back({"xmin", std::make_shared<FluxBC>([q](const Vec3&, Real) { return q; })});
    p.boundary.push_back({"xmax", std::make_shared<ConvectionBC>(h, Tinf)});
    const VecX T = HeatSolver(p).solveSteady().T;
    Real err = 0;
    for (Index i = 0; i < T.size(); ++i)
      err = std::max(err, std::abs(T[i] - (Tinf + q / h + q / k * (1 - p.mesh.nodes[i].x()))));
    EXPECT_LT(err, 1e-9) << label(c);
  }
}

TEST(MixedMesh, ConvergesAtTheExpectedOrder) {
  std::printf("\n  L2 error of the manufactured solution   n = 4       n = 8       n = 16   order\n");
  for (Cells c : kAll) {
    const bool quadratic = c == Cells::TetQuadratic;   // n = 2, 4, 8: already as many nodes
    Real e[3];
    for (int i = 0; i < 3; ++i) e[i] = mmsError(c, (quadratic ? 2 : 4) << i);
    const Real order = std::log2(e[1] / e[2]);
    std::printf("  %-36s %10.3e  %10.3e  %10.3e   %.2f%s\n", label(c), e[0], e[1], e[2], order, quadratic ? "  (n = 2, 4, 8)" : "");
    EXPECT_NEAR(order, quadratic ? 3 : 2, 0.25) << label(c);
  }
}

TEST(MixedMesh, TransientStoresTheHeatThatFlowsIn) {
  for (Cells c : kAll) {
    Problem p = heat(cubeMesh(4, c, 0.1));
    p.boundary.push_back({"xmin", std::make_shared<FluxBC>([](const Vec3&, Real) { return 100.0; })});
    TransientOptions opt;
    opt.dt = 0.1;
    opt.tEnd = 1;
    const VecX T = HeatSolver(p).solveTransient(opt).T;
    EXPECT_NEAR(nodalCapacity(p, T).dot(T), 100, 1e-8) << label(c);   // q A t = sum rho c T V
  }
}

TEST(MixedMesh, LumpedCapacityIsRejectedOnlyForQuadraticTetrahedra) {
  EXPECT_NO_THROW(heat(cubeMesh(4, Cells::Mixed), 2, true).validate());
  EXPECT_NO_THROW(heat(cubeMesh(2, Cells::TetQuadratic), 2, false).validate());
  expectError([] { heat(cubeMesh(2, Cells::TetQuadratic), 2, true).validate(); }, "Tet10");
}

TEST(MixedMesh, NonMatchingNeighboursAreReported) {
  Mesh m;
  m.nodes = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}, {2, 0, 0}};
  const Index hex[8] = {0, 1, 2, 3, 4, 5, 6, 7}, tet[4] = {1, 8, 2, 6};   // triangle 1-2-6 on the quad 1-2-6-5
  m.addElement(hex8(), hex);
  EXPECT_EQ(m.exteriorFaces().size(), 6u);
  m.addElement(tet4(), tet);
  expectError([&] { m.exteriorFaces(); }, "put pyramids between");

  Mesh t = cubeMesh(1, Cells::TetQuadratic);
  t.nodes.push_back(Vec3(2, 0.5, 0.5));
  const Face f = t.faceSet("xmax")[0];
  const auto& fn = t.elem(f.elem).faceNodes(f.local);
  const Index* c = t.elemNodes(f.elem);
  const Index linear[4] = {c[fn[0]], c[fn[2]], c[fn[1]], t.numNodes() - 1};
  t.addElement(tet4(), linear);
  expectError([&] { t.exteriorFaces(); }, "do not mix linear and quadratic");
}

TEST(MixedMesh, VtuHasOneOffsetAndTypePerElement) {
  const Mesh m = cubeMesh(4, Cells::Mixed);
  const auto path = std::filesystem::temp_directory_path() / "fem3d_mixed.vtu";
  writeVtu(path.string(), m, {{"x", VecX::Zero(m.numNodes())}}, {});
  std::stringstream s;
  s << std::ifstream(path).rdbuf();
  std::filesystem::remove(path);
  auto block = [&](const std::string& name) {
    const std::string text = s.str();
    const size_t a = text.find('>', text.find("Name=\"" + name + "\"")) + 1;
    std::istringstream is(text.substr(a, text.find('<', a) - a));
    return std::vector<int>(std::istream_iterator<int>(is), {});
  };
  const auto offsets = block("offsets"), types = block("types");
  ASSERT_EQ(offsets.size(), static_cast<size_t>(m.numElems()));
  EXPECT_EQ(offsets.back(), static_cast<int>(block("connectivity").size()));
  EXPECT_EQ(std::set<int>(types.begin(), types.end()), (std::set<int>{10, 12, 13, 14}));
}

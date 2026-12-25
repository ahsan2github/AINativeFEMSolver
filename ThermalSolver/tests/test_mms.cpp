// Method of manufactured solutions (MMS): measures the discretization error of the steady
// conduction solver and its order of convergence under mesh refinement.
//
// Manufactured solution on the unit cube [0, 1]^3 with constant conductivity k:
//     T*(x, y, z) = sin(pi x) sin(pi y) sin(pi z)
// Inserting T* into  -div(k grad T) = Q  gives the source that makes T* the exact solution:
//     Q(x, y, z)  = 3 pi^2 k T*(x, y, z)
// T = T* is prescribed on the whole exterior (here T* = 0 there).
//
// Three meshes: N = 8, 16, 32 voxels per side (h = 1/8 -> 1/16 -> 1/32, two refinements).
// Errors measured on each mesh:
//     L2 norm       ||T_h - T*||                       expected order 2 for trilinear Hex8
//     H1 seminorm   ||grad T_h - grad T*||             expected order 1
//     nodal max     max_i |T_h(x_i) - T*(x_i)|         (often order 2 on uniform grids)
// The integrals use a 4x4x4 Gauss rule per element (the solver itself uses 2x2x2), so the error
// measurement is far more accurate than the error being measured.
// Observed order between meshes h and h/2:  p = log2(e_h / e_{h/2}).
#include <gtest/gtest.h>

#include <cmath>
#include <cstdio>
#include <vector>

#include "test_helpers.h"

using namespace fem3d;
using namespace fem3d::test;

namespace {

constexpr Real kCond = 2.0;   // W/(m K)

Real exactT(const Vec3& x) { return std::sin(kPi * x[0]) * std::sin(kPi * x[1]) * std::sin(kPi * x[2]); }

Vec3 exactGrad(const Vec3& x) {
  const Real sx = std::sin(kPi * x[0]), sy = std::sin(kPi * x[1]), sz = std::sin(kPi * x[2]);
  const Real cx = std::cos(kPi * x[0]), cy = std::cos(kPi * x[1]), cz = std::cos(kPi * x[2]);
  return kPi * Vec3(cx * sy * sz, sx * cy * sz, sx * sy * cz);
}

Real source(const Vec3& x, Real) { return 3 * kPi * kPi * kCond * exactT(x); }

struct MmsErrors {
  int n = 0;
  Real h = 0, l2 = 0, h1 = 0, nodalMax = 0;
};

MmsErrors solveAndMeasure(int n) {
  VoxelGrid grid(n, n, n, Vec3::Constant(1.0 / n));
  Problem problem;
  problem.mesh = grid.buildMesh();
  problem.materials = {makeMaterial("mms", constant(kCond))};
  problem.addHeatKernels();
  problem.kernels.push_back(std::make_shared<SourceKernel>(source));
  problem.dirichlet.push_back({"exterior", [](const Vec3& x, Real) { return exactT(x); }});
  const VecX T = HeatSolver(problem).solveSteady().T;

  MmsErrors errors;
  errors.n = n;
  errors.h = 1.0 / n;
  for (Index i = 0; i < problem.mesh.numNodes(); ++i)
    errors.nodalMax = std::max(errors.nodalMax, std::abs(T[i] - exactT(problem.mesh.nodes[i])));

  const Element& el = problem.mesh.elem(0);
  const QuadRule rule = gaussHex(4);
  ElemCoords Xe;
  ElemVec N, Te(el.numNodes());
  ShapeGrad dN;
  Real l2sq = 0, h1sq = 0;
  for (Index c = 0; c < problem.mesh.numElems(); ++c) {
    problem.mesh.elementCoords(c, Xe);
    const Index* nodes = problem.mesh.elemNodes(c);
    for (int a = 0; a < el.numNodes(); ++a) Te[a] = T[nodes[a]];
    for (int q = 0; q < rule.size(); ++q) {
      el.shape(rule.points[q], N, dN);
      const Mat3 J = Xe.transpose() * dN;                 // J_ij = dx_i / dxi_j
      const Real JxW = J.determinant() * rule.weights[q];
      const ShapeGrad dNdx = dN * J.inverse();            // physical shape-function gradients
      const Vec3 x = Xe.transpose() * N;
      const Real eT = N.dot(Te) - exactT(x);
      const Vec3 eG = dNdx.transpose() * Te - exactGrad(x);
      l2sq += eT * eT * JxW;
      h1sq += eG.squaredNorm() * JxW;
    }
  }
  errors.l2 = std::sqrt(l2sq);
  errors.h1 = std::sqrt(h1sq);
  return errors;
}

Real order(Real coarse, Real fine) { return std::log2(coarse / fine); }

}  // namespace

TEST(MMS, SteadyConductionConvergesAtTheExpectedOrder) {
  std::vector<MmsErrors> runs;
  for (int n : {8, 16, 32}) runs.push_back(solveAndMeasure(n));

  std::printf("\n  MMS: T* = sin(pi x) sin(pi y) sin(pi z) on [0,1]^3, k = %.1f, trilinear Hex8\n", kCond);
  std::printf("  %4s %9s %12s %6s %12s %6s %12s %6s\n", "N", "h", "L2 error", "order", "H1 error", "order",
              "nodal max", "order");
  for (size_t i = 0; i < runs.size(); ++i) {
    const MmsErrors& fine = runs[i];
    if (i == 0) {
      std::printf("  %4d %9.5f %12.4e %6s %12.4e %6s %12.4e %6s\n", fine.n, fine.h, fine.l2, "-", fine.h1, "-", fine.nodalMax, "-");
    } else {
      const MmsErrors& coarse = runs[i - 1];
      std::printf("  %4d %9.5f %12.4e %6.3f %12.4e %6.3f %12.4e %6.3f\n", fine.n, fine.h, fine.l2, order(coarse.l2, fine.l2), fine.h1,
                  order(coarse.h1, fine.h1), fine.nodalMax, order(coarse.nodalMax, fine.nodalMax));
    }
  }
  std::printf("\n");

  // Asymptotic orders for trilinear elements: 2 in L2, 1 in the H1 seminorm.
  const MmsErrors &mid = runs[1], &fine = runs[2];
  EXPECT_NEAR(order(mid.l2, fine.l2), 2.0, 0.1);
  EXPECT_NEAR(order(mid.h1, fine.h1), 1.0, 0.1);
  // Errors must actually decrease on every refinement.
  for (size_t i = 1; i < runs.size(); ++i) {
    EXPECT_LT(runs[i].l2, runs[i - 1].l2);
    EXPECT_LT(runs[i].h1, runs[i - 1].h1);
  }
}

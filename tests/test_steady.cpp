// Steady problems: patch test, exact nodal solutions, nonlinear Kirchhoff bar, Newton tangent.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "test_helpers.h"

using namespace fem3d;
using namespace fem3d::test;

TEST(Steady, PatchTestReproducesLinearField) {
  VoxelGrid g(3, 3, 3, Vec3(0.5, 0.4, 0.3));
  Problem p;
  p.mesh = g.buildMesh();
  p.materials = {makeMaterial("m", constant(2.0))};
  p.addHeatKernels();
  auto exact = [](const Vec3& x, Real) { return 1 + 2 * x[0] + 3 * x[1] + 4 * x[2]; };
  p.dirichlet.push_back({"exterior", exact});
  HeatSolver s(p);
  const HeatResult r = s.solveSteady();
  for (Index i = 0; i < p.mesh.numNodes(); ++i) EXPECT_NEAR(r.T[i], exact(p.mesh.nodes[i], 0), 1e-10);
}

TEST(Steady, UniformSourceSlabIsNodallyExact) {
  const Real L = 1, k = 2, Q = 5;
  Problem p = bar(10, L, constant(k));
  p.kernels.push_back(std::make_shared<SourceKernel>(value(Q)));
  p.dirichlet.push_back({"xmin", value(0)});
  p.dirichlet.push_back({"xmax", value(0)});
  const HeatResult r = HeatSolver(p).solveSteady();
  for (Index i = 0; i < p.mesh.numNodes(); ++i) {
    const Real x = p.mesh.nodes[i].x();
    EXPECT_NEAR(r.T[i], Q / (2 * k) * x * (L - x), 1e-12);
  }
  // Energy balance: all generated heat leaves through the two fixed faces.
  EXPECT_NEAR(r.reaction.sum(), -Q * L * 0.01 * 0.01, 1e-15);
}

TEST(Steady, ConvectionMatchesThermalResistanceNetwork) {
  // Bar, T0 at x = 0, convection (h, Tinf) at x = L:  q = (T0 - Tinf) / (L/k + 1/h).
  const Real L = 0.2, k = 4, h = 25, T0 = 400, Tinf = 300, a = 0.01;
  Problem p = bar(8, L, constant(k), a);
  p.dirichlet.push_back({"xmin", value(T0)});
  p.boundary.push_back({"xmax", std::make_shared<ConvectionBC>(h, Tinf)});
  const HeatResult r = HeatSolver(p).solveSteady();
  const Real q = (T0 - Tinf) / (L / k + 1 / h);
  EXPECT_NEAR(r.reaction.sum(), q * a * a, 1e-12);
  const Real Tend = interpolateAt(p.mesh, r.T, Vec3(L, a / 2, a / 2));
  EXPECT_NEAR(Tend, Tinf + q / h, 1e-9);
}

namespace {
struct KirchhoffBar {
  Real k0 = 15, beta = 1e-3, T0 = 300, TL = 1000, L = 0.1, a = 0.01;
  Real theta(Real T) const { return T + 0.5 * beta * T * T; }
  Real exact(Real x) const {
    const Real th = theta(T0) + (theta(TL) - theta(T0)) * x / L;
    return (std::sqrt(1 + 2 * beta * th) - 1) / beta;
  }
  Real flux() const { return -k0 * (theta(TL) - theta(T0)) / L; }   // q_x, constant along the bar
  Problem problem(int nx) const {
    Problem p = bar(nx, L, std::make_shared<LinearProperty>(k0, beta), a);
    p.dirichlet.push_back({"xmin", value(T0)});
    p.dirichlet.push_back({"xmax", value(TL)});
    p.initialTemperature = value(T0);
    return p;
  }
  Real maxError(const Problem& p, const VecX& T) const {
    Real e = 0;
    for (Index i = 0; i < p.mesh.numNodes(); ++i) e = std::max(e, std::abs(T[i] - exact(p.mesh.nodes[i].x())));
    return e;
  }
};
}  // namespace

TEST(Steady, NonlinearBarIsNodallyExactAgainstKirchhoffSolution) {
  // With k linear in T, k(T_h) is linear in x on each element, 2x2x2 Gauss integrates the element
  // equations exactly, and the Kirchhoff transform makes the discrete nodal values exact.
  const KirchhoffBar kb;
  for (int nx : {5, 10, 40}) {
    const Problem p = kb.problem(nx);
    const HeatResult r = HeatSolver(p).solveSteady();
    EXPECT_LE(r.steps[0].iterations, 8);
    EXPECT_LT(kb.maxError(p, r.T), 1e-9 * kb.TL) << "nx = " << nx;
    // Heat entering at x = 0 equals q_x * A (negative: heat leaves through the cold end).
    Real Rin = 0;
    for (Index i : p.mesh.faceSetNodes("xmin")) Rin += r.reaction[i];
    EXPECT_NEAR(Rin / (kb.flux() * kb.a * kb.a), 1.0, 1e-9);
    EXPECT_NEAR(r.reaction.sum(), 0.0, 1e-7 * std::abs(Rin));
  }
}

TEST(Steady, PicardReachesTheSameSolutionWithMoreIterations) {
  const KirchhoffBar kb;
  const Problem p = kb.problem(20);
  const HeatResult rn = HeatSolver(p).solveSteady();
  SolverOptions o;
  o.method = NonlinearMethod::Picard;
  o.maxIterations = 100;
  const HeatResult rp = HeatSolver(p, o).solveSteady();
  EXPECT_LT((rn.T - rp.T).cwiseAbs().maxCoeff(), 1e-6);
  EXPECT_GT(rp.steps[0].iterations, rn.steps[0].iterations);
}

TEST(Assembly, NewtonTangentMatchesFiniteDifferences) {
  VoxelGrid g(2, 2, 2, Vec3(0.1, 0.12, 0.08));
  for (bool lumped : {false, true}) {
    Problem p;
    p.mesh = g.buildMesh();
    p.materials = {makeMaterial("steel", std::make_shared<LinearProperty>(10, 2e-3), 7800,
                                std::make_shared<LinearProperty>(500, 1e-3))};
    p.addHeatKernels(lumped);
    p.kernels.push_back(std::make_shared<SourceKernel>([](const Vec3& x, Real) { return 1e6 * (1 + x[0]); }));
    p.boundary.push_back({"zmin", std::make_shared<FluxBC>(value(1e4))});
    p.boundary.push_back({"zmax", std::make_shared<ConvectionBC>(50, 300)});
    Assembler A(p);
    std::mt19937 rng(42);
    std::uniform_real_distribution<Real> U(300, 800);
    const Index n = p.mesh.numNodes();
    VecX T(n), Told(n);
    for (Index i = 0; i < n; ++i) {
      T[i] = U(rng);
      Told[i] = U(rng);
    }
    const Real dt = 0.5;
    VecX R, Rp, Rm;
    SpMat K;
    A.assemble(T, Told, 1.0, dt, true, R, K);
    const MatX Kd(K);
    MatX Kfd(n, n);
    for (Index c = 0; c < n; ++c) {
      const Real d = 1e-4;
      VecX Tp = T, Tm = T;
      Tp[c] += d;
      Tm[c] -= d;
      A.residual(Tp, Told, 1.0, dt, Rp);
      A.residual(Tm, Told, 1.0, dt, Rm);
      Kfd.col(c) = (Rp - Rm) / (2 * d);
    }
    EXPECT_LT((Kfd - Kd).norm(), 1e-7 * Kd.norm()) << (lumped ? "lumped" : "consistent");
    // The Picard matrix drops the d/dT terms and is symmetric for consistent capacity.
    A.assemble(T, Told, 1.0, dt, false, R, K);
    if (!lumped) {
      const MatX Kp(K);
      EXPECT_LT((Kp - Kp.transpose()).norm(), 1e-12 * Kp.norm());
    }
  }
}

TEST(Dirichlet, RowsAreKeptAndSymmetryPreserved) {
  Problem p = bar(5, 1.0, constant(1.0));
  p.dirichlet.push_back({"xmin", value(2.0)});
  Assembler A(p);
  VecX T = VecX::Zero(p.mesh.numNodes()), R;
  SpMat K;
  A.assemble(T, T, 0, 0, false, R, K);
  const Index nnz = K.nonZeros();
  VecX rhs = -R;
  const DirichletSet bc = buildDirichlet(p, 0);
  VecX prescribed = VecX::Zero(T.size());
  for (Index d : bc.nodes) prescribed[d] = 2.0;
  applyDirichlet(K, rhs, bc, prescribed);
  EXPECT_EQ(K.rows(), p.mesh.numNodes());
  EXPECT_EQ(K.nonZeros(), nnz);   // pattern unchanged
  const MatX Kd(K);
  EXPECT_LT((Kd - Kd.transpose()).norm(), 1e-14);
  for (Index d : bc.nodes) EXPECT_NEAR(rhs[d] / Kd(d, d), 2.0, 1e-14);
}

TEST(Problem, ReadableErrorsForBadInput) {
  Problem p = bar(2, 1.0, constant(1.0));
  p.dirichlet.push_back({"upper_surface", value(1.0)});
  EXPECT_THROW(HeatSolver s(p), std::invalid_argument);
  Problem q = bar(2, 1.0, constant(1.0));   // heated, but no fixed temperature or convection: no steady state
  q.kernels.push_back(std::make_shared<SourceKernel>(value(1.0)));
  EXPECT_THROW(HeatSolver(q).solveSteady(), std::runtime_error);
}

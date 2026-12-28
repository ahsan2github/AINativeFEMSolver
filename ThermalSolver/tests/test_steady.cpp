// Steady problems: patch test, exact nodal solutions, nonlinear Kirchhoff bar, Newton tangent.
#include <gtest/gtest.h>

#include <cmath>
#include <random>

#include "test_helpers.h"

using namespace fem3d;
using namespace fem3d::test;

TEST(Steady, PatchTestReproducesLinearField) {
  VoxelGrid grid(3, 3, 3, Vec3(0.5, 0.4, 0.3));
  Problem problem;
  problem.m_mesh = grid.buildMesh();
  problem.m_materials = {makeMaterial("m", constant(2.0))};
  problem.addHeatKernels();
  auto exact = [](const Vec3& x, Real) { return 1 + 2 * x[0] + 3 * x[1] + 4 * x[2]; };
  problem.m_dirichlet.push_back({"exterior", exact});
  HeatSolver solver(problem);
  const HeatResult result = solver.solveSteady();
  for (Index i = 0; i < problem.m_mesh.numNodes(); ++i) EXPECT_NEAR(result.m_T[i], exact(problem.m_mesh.m_nodes[i], 0), 1e-10);
}

TEST(Steady, UniformSourceSlabIsNodallyExact) {
  const Real L = 1, k = 2, Q = 5;
  Problem problem = bar(10, L, constant(k));
  problem.m_kernels.push_back(std::make_shared<SourceKernel>(value(Q)));
  problem.m_dirichlet.push_back({"xmin", value(0)});
  problem.m_dirichlet.push_back({"xmax", value(0)});
  const HeatResult result = HeatSolver(problem).solveSteady();
  for (Index i = 0; i < problem.m_mesh.numNodes(); ++i) {
    const Real x = problem.m_mesh.m_nodes[i].x();
    EXPECT_NEAR(result.m_T[i], Q / (2 * k) * x * (L - x), 1e-12);
  }
  // Energy balance: all generated heat leaves through the two fixed faces.
  EXPECT_NEAR(result.m_reaction.sum(), -Q * L * 0.01 * 0.01, 1e-15);
}

TEST(Steady, ConvectionMatchesThermalResistanceNetwork) {
  // Bar, T0 at x = 0, convection (h, Tinf) at x = L:  q = (T0 - Tinf) / (L/k + 1/h).
  const Real L = 0.2, k = 4, h = 25, T0 = 400, Tinf = 300, a = 0.01;
  Problem problem = bar(8, L, constant(k), a);
  problem.m_dirichlet.push_back({"xmin", value(T0)});
  problem.m_boundary.push_back({"xmax", std::make_shared<ConvectionBC>(h, Tinf)});
  const HeatResult result = HeatSolver(problem).solveSteady();
  const Real q = (T0 - Tinf) / (L / k + 1 / h);
  EXPECT_NEAR(result.m_reaction.sum(), q * a * a, 1e-12);
  const Real Tend = interpolateAt(problem.m_mesh, result.m_T, Vec3(L, a / 2, a / 2));
  EXPECT_NEAR(Tend, Tinf + q / h, 1e-9);
}

namespace {
struct KirchhoffBar {
  Real m_k0 = 15, m_beta = 1e-3, m_T0 = 300, m_TL = 1000, m_L = 0.1, m_a = 0.01;
  Real theta(Real T) const { return T + 0.5 * m_beta * T * T; }
  Real exact(Real x) const {
    const Real th = theta(m_T0) + (theta(m_TL) - theta(m_T0)) * x / m_L;
    return (std::sqrt(1 + 2 * m_beta * th) - 1) / m_beta;
  }
  Real flux() const { return -m_k0 * (theta(m_TL) - theta(m_T0)) / m_L; }  // q_x, constant along the bar
  Problem problem(int nx) const {
    Problem problem = bar(nx, m_L, std::make_shared<LinearProperty>(m_k0, m_beta), m_a);
    problem.m_dirichlet.push_back({"xmin", value(m_T0)});
    problem.m_dirichlet.push_back({"xmax", value(m_TL)});
    problem.m_initialTemperature = value(m_T0);
    return problem;
  }
  Real maxError(const Problem& problem, const VecX& T) const {
    Real e = 0;
    for (Index i = 0; i < problem.m_mesh.numNodes(); ++i) e = std::max(e, std::abs(T[i] - exact(problem.m_mesh.m_nodes[i].x())));
    return e;
  }
};
}  // namespace

TEST(Steady, NonlinearBarIsNodallyExactAgainstKirchhoffSolution) {
  // With k linear in T, k(T_h) is linear in x on each element, 2x2x2 Gauss integrates the element
  // equations exactly, and the Kirchhoff transform makes the discrete nodal values exact.
  const KirchhoffBar kb;
  for (int nx : {5, 10, 40}) {
    const Problem problem = kb.problem(nx);
    const HeatResult result = HeatSolver(problem).solveSteady();
    EXPECT_LE(result.m_steps[0].m_iterations, 8);
    EXPECT_LT(kb.maxError(problem, result.m_T), 1e-9 * kb.m_TL) << "nx = " << nx;
    // Heat entering at x = 0 equals q_x * A (negative: heat leaves through the cold end).
    Real Rin = 0;
    for (Index i : problem.m_mesh.faceSetNodes("xmin")) Rin += result.m_reaction[i];
    EXPECT_NEAR(Rin / (kb.flux() * kb.m_a * kb.m_a), 1.0, 1e-9);
    EXPECT_NEAR(result.m_reaction.sum(), 0.0, 1e-7 * std::abs(Rin));
  }
}

TEST(Steady, PicardReachesTheSameSolutionWithMoreIterations) {
  const KirchhoffBar kb;
  const Problem problem = kb.problem(20);
  const HeatResult rn = HeatSolver(problem).solveSteady();
  SolverOptions options;
  options.m_method = NonlinearMethod::Picard;
  options.m_maxIterations = 100;
  const HeatResult rp = HeatSolver(problem, options).solveSteady();
  EXPECT_LT((rn.m_T - rp.m_T).cwiseAbs().maxCoeff(), 1e-6);
  EXPECT_GT(rp.m_steps[0].m_iterations, rn.m_steps[0].m_iterations);
}

TEST(Assembly, NewtonTangentMatchesFiniteDifferences) {
  VoxelGrid grid(2, 2, 2, Vec3(0.1, 0.12, 0.08));
  for (bool lumped : {false, true}) {
    Problem problem;
    problem.m_mesh = grid.buildMesh();
    problem.m_materials = {makeMaterial("steel", std::make_shared<LinearProperty>(10, 2e-3), 7800,
                                std::make_shared<LinearProperty>(500, 1e-3))};
    problem.addHeatKernels(lumped);
    problem.m_kernels.push_back(std::make_shared<SourceKernel>([](const Vec3& x, Real) { return 1e6 * (1 + x[0]); }));
    problem.m_boundary.push_back({"zmin", std::make_shared<FluxBC>(value(1e4))});
    problem.m_boundary.push_back({"zmax", std::make_shared<ConvectionBC>(50, 300)});
    Assembler assembler(problem);
    std::mt19937 rng(42);
    std::uniform_real_distribution<Real> randomTemperature(300, 800);
    const Index n = problem.m_mesh.numNodes();
    VecX T(n), Told(n);
    for (Index i = 0; i < n; ++i) {
      T[i] = randomTemperature(rng);
      Told[i] = randomTemperature(rng);
    }
    const Real dt = 0.5;
    VecX R, Rp, Rm;
    SpMat K;
    assembler.assemble(T, Told, 1.0, dt, true, R, K);
    const MatX Kd(K);
    MatX Kfd(n, n);
    for (Index c = 0; c < n; ++c) {
      const Real d = 1e-4;
      VecX Tp = T, Tm = T;
      Tp[c] += d;
      Tm[c] -= d;
      assembler.residual(Tp, Told, 1.0, dt, Rp);
      assembler.residual(Tm, Told, 1.0, dt, Rm);
      Kfd.col(c) = (Rp - Rm) / (2 * d);
    }
    EXPECT_LT((Kfd - Kd).norm(), 1e-7 * Kd.norm()) << (lumped ? "lumped" : "consistent");
    // The Picard matrix drops the d/dT terms and is symmetric for consistent capacity.
    assembler.assemble(T, Told, 1.0, dt, false, R, K);
    if (!lumped) {
      const MatX Kp(K);
      EXPECT_LT((Kp - Kp.transpose()).norm(), 1e-12 * Kp.norm());
    }
  }
}

TEST(Dirichlet, RowsAreKeptAndSymmetryPreserved) {
  Problem problem = bar(5, 1.0, constant(1.0));
  problem.m_dirichlet.push_back({"xmin", value(2.0)});
  Assembler assembler(problem);
  VecX T = VecX::Zero(problem.m_mesh.numNodes()), R;
  SpMat K;
  assembler.assemble(T, T, 0, 0, false, R, K);
  const Index nnz = K.nonZeros();
  VecX rhs = -R;
  const DirichletSet bc = buildDirichlet(problem, 0);
  VecX prescribed = VecX::Zero(T.size());
  for (Index d : bc.m_nodes) prescribed[d] = 2.0;
  applyDirichlet(K, rhs, bc, prescribed);
  EXPECT_EQ(K.rows(), problem.m_mesh.numNodes());
  EXPECT_EQ(K.nonZeros(), nnz);   // pattern unchanged
  const MatX Kd(K);
  EXPECT_LT((Kd - Kd.transpose()).norm(), 1e-14);
  for (Index d : bc.m_nodes) EXPECT_NEAR(rhs[d] / Kd(d, d), 2.0, 1e-14);
}

TEST(Problem, ReadableErrorsForBadInput) {
  Problem problem = bar(2, 1.0, constant(1.0));
  problem.m_dirichlet.push_back({"upper_surface", value(1.0)});
  EXPECT_THROW(HeatSolver s(problem), std::invalid_argument);
  Problem unfixed = bar(2, 1.0, constant(1.0));   // heated, but no fixed temperature or convection: no steady state
  unfixed.m_kernels.push_back(std::make_shared<SourceKernel>(value(1.0)));
  EXPECT_THROW(HeatSolver(unfixed).solveSteady(), std::runtime_error);
}

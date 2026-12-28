// Transient (backward Euler) problems.
#include <gtest/gtest.h>

#include <cmath>

#include "test_helpers.h"

using namespace fem3d;
using namespace fem3d::test;

namespace {
// Slab 0 < x < L at T_i, both faces held at T_s from t = 0 (alpha = k / rho c).
Real slabSeries(Real x, Real t, Real L, Real alpha, Real Ti, Real Ts) {
  Real s = 0;
  for (int n = 1; n < 400; n += 2)
    s += 4 / (n * kPi) * std::sin(n * kPi * x / L) * std::exp(-n * n * kPi * kPi * alpha * t / (L * L));
  return Ts + (Ti - Ts) * s;
}

Problem slab(int nx, bool lumped = false) {
  Problem problem = bar(nx, 1.0, constant(1.0), 0.01, 1.0, constant(1.0));
  if (lumped) {
    problem.m_kernels.clear();
    problem.addHeatKernels(true);
  }
  problem.m_initialTemperature = value(1.0);
  problem.m_dirichlet.push_back({"xmin", value(0.0)});
  problem.m_dirichlet.push_back({"xmax", value(0.0)});
  return problem;
}

Real midpointAt(const Problem& problem, const VecX& T) { return interpolateAt(problem.m_mesh, T, Vec3(0.5, 0.005, 0.005)); }
}  // namespace

TEST(Transient, BackwardEulerIsFirstOrderInTime) {
  const Problem problem = slab(200);
  const Real tEnd = 0.05, exact = slabSeries(0.5, tEnd, 1, 1, 1, 0);
  std::vector<Real> err;
  for (Real dt : {0.005, 0.0025, 0.00125}) {
    TransientOptions options;
    options.m_dt = dt;
    options.m_tEnd = tEnd;
    options.m_adaptive = false;
    const HeatResult result = HeatSolver(problem).solveTransient(options);
    EXPECT_NEAR(result.m_time, tEnd, 1e-12);
    err.push_back(std::abs(midpointAt(problem, result.m_T) - exact));
  }
  for (size_t i = 1; i < err.size(); ++i) {
    EXPECT_GT(err[i - 1] / err[i], 1.7);
    EXPECT_LT(err[i - 1] / err[i], 2.3);
  }
}

TEST(Transient, ReactionsBalanceStoredEnergyEveryStep) {
  const Problem problem = slab(40);
  const VecX C = nodalCapacity(problem, VecX::Zero(problem.m_mesh.numNodes()));  // constant c: independent of T
  VecX prev;
  int checked = 0;
  TransientOptions options;
  options.m_dt = 0.002;
  options.m_tEnd = 0.02;
  options.m_onStep = [&](const StepInfo& step) {
    if (step.m_step > 0) {
      const Real stored = C.dot(step.m_T - prev) / step.m_dt;  // rate of change of stored heat
      EXPECT_NEAR(step.m_reaction.sum(), stored, 1e-8 * std::abs(stored)) << "step " << step.m_step;
      ++checked;
    }
    prev = step.m_T;
  };
  HeatSolver(problem).solveTransient(options);
  EXPECT_EQ(checked, 10);
}

TEST(Transient, NonlinearBarApproachesSteadyState) {
  Problem problem = bar(20, 0.1, std::make_shared<LinearProperty>(15, 1e-3), 0.01, 7800, constant(500));
  problem.m_initialTemperature = value(300);
  problem.m_dirichlet.push_back({"xmin", value(300)});
  problem.m_dirichlet.push_back({"xmax", value(1000)});
  const HeatResult steady = HeatSolver(problem).solveSteady();
  TransientOptions options;
  options.m_dt = 500;
  options.m_tEnd = 5e4;  // ~20 diffusion times L^2 / alpha
  const HeatResult tr = HeatSolver(problem).solveTransient(options);
  EXPECT_LT((tr.m_T - steady.m_T).cwiseAbs().maxCoeff(), 1e-6);
  for (const auto& st : tr.m_steps) EXPECT_LE(st.m_iterations, 6);
}

TEST(Transient, LumpedAndConsistentCapacityAgree) {
  TransientOptions options;
  options.m_dt = 0.001;
  options.m_tEnd = 0.05;
  const Problem pc = slab(100), pl = slab(100, true);
  const Real tc = midpointAt(pc, HeatSolver(pc).solveTransient(options).m_T);
  const Real tl = midpointAt(pl, HeatSolver(pl).solveTransient(options).m_T);
  EXPECT_NEAR(tc, tl, 2e-3);
  EXPECT_NEAR(tc, slabSeries(0.5, 0.05, 1, 1, 1, 0), 5e-3);
}

TEST(Transient, MissingSpecificHeatIsReported) {
  Problem problem = bar(2, 1.0, constant(1.0));
  problem.m_dirichlet.push_back({"xmin", value(0.0)});
  TransientOptions options;
  options.m_dt = 0.1;
  options.m_tEnd = 1;
  EXPECT_THROW(HeatSolver(problem).solveTransient(options), std::invalid_argument);
}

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
  Problem p = bar(nx, 1.0, constant(1.0), 0.01, 1.0, constant(1.0));
  if (lumped) {
    p.kernels.clear();
    p.addHeatKernels(true);
  }
  p.initialTemperature = value(1.0);
  p.dirichlet.push_back({"xmin", value(0.0)});
  p.dirichlet.push_back({"xmax", value(0.0)});
  return p;
}

Real midpointAt(const Problem& p, const VecX& T) { return interpolateAt(p.mesh, T, Vec3(0.5, 0.005, 0.005)); }
}  // namespace

TEST(Transient, BackwardEulerIsFirstOrderInTime) {
  const Problem p = slab(200);
  const Real tEnd = 0.05, exact = slabSeries(0.5, tEnd, 1, 1, 1, 0);
  std::vector<Real> err;
  for (Real dt : {0.005, 0.0025, 0.00125}) {
    TransientOptions o;
    o.dt = dt;
    o.tEnd = tEnd;
    o.adaptive = false;
    const HeatResult r = HeatSolver(p).solveTransient(o);
    EXPECT_NEAR(r.time, tEnd, 1e-12);
    err.push_back(std::abs(midpointAt(p, r.T) - exact));
  }
  for (size_t i = 1; i < err.size(); ++i) {
    EXPECT_GT(err[i - 1] / err[i], 1.7);
    EXPECT_LT(err[i - 1] / err[i], 2.3);
  }
}

TEST(Transient, ReactionsBalanceStoredEnergyEveryStep) {
  const Problem p = slab(40);
  const VecX C = nodalCapacity(p, VecX::Zero(p.mesh.numNodes()));   // constant c: independent of T
  VecX prev;
  int checked = 0;
  TransientOptions o;
  o.dt = 0.002;
  o.tEnd = 0.02;
  o.onStep = [&](const StepInfo& s) {
    if (s.step > 0) {
      const Real stored = C.dot(s.T - prev) / s.dt;   // rate of change of stored heat
      EXPECT_NEAR(s.reaction.sum(), stored, 1e-8 * std::abs(stored)) << "step " << s.step;
      ++checked;
    }
    prev = s.T;
  };
  HeatSolver(p).solveTransient(o);
  EXPECT_EQ(checked, 10);
}

TEST(Transient, NonlinearBarApproachesSteadyState) {
  Problem p = bar(20, 0.1, std::make_shared<LinearProperty>(15, 1e-3), 0.01, 7800, constant(500));
  p.initialTemperature = value(300);
  p.dirichlet.push_back({"xmin", value(300)});
  p.dirichlet.push_back({"xmax", value(1000)});
  const HeatResult steady = HeatSolver(p).solveSteady();
  TransientOptions o;
  o.dt = 500;
  o.tEnd = 5e4;   // ~20 diffusion times L^2 / alpha
  const HeatResult tr = HeatSolver(p).solveTransient(o);
  EXPECT_LT((tr.T - steady.T).cwiseAbs().maxCoeff(), 1e-6);
  for (const auto& st : tr.steps) EXPECT_LE(st.iterations, 6);
}

TEST(Transient, LumpedAndConsistentCapacityAgree) {
  TransientOptions o;
  o.dt = 0.001;
  o.tEnd = 0.05;
  const Problem pc = slab(100), pl = slab(100, true);
  const Real tc = midpointAt(pc, HeatSolver(pc).solveTransient(o).T);
  const Real tl = midpointAt(pl, HeatSolver(pl).solveTransient(o).T);
  EXPECT_NEAR(tc, tl, 2e-3);
  EXPECT_NEAR(tc, slabSeries(0.5, 0.05, 1, 1, 1, 0), 5e-3);
}

TEST(Transient, MissingSpecificHeatIsReported) {
  Problem p = bar(2, 1.0, constant(1.0));
  p.dirichlet.push_back({"xmin", value(0.0)});
  TransientOptions o;
  o.dt = 0.1;
  o.tEnd = 1;
  EXPECT_THROW(HeatSolver(p).solveTransient(o), std::invalid_argument);
}

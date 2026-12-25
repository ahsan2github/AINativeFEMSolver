// The linear solvers against each other, reuse for changing matrices, and singular systems.
#include <gtest/gtest.h>

#include "linear_solver.h"
#include "test_helpers.h"
#include "test_meshes.h"

using namespace fem3d;
using namespace fem3d::test;

namespace {

// Strongly temperature-dependent conductivity: the Newton matrix is not symmetric.
Problem nonlinearCube() {
  Problem p;
  p.mesh = cubeMesh(4, Cells::Mixed, 0.1);
  p.materials = {makeMaterial("m", std::make_shared<LinearProperty>(10, 0.01, 300), 1000, constant(500))};
  p.addHeatKernels();
  p.dirichlet.push_back({"xmin", value(300)});
  p.boundary.push_back({"xmax", std::make_shared<ConvectionBC>(200, 900)});
  return p;
}

std::vector<LinearSolverType> directAndIterative() {
  std::vector<LinearSolverType> t = {LinearSolverType::Auto, LinearSolverType::SparseLU, LinearSolverType::BiCGSTAB};
  if (LinearSolver::hasPardiso()) t.insert(t.end(), {LinearSolverType::Pardiso, LinearSolverType::PardisoLU});
  return t;
}

}  // namespace

TEST(LinearSolver, AllGiveTheSameNonlinearSolution) {
  const Problem p = nonlinearCube();
  SolverOptions o;
  o.linearSolver = LinearSolverType::SparseLU;
  const HeatResult ref = HeatSolver(p, o).solveSteady();
  ASSERT_GT(ref.totalIterations(), 2);
  for (LinearSolverType t : directAndIterative()) {
    o.linearSolver = t;
    const HeatResult r = HeatSolver(p, o).solveSteady();
    EXPECT_LT((r.T - ref.T).cwiseAbs().maxCoeff(), 1e-7) << LinearSolver::create(t)->name();
    EXPECT_EQ(r.totalIterations(), ref.totalIterations());   // a wrong (transposed) matrix would need more
  }
  o.method = NonlinearMethod::Picard;   // symmetric solvers
  for (LinearSolverType t : {LinearSolverType::Auto, LinearSolverType::LDLT, LinearSolver::hasPardiso() ? LinearSolverType::Pardiso : LinearSolverType::CG}) {
    o.linearSolver = t;
    EXPECT_LT((HeatSolver(p, o).solveSteady().T - ref.T).cwiseAbs().maxCoeff(), 1e-6);
  }
}

TEST(LinearSolver, SingularSystemIsReported) {
  Problem p = nonlinearCube();
  p.dirichlet.clear();
  p.boundary.clear();
  p.boundary.push_back({"xmax", std::make_shared<FluxBC>([](const Vec3&, Real) { return 1e4; })});
  for (NonlinearMethod m : {NonlinearMethod::Newton, NonlinearMethod::Picard}) {
    if (!LinearSolver::hasPardiso()) continue;
    SolverOptions o;
    o.method = m;
    o.linearSolver = LinearSolverType::Pardiso;
    p.initialTemperature = [](const Vec3&, Real) { return 300.0; };
    try {
      HeatSolver(p, o).solveSteady();
      ADD_FAILURE() << "no exception for a model without a temperature reference";
    } catch (const std::runtime_error& e) {
      EXPECT_NE(std::string(e.what()).find("singular"), std::string::npos) << e.what();
    }
  }
}

TEST(LinearSolver, PardisoIsOptional) {
  if (LinearSolver::hasPardiso()) EXPECT_EQ(LinearSolver::create(LinearSolverType::PardisoLDLT)->name(), "PARDISO LDLT");
  else EXPECT_THROW(LinearSolver::create(LinearSolverType::Pardiso), std::invalid_argument);
}

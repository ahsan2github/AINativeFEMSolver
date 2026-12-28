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
  Problem problem;
  problem.m_mesh = cubeMesh(4, Cells::Mixed, 0.1);
  problem.m_materials = {makeMaterial("m", std::make_shared<LinearProperty>(10, 0.01, 300), 1000, constant(500))};
  problem.addHeatKernels();
  problem.m_dirichlet.push_back({"xmin", value(300)});
  problem.m_boundary.push_back({"xmax", std::make_shared<ConvectionBC>(200, 900)});
  return problem;
}

std::vector<LinearSolverType> directAndIterative() {
  std::vector<LinearSolverType> types = {LinearSolverType::Auto, LinearSolverType::SparseLU, LinearSolverType::BiCGSTAB};
  if (LinearSolver::hasPardiso()) types.insert(types.end(), {LinearSolverType::Pardiso, LinearSolverType::PardisoLU});
  return types;
}

}  // namespace

TEST(LinearSolver, AllGiveTheSameNonlinearSolution) {
  const Problem problem = nonlinearCube();
  SolverOptions options;
  options.m_linearSolver = LinearSolverType::SparseLU;
  const HeatResult ref = HeatSolver(problem, options).solveSteady();
  ASSERT_GT(ref.totalIterations(), 2);
  for (LinearSolverType type : directAndIterative()) {
    options.m_linearSolver = type;
    const HeatResult result = HeatSolver(problem, options).solveSteady();
    EXPECT_LT((result.m_T - ref.m_T).cwiseAbs().maxCoeff(), 1e-7) << LinearSolver::create(type)->name();
    EXPECT_EQ(result.totalIterations(), ref.totalIterations());   // a wrong (transposed) matrix would need more
  }
  options.m_method = NonlinearMethod::Picard;  // symmetric solvers
  for (LinearSolverType type : {LinearSolverType::Auto, LinearSolverType::LDLT, LinearSolver::hasPardiso() ? LinearSolverType::Pardiso : LinearSolverType::CG}) {
    options.m_linearSolver = type;
    EXPECT_LT((HeatSolver(problem, options).solveSteady().m_T - ref.m_T).cwiseAbs().maxCoeff(), 1e-6);
  }
}

TEST(LinearSolver, SingularSystemIsReported) {
  Problem problem = nonlinearCube();
  problem.m_dirichlet.clear();
  problem.m_boundary.clear();
  problem.m_boundary.push_back({"xmax", std::make_shared<FluxBC>([](const Vec3&, Real) { return 1e4; })});
  for (NonlinearMethod method : {NonlinearMethod::Newton, NonlinearMethod::Picard}) {
    if (!LinearSolver::hasPardiso()) continue;
    SolverOptions options;
    options.m_method = method;
    options.m_linearSolver = LinearSolverType::Pardiso;
    problem.m_initialTemperature = [](const Vec3&, Real) { return 300.0; };
    try {
      HeatSolver(problem, options).solveSteady();
      ADD_FAILURE() << "no exception for a model without a temperature reference";
    } catch (const std::runtime_error& error) {
      EXPECT_NE(std::string(error.what()).find("singular"), std::string::npos) << error.what();
    }
  }
}

TEST(LinearSolver, PardisoIsOptional) {
  if (LinearSolver::hasPardiso()) EXPECT_EQ(LinearSolver::create(LinearSolverType::PardisoLDLT)->name(), "PARDISO LDLT");
  else EXPECT_THROW(LinearSolver::create(LinearSolverType::Pardiso), std::invalid_argument);
}

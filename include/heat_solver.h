#pragma once
// Nonlinear steady and transient (backward Euler) heat solver: Newton or Picard on R(T) = 0.
#include <functional>
#include <memory>
#include <vector>

#include "assembler.h"
#include "dirichlet.h"
#include "linear_solver.h"

namespace fem3d {

enum class NonlinearMethod { Newton, Picard };

struct SolverOptions {
  NonlinearMethod method = NonlinearMethod::Newton;
  LinearSolverType linearSolver = LinearSolverType::Auto;
  Real relTolerance = 1e-10;   // ||R_free|| <= relTolerance * ||R_free^0|| + absTolerance
  Real absTolerance = 1e-12;
  int maxIterations = 30;
  int verbosity = 0;           // 1: one line per step, 2: one line per iteration
};

struct StepStats {
  int iterations = 0;
  bool converged = false;
  std::vector<Real> residualNorms;   // free-node residual norm at each iteration
};

struct StepInfo {
  int step;
  Real t;
  Real dt;
  const VecX& T;
  const VecX& reaction;   // nodal heat flow INTO the body through Dirichlet nodes (W)
  const StepStats& stats;
};

struct TransientOptions {
  Real dt = 0;
  Real tEnd = 0;
  bool adaptive = true;     // halve dt when Newton fails, grow back after easy steps
  Real dtMin = 0;           // 0: dt / 1024
  int outputEvery = 1;      // call onStep every n steps (and always at the last step)
  std::function<void(const StepInfo&)> onStep;
};

struct HeatResult {
  VecX T;
  VecX reaction;            // nodal heat flow into the body through Dirichlet nodes (W)
  std::vector<StepStats> steps;
  Real time = 0;
  int totalIterations() const;
};

class HeatSolver {
 public:
  explicit HeatSolver(const Problem& problem, SolverOptions options = {});

  HeatResult solveSteady(const VecX* initialGuess = nullptr);
  HeatResult solveTransient(const TransientOptions& opt);

  // One nonlinear solve at time t (dt <= 0: steady). T is the initial guess on entry and the
  // solution on exit. 'reaction' (optional) receives the Dirichlet reactions.
  StepStats solveStep(VecX& T, const VecX& Told, Real t, Real dt, VecX* reaction = nullptr);

  const Assembler& assembler() const { return asm_; }
  VecX initialField() const;

 private:
  const Problem& p_;
  SolverOptions opt_;
  Assembler asm_;
  std::unique_ptr<LinearSolver> lin_;
};

}  // namespace fem3d

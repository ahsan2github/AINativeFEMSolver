#pragma once
// Nonlinear steady and transient (backward Euler) heat solver: Newton or Picard on R(T) = 0.
#include <atomic>
#include <functional>
#include <memory>
#include <stdexcept>
#include <vector>

#include "assembler.h"
#include "dirichlet.h"
#include "linear_solver.h"

namespace fem3d {

enum class NonlinearMethod { Newton, Picard };

struct SolverOptions {
  NonlinearMethod m_method = NonlinearMethod::Newton;
  LinearSolverType m_linearSolver = LinearSolverType::Auto;
  Real m_relTolerance = 1e-10;  // ||R_free|| <= m_relTolerance * ||R_free^0|| + m_absTolerance
  Real m_absTolerance = 1e-12;
  int m_maxIterations = 30;
  int m_verbosity = 0;         // 1: one line per step, 2: one line per iteration
};

struct StepStats {
  int m_iterations = 0;
  bool m_converged = false;
  std::vector<Real> m_residualNorms;  // free-node residual norm at each iteration
};

struct StepInfo {
  int m_step;
  Real m_t;
  Real m_dt;
  const VecX& m_T;
  const VecX& m_reaction;  // nodal heat flow INTO the body through Dirichlet nodes (W)
  const StepStats& m_stats;
};

struct TransientOptions {
  Real m_dt = 0;
  Real m_tEnd = 0;
  bool m_adaptive = true;   // halve dt when Newton fails, grow back after easy steps
  Real m_dtMin = 0;         // 0: dt / 1024
  int m_outputEvery = 1;    // call m_onStep every n steps (and always at the last step)
  std::function<void(const StepInfo&)> m_onStep;
};

// Reported once per nonlinear iteration.
struct SolveProgress {
  int m_step = 0;              // time step being solved, from 1; 0: steady
  int m_iteration = 0;         // from 0
  Real m_time = 0;             // end of this time step
  Real m_endTime = 0;          // 0: steady
  Real m_residual = 0;         // free-node residual norm
};

class SolveCancelled : public std::runtime_error {
 public:
  SolveCancelled() : std::runtime_error("cancelled by the user") {}
};

// How a caller watches and stops a solve. The flag may be set from another thread. It is read between the parts of an
// iteration, so a matrix factorization that has started is finished first.
struct SolveMonitor {
  std::function<void(const SolveProgress&)> m_onProgress;
  const std::atomic<bool>* m_cancel = nullptr;
};

struct HeatResult {
  VecX m_T;
  VecX m_reaction;          // nodal heat flow into the body through Dirichlet nodes (W)
  std::vector<StepStats> m_steps;
  Real m_time = 0;
  int totalIterations() const;
};

class HeatSolver {
 public:
  explicit HeatSolver(const Problem& problem, SolverOptions options = {}, SolveMonitor monitor = {});

  HeatResult solveSteady(const VecX* initialGuess = nullptr);
  HeatResult solveTransient(const TransientOptions& opt);

  // One nonlinear solve at time t (dt <= 0: steady). T is the initial guess on entry and the
  // solution on exit. 'reaction' (optional) receives the Dirichlet reactions.
  StepStats solveStep(VecX& T, const VecX& Told, Real t, Real dt, VecX* reaction = nullptr);

  const Assembler& assembler() const { return m_asm; }
  VecX initialField() const;

 private:
  void throwIfCancelled() const;

  const Problem& m_p;
  SolverOptions m_opt;
  SolveMonitor m_monitor;
  SolveProgress m_progress;
  Assembler m_asm;
  std::unique_ptr<LinearSolver> m_lin;
};

}  // namespace fem3d

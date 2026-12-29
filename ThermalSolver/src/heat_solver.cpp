#include "heat_solver.h"

#include <cmath>
#include <cstdio>
#include <sstream>
#include <stdexcept>

namespace fem3d {
namespace {

Real freeNorm(const VecX& R, const DirichletSet& bc) {
  Real s = 0;
  for (Index i = 0; i < R.size(); ++i)
    if (!bc.m_fixed[i]) s += R[i] * R[i];
  return std::sqrt(s);
}

LinearSolverType resolve(LinearSolverType type, NonlinearMethod method) {
  if (type == LinearSolverType::Auto && LinearSolver::hasPardiso()) type = LinearSolverType::Pardiso;
  // Picard matrices are symmetric; the Newton tangent is not when k or c depend on T.
  const bool symmetric = method == NonlinearMethod::Picard;
  if (type == LinearSolverType::Auto) return symmetric ? LinearSolverType::LDLT : LinearSolverType::SparseLU;
  if (type == LinearSolverType::Pardiso) return symmetric ? LinearSolverType::PardisoLDLT : LinearSolverType::PardisoLU;
  return type;
}

}  // namespace

int HeatResult::totalIterations() const {
  int n = 0;
  for (const auto& step : m_steps) n += step.m_iterations;
  return n;
}

HeatSolver::HeatSolver(const Problem& problem, SolverOptions options, SolveMonitor monitor)
    : m_p(problem), m_opt(options), m_monitor(std::move(monitor)), m_asm(problem), m_lin(LinearSolver::create(resolve(options.m_linearSolver, options.m_method))) {}

void HeatSolver::throwIfCancelled() const {
  if (m_monitor.m_cancel && m_monitor.m_cancel->load()) throw SolveCancelled();
}

VecX HeatSolver::initialField() const {
  const Mesh& mesh = m_p.m_mesh;
  VecX T(mesh.numNodes());
  for (Index i = 0; i < mesh.numNodes(); ++i) T[i] = m_p.m_initialTemperature(mesh.m_nodes[i], 0);
  return T;
}

StepStats HeatSolver::solveStep(VecX& T, const VecX& Told, Real t, Real dt, VecX* reaction) {
  const Index n = m_p.m_mesh.numNodes();
  const DirichletSet bc = buildDirichlet(m_p, t);
  for (Index d : bc.m_nodes) T[d] = bc.m_value[d];  // the start value satisfies the BC, so increments are 0 there

  const bool full = m_opt.m_method == NonlinearMethod::Newton;
  const VecX zero = VecX::Zero(n);
  VecX R, rhs;
  SpMat K;
  StepStats st;
  Real r0 = 0;
  for (int it = 0;; ++it) {
    throwIfCancelled();
    m_asm.assemble(T, Told, t, dt, full, R, K);
    const Real rn = freeNorm(R, bc);
    if (m_monitor.m_onProgress) {
      m_progress.m_iteration = it;
      m_progress.m_time = t;
      m_progress.m_residual = rn;
      m_monitor.m_onProgress(m_progress);
    }
    st.m_residualNorms.push_back(rn);
    if (it == 0) r0 = rn;
    if (m_opt.m_verbosity >= 2) std::printf("    iteration %2d  |R_free| = %.3e\n", it, rn);
    if (rn <= m_opt.m_relTolerance * r0 + m_opt.m_absTolerance) {
      st.m_converged = true;
      break;
    }
    if (it == m_opt.m_maxIterations || !std::isfinite(rn)) break;
    rhs = -R;
    applyDirichlet(K, rhs, bc, zero);   // rows kept: K dT = -R with dT = 0 at fixed nodes
    throwIfCancelled();
    m_lin->compute(K);
    throwIfCancelled();
    T += m_lin->solve(rhs);
    st.m_iterations = it + 1;
  }
  if (reaction) {
    reaction->setZero(n);
    for (Index d : bc.m_nodes) (*reaction)[d] = R[d];  // R = K T - F at fixed nodes: heat flowing in
  }
  return st;
}

HeatResult HeatSolver::solveSteady(const VecX* initialGuess) {
  HeatResult res;
  m_progress = {};
  res.m_T = initialGuess ? *initialGuess : initialField();
  const VecX Told = res.m_T;
  const StepStats st = solveStep(res.m_T, Told, 0, 0, &res.m_reaction);
  res.m_steps.push_back(st);
  if (m_opt.m_verbosity >= 1)
    std::printf("  steady: %s in %d iterations, |R_free| = %.3e\n", st.m_converged ? "converged" : "NOT converged",
                st.m_iterations, st.m_residualNorms.back());
  if (!st.m_converged) {
    std::ostringstream text;
    text << "Steady solve did not converge in " << st.m_iterations << " iterations (residual " << st.m_residualNorms.front()
      << " -> " << st.m_residualNorms.back() << "). Try method='picard' first or check the material data.";
    throw std::runtime_error(text.str());
  }
  return res;
}

HeatResult HeatSolver::solveTransient(const TransientOptions& opt) {
  if (!(opt.m_dt > 0) || !(opt.m_tEnd > 0)) throw std::invalid_argument("Transient solve needs dt > 0 and t_end > 0");
  for (const auto& material : m_p.m_materials)
    if (!material.m_specificHeat) throw std::invalid_argument("Material '" + material.m_name + "' has no specific heat; it is required for transient analysis");

  HeatResult res;
  VecX T = initialField(), Told;
  VecX reaction = VecX::Zero(T.size());
  const StepStats none;
  if (opt.m_onStep) opt.m_onStep({0, 0, 0, T, reaction, none});

  const Real dtMin = opt.m_dtMin > 0 ? opt.m_dtMin : opt.m_dt / 1024;
  const Real eps = 1e-12 * opt.m_tEnd;
  Real t = 0, dt = opt.m_dt;
  int step = 0, easy = 0;
  m_progress = {};
  m_progress.m_endTime = opt.m_tEnd;
  while (t < opt.m_tEnd - eps) {
    const Real h = std::min(dt, opt.m_tEnd - t);
    Told = T;
    m_progress.m_step = step + 1;
    StepStats st = solveStep(T, Told, t + h, h, &reaction);
    if (!st.m_converged) {
      if (!opt.m_adaptive || h / 2 < dtMin) {
        std::ostringstream text;
        text << "Transient solve: Newton did not converge at t = " << t + h << " with dt = " << h;
        throw std::runtime_error(text.str());
      }
      T = Told;
      dt = h / 2;
      easy = 0;
      if (m_opt.m_verbosity >= 1) std::printf("  t = %.4g: no convergence, dt -> %.3g\n", t + h, dt);
      continue;
    }
    t += h;
    ++step;
    if (m_opt.m_verbosity >= 1) std::printf("  step %4d  t = %.5g  dt = %.3g  iterations = %d\n", step, t, h, st.m_iterations);
    if (dt < opt.m_dt && st.m_iterations <= 3 && ++easy >= 3) {
      dt = std::min(opt.m_dt, 2 * dt);
      easy = 0;
    }
    res.m_steps.push_back(st);
    const bool last = t >= opt.m_tEnd - eps;
    if (opt.m_onStep && (step % std::max(1, opt.m_outputEvery) == 0 || last)) opt.m_onStep({step, t, h, T, reaction, res.m_steps.back()});
  }
  res.m_T = T;
  res.m_reaction = reaction;
  res.m_time = t;
  return res;
}

}  // namespace fem3d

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
    if (!bc.fixed[i]) s += R[i] * R[i];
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
  for (const auto& step : steps) n += step.iterations;
  return n;
}

HeatSolver::HeatSolver(const Problem& problem, SolverOptions options)
    : p_(problem), opt_(options), asm_(problem), lin_(LinearSolver::create(resolve(options.linearSolver, options.method))) {}

VecX HeatSolver::initialField() const {
  const Mesh& mesh = p_.mesh;
  VecX T(mesh.numNodes());
  for (Index i = 0; i < mesh.numNodes(); ++i) T[i] = p_.initialTemperature(mesh.nodes[i], 0);
  return T;
}

StepStats HeatSolver::solveStep(VecX& T, const VecX& Told, Real t, Real dt, VecX* reaction) {
  const Index n = p_.mesh.numNodes();
  const DirichletSet bc = buildDirichlet(p_, t);
  for (Index d : bc.nodes) T[d] = bc.value[d];   // the start value satisfies the BC, so increments are 0 there

  const bool full = opt_.method == NonlinearMethod::Newton;
  const VecX zero = VecX::Zero(n);
  VecX R, rhs;
  SpMat K;
  StepStats st;
  Real r0 = 0;
  for (int it = 0;; ++it) {
    asm_.assemble(T, Told, t, dt, full, R, K);
    const Real rn = freeNorm(R, bc);
    st.residualNorms.push_back(rn);
    if (it == 0) r0 = rn;
    if (opt_.verbosity >= 2) std::printf("    iteration %2d  |R_free| = %.3e\n", it, rn);
    if (rn <= opt_.relTolerance * r0 + opt_.absTolerance) {
      st.converged = true;
      break;
    }
    if (it == opt_.maxIterations || !std::isfinite(rn)) break;
    rhs = -R;
    applyDirichlet(K, rhs, bc, zero);   // rows kept: K dT = -R with dT = 0 at fixed nodes
    lin_->compute(K);
    T += lin_->solve(rhs);
    st.iterations = it + 1;
  }
  if (reaction) {
    reaction->setZero(n);
    for (Index d : bc.nodes) (*reaction)[d] = R[d];   // R = K T - F at fixed nodes: heat flowing in
  }
  return st;
}

HeatResult HeatSolver::solveSteady(const VecX* initialGuess) {
  HeatResult res;
  res.T = initialGuess ? *initialGuess : initialField();
  const VecX Told = res.T;
  const StepStats st = solveStep(res.T, Told, 0, 0, &res.reaction);
  res.steps.push_back(st);
  if (opt_.verbosity >= 1)
    std::printf("  steady: %s in %d iterations, |R_free| = %.3e\n", st.converged ? "converged" : "NOT converged",
                st.iterations, st.residualNorms.back());
  if (!st.converged) {
    std::ostringstream text;
    text << "Steady solve did not converge in " << st.iterations << " iterations (residual " << st.residualNorms.front()
      << " -> " << st.residualNorms.back() << "). Try method='picard' first or check the material data.";
    throw std::runtime_error(text.str());
  }
  return res;
}

HeatResult HeatSolver::solveTransient(const TransientOptions& opt) {
  if (!(opt.dt > 0) || !(opt.tEnd > 0)) throw std::invalid_argument("Transient solve needs dt > 0 and t_end > 0");
  for (const auto& material : p_.materials)
    if (!material.specificHeat) throw std::invalid_argument("Material '" + material.name + "' has no specific heat; it is required for transient analysis");

  HeatResult res;
  VecX T = initialField(), Told;
  VecX reaction = VecX::Zero(T.size());
  const StepStats none;
  if (opt.onStep) opt.onStep({0, 0, 0, T, reaction, none});

  const Real dtMin = opt.dtMin > 0 ? opt.dtMin : opt.dt / 1024;
  const Real eps = 1e-12 * opt.tEnd;
  Real t = 0, dt = opt.dt;
  int step = 0, easy = 0;
  while (t < opt.tEnd - eps) {
    const Real h = std::min(dt, opt.tEnd - t);
    Told = T;
    StepStats st = solveStep(T, Told, t + h, h, &reaction);
    if (!st.converged) {
      if (!opt.adaptive || h / 2 < dtMin) {
        std::ostringstream text;
        text << "Transient solve: Newton did not converge at t = " << t + h << " with dt = " << h;
        throw std::runtime_error(text.str());
      }
      T = Told;
      dt = h / 2;
      easy = 0;
      if (opt_.verbosity >= 1) std::printf("  t = %.4g: no convergence, dt -> %.3g\n", t + h, dt);
      continue;
    }
    t += h;
    ++step;
    if (opt_.verbosity >= 1) std::printf("  step %4d  t = %.5g  dt = %.3g  iterations = %d\n", step, t, h, st.iterations);
    if (dt < opt.dt && st.iterations <= 3 && ++easy >= 3) {
      dt = std::min(opt.dt, 2 * dt);
      easy = 0;
    }
    res.steps.push_back(st);
    const bool last = t >= opt.tEnd - eps;
    if (opt.onStep && (step % std::max(1, opt.outputEvery) == 0 || last)) opt.onStep({step, t, h, T, reaction, res.steps.back()});
  }
  res.T = T;
  res.reaction = reaction;
  res.time = t;
  return res;
}

}  // namespace fem3d

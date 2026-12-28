#include "linear_solver.h"

#include <Eigen/IterativeLinearSolvers>
#include <Eigen/SparseCholesky>
#include <Eigen/SparseLU>
#ifdef FEM3D_HAS_MKL
#include <Eigen/PardisoSupport>
#endif
#include <stdexcept>

namespace fem3d {
namespace {

const char* kSingularHint =
    " (the system is singular: every connected part needs a fixed temperature or a convection boundary)";

template <class S>
class DirectSolver final : public LinearSolver {
 public:
  explicit DirectSolver(std::string name) : m_name(std::move(name)) {}
  std::string name() const override { return m_name; }
  void compute(const SpMat& A) override {
    if (A.nonZeros() != m_nnz || A.rows() != m_rows) {  // symbolic analysis only when the pattern changes
      m_s.analyzePattern(A);
      m_nnz = A.nonZeros();
      m_rows = A.rows();
    }
    m_s.factorize(A);
    if (m_s.info() != Eigen::Success) throw std::runtime_error(m_name + ": factorization failed" + kSingularHint);
  }
  VecX solve(const VecX& b) override {
    VecX x = m_s.solve(b);
    if (m_s.info() != Eigen::Success || !x.allFinite()) throw std::runtime_error(m_name + ": solve failed" + kSingularHint);
    return x;
  }
 private:
  std::string m_name;
  S m_s;
  Index m_nnz = -1, m_rows = -1;
};

template <class S>
class IterativeSolver final : public LinearSolver {
 public:
  explicit IterativeSolver(std::string name) : m_name(std::move(name)) { m_s.setTolerance(1e-12); }
  std::string name() const override { return m_name; }
  void compute(const SpMat& A) override {
    m_s.compute(A);
    if (m_s.info() != Eigen::Success) throw std::runtime_error(m_name + ": preconditioner setup failed");
  }
  VecX solve(const VecX& b) override {
    VecX x = m_s.solve(b);
    if (m_s.info() != Eigen::Success || !x.allFinite())
      throw std::runtime_error(m_name + ": did not converge in " + std::to_string(m_s.iterations()) + " iterations");
    return x;
  }
 private:
  std::string m_name;
  S m_s;
};

#ifdef FEM3D_HAS_MKL
// PARDISO replaces zero pivots by small numbers instead of failing, so a singular system would give a
// plausible-looking wrong answer. The number of such pivots tells.
template <class S>
class PardisoSolver final : public LinearSolver {
 public:
  explicit PardisoSolver(std::string name) : m_name(std::move(name)) {}
  std::string name() const override { return m_name; }
  void compute(const SpMat& A) override {
    if (A.nonZeros() != m_nnz || A.rows() != m_rows) {
      m_s.analyzePattern(A);
      if (m_s.info() != Eigen::Success) throw std::runtime_error(m_name + ": analysis failed (out of memory?)");
      m_nnz = A.nonZeros();
      m_rows = A.rows();
    }
    m_s.factorize(A);
    constexpr int kPerturbedPivots = 13;   // iparm(14) in the MKL manual
    if (m_s.info() != Eigen::Success || m_s.pardisoParameterArray()[kPerturbedPivots] > 0)
      throw std::runtime_error(m_name + ": factorization failed" + kSingularHint);
  }
  VecX solve(const VecX& b) override {
    VecX x = m_s.solve(b);
    if (m_s.info() != Eigen::Success || !x.allFinite()) throw std::runtime_error(m_name + ": solve failed" + kSingularHint);
    return x;
  }
 private:
  std::string m_name;
  S m_s;
  Index m_nnz = -1, m_rows = -1;
};
#endif

}  // namespace

bool LinearSolver::hasPardiso() {
#ifdef FEM3D_HAS_MKL
  return true;
#else
  return false;
#endif
}

std::unique_ptr<LinearSolver> LinearSolver::create(LinearSolverType type) {
  switch (type) {
    case LinearSolverType::Auto:
    case LinearSolverType::SparseLU:
      return std::make_unique<DirectSolver<Eigen::SparseLU<SpMat, Eigen::COLAMDOrdering<Index>>>>("SparseLU");
    case LinearSolverType::LDLT:
      return std::make_unique<DirectSolver<Eigen::SimplicialLDLT<SpMat>>>("LDLT");
    case LinearSolverType::Pardiso:
    case LinearSolverType::PardisoLU:
#ifdef FEM3D_HAS_MKL
      return std::make_unique<PardisoSolver<Eigen::PardisoLU<SpMat>>>("PARDISO LU");
#endif
    case LinearSolverType::PardisoLDLT:
#ifdef FEM3D_HAS_MKL
      return std::make_unique<PardisoSolver<Eigen::PardisoLDLT<SpMat>>>("PARDISO LDLT");
#endif
      throw std::invalid_argument("LinearSolver: this build has no PARDISO (pip install mkl-static, then build again)");
    case LinearSolverType::BiCGSTAB:
      return std::make_unique<IterativeSolver<Eigen::BiCGSTAB<SpMat, Eigen::IncompleteLUT<Real>>>>("BiCGSTAB+ILUT");
    case LinearSolverType::CG:
      return std::make_unique<IterativeSolver<Eigen::ConjugateGradient<SpMat, Eigen::Lower | Eigen::Upper,
                                                                       Eigen::IncompleteCholesky<Real>>>>("CG+IC");
  }
  throw std::invalid_argument("LinearSolver::create: unknown type");
}

}  // namespace fem3d

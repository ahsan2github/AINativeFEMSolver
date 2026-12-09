#include "linear_solver.h"

#include <Eigen/IterativeLinearSolvers>
#include <Eigen/SparseCholesky>
#include <Eigen/SparseLU>
#include <stdexcept>

namespace fem3d {
namespace {

const char* kSingularHint =
    " (the system is singular: every connected part needs a fixed temperature or a convection boundary)";

template <class S>
class DirectSolver final : public LinearSolver {
 public:
  explicit DirectSolver(std::string name) : name_(std::move(name)) {}
  std::string name() const override { return name_; }
  void compute(const SpMat& A) override {
    if (A.nonZeros() != nnz_ || A.rows() != rows_) {   // symbolic analysis only when the pattern changes
      s_.analyzePattern(A);
      nnz_ = A.nonZeros();
      rows_ = A.rows();
    }
    s_.factorize(A);
    if (s_.info() != Eigen::Success) throw std::runtime_error(name_ + ": factorization failed" + kSingularHint);
  }
  VecX solve(const VecX& b) override {
    VecX x = s_.solve(b);
    if (s_.info() != Eigen::Success || !x.allFinite()) throw std::runtime_error(name_ + ": solve failed" + kSingularHint);
    return x;
  }
 private:
  std::string name_;
  S s_;
  Index nnz_ = -1, rows_ = -1;
};

template <class S>
class IterativeSolver final : public LinearSolver {
 public:
  explicit IterativeSolver(std::string name) : name_(std::move(name)) { s_.setTolerance(1e-12); }
  std::string name() const override { return name_; }
  void compute(const SpMat& A) override {
    s_.compute(A);
    if (s_.info() != Eigen::Success) throw std::runtime_error(name_ + ": preconditioner setup failed");
  }
  VecX solve(const VecX& b) override {
    VecX x = s_.solve(b);
    if (s_.info() != Eigen::Success || !x.allFinite())
      throw std::runtime_error(name_ + ": did not converge in " + std::to_string(s_.iterations()) + " iterations");
    return x;
  }
 private:
  std::string name_;
  S s_;
};

}  // namespace

std::unique_ptr<LinearSolver> LinearSolver::create(LinearSolverType type) {
  switch (type) {
    case LinearSolverType::Auto:
    case LinearSolverType::SparseLU:
      return std::make_unique<DirectSolver<Eigen::SparseLU<SpMat, Eigen::COLAMDOrdering<Index>>>>("SparseLU");
    case LinearSolverType::LDLT:
      return std::make_unique<DirectSolver<Eigen::SimplicialLDLT<SpMat>>>("LDLT");
    case LinearSolverType::BiCGSTAB:
      return std::make_unique<IterativeSolver<Eigen::BiCGSTAB<SpMat, Eigen::IncompleteLUT<Real>>>>("BiCGSTAB+ILUT");
    case LinearSolverType::CG:
      return std::make_unique<IterativeSolver<Eigen::ConjugateGradient<SpMat, Eigen::Lower | Eigen::Upper,
                                                                       Eigen::IncompleteCholesky<Real>>>>("CG+IC");
  }
  throw std::invalid_argument("LinearSolver::create: unknown type");
}

}  // namespace fem3d

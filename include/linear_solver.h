#pragma once
// Sparse linear solvers behind one interface. The symbolic analysis is done once and reused,
// because the sparsity pattern never changes (rows are kept for Dirichlet conditions).
#include <memory>
#include <string>

#include "types.h"

namespace fem3d {

enum class LinearSolverType {
  Auto,       // LDLT for symmetric (Picard) systems, SparseLU for Newton
  SparseLU,   // direct, general
  LDLT,       // direct, symmetric only
  BiCGSTAB,   // iterative, general, ILUT preconditioner
  CG          // iterative, symmetric positive definite, incomplete Cholesky
};

class LinearSolver {
 public:
  virtual ~LinearSolver() = default;
  virtual std::string name() const = 0;
  virtual void compute(const SpMat& A) = 0;   // analyze (first call) + factorize
  virtual VecX solve(const VecX& b) = 0;      // throws std::runtime_error on failure
  static std::unique_ptr<LinearSolver> create(LinearSolverType type);
};

}  // namespace fem3d

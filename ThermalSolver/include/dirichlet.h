#pragma once
// Essential (Dirichlet) conditions imposed WITHOUT deleting rows (booklet Section 9):
//   1. lift known columns to the right-hand side,  2. zero rows and columns,
//   3. put a scaled 1 on the diagonal and the prescribed value in the right-hand side.
// The system keeps its size, numbering, symmetry and sparsity pattern.
#include <vector>

#include "problem.h"

namespace fem3d {

struct DirichletSet {
  std::vector<char> m_fixed;   // per node
  std::vector<Index> m_nodes;  // fixed nodes, sorted
  VecX m_value;                // prescribed value at fixed nodes (0 elsewhere)
};

DirichletSet buildDirichlet(const Problem& problem, Real t);

// Modify K and rhs in place so that x_d = prescribed[d] for every fixed node d.
void applyDirichlet(SpMat& K, VecX& rhs, const DirichletSet& bc, const VecX& prescribed);

}  // namespace fem3d

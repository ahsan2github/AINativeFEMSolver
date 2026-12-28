#include "dirichlet.h"

namespace fem3d {

DirichletSet buildDirichlet(const Problem& problem, Real t) {
  const Mesh& mesh = problem.m_mesh;
  DirichletSet bc;
  bc.m_fixed.assign(mesh.numNodes(), 0);
  bc.m_value = VecX::Zero(mesh.numNodes());
  // Later conditions override earlier ones at shared nodes.
  for (const DirichletCondition& condition : problem.m_dirichlet)
    for (Index i : mesh.faceSetNodes(condition.m_faceSet)) {
      bc.m_fixed[i] = 1;
      bc.m_value[i] = condition.m_value(mesh.m_nodes[i], t);
    }
  for (Index i = 0; i < mesh.numNodes(); ++i)
    if (bc.m_fixed[i]) bc.m_nodes.push_back(i);
  return bc;
}

void applyDirichlet(SpMat& K, VecX& rhs, const DirichletSet& bc, const VecX& prescribed) {
  if (bc.m_nodes.empty()) return;
  const std::vector<char>& fixed = bc.m_fixed;
  VecX diag = VecX::Zero(K.rows());
  for (Index j = 0; j < K.outerSize(); ++j)
    for (SpMat::InnerIterator it(K, j); it; ++it) {
      const Index i = it.row();
      if (i == j && fixed[j]) diag[j] = it.value();
      if (fixed[j] && !fixed[i]) rhs[i] -= it.value() * prescribed[j];   // 1. lift known column
      if (fixed[i] || fixed[j]) it.valueRef() = 0;                         // 2. zero row and column
    }
  for (Index d : bc.m_nodes) {                                             // 3. scaled identity row
    const Real alpha = diag[d] > 0 ? diag[d] : 1.0;
    K.coeffRef(d, d) = alpha;
    rhs[d] = alpha * prescribed[d];
  }
}

}  // namespace fem3d

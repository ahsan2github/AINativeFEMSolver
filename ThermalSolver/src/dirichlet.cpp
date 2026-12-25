#include "dirichlet.h"

namespace fem3d {

DirichletSet buildDirichlet(const Problem& problem, Real t) {
  const Mesh& mesh = problem.mesh;
  DirichletSet bc;
  bc.fixed.assign(mesh.numNodes(), 0);
  bc.value = VecX::Zero(mesh.numNodes());
  // Later conditions override earlier ones at shared nodes.
  for (const DirichletCondition& condition : problem.dirichlet)
    for (Index i : mesh.faceSetNodes(condition.faceSet)) {
      bc.fixed[i] = 1;
      bc.value[i] = condition.value(mesh.nodes[i], t);
    }
  for (Index i = 0; i < mesh.numNodes(); ++i)
    if (bc.fixed[i]) bc.nodes.push_back(i);
  return bc;
}

void applyDirichlet(SpMat& K, VecX& rhs, const DirichletSet& bc, const VecX& prescribed) {
  if (bc.nodes.empty()) return;
  const std::vector<char>& fixed = bc.fixed;
  VecX diag = VecX::Zero(K.rows());
  for (Index j = 0; j < K.outerSize(); ++j)
    for (SpMat::InnerIterator it(K, j); it; ++it) {
      const Index i = it.row();
      if (i == j && fixed[j]) diag[j] = it.value();
      if (fixed[j] && !fixed[i]) rhs[i] -= it.value() * prescribed[j];   // 1. lift known column
      if (fixed[i] || fixed[j]) it.valueRef() = 0;                         // 2. zero row and column
    }
  for (Index d : bc.nodes) {                                               // 3. scaled identity row
    const Real alpha = diag[d] > 0 ? diag[d] : 1.0;
    K.coeffRef(d, d) = alpha;
    rhs[d] = alpha * prescribed[d];
  }
}

}  // namespace fem3d

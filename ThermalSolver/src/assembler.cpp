#include "assembler.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace fem3d {

Assembler::Assembler(const Problem& problem) : p_(problem) {
  p_.validate();
  const Mesh& mesh = p_.mesh;
  const Index n = mesh.numNodes();

  // Shape functions at the volume quadrature points: identical for every element of one type.
  for (const Element* el : mesh.types()) {
    const QuadRule& rule = el->volumeRule();
    ShapeTable table;
    table.N.resize(rule.size());
    table.dN.resize(rule.size());
    for (int g = 0; g < rule.size(); ++g) el->shape(rule.points[g], table.N[g], table.dN[g]);
    tables_.push_back(std::move(table));
  }

  // Element matrices differ in size, so each element has its own start in the scatter map.
  scatterOffset_.assign(static_cast<size_t>(mesh.numElems()) + 1, 0);
  for (Index e = 0; e < mesh.numElems(); ++e)
    scatterOffset_[e + 1] = scatterOffset_[e] + static_cast<size_t>(mesh.nen(e)) * mesh.nen(e);

  // Sparsity pattern: every pair of nodes sharing an element. Explicit zeros are kept.
  std::vector<Eigen::Triplet<Real, Index>> trip;
  trip.reserve(scatterOffset_.back());
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Index* nodes = mesh.elemNodes(e);
    const int nen = mesh.nen(e);
    for (int b = 0; b < nen; ++b)
      for (int a = 0; a < nen; ++a) trip.emplace_back(nodes[a], nodes[b], 0.0);
  }
  pattern_.resize(n, n);
  pattern_.setFromTriplets(trip.begin(), trip.end());
  pattern_.makeCompressed();

  // Scatter map: position of element entry (a, b) in the value array of the global matrix.
  scatter_.resize(scatterOffset_.back());
  const Index* outer = pattern_.outerIndexPtr();
  const Index* inner = pattern_.innerIndexPtr();
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Index* nodes = mesh.elemNodes(e);
    const int nen = mesh.nen(e);
    for (int b = 0; b < nen; ++b) {
      const Index* first = inner + outer[nodes[b]];
      const Index* last = inner + outer[nodes[b] + 1];
      for (int a = 0; a < nen; ++a)
        scatter_[scatterOffset_[e] + b * nen + a] =
            static_cast<Index>(std::lower_bound(first, last, nodes[a]) - inner);
    }
  }

  for (const BoundaryCondition& bc : p_.boundary)
    for (const Face& face : mesh.faceSet(bc.faceSet)) faces_.push_back({face, bc.kernel.get()});
}

void Assembler::assemble(const VecX& T, const VecX& Told, Real t, Real dt, bool fullTangent, VecX& R,
                         SpMat& K) const {
  run(T, Told, t, dt, fullTangent, R, &K);
}

void Assembler::residual(const VecX& T, const VecX& Told, Real t, Real dt, VecX& R) const {
  run(T, Told, t, dt, true, R, nullptr);
}

void Assembler::run(const VecX& T, const VecX& Told, Real t, Real dt, bool fullTangent, VecX& R,
                    SpMat* K) const {
  const Mesh& mesh = p_.mesh;
  const Index n = mesh.numNodes();
  const bool transient = dt > 0;
  if (T.size() != n || Told.size() != n) throw std::invalid_argument("Assembler: temperature vector has the wrong size");

  R.setZero(n);
  Real* vals = nullptr;
  if (K) {
    if (K->rows() != n || K->nonZeros() != pattern_.nonZeros()) *K = pattern_;
    std::fill(K->valuePtr(), K->valuePtr() + K->nonZeros(), 0.0);
    vals = K->valuePtr();
  }

  // Work arrays are resized per element without heap allocation (bounded by kMaxNen).
  ElemCoords Xe;
  ElemVec Te, TeOld, Re;
  ElemMat Ke;
  QpData qp;
  qp.t = t;
  qp.dt = dt;
  qp.fullTangent = fullTangent;
  qp.Te = &Te;
  qp.TeOld = &TeOld;

  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Index* nodes = mesh.elemNodes(e);
    const int nen = mesh.nen(e);
    const QuadRule& rule = mesh.elem(e).volumeRule();
    const ShapeTable& table = tables_[mesh.typeIndex(e)];
    mesh.elementCoords(e, Xe);
    Te.resize(nen);
    TeOld.resize(nen);
    for (int a = 0; a < nen; ++a) {
      Te[a] = T[nodes[a]];
      TeOld[a] = Told[nodes[a]];
    }
    Re.setZero(nen);
    Ke.setZero(nen, nen);
    const Material& mat = p_.materials[mesh.material[e]];
    if (transient && !mat.specificHeat)
      throw std::invalid_argument("Material '" + mat.name + "' has no specific heat; it is required for transient analysis");
    qp.elem = e;
    qp.nen = nen;
    qp.mat = &mat;

    for (int g = 0; g < rule.size(); ++g) {
      const ElemVec& N = table.N[g];
      const ShapeGrad& dN = table.dN[g];
      const Mat3 J = dN.transpose() * Xe;   // J(i, j) = dx_j / dxi_i
      const Real detJ = J.determinant();
      if (!(detJ > 0)) throw std::runtime_error("Element " + std::to_string(e) + " (" + mesh.elem(e).name() + ") has a non-positive Jacobian determinant");
      qp.B.noalias() = dN * J.inverse().transpose();   // row a = grad N_a = J^-1 dN_a/dxi
      qp.N = N;
      qp.JxW = detJ * rule.weights[g];
      qp.x = Xe.transpose() * N;
      qp.T = N.dot(Te);
      qp.Told = N.dot(TeOld);
      qp.gradT = qp.B.transpose() * Te;
      qp.k = mat.conductivity->value(qp.T);
      qp.dkdT = mat.conductivity->deriv(qp.T);
      if (transient) {
        qp.rhoC = mat.density * mat.specificHeat->value(qp.T);
        qp.rhoDcdT = mat.density * mat.specificHeat->deriv(qp.T);
      }
      for (const auto& kern : p_.kernels) {
        if (kern->transientOnly() && !transient) continue;
        kern->add(qp, Re, Ke);
      }
    }

    for (int a = 0; a < nen; ++a) R[nodes[a]] += Re[a];
    if (vals) {
      const Index* slots = scatter_.data() + scatterOffset_[e];
      for (int b = 0; b < nen; ++b)
        for (int a = 0; a < nen; ++a) vals[slots[b * nen + a]] += Ke(a, b);
    }
  }

  // Boundary faces.
  ElemVec Nf, Tf, Rf;
  FaceGrad dNf;
  ElemMat Kf;
  FaceQpData fq;
  fq.t = t;
  fq.fullTangent = fullTangent;
  for (const BoundaryFace& bf : faces_) {
    const Face& face = bf.face;
    const Element& el = mesh.elem(face.elem);
    const int nen = mesh.nen(face.elem);
    const Index* nodes = mesh.elemNodes(face.elem);
    const std::vector<int>& fn = el.faceNodes(face.local);
    const int nfn = static_cast<int>(fn.size());
    Tf.resize(nfn);
    for (int a = 0; a < nfn; ++a) Tf[a] = T[nodes[fn[a]]];
    Rf.setZero(nfn);
    Kf.setZero(nfn, nfn);
    fq.elem = face.elem;
    fq.nfn = nfn;
    const QuadRule& fr = el.faceRule(face.local);
    for (int g = 0; g < fr.size(); ++g) {
      el.faceShape(face.local, fr.points[g].head<2>(), Nf, dNf);
      Vec3 ds = Vec3::Zero(), dtv = Vec3::Zero(), x = Vec3::Zero();
      for (int a = 0; a < nfn; ++a) {
        const Vec3& X = mesh.nodes[nodes[fn[a]]];
        ds += dNf(a, 0) * X;
        dtv += dNf(a, 1) * X;
        x += Nf[a] * X;
      }
      const Vec3 cr = ds.cross(dtv);
      const Real jac = cr.norm();
      fq.N = Nf;
      fq.JxW = jac * fr.weights[g];
      fq.x = x;
      fq.normal = cr / jac;
      fq.T = Nf.dot(Tf);
      bf.kernel->add(fq, Rf, Kf);
    }
    for (int a = 0; a < nfn; ++a) R[nodes[fn[a]]] += Rf[a];
    if (vals) {
      const Index* slots = scatter_.data() + scatterOffset_[face.elem];
      for (int b = 0; b < nfn; ++b)
        for (int a = 0; a < nfn; ++a) vals[slots[fn[b] * nen + fn[a]]] += Kf(a, b);
    }
  }
}

}  // namespace fem3d

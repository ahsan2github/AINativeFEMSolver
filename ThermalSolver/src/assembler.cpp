#include "assembler.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace fem3d {

Assembler::Assembler(const Problem& problem) : p_(problem) {
  p_.validate();
  const Mesh& m = p_.mesh;
  const Index n = m.numNodes();

  // Shape functions at the volume quadrature points: identical for every element of one type.
  for (const Element* el : m.types()) {
    const QuadRule& rule = el->volumeRule();
    ShapeTable table;
    table.N.resize(rule.size());
    table.dN.resize(rule.size());
    for (int g = 0; g < rule.size(); ++g) el->shape(rule.points[g], table.N[g], table.dN[g]);
    tables_.push_back(std::move(table));
  }

  // Element matrices differ in size, so each element has its own start in the scatter map.
  scatterOffset_.assign(static_cast<size_t>(m.numElems()) + 1, 0);
  for (Index e = 0; e < m.numElems(); ++e)
    scatterOffset_[e + 1] = scatterOffset_[e] + static_cast<size_t>(m.nen(e)) * m.nen(e);

  // Sparsity pattern: every pair of nodes sharing an element. Explicit zeros are kept.
  std::vector<Eigen::Triplet<Real, Index>> trip;
  trip.reserve(scatterOffset_.back());
  for (Index e = 0; e < m.numElems(); ++e) {
    const Index* c = m.elemNodes(e);
    const int nen = m.nen(e);
    for (int b = 0; b < nen; ++b)
      for (int a = 0; a < nen; ++a) trip.emplace_back(c[a], c[b], 0.0);
  }
  pattern_.resize(n, n);
  pattern_.setFromTriplets(trip.begin(), trip.end());
  pattern_.makeCompressed();

  // Scatter map: position of element entry (a, b) in the value array of the global matrix.
  scatter_.resize(scatterOffset_.back());
  const Index* outer = pattern_.outerIndexPtr();
  const Index* inner = pattern_.innerIndexPtr();
  for (Index e = 0; e < m.numElems(); ++e) {
    const Index* c = m.elemNodes(e);
    const int nen = m.nen(e);
    for (int b = 0; b < nen; ++b) {
      const Index* first = inner + outer[c[b]];
      const Index* last = inner + outer[c[b] + 1];
      for (int a = 0; a < nen; ++a)
        scatter_[scatterOffset_[e] + b * nen + a] =
            static_cast<Index>(std::lower_bound(first, last, c[a]) - inner);
    }
  }

  for (const BoundaryCondition& bc : p_.boundary)
    for (const Face& f : m.faceSet(bc.faceSet)) faces_.push_back({f, bc.kernel.get()});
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
  const Mesh& m = p_.mesh;
  const Index n = m.numNodes();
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
  QpData q;
  q.t = t;
  q.dt = dt;
  q.fullTangent = fullTangent;
  q.Te = &Te;
  q.TeOld = &TeOld;

  for (Index e = 0; e < m.numElems(); ++e) {
    const Index* c = m.elemNodes(e);
    const int nen = m.nen(e);
    const QuadRule& rule = m.elem(e).volumeRule();
    const ShapeTable& table = tables_[m.typeIndex(e)];
    m.elementCoords(e, Xe);
    Te.resize(nen);
    TeOld.resize(nen);
    for (int a = 0; a < nen; ++a) {
      Te[a] = T[c[a]];
      TeOld[a] = Told[c[a]];
    }
    Re.setZero(nen);
    Ke.setZero(nen, nen);
    const Material& mat = p_.materials[m.material[e]];
    if (transient && !mat.specificHeat)
      throw std::invalid_argument("Material '" + mat.name + "' has no specific heat; it is required for transient analysis");
    q.elem = e;
    q.nen = nen;
    q.mat = &mat;

    for (int g = 0; g < rule.size(); ++g) {
      const ElemVec& N = table.N[g];
      const ShapeGrad& dN = table.dN[g];
      const Mat3 J = dN.transpose() * Xe;   // J(i, j) = dx_j / dxi_i
      const Real detJ = J.determinant();
      if (!(detJ > 0)) throw std::runtime_error("Element " + std::to_string(e) + " (" + m.elem(e).name() + ") has a non-positive Jacobian determinant");
      q.B.noalias() = dN * J.inverse().transpose();   // row a = grad N_a = J^-1 dN_a/dxi
      q.N = N;
      q.JxW = detJ * rule.weights[g];
      q.x = Xe.transpose() * N;
      q.T = N.dot(Te);
      q.Told = N.dot(TeOld);
      q.gradT = q.B.transpose() * Te;
      q.k = mat.conductivity->value(q.T);
      q.dkdT = mat.conductivity->deriv(q.T);
      if (transient) {
        q.rhoC = mat.density * mat.specificHeat->value(q.T);
        q.rhoDcdT = mat.density * mat.specificHeat->deriv(q.T);
      }
      for (const auto& kern : p_.kernels) {
        if (kern->transientOnly() && !transient) continue;
        kern->add(q, Re, Ke);
      }
    }

    for (int a = 0; a < nen; ++a) R[c[a]] += Re[a];
    if (vals) {
      const Index* s = scatter_.data() + scatterOffset_[e];
      for (int b = 0; b < nen; ++b)
        for (int a = 0; a < nen; ++a) vals[s[b * nen + a]] += Ke(a, b);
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
    const Face& f = bf.face;
    const Element& el = m.elem(f.elem);
    const int nen = m.nen(f.elem);
    const Index* c = m.elemNodes(f.elem);
    const std::vector<int>& fn = el.faceNodes(f.local);
    const int nfn = static_cast<int>(fn.size());
    Tf.resize(nfn);
    for (int a = 0; a < nfn; ++a) Tf[a] = T[c[fn[a]]];
    Rf.setZero(nfn);
    Kf.setZero(nfn, nfn);
    fq.elem = f.elem;
    fq.nfn = nfn;
    const QuadRule& fr = el.faceRule(f.local);
    for (int g = 0; g < fr.size(); ++g) {
      el.faceShape(f.local, fr.points[g].head<2>(), Nf, dNf);
      Vec3 ds = Vec3::Zero(), dtv = Vec3::Zero(), x = Vec3::Zero();
      for (int a = 0; a < nfn; ++a) {
        const Vec3& X = m.nodes[c[fn[a]]];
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
    for (int a = 0; a < nfn; ++a) R[c[fn[a]]] += Rf[a];
    if (vals) {
      const Index* s = scatter_.data() + scatterOffset_[f.elem];
      for (int b = 0; b < nfn; ++b)
        for (int a = 0; a < nfn; ++a) vals[s[fn[b] * nen + fn[a]]] += Kf(a, b);
    }
  }
}

}  // namespace fem3d

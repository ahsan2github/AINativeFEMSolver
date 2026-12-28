#include "assembler.h"

#include <algorithm>
#include <stdexcept>
#include <string>

namespace fem3d {

Assembler::Assembler(const Problem& problem) : m_p(problem) {
  m_p.validate();
  const Mesh& mesh = m_p.m_mesh;
  const Index n = mesh.numNodes();

  // Shape functions at the volume quadrature points: identical for every element of one type.
  for (const Element* el : mesh.types()) {
    const QuadRule& rule = el->volumeRule();
    ShapeTable table;
    table.m_N.resize(rule.size());
    table.m_dN.resize(rule.size());
    for (int g = 0; g < rule.size(); ++g) el->shape(rule.m_points[g], table.m_N[g], table.m_dN[g]);
    m_tables.push_back(std::move(table));
  }

  // Element matrices differ in size, so each element has its own start in the scatter map.
  m_scatterOffset.assign(static_cast<size_t>(mesh.numElems()) + 1, 0);
  for (Index e = 0; e < mesh.numElems(); ++e)
    m_scatterOffset[e + 1] = m_scatterOffset[e] + static_cast<size_t>(mesh.nen(e)) * mesh.nen(e);

  // Sparsity pattern: every pair of nodes sharing an element. Explicit zeros are kept.
  std::vector<Eigen::Triplet<Real, Index>> trip;
  trip.reserve(m_scatterOffset.back());
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Index* nodes = mesh.elemNodes(e);
    const int nen = mesh.nen(e);
    for (int b = 0; b < nen; ++b)
      for (int a = 0; a < nen; ++a) trip.emplace_back(nodes[a], nodes[b], 0.0);
  }
  m_pattern.resize(n, n);
  m_pattern.setFromTriplets(trip.begin(), trip.end());
  m_pattern.makeCompressed();

  // Scatter map: position of element entry (a, b) in the value array of the global matrix.
  m_scatter.resize(m_scatterOffset.back());
  const Index* outer = m_pattern.outerIndexPtr();
  const Index* inner = m_pattern.innerIndexPtr();
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Index* nodes = mesh.elemNodes(e);
    const int nen = mesh.nen(e);
    for (int b = 0; b < nen; ++b) {
      const Index* first = inner + outer[nodes[b]];
      const Index* last = inner + outer[nodes[b] + 1];
      for (int a = 0; a < nen; ++a)
        m_scatter[m_scatterOffset[e] + b * nen + a] =
            static_cast<Index>(std::lower_bound(first, last, nodes[a]) - inner);
    }
  }

  for (const BoundaryCondition& bc : m_p.m_boundary)
    for (const Face& face : mesh.faceSet(bc.m_faceSet)) m_faces.push_back({face, bc.m_kernel.get()});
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
  const Mesh& mesh = m_p.m_mesh;
  const Index n = mesh.numNodes();
  const bool transient = dt > 0;
  if (T.size() != n || Told.size() != n) throw std::invalid_argument("Assembler: temperature vector has the wrong size");

  R.setZero(n);
  Real* vals = nullptr;
  if (K) {
    if (K->rows() != n || K->nonZeros() != m_pattern.nonZeros()) *K = m_pattern;
    std::fill(K->valuePtr(), K->valuePtr() + K->nonZeros(), 0.0);
    vals = K->valuePtr();
  }

  // Work arrays are resized per element without heap allocation (bounded by kMaxNen).
  ElemCoords Xe;
  ElemVec Te, TeOld, Re;
  ElemMat Ke;
  QpData qp;
  qp.m_t = t;
  qp.m_dt = dt;
  qp.m_fullTangent = fullTangent;
  qp.m_Te = &Te;
  qp.m_TeOld = &TeOld;

  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Index* nodes = mesh.elemNodes(e);
    const int nen = mesh.nen(e);
    const QuadRule& rule = mesh.elem(e).volumeRule();
    const ShapeTable& table = m_tables[mesh.typeIndex(e)];
    mesh.elementCoords(e, Xe);
    Te.resize(nen);
    TeOld.resize(nen);
    for (int a = 0; a < nen; ++a) {
      Te[a] = T[nodes[a]];
      TeOld[a] = Told[nodes[a]];
    }
    Re.setZero(nen);
    Ke.setZero(nen, nen);
    const Material& mat = m_p.m_materials[mesh.m_material[e]];
    if (transient && !mat.m_specificHeat)
      throw std::invalid_argument("Material '" + mat.m_name + "' has no specific heat; it is required for transient analysis");
    qp.m_elem = e;
    qp.m_nen = nen;
    qp.m_mat = &mat;

    for (int g = 0; g < rule.size(); ++g) {
      const ElemVec& N = table.m_N[g];
      const ShapeGrad& dN = table.m_dN[g];
      const Mat3 J = dN.transpose() * Xe;   // J(i, j) = dx_j / dxi_i
      const Real detJ = J.determinant();
      if (!(detJ > 0)) throw std::runtime_error("Element " + std::to_string(e) + " (" + mesh.elem(e).name() + ") has a non-positive Jacobian determinant");
      qp.m_B.noalias() = dN * J.inverse().transpose();  // row a = grad N_a = J^-1 dN_a/dxi
      qp.m_N = N;
      qp.m_JxW = detJ * rule.m_weights[g];
      qp.m_x = Xe.transpose() * N;
      qp.m_T = N.dot(Te);
      qp.m_Told = N.dot(TeOld);
      qp.m_gradT = qp.m_B.transpose() * Te;
      qp.m_k = mat.m_conductivity->value(qp.m_T);
      qp.m_dkdT = mat.m_conductivity->deriv(qp.m_T);
      if (transient) {
        qp.m_rhoC = mat.m_density * mat.m_specificHeat->value(qp.m_T);
        qp.m_rhoDcdT = mat.m_density * mat.m_specificHeat->deriv(qp.m_T);
      }
      for (const auto& kern : m_p.m_kernels) {
        if (kern->transientOnly() && !transient) continue;
        kern->add(qp, Re, Ke);
      }
    }

    for (int a = 0; a < nen; ++a) R[nodes[a]] += Re[a];
    if (vals) {
      const Index* slots = m_scatter.data() + m_scatterOffset[e];
      for (int b = 0; b < nen; ++b)
        for (int a = 0; a < nen; ++a) vals[slots[b * nen + a]] += Ke(a, b);
    }
  }

  // Boundary faces.
  ElemVec Nf, Tf, Rf;
  FaceGrad dNf;
  ElemMat Kf;
  FaceQpData fq;
  fq.m_t = t;
  fq.m_fullTangent = fullTangent;
  for (const BoundaryFace& bf : m_faces) {
    const Face& face = bf.m_face;
    const Element& el = mesh.elem(face.m_elem);
    const int nen = mesh.nen(face.m_elem);
    const Index* nodes = mesh.elemNodes(face.m_elem);
    const std::vector<int>& fn = el.faceNodes(face.m_local);
    const int nfn = static_cast<int>(fn.size());
    Tf.resize(nfn);
    for (int a = 0; a < nfn; ++a) Tf[a] = T[nodes[fn[a]]];
    Rf.setZero(nfn);
    Kf.setZero(nfn, nfn);
    fq.m_elem = face.m_elem;
    fq.m_nfn = nfn;
    const QuadRule& fr = el.faceRule(face.m_local);
    for (int g = 0; g < fr.size(); ++g) {
      el.faceShape(face.m_local, fr.m_points[g].head<2>(), Nf, dNf);
      Vec3 ds = Vec3::Zero(), dtv = Vec3::Zero(), x = Vec3::Zero();
      for (int a = 0; a < nfn; ++a) {
        const Vec3& X = mesh.m_nodes[nodes[fn[a]]];
        ds += dNf(a, 0) * X;
        dtv += dNf(a, 1) * X;
        x += Nf[a] * X;
      }
      const Vec3 cr = ds.cross(dtv);
      const Real jac = cr.norm();
      fq.m_N = Nf;
      fq.m_JxW = jac * fr.m_weights[g];
      fq.m_x = x;
      fq.m_normal = cr / jac;
      fq.m_T = Nf.dot(Tf);
      bf.m_kernel->add(fq, Rf, Kf);
    }
    for (int a = 0; a < nfn; ++a) R[nodes[fn[a]]] += Rf[a];
    if (vals) {
      const Index* slots = m_scatter.data() + m_scatterOffset[face.m_elem];
      for (int b = 0; b < nfn; ++b)
        for (int a = 0; a < nfn; ++a) vals[slots[fn[b] * nen + fn[a]]] += Kf(a, b);
    }
  }
}

}  // namespace fem3d

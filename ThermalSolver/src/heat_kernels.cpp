#include "heat_kernels.h"

namespace fem3d {

void DiffusionKernel::add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const {
  // B is nen x 3 with row a = grad N_a.
  const ElemVec BgT = qp.m_B * qp.m_gradT;  // grad N_a . grad T
  Re.noalias() += (qp.m_k * qp.m_JxW) * BgT;
  Ke.noalias() += (qp.m_k * qp.m_JxW) * (qp.m_B * qp.m_B.transpose());
  if (qp.m_fullTangent && qp.m_dkdT != 0)  // conductivity changes with T: non-symmetric term
    Ke.noalias() += (qp.m_dkdT * qp.m_JxW) * (BgT * qp.m_N.transpose());
}

void SourceKernel::add(const QpData& qp, ElemVec& Re, ElemMat&) const {
  if (!m_mask.empty() && !m_mask[qp.m_elem]) return;
  Re.noalias() -= (m_Q(qp.m_x, qp.m_t) * qp.m_JxW) * qp.m_N;
}

void CapacityKernel::add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const {
  const Real s = qp.m_JxW / qp.m_dt;
  if (!m_lumped) {
    // consistent: R_a = N_a rho c(T) (T - Told)/dt
    Re.noalias() += (qp.m_rhoC * (qp.m_T - qp.m_Told) * s) * qp.m_N;
    Real d = qp.m_rhoC;
    if (qp.m_fullTangent) d += qp.m_rhoDcdT * (qp.m_T - qp.m_Told);
    Ke.noalias() += (d * s) * (qp.m_N * qp.m_N.transpose());
  } else {
    // lumped: R_a = N_a rho c(T) (T_a - Told_a)/dt  (row-sum of the consistent matrix)
    const ElemVec dTe = *qp.m_Te - *qp.m_TeOld;
    for (int a = 0; a < qp.m_nen; ++a) {
      Re[a] += qp.m_rhoC * qp.m_N[a] * dTe[a] * s;
      Ke(a, a) += qp.m_rhoC * qp.m_N[a] * s;
      if (qp.m_fullTangent && qp.m_rhoDcdT != 0)
        Ke.row(a).noalias() += (qp.m_rhoDcdT * qp.m_N[a] * dTe[a] * s) * qp.m_N.transpose();
    }
  }
}

}  // namespace fem3d

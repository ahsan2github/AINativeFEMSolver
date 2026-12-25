#include "heat_kernels.h"

namespace fem3d {

void DiffusionKernel::add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const {
  // B is nen x 3 with row a = grad N_a.
  const ElemVec BgT = qp.B * qp.gradT;   // grad N_a . grad T
  Re.noalias() += (qp.k * qp.JxW) * BgT;
  Ke.noalias() += (qp.k * qp.JxW) * (qp.B * qp.B.transpose());
  if (qp.fullTangent && qp.dkdT != 0)    // conductivity changes with T: non-symmetric term
    Ke.noalias() += (qp.dkdT * qp.JxW) * (BgT * qp.N.transpose());
}

void SourceKernel::add(const QpData& qp, ElemVec& Re, ElemMat&) const {
  if (!mask_.empty() && !mask_[qp.elem]) return;
  Re.noalias() -= (Q_(qp.x, qp.t) * qp.JxW) * qp.N;
}

void CapacityKernel::add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const {
  const Real s = qp.JxW / qp.dt;
  if (!lumped_) {
    // consistent: R_a = N_a rho c(T) (T - Told)/dt
    Re.noalias() += (qp.rhoC * (qp.T - qp.Told) * s) * qp.N;
    Real d = qp.rhoC;
    if (qp.fullTangent) d += qp.rhoDcdT * (qp.T - qp.Told);
    Ke.noalias() += (d * s) * (qp.N * qp.N.transpose());
  } else {
    // lumped: R_a = N_a rho c(T) (T_a - Told_a)/dt  (row-sum of the consistent matrix)
    const ElemVec dTe = *qp.Te - *qp.TeOld;
    for (int a = 0; a < qp.nen; ++a) {
      Re[a] += qp.rhoC * qp.N[a] * dTe[a] * s;
      Ke(a, a) += qp.rhoC * qp.N[a] * s;
      if (qp.fullTangent && qp.rhoDcdT != 0)
        Ke.row(a).noalias() += (qp.rhoDcdT * qp.N[a] * dTe[a] * s) * qp.N.transpose();
    }
  }
}

}  // namespace fem3d

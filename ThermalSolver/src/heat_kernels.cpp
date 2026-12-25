#include "heat_kernels.h"

namespace fem3d {

void DiffusionKernel::add(const QpData& q, ElemVec& Re, ElemMat& Ke) const {
  // B is nen x 3 with row a = grad N_a.
  const ElemVec BgT = q.B * q.gradT;   // grad N_a . grad T
  Re.noalias() += (q.k * q.JxW) * BgT;
  Ke.noalias() += (q.k * q.JxW) * (q.B * q.B.transpose());
  if (q.fullTangent && q.dkdT != 0)    // conductivity changes with T: non-symmetric term
    Ke.noalias() += (q.dkdT * q.JxW) * (BgT * q.N.transpose());
}

void SourceKernel::add(const QpData& q, ElemVec& Re, ElemMat&) const {
  if (!mask_.empty() && !mask_[q.elem]) return;
  Re.noalias() -= (Q_(q.x, q.t) * q.JxW) * q.N;
}

void CapacityKernel::add(const QpData& q, ElemVec& Re, ElemMat& Ke) const {
  const Real s = q.JxW / q.dt;
  if (!lumped_) {
    // consistent: R_a = N_a rho c(T) (T - Told)/dt
    Re.noalias() += (q.rhoC * (q.T - q.Told) * s) * q.N;
    Real d = q.rhoC;
    if (q.fullTangent) d += q.rhoDcdT * (q.T - q.Told);
    Ke.noalias() += (d * s) * (q.N * q.N.transpose());
  } else {
    // lumped: R_a = N_a rho c(T) (T_a - Told_a)/dt  (row-sum of the consistent matrix)
    const ElemVec dTe = *q.Te - *q.TeOld;
    for (int a = 0; a < q.nen; ++a) {
      Re[a] += q.rhoC * q.N[a] * dTe[a] * s;
      Ke(a, a) += q.rhoC * q.N[a] * s;
      if (q.fullTangent && q.rhoDcdT != 0)
        Ke.row(a).noalias() += (q.rhoDcdT * q.N[a] * dTe[a] * s) * q.N.transpose();
    }
  }
}

}  // namespace fem3d

#include "boundary_kernels.h"

#include <sstream>

namespace fem3d {

void FluxBC::add(const FaceQpData& q, ElemVec& Re, ElemMat&) const {
  Re.noalias() -= (q_(q.x, q.t) * q.JxW) * q.N;
}

void ConvectionBC::add(const FaceQpData& q, ElemVec& Re, ElemMat& Ke) const {
  Re.noalias() += (h_ * (q.T - Tinf_) * q.JxW) * q.N;
  Ke.noalias() += (h_ * q.JxW) * (q.N * q.N.transpose());
}

std::string ConvectionBC::describe() const {
  std::ostringstream s;
  s << "convection h = " << h_ << " W/(m^2 K) to T_inf = " << Tinf_ << " K";
  return s.str();
}

}  // namespace fem3d

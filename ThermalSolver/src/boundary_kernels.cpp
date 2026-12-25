#include "boundary_kernels.h"

#include <sstream>

namespace fem3d {

void FluxBC::add(const FaceQpData& qp, ElemVec& Re, ElemMat&) const {
  Re.noalias() -= (q_(qp.x, qp.t) * qp.JxW) * qp.N;
}

void ConvectionBC::add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const {
  Re.noalias() += (h_ * (qp.T - Tinf_) * qp.JxW) * qp.N;
  Ke.noalias() += (h_ * qp.JxW) * (qp.N * qp.N.transpose());
}

std::string ConvectionBC::describe() const {
  std::ostringstream text;
  text << "convection h = " << h_ << " W/(m^2 K) to T_inf = " << Tinf_ << " K";
  return text.str();
}

}  // namespace fem3d

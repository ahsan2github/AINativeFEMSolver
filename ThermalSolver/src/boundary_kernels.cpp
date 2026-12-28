#include "boundary_kernels.h"

#include <sstream>

namespace fem3d {

void FluxBC::add(const FaceQpData& qp, ElemVec& Re, ElemMat&) const {
  Re.noalias() -= (m_q(qp.m_x, qp.m_t) * qp.m_JxW) * qp.m_N;
}

void ConvectionBC::add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const {
  Re.noalias() += (m_h * (qp.m_T - m_Tinf) * qp.m_JxW) * qp.m_N;
  Ke.noalias() += (m_h * qp.m_JxW) * (qp.m_N * qp.m_N.transpose());
}

std::string ConvectionBC::describe() const {
  std::ostringstream text;
  text << "convection h = " << m_h << " W/(m^2 K) to T_inf = " << m_Tinf << " K";
  return text.str();
}

}  // namespace fem3d

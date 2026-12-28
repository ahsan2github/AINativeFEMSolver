#pragma once
// Natural boundary conditions as face kernels (booklet Sections 3 and 9).
#include "heat_kernels.h"

namespace fem3d {

// Prescribed heat flux INTO the body, q (W/m^2):   R_a -= N_a q
class FluxBC final : public BoundaryKernel {
 public:
  explicit FluxBC(SpaceTimeFunction flux, std::string text = "") : m_q(std::move(flux)), m_text(std::move(text)) {}
  std::string name() const override { return "Flux"; }
  std::string describe() const override { return m_text.empty() ? "heat flux" : m_text; }
  void add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const override;
 private:
  SpaceTimeFunction m_q;
  std::string m_text;
};

// Convection to ambient:  R_a += N_a h (T - T_inf),   K_ab += h N_a N_b
class ConvectionBC final : public BoundaryKernel {
 public:
  ConvectionBC(Real h, Real Tinf) : m_h(h), m_Tinf(Tinf) {}
  std::string name() const override { return "Convection"; }
  std::string describe() const override;
  void add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const override;
  Real h() const { return m_h; }
  Real Tinf() const { return m_Tinf; }
 private:
  Real m_h, m_Tinf;
};

}  // namespace fem3d

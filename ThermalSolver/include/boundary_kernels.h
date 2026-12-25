#pragma once
// Natural boundary conditions as face kernels (booklet Sections 3 and 9).
#include "heat_kernels.h"

namespace fem3d {

// Prescribed heat flux INTO the body, q (W/m^2):   R_a -= N_a q
class FluxBC final : public BoundaryKernel {
 public:
  explicit FluxBC(SpaceTimeFunction flux, std::string text = "") : q_(std::move(flux)), text_(std::move(text)) {}
  std::string name() const override { return "Flux"; }
  std::string describe() const override { return text_.empty() ? "heat flux" : text_; }
  void add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const override;
 private:
  SpaceTimeFunction q_;
  std::string text_;
};

// Convection to ambient:  R_a += N_a h (T - T_inf),   K_ab += h N_a N_b
class ConvectionBC final : public BoundaryKernel {
 public:
  ConvectionBC(Real h, Real Tinf) : h_(h), Tinf_(Tinf) {}
  std::string name() const override { return "Convection"; }
  std::string describe() const override;
  void add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const override;
  Real h() const { return h_; }
  Real Tinf() const { return Tinf_; }
 private:
  Real h_, Tinf_;
};

}  // namespace fem3d

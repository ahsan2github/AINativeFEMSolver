#pragma once
// Volume kernels of nonlinear heat conduction (see the math booklet, Sections 7, 8 and 10).
#include <functional>
#include <vector>

#include "kernel.h"

namespace fem3d {

using SpaceTimeFunction = std::function<Real(const Vec3& x, Real t)>;

// R_a += k(T) grad N_a . grad T                  K_ab += k grad N_a . grad N_b  (+ dk/dT N_b grad N_a . grad T)
class DiffusionKernel final : public Kernel {
 public:
  std::string name() const override { return "Diffusion"; }
  void add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const override;
};

// R_a -= N_a Q(x, t), optionally only on selected elements.
class SourceKernel final : public Kernel {
 public:
  explicit SourceKernel(SpaceTimeFunction Q, std::vector<char> elemMask = {})
      : m_Q(std::move(Q)), m_mask(std::move(elemMask)) {}
  std::string name() const override { return "Source"; }
  void add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const override;
 private:
  SpaceTimeFunction m_Q;
  std::vector<char> m_mask;
};

// Backward Euler capacity: R_a += N_a rho c(T) (T - T_old)/dt, consistent or lumped.
class CapacityKernel final : public Kernel {
 public:
  explicit CapacityKernel(bool lumped = false) : m_lumped(lumped) {}
  std::string name() const override { return m_lumped ? "Capacity(lumped)" : "Capacity"; }
  bool transientOnly() const override { return true; }
  bool rowSumLumped() const override { return m_lumped; }
  void add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const override;
 private:
  bool m_lumped;
};

}  // namespace fem3d

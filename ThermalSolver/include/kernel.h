#pragma once
// Weak-form terms. A volume Kernel adds its integrand (residual and tangent) at one quadrature
// point; a BoundaryKernel does the same on a face. The assembler multiplies nothing: kernels include
// JxW themselves, so each term is self-contained and new physics is a new kernel.
#include <string>

#include "qp_data.h"

namespace fem3d {

class Kernel {
 public:
  virtual ~Kernel() = default;
  virtual std::string name() const = 0;
  // Only evaluated in transient steps (dt > 0).
  virtual bool transientOnly() const { return false; }
  // True if the kernel lumps by row sums; Problem::validate then checks that every element allows it.
  virtual bool rowSumLumped() const { return false; }
  // Re += residual contribution, Ke += dR/dT contribution (both element-local).
  virtual void add(const QpData& qp, ElemVec& Re, ElemMat& Ke) const = 0;
};

class BoundaryKernel {
 public:
  virtual ~BoundaryKernel() = default;
  virtual std::string name() const = 0;
  virtual std::string describe() const = 0;
  // Re, Ke are face-local (nfn).
  virtual void add(const FaceQpData& qp, ElemVec& Re, ElemMat& Ke) const = 0;
};

}  // namespace fem3d

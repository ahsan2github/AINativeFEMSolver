#pragma once
// Global assembly in residual form. The sparsity pattern and a scatter map (element entry ->
// position in the sparse value array) are built once; each assembly only overwrites values.
#include <vector>

#include "problem.h"

namespace fem3d {

class Assembler {
 public:
  explicit Assembler(const Problem& problem);

  // R(T) and its tangent K = dR/dT (Picard matrix if fullTangent is false).
  // dt <= 0 means steady: transient-only kernels are skipped.
  void assemble(const VecX& T, const VecX& Told, Real t, Real dt, bool fullTangent,
                VecX& R, SpMat& K) const;
  // Residual only (cheaper; used for checks and reactions).
  void residual(const VecX& T, const VecX& Told, Real t, Real dt, VecX& R) const;

  const SpMat& pattern() const { return pattern_; }
  const Problem& problem() const { return p_; }

 private:
  struct BoundaryFace {
    Face face;
    const BoundaryKernel* kernel;
  };
  struct ShapeTable {   // shape functions at the volume quadrature points, computed once
    std::vector<ElemVec> N;
    std::vector<ShapeGrad> dN;
  };
  void run(const VecX& T, const VecX& Told, Real t, Real dt, bool fullTangent, VecX& R, SpMat* K) const;

  const Problem& p_;
  SpMat pattern_;
  std::vector<Index> scatter_;   // numElems * nen * nen
  std::vector<BoundaryFace> faces_;
  ShapeTable table_;
};

}  // namespace fem3d

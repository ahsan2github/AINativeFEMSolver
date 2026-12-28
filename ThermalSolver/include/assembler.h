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

  const SpMat& pattern() const { return m_pattern; }
  const Problem& problem() const { return m_p; }

 private:
  struct BoundaryFace {
    Face m_face;
    const BoundaryKernel* m_kernel;
  };
  struct ShapeTable {   // shape functions at the volume quadrature points, computed once
    std::vector<ElemVec> m_N;
    std::vector<ShapeGrad> m_dN;
  };
  void run(const VecX& T, const VecX& Told, Real t, Real dt, bool fullTangent, VecX& R, SpMat* K) const;

  const Problem& m_p;
  SpMat m_pattern;
  std::vector<size_t> m_scatterOffset;  // first entry of each element in m_scatter
  std::vector<Index> m_scatter;         // nen * nen entries per element, column by column
  std::vector<BoundaryFace> m_faces;
  std::vector<ShapeTable> m_tables;     // one per entry of mesh.types()
};

}  // namespace fem3d

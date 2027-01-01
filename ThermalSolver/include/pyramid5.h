#pragma once
// 5-node pyramid: the transition element between hexahedra (quadrilateral base) and tetrahedra
// (triangular sides). Reference cell: base [-1, 1]^2 at zeta = 0, apex at zeta = 1.
// Nodes 0..3 around the base, 4 at the apex (VTK_PYRAMID and .msh ordering).
// The shape functions are rational, so they are bilinear on the base and linear on the sides, as the
// neighbours need. Their gradient has no unique value at the apex; quadrature points are never there.
#include "element.h"

namespace fem3d {

class Pyramid5 final : public Element {
 public:
  Pyramid5();
  const char* name() const override { return "Pyramid5"; }
  int numNodes() const override { return 5; }
  int vtkCellType() const override { return 14; }

  void shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const override;
  const QuadRule& volumeRule() const override { return m_volRule; }
  Vec3 center() const override { return Vec3(0, 0, 0.25); }
  bool inside(const Vec3& xi, Real tol) const override;

  int numFaces() const override { return 5; }   // 0: base; 1..4: triangles
  int faceCorners(int f) const override { return f == 0 ? 4 : 3; }
  const std::vector<int>& faceNodes(int f) const override { return m_faces[f]; }
  void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const override;
  const QuadRule& faceRule(int f) const override { return f == 0 ? m_quadRule : m_triRule; }

 private:
  QuadRule m_volRule, m_triRule, m_quadRule;
  std::vector<std::vector<int>> m_faces;
};

// Shared immutable instance.
const Element& pyramid5();

}  // namespace fem3d

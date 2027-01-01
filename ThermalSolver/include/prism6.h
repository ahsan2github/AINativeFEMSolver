#pragma once
// Linear 6-node prism (wedge): triangle xi, eta >= 0, xi + eta <= 1 times zeta in [-1, 1].
// Nodes 0,1,2 at zeta = -1 and 3,4,5 above them at zeta = +1 (VTK_WEDGE and .msh ordering).
#include "element.h"

namespace fem3d {

class Prism6 final : public Element {
 public:
  Prism6();
  const char* name() const override { return "Prism6"; }
  int numNodes() const override { return 6; }
  int vtkCellType() const override { return 13; }

  void shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const override;
  const QuadRule& volumeRule() const override { return m_volRule; }
  Vec3 center() const override { return Vec3(1.0 / 3, 1.0 / 3, 0); }
  bool inside(const Vec3& xi, Real tol) const override;

  int numFaces() const override { return 5; }   // 0, 1: triangles; 2, 3, 4: quadrilaterals
  int faceCorners(int f) const override { return f < 2 ? 3 : 4; }
  const std::vector<int>& faceNodes(int f) const override { return m_faces[f]; }
  void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const override;
  const QuadRule& faceRule(int f) const override { return f < 2 ? m_triRule : m_quadRule; }

 private:
  QuadRule m_volRule, m_triRule, m_quadRule;
  std::vector<std::vector<int>> m_faces;
};

// Shared immutable instance.
const Element& prism6();

}  // namespace fem3d

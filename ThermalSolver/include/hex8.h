#pragma once
// Trilinear 8-node hexahedron, VTK_HEXAHEDRON node ordering, 2x2x2 Gauss rule.
#include "element.h"

namespace fem3d {

class Hex8 final : public Element {
 public:
  Hex8();
  const char* name() const override { return "Hex8"; }
  int numNodes() const override { return 8; }
  int vtkCellType() const override { return 12; }

  void shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const override;
  const QuadRule& volumeRule() const override { return m_volRule; }
  Vec3 center() const override { return Vec3::Zero(); }
  bool inside(const Vec3& xi, Real tol) const override { return (xi.array().abs() <= 1 + tol).all(); }

  int numFaces() const override { return 6; }
  int faceCorners(int) const override { return 4; }
  const std::vector<int>& faceNodes(int f) const override { return m_faces[f]; }
  void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const override;
  const QuadRule& faceRule(int) const override { return m_faceRule; }

  // Reference corner coordinates of node a (each component is -1 or +1).
  static const Real kCorner[8][3];
  // Face order: 0:-x 1:+x 2:-y 3:+y 4:-z 5:+z
  enum FaceId { kXmin = 0, kXmax, kYmin, kYmax, kZmin, kZmax };

 private:
  QuadRule m_volRule, m_faceRule;
  std::vector<std::vector<int>> m_faces;
};

// Shared immutable instance.
const Element& hex8();

}  // namespace fem3d

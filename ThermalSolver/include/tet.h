#pragma once
// Tetrahedra on the reference cell xi, eta, zeta >= 0, xi + eta + zeta <= 1.
// Corners: 0 (0,0,0), 1 (1,0,0), 2 (0,1,0), 3 (0,0,1).
#include "element.h"

namespace fem3d {

class TetBase : public Element {
 public:
  int numFaces() const override { return 4; }
  int faceCorners(int) const override { return 3; }
  const std::vector<int>& faceNodes(int f) const override { return m_faces[f]; }
  const QuadRule& volumeRule() const override { return m_volRule; }
  const QuadRule& faceRule(int) const override { return m_faceRule; }
  Vec3 center() const override { return Vec3::Constant(0.25); }
  bool inside(const Vec3& xi, Real tol) const override { return xi.minCoeff() >= -tol && xi.sum() <= 1 + tol; }

 protected:
  TetBase(QuadRule vol, QuadRule face, std::vector<std::vector<int>> faces)
      : m_volRule(std::move(vol)), m_faceRule(std::move(face)), m_faces(std::move(faces)) {}

 private:
  QuadRule m_volRule, m_faceRule;
  std::vector<std::vector<int>> m_faces;
};

// Linear tetrahedron. 4-point rule: one point would integrate conduction exactly but not N_a N_b,
// which the capacity matrix needs.
class Tet4 final : public TetBase {
 public:
  Tet4();
  const char* name() const override { return "Tet4"; }
  int numNodes() const override { return 4; }
  int vtkCellType() const override { return 10; }
  void shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const override;
  void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const override;
};

// Quadratic tetrahedron, VTK_QUADRATIC_TETRA ordering: midsides 4..9 on edges 01, 12, 20, 03, 13, 23.
// (The .msh format swaps the last two.)
class Tet10 final : public TetBase {
 public:
  Tet10();
  const char* name() const override { return "Tet10"; }
  int numNodes() const override { return 10; }
  int vtkCellType() const override { return 24; }
  bool rowSumLumpingOk() const override { return false; }   // corner row sums are negative (-V/20)
  void shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const override;
  void faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const override;

  static const int kEdge[6][2];   // corners of midside node 4 + m
};

// Shared immutable instances.
const Element& tet4();
const Element& tet10();

}  // namespace fem3d

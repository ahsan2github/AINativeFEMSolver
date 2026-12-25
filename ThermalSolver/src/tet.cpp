#include "tet.h"

#include "face_shapes.h"

namespace fem3d {
namespace {

// Gradients of the volume coordinates L0 = 1 - xi - eta - zeta, L1 = xi, L2 = eta, L3 = zeta.
constexpr Real kDL[4][3] = {{-1, -1, -1}, {1, 0, 0}, {0, 1, 0}, {0, 0, 1}};

}  // namespace

// Faces are listed so that cross(dx/ds, dx/dt) is the outward normal; corners first, then midsides.
Tet4::Tet4() : TetBase(tetRule(2), triRule(2), {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {0, 3, 2}}) {}

void Tet4::shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const {
  N.resize(4);
  dN.resize(4, 3);
  N << 1 - xi.sum(), xi[0], xi[1], xi[2];
  for (int a = 0; a < 4; ++a)
    for (int i = 0; i < 3; ++i) dN(a, i) = kDL[a][i];
}

void Tet4::faceShape(int, const Vec2& st, ElemVec& N, FaceGrad& dN) const { tri3Shape(st, N, dN); }

const int Tet10::kEdge[6][2] = {{0, 1}, {1, 2}, {2, 0}, {0, 3}, {1, 3}, {2, 3}};

// Degree 4 is needed for N_a N_b on a straight-sided cell; tetRule(5) is the next rule available.
Tet10::Tet10()
    : TetBase(tetRule(5), triRule(4),
              {{0, 2, 1, 6, 5, 4}, {0, 1, 3, 4, 8, 7}, {1, 2, 3, 5, 9, 8}, {0, 3, 2, 7, 9, 6}}) {}

void Tet10::shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const {
  const Real L[4] = {1 - xi.sum(), xi[0], xi[1], xi[2]};
  N.resize(10);
  dN.resize(10, 3);
  for (int a = 0; a < 4; ++a) {
    N[a] = L[a] * (2 * L[a] - 1);
    for (int i = 0; i < 3; ++i) dN(a, i) = (4 * L[a] - 1) * kDL[a][i];
  }
  for (int m = 0; m < 6; ++m) {
    const int a = kEdge[m][0], b = kEdge[m][1];
    N[4 + m] = 4 * L[a] * L[b];
    for (int i = 0; i < 3; ++i) dN(4 + m, i) = 4 * (kDL[a][i] * L[b] + L[a] * kDL[b][i]);
  }
}

void Tet10::faceShape(int, const Vec2& st, ElemVec& N, FaceGrad& dN) const { tri6Shape(st, N, dN); }

const Element& tet4() {
  static const Tet4 instance;
  return instance;
}

const Element& tet10() {
  static const Tet10 instance;
  return instance;
}

}  // namespace fem3d

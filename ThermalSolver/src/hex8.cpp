#include "hex8.h"

#include "face_shapes.h"

namespace fem3d {

const Real Hex8::kCorner[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                  {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};

Hex8::Hex8() : m_volRule(gaussHex(2)), m_faceRule(gaussQuad(2)) {
  // Each face lists its 4 nodes cyclically so that cross(dx/ds, dx/dt) is the outward normal.
  m_faces = {{0, 4, 7, 3}, {1, 2, 6, 5}, {0, 1, 5, 4}, {3, 7, 6, 2}, {0, 3, 2, 1}, {4, 5, 6, 7}};
}

void Hex8::shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const {
  N.resize(8);
  dN.resize(8, 3);
  for (int a = 0; a < 8; ++a) {
    const Real fx = 1 + xi[0] * kCorner[a][0];
    const Real fy = 1 + xi[1] * kCorner[a][1];
    const Real fz = 1 + xi[2] * kCorner[a][2];
    N[a] = 0.125 * fx * fy * fz;
    dN(a, 0) = 0.125 * kCorner[a][0] * fy * fz;
    dN(a, 1) = 0.125 * kCorner[a][1] * fx * fz;
    dN(a, 2) = 0.125 * kCorner[a][2] * fx * fy;
  }
}

void Hex8::faceShape(int, const Vec2& st, ElemVec& N, FaceGrad& dN) const {
  quad4Shape(st, N, dN);
}

const Element& hex8() {
  static const Hex8 instance;
  return instance;
}

}  // namespace fem3d

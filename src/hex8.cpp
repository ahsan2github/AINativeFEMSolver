#include "hex8.h"

namespace fem3d {

const Real Hex8::kCorner[8][3] = {{-1, -1, -1}, {1, -1, -1}, {1, 1, -1}, {-1, 1, -1},
                                  {-1, -1, 1},  {1, -1, 1},  {1, 1, 1},  {-1, 1, 1}};

Hex8::Hex8() : volRule_(gaussHex(2)), faceRule_(gaussQuad(2)) {
  // Each face lists its 4 nodes cyclically so that cross(dx/ds, dx/dt) is the outward normal.
  faces_ = {{0, 4, 7, 3}, {1, 2, 6, 5}, {0, 1, 5, 4}, {3, 7, 6, 2}, {0, 3, 2, 1}, {4, 5, 6, 7}};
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
  // Bilinear Quad4 with corners (-1,-1), (1,-1), (1,1), (-1,1) in face-node order.
  static const Real c[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  N.resize(4);
  dN.resize(4, 2);
  for (int a = 0; a < 4; ++a) {
    const Real fs = 1 + st[0] * c[a][0], ft = 1 + st[1] * c[a][1];
    N[a] = 0.25 * fs * ft;
    dN(a, 0) = 0.25 * c[a][0] * ft;
    dN(a, 1) = 0.25 * c[a][1] * fs;
  }
}

const Element& hex8() {
  static const Hex8 instance;
  return instance;
}

}  // namespace fem3d

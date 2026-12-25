#include "face_shapes.h"

namespace fem3d {
namespace {

// Gradients of the area coordinates L0 = 1 - s - t, L1 = s, L2 = t.
constexpr Real kDL[3][2] = {{-1, -1}, {1, 0}, {0, 1}};

}  // namespace

void quad4Shape(const Vec2& st, ElemVec& N, FaceGrad& dN) {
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

void tri3Shape(const Vec2& st, ElemVec& N, FaceGrad& dN) {
  N.resize(3);
  dN.resize(3, 2);
  N << 1 - st[0] - st[1], st[0], st[1];
  for (int a = 0; a < 3; ++a)
    for (int i = 0; i < 2; ++i) dN(a, i) = kDL[a][i];
}

void tri6Shape(const Vec2& st, ElemVec& N, FaceGrad& dN) {
  const Real L[3] = {1 - st[0] - st[1], st[0], st[1]};
  N.resize(6);
  dN.resize(6, 2);
  for (int a = 0; a < 3; ++a) {
    const int b = (a + 1) % 3;   // midside node 3 + a lies between corners a and b
    N[a] = L[a] * (2 * L[a] - 1);
    N[3 + a] = 4 * L[a] * L[b];
    for (int i = 0; i < 2; ++i) {
      dN(a, i) = (4 * L[a] - 1) * kDL[a][i];
      dN(3 + a, i) = 4 * (kDL[a][i] * L[b] + L[a] * kDL[b][i]);
    }
  }
}

}  // namespace fem3d

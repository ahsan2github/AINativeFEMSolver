#include "prism6.h"

#include <cmath>

#include "face_shapes.h"

namespace fem3d {

Prism6::Prism6() : m_volRule(prismRule()), m_triRule(triRule(2)), m_quadRule(gaussQuad(2)) {
  // Ordered so that cross(dx/ds, dx/dt) is the outward normal.
  m_faces = {{0, 2, 1}, {3, 4, 5}, {0, 1, 4, 3}, {1, 2, 5, 4}, {2, 0, 3, 5}};
}

void Prism6::shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const {
  const Real L[3] = {1 - xi[0] - xi[1], xi[0], xi[1]};
  static const Real dL[3][2] = {{-1, -1}, {1, 0}, {0, 1}};
  N.resize(6);
  dN.resize(6, 3);
  for (int k = 0; k < 2; ++k) {
    const Real sign = k == 0 ? -1 : 1;
    const Real h = 0.5 * (1 + sign * xi[2]);
    for (int a = 0; a < 3; ++a) {
      N[3 * k + a] = L[a] * h;
      dN(3 * k + a, 0) = dL[a][0] * h;
      dN(3 * k + a, 1) = dL[a][1] * h;
      dN(3 * k + a, 2) = 0.5 * sign * L[a];
    }
  }
}

bool Prism6::inside(const Vec3& xi, Real tol) const {
  return xi[0] >= -tol && xi[1] >= -tol && xi[0] + xi[1] <= 1 + tol && std::abs(xi[2]) <= 1 + tol;
}

void Prism6::faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const {
  if (f < 2) tri3Shape(st, N, dN);
  else quad4Shape(st, N, dN);
}

const Element& prism6() {
  static const Prism6 instance;
  return instance;
}

}  // namespace fem3d

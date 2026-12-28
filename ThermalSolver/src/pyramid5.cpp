#include "pyramid5.h"

#include <cmath>

#include "face_shapes.h"

namespace fem3d {

Pyramid5::Pyramid5() : m_volRule(pyramidRule()), m_triRule(triRule(2)), m_quadRule(gaussQuad(2)) {
  // Ordered so that cross(dx/ds, dx/dt) is the outward normal.
  m_faces = {{0, 3, 2, 1}, {0, 1, 4}, {1, 2, 4}, {2, 3, 4}, {3, 0, 4}};
}

void Pyramid5::shape(const Vec3& xi, ElemVec& N, ShapeGrad& dN) const {
  static const Real c[4][2] = {{-1, -1}, {1, -1}, {1, 1}, {-1, 1}};
  Real s = 1 - xi[2];
  if (std::abs(s) < 1e-12) s = 1e-12;   // apex: N is well defined in the limit
  N.resize(5);
  dN.resize(5, 3);
  for (int a = 0; a < 4; ++a) {   // N_a = (s + c_x xi)(s + c_y eta) / (4 s),  s = 1 - zeta
    const Real fx = s + c[a][0] * xi[0], fy = s + c[a][1] * xi[1];
    N[a] = fx * fy / (4 * s);
    dN(a, 0) = c[a][0] * fy / (4 * s);
    dN(a, 1) = c[a][1] * fx / (4 * s);
    dN(a, 2) = (fx * fy - (fx + fy) * s) / (4 * s * s);
  }
  N[4] = xi[2];
  dN.row(4) << 0, 0, 1;
}

bool Pyramid5::inside(const Vec3& xi, Real tol) const {
  const Real half = 1 - xi[2] + tol;   // half width of the section at this height
  return xi[2] >= -tol && xi[2] <= 1 + tol && std::abs(xi[0]) <= half && std::abs(xi[1]) <= half;
}

void Pyramid5::faceShape(int f, const Vec2& st, ElemVec& N, FaceGrad& dN) const {
  if (f == 0) quad4Shape(st, N, dN);
  else tri3Shape(st, N, dN);
}

const Element& pyramid5() {
  static const Pyramid5 instance;
  return instance;
}

}  // namespace fem3d

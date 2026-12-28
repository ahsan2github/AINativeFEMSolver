#pragma once
// Gauss-Legendre quadrature rules on reference domains.
// A rule is just points + weights; elements choose which rule they use, so rules are swappable.
#include <vector>

#include "types.h"

namespace fem3d {

struct QuadRule {
  std::vector<Vec3> m_points;  // reference coordinates (unused components are 0)
  std::vector<Real> m_weights;
  int size() const { return static_cast<int>(m_weights.size()); }
};

// n-point Gauss-Legendre rule on [-1, 1] (points stored in x component).
QuadRule gaussLine(int n);
// Tensor-product n x n rule on the square [-1, 1]^2 (faces of hexahedra).
QuadRule gaussQuad(int n);
// Tensor-product n x n x n rule on the cube [-1, 1]^3.
QuadRule gaussHex(int n);

// Triangle s, t >= 0, s + t <= 1 (area 1/2). Exact to 'degree': 2 (3 points) or 4 (6 points).
QuadRule triRule(int degree);
// Tetrahedron with corners at the origin and the unit points (volume 1/6). Exact to 'degree':
// 2 (4 points) or 5 (14 points). All weights are positive.
QuadRule tetRule(int degree);
// Prism, triangle x [-1, 1] (volume 1): triRule(2) x 2 Gauss points.
QuadRule prismRule();
// Pyramid with base [-1, 1]^2 and height 1 (volume 4/3): 2 x 2 x 3 Gauss points of a cube collapsed
// onto the apex.
QuadRule pyramidRule();

}  // namespace fem3d

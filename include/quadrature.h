#pragma once
// Gauss-Legendre quadrature rules on reference domains.
// A rule is just points + weights; elements choose which rule they use, so rules are swappable.
#include <vector>

#include "types.h"

namespace fem3d {

struct QuadRule {
  std::vector<Vec3> points;   // reference coordinates (unused components are 0)
  std::vector<Real> weights;
  int size() const { return static_cast<int>(weights.size()); }
};

// n-point Gauss-Legendre rule on [-1, 1] (points stored in x component).
QuadRule gaussLine(int n);
// Tensor-product n x n rule on the square [-1, 1]^2 (faces of hexahedra).
QuadRule gaussQuad(int n);
// Tensor-product n x n x n rule on the cube [-1, 1]^3.
QuadRule gaussHex(int n);

}  // namespace fem3d

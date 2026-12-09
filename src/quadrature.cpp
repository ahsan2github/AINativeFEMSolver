#include "quadrature.h"

#include <cmath>
#include <stdexcept>

namespace fem3d {

QuadRule gaussLine(int n) {
  if (n < 1 || n > 20) throw std::invalid_argument("gaussLine: n must be in [1, 20]");
  QuadRule r;
  // Roots of the Legendre polynomial P_n by Newton iteration from Chebyshev-like guesses.
  for (int i = 0; i < n; ++i) {
    Real x = std::cos(kPi * (i + 0.75) / (n + 0.5));
    Real pn = 0, dp = 0;
    auto legendre = [&](Real z) {   // P_n(z) and P_n'(z) by the three-term recurrence
      Real p0 = 1, p1 = z;
      for (int k = 2; k <= n; ++k) {
        const Real p2 = ((2 * k - 1) * z * p1 - (k - 1) * p0) / k;
        p0 = p1;
        p1 = p2;
      }
      pn = (n == 1) ? z : p1;
      dp = n * (z * pn - ((n == 1) ? 1 : p0)) / (z * z - 1);
    };
    for (int it = 0; it < 100; ++it) {
      legendre(x);
      const Real dx = pn / dp;
      x -= dx;
      if (std::abs(dx) < 1e-16) break;
    }
    legendre(x);   // derivative at the converged root for the weight
    r.points.push_back(Vec3(-x, 0, 0));   // ascending order
    r.weights.push_back(2 / ((1 - x * x) * dp * dp));
  }
  return r;
}

QuadRule gaussQuad(int n) {
  const QuadRule g = gaussLine(n);
  QuadRule r;
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      r.points.push_back(Vec3(g.points[i].x(), g.points[j].x(), 0));
      r.weights.push_back(g.weights[i] * g.weights[j]);
    }
  return r;
}

QuadRule gaussHex(int n) {
  const QuadRule g = gaussLine(n);
  QuadRule r;
  for (int k = 0; k < n; ++k)
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        r.points.push_back(Vec3(g.points[i].x(), g.points[j].x(), g.points[k].x()));
        r.weights.push_back(g.weights[i] * g.weights[j] * g.weights[k]);
      }
  return r;
}

}  // namespace fem3d

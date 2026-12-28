#include "quadrature.h"

#include <cmath>
#include <stdexcept>

namespace fem3d {

QuadRule gaussLine(int n) {
  if (n < 1 || n > 20) throw std::invalid_argument("gaussLine: n must be in [1, 20]");
  QuadRule rule;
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
    rule.m_points.push_back(Vec3(-x, 0, 0));  // ascending order
    rule.m_weights.push_back(2 / ((1 - x * x) * dp * dp));
  }
  return rule;
}

QuadRule gaussQuad(int n) {
  const QuadRule line = gaussLine(n);
  QuadRule rule;
  for (int j = 0; j < n; ++j)
    for (int i = 0; i < n; ++i) {
      rule.m_points.push_back(Vec3(line.m_points[i].x(), line.m_points[j].x(), 0));
      rule.m_weights.push_back(line.m_weights[i] * line.m_weights[j]);
    }
  return rule;
}

QuadRule gaussHex(int n) {
  const QuadRule line = gaussLine(n);
  QuadRule rule;
  for (int k = 0; k < n; ++k)
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        rule.m_points.push_back(Vec3(line.m_points[i].x(), line.m_points[j].x(), line.m_points[k].x()));
        rule.m_weights.push_back(line.m_weights[i] * line.m_weights[j] * line.m_weights[k]);
      }
  return rule;
}

QuadRule triRule(int degree) {
  QuadRule rule;
  auto orbit = [&rule](Real a, Real w) {   // (a, a), (1-2a, a), (a, 1-2a)
    for (const Vec3& p : {Vec3(a, a, 0), Vec3(1 - 2 * a, a, 0), Vec3(a, 1 - 2 * a, 0)}) {
      rule.m_points.push_back(p);
      rule.m_weights.push_back(w);
    }
  };
  if (degree == 2) {
    orbit(1.0 / 6, 1.0 / 6);
  } else if (degree == 4) {   // Dunavant (1985)
    orbit(0.445948490915965, 0.5 * 0.223381589678011);
    orbit(0.091576213509771, 0.5 * 0.109951743655322);
  } else {
    throw std::invalid_argument("triRule: degree must be 2 or 4");
  }
  return rule;
}

QuadRule tetRule(int degree) {
  QuadRule rule;
  auto add = [&rule](const Vec3& p, Real w) {
    rule.m_points.push_back(p);
    rule.m_weights.push_back(w);
  };
  auto orbit4 = [&](Real a, Real w) {   // three volume coordinates equal to a
    const Real b = 1 - 3 * a;
    for (const Vec3& p : {Vec3(a, a, a), Vec3(b, a, a), Vec3(a, b, a), Vec3(a, a, b)}) add(p, w);
  };
  if (degree == 2) {
    orbit4((5 - std::sqrt(5.0)) / 20, 1.0 / 24);
  } else if (degree == 5) {   // Walkington (2000)
    orbit4(0.31088591926330060980, 0.018781320953002641800);
    orbit4(0.092735250310891226402, 0.012248840519393658257);
    const Real a = 0.045503704125649649492, b = 0.5 - a;   // two pairs of equal volume coordinates
    for (const Vec3& p : {Vec3(a, a, b), Vec3(a, b, a), Vec3(b, a, a), Vec3(b, b, a), Vec3(b, a, b), Vec3(a, b, b)})
      add(p, 0.0070910034628469110730);
  } else {
    throw std::invalid_argument("tetRule: degree must be 2 or 5");
  }
  return rule;
}

QuadRule prismRule() {
  const QuadRule tri = triRule(2), line = gaussLine(2);
  QuadRule rule;
  for (int k = 0; k < line.size(); ++k)
    for (int i = 0; i < tri.size(); ++i) {
      rule.m_points.push_back(Vec3(tri.m_points[i].x(), tri.m_points[i].y(), line.m_points[k].x()));
      rule.m_weights.push_back(tri.m_weights[i] * line.m_weights[k]);
    }
  return rule;
}

QuadRule pyramidRule() {
  // xi = u (1 - z), eta = v (1 - z): the Jacobian (1 - z)^2 raises the degree in z, hence 3 points there.
  const QuadRule twoPoint = gaussLine(2), threePoint = gaussLine(3);
  QuadRule rule;
  for (int k = 0; k < threePoint.size(); ++k) {
    const Real z = 0.5 * (1 + threePoint.m_points[k].x()), s = 1 - z;
    for (int j = 0; j < twoPoint.size(); ++j)
      for (int i = 0; i < twoPoint.size(); ++i) {
        rule.m_points.push_back(Vec3(twoPoint.m_points[i].x() * s, twoPoint.m_points[j].x() * s, z));
        rule.m_weights.push_back(0.5 * threePoint.m_weights[k] * s * s * twoPoint.m_weights[i] * twoPoint.m_weights[j]);
      }
  }
  return rule;
}

}  // namespace fem3d

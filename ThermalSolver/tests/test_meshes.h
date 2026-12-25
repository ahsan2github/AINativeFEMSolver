#pragma once
// Unit-cube meshes of every element type for the tests, made by subdividing the cells of an n x n x n
// grid. All use the same face diagonal (low corner to high corner), so neighbouring cells match.
#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "hex8.h"
#include "mesh.h"
#include "prism6.h"
#include "pyramid5.h"
#include "tet.h"

namespace fem3d::test {

enum class Cells { Hex, Prism, Pyramid, Tet, TetQuadratic, Mixed };   // Mixed: prism | hex | pyramid + tet | tet along x

// 'shift' moves interior corner nodes by up to shift * h, to get distorted elements.
inline Mesh cubeMesh(int n, Cells kind, Real shift = 0) {
  Mesh m;
  const Real h = 1.0 / n;
  const int N = n + 1;
  auto id = [N](int i, int j, int k) { return (k * N + j) * N + i; };
  for (int k = 0; k < N; ++k)
    for (int j = 0; j < N; ++j)
      for (int i = 0; i < N; ++i) {
        Vec3 x(i * h, j * h, k * h);
        if (i > 0 && j > 0 && k > 0 && i < n && j < n && k < n)
          x += shift * h * Vec3(std::sin(7. * i + 3 * j + k), std::sin(2. * i + 5 * j + 3 * k), std::sin(i + 4. * j + 6 * k));
        m.nodes.push_back(x);
      }
  std::map<std::pair<Index, Index>, Index> mid;   // midside node of an edge
  auto add = [&](const Element& t, std::vector<Index> c) { m.addElement(t, c.data()); };
  auto addTet = [&](Index a, Index b, Index c, Index d) {
    std::vector<Index> v{a, b, c, d};
    if (kind == Cells::TetQuadratic)
      for (const auto& e : Tet10::kEdge) {
        const auto key = std::minmax({v[e[0]], v[e[1]]});
        auto it = mid.find(key);
        if (it == mid.end()) {
          it = mid.emplace(key, m.numNodes()).first;
          m.nodes.push_back(0.5 * (m.nodes[key.first] + m.nodes[key.second]));
        }
        v.push_back(it->second);
      }
    add(kind == Cells::TetQuadratic ? tet10() : tet4(), v);
  };
  for (int k = 0; k < n; ++k)
    for (int j = 0; j < n; ++j)
      for (int i = 0; i < n; ++i) {
        const Index c[8] = {id(i, j, k),     id(i + 1, j, k),     id(i + 1, j + 1, k),     id(i, j + 1, k),
                            id(i, j, k + 1), id(i + 1, j, k + 1), id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
        Cells cell = kind;
        bool transition = false;
        if (kind == Cells::Mixed) {
          const int zone = 4 * i / n;
          cell = zone == 0 ? Cells::Prism : zone == 1 ? Cells::Hex : Cells::Tet;
          transition = zone == 2 && 4 * (i - 1) / n == 1;   // first layer after the hexahedra
        }
        if (transition) {
          // Centre node: a pyramid on the face toward the hexahedra, two tetrahedra on each other face.
          Vec3 x = Vec3::Zero();
          for (Index a : c) x += m.nodes[a] / 8;
          const Index o = m.numNodes();
          m.nodes.push_back(x);
          for (int f = 0; f < 6; ++f) {
            const std::vector<int>& q = hex8().faceNodes(f);   // outward, so its reverse points at o
            if (f == 0) add(pyramid5(), {c[q[0]], c[q[3]], c[q[2]], c[q[1]], o});
            else {
              int s = 0;   // position of the face's low corner: the diagonal starts there
              for (int a = 1; a < 4; ++a)
                if (c[q[a]] < c[q[s]]) s = a;
              const Index p0 = c[q[s]], p1 = c[q[(s + 1) % 4]], p2 = c[q[(s + 2) % 4]], p3 = c[q[(s + 3) % 4]];
              addTet(p0, p2, p1, o);
              addTet(p0, p3, p2, o);
            }
          }
        } else if (cell == Cells::Hex) {
          add(hex8(), std::vector<Index>(c, c + 8));
        } else if (cell == Cells::Prism) {
          add(prism6(), {c[0], c[1], c[2], c[4], c[5], c[6]});
          add(prism6(), {c[0], c[2], c[3], c[4], c[6], c[7]});
        } else if (cell == Cells::Pyramid) {
          Vec3 x = Vec3::Zero();
          for (Index a : c) x += m.nodes[a] / 8;
          const Index o = m.numNodes();
          m.nodes.push_back(x);
          for (int f = 0; f < 6; ++f) {
            const std::vector<int>& q = hex8().faceNodes(f);
            add(pyramid5(), {c[q[0]], c[q[3]], c[q[2]], c[q[1]], o});
          }
        } else {   // six tetrahedra around the diagonal c0 - c6
          static const int ring[7] = {1, 2, 3, 7, 4, 5, 1};
          for (int t = 0; t < 6; ++t) addTet(c[0], c[ring[t]], c[ring[t + 1]], c[6]);
        }
      }
  const std::vector<Face> ext = m.exteriorFaces();
  m.addFaceSet("exterior", ext, "all exterior faces");
  std::vector<Face> lo, hi;
  for (const Face& f : ext) {
    if (m.faceCenter(f).x() < 1e-9) lo.push_back(f);
    if (m.faceCenter(f).x() > 1 - 1e-9) hi.push_back(f);
  }
  m.addFaceSet("xmin", lo, "x = 0");
  m.addFaceSet("xmax", hi, "x = 1");
  return m;
}

}  // namespace fem3d::test

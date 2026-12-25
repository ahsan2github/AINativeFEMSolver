#include "mesh_data.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>

#include "hex8.h"
#include "prism6.h"
#include "pyramid5.h"
#include "tet.h"

namespace fem3d {
namespace {

[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument("mesh: " + msg); }

const Element& elementType(const std::string& name) {
  static const std::map<std::string, const Element*> types = {
      {"hex8", &hex8()}, {"prism6", &prism6()}, {"pyramid5", &pyramid5()}, {"tet4", &tet4()}, {"tet10", &tet10()}};
  const auto it = types.find(name);
  if (it == types.end()) fail("element type '" + name + "' is not supported; use hex8, prism6, pyramid5, tet4 or tet10");
  return *it->second;
}

// Names follow the rule of the tools (a-z, 0-9, _), whatever the mesh file used.
std::string cleanName(const std::string& raw, const std::string& prefix) {
  std::string s;
  for (char c : raw) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    s += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
  }
  if (s.empty() || s[0] < 'a' || s[0] > 'z') s = prefix + s;
  return s;
}

using Key = std::array<Index, 4>;
Key faceKey(const Mesh& m, const Face& f) {
  Key k{-1, -1, -1, -1};
  const std::vector<int>& fn = m.elem(f.elem).faceNodes(f.local);
  for (int a = 0; a < m.elem(f.elem).faceCorners(f.local); ++a) k[a] = m.elemNodes(f.elem)[fn[a]];
  std::sort(k.begin(), k.end());
  return k;
}

// True if the face lies on the boundary of the shape. The nodes decide the position; the normal separates
// a curved side from a flat face whose corners all happen to be on its rim.
bool onShape(const Mesh& m, const Face& f, const ShapeSurface& s, Real tol) {
  const std::vector<int>& fn = m.elem(f.elem).faceNodes(f.local);
  const Index* c = m.elemNodes(f.elem);
  auto all = [&](auto&& test) {
    return std::all_of(fn.begin(), fn.end(), [&](int a) { return test(m.nodes[c[a]]); });
  };
  const Vec3 a(s.a[0], s.a[1], s.a[2]), b(s.b[0], s.b[1], s.b[2]);
  if (s.kind == "box") {
    if (!all([&](const Vec3& x) { return (x.array() >= a.array() - tol).all() && (x.array() <= b.array() + tol).all(); }))
      return false;
    for (int d = 0; d < 3; ++d)
      for (Real plane : {a[d], b[d]})
        if (all([&](const Vec3& x) { return std::abs(x[d] - plane) <= tol; })) return true;
    return false;
  }
  if (s.kind == "sphere") {
    return all([&](const Vec3& x) { return std::abs((x - a).norm() - s.radius) <= tol; }) &&
           std::abs(m.faceNormal(f).dot((m.faceCenter(f) - a).normalized())) > 0.7;
  }
  if (s.kind != "cylinder" && s.kind != "cylinder_side") fail("shape '" + s.name + "' has the unknown kind '" + s.kind + "'");
  auto radial = [&](Vec3 x) {
    x -= a;
    x[s.axis] = 0;
    return x;
  };
  if (s.length > 0) {
    if (!all([&](const Vec3& x) { return x[s.axis] >= a[s.axis] - tol && x[s.axis] <= a[s.axis] + s.length + tol; })) return false;
    for (Real plane : {a[s.axis], a[s.axis] + s.length})
      if (s.kind == "cylinder" && all([&](const Vec3& x) { return std::abs(x[s.axis] - plane) <= tol && radial(x).norm() <= s.radius + tol; })) return true;
  }
  return all([&](const Vec3& x) { return std::abs(radial(x).norm() - s.radius) <= tol; }) &&
         std::abs(m.faceNormal(f).dot(radial(m.faceCenter(f)).normalized())) > 0.7;
}

}  // namespace

ImportedMesh importMesh(const MeshData& data) {
  ImportedMesh out;
  out.source = data.source;
  Mesh& m = out.mesh;

  // Elements; nodes are numbered in order of first use, which drops unused ones (they would leave empty rows).
  std::vector<Index> newId(data.nodes.size(), -1);
  std::vector<Index> c;
  for (const CellBlock& block : data.cells) {
    const Element& type = elementType(block.type);
    const size_t nen = static_cast<size_t>(type.numNodes());
    if (block.nodes.size() % nen != 0)
      fail("a block of " + block.type + " elements has " + std::to_string(block.nodes.size()) + " node ids, not a multiple of " +
           std::to_string(nen));
    if (block.nodes.empty()) continue;
    const std::string solid = cleanName(block.solid, "solid_");
    const auto it = std::find(out.solids.begin(), out.solids.end(), solid);
    const int id = static_cast<int>(it - out.solids.begin());
    if (it == out.solids.end()) out.solids.push_back(solid);
    for (size_t i = 0; i < block.nodes.size(); i += nen) {
      c.assign(block.nodes.begin() + i, block.nodes.begin() + i + nen);
      for (Index& n : c) {
        if (n < 0 || n >= static_cast<Index>(data.nodes.size())) fail("node id " + std::to_string(n) + " does not exist");
        if (newId[n] < 0) {
          newId[n] = m.numNodes();
          m.nodes.emplace_back(data.nodes[n][0], data.nodes[n][1], data.nodes[n][2]);
        }
        n = newId[n];
      }
      m.addElement(type, c.data());
      out.solidOf.push_back(id);
    }
  }
  if (m.numElems() == 0) fail("there are no volume elements");

  Vec3 lo = Vec3::Constant(std::numeric_limits<Real>::infinity()), hi = -lo;
  for (const Vec3& x : m.nodes) {
    if (!x.allFinite()) fail("a node coordinate is not finite");
    lo = lo.cwiseMin(x);
    hi = hi.cwiseMax(x);
  }
  const Real tol = 1e-6 * (hi - lo).norm();

  // Volumes, and elements that are inverted or folded.
  out.solidVolume.assign(out.solids.size(), 0);
  Index bad = 0, firstBad = -1;
  ElemVec N;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < m.numElems(); ++e) {
    const QuadRule& rule = m.elem(e).volumeRule();
    m.elementCoords(e, Xe);
    bool ok = true;
    for (int g = 0; g < rule.size(); ++g) {
      m.elem(e).shape(rule.points[g], N, dN);
      const Real detJ = (dN.transpose() * Xe).determinant();
      ok = ok && detJ > 0;
      out.solidVolume[out.solidOf[e]] += detJ * rule.weights[g];
    }
    if (!ok && ++bad == 1) firstBad = e;
  }
  if (bad > 0)
    fail(std::to_string(bad) + " of " + std::to_string(m.numElems()) + " elements are inverted or folded (first: element " +
         std::to_string(firstBad) + ", " + m.elem(firstBad).name() + "). Try a smaller element size or linear elements");

  // ---- surfaces ----
  const std::vector<Face> exterior = m.exteriorFaces();
  std::map<Key, Face> faceOf;
  for (const Face& f : exterior) faceOf[faceKey(m, f)] = f;
  m.addFaceSet("exterior", exterior, "all exterior faces of the part");

  std::map<std::string, std::vector<Face>> given;   // sets with the same name are merged
  for (const FacetSet& s : data.surfaces) {
    const std::string name = cleanName(s.name, "surface_");
    size_t inside = 0;
    for (const std::vector<Index>& facet : s.facets) {
      if (facet.size() != 3 && facet.size() != 4) fail("surface '" + name + "': a face needs its 3 or 4 corner nodes");
      Key k{-1, -1, -1, -1};
      for (size_t a = 0; a < facet.size(); ++a) {
        if (facet[a] < 0 || facet[a] >= static_cast<Index>(newId.size())) fail("surface '" + name + "' uses a node that does not exist");
        k[a] = newId[facet[a]];
      }
      std::sort(k.begin(), k.end());
      const auto it = faceOf.find(k);
      if (it == faceOf.end()) ++inside;
      else given[name].push_back(it->second);
    }
    if (inside > 0)
      out.warnings.push_back("surface '" + name + "': " + std::to_string(inside) + " of " + std::to_string(s.facets.size()) +
                             " faces are not on the exterior and were ignored");
  }
  for (const ShapeSurface& s : data.shapes) {
    std::vector<Face> faces;
    for (const Face& f : exterior)
      if (onShape(m, f, s, tol)) faces.push_back(f);
    if (m.hasFaceSet(s.name)) out.warnings.push_back("a second surface named '" + s.name + "' was ignored");
    else if (faces.empty() && s.kind == "cylinder_side") continue;   // covered by other solids
    else if (faces.empty()) out.warnings.push_back("'" + s.name + "' leaves no surface on the part; check its position and size (in metres)");
    else m.addFaceSet(s.name, faces, s.kind == "cylinder_side" ? "curved side of a cylinder" : "surface made by '" + s.name + "'");
  }
  for (const auto& [name, faces] : given) {
    if (m.hasFaceSet(name)) out.warnings.push_back("a second surface named '" + name + "' was ignored");
    else m.addFaceSet(name, faces, "surface '" + name + "' of the mesh");
  }

  static const char* planeName[6] = {"xmin", "xmax", "ymin", "ymax", "zmin", "zmax"};
  static const char* alias[6] = {"left", "right", "front", "back", "bottom", "top"};
  for (int p = 0; p < 6; ++p) {
    const int d = p / 2;
    const Real pos = p % 2 == 0 ? lo[d] : hi[d];
    std::vector<Face> faces;
    for (const Face& f : exterior) {
      const std::vector<int>& fn = m.elem(f.elem).faceNodes(f.local);
      if (std::all_of(fn.begin(), fn.end(), [&](int a) { return std::abs(m.nodes[m.elemNodes(f.elem)[a]][d] - pos) <= tol; }))
        faces.push_back(f);
    }
    if (faces.empty()) continue;   // e.g. a cylinder touches its bounding box only along a line
    std::ostringstream s;
    s << "outer face on the bounding-box plane " << "xyz"[d] << " = " << pos << ", normal " << (p % 2 == 0 ? '-' : '+') << "xyz"[d];
    if (!m.hasFaceSet(planeName[p])) m.addFaceSet(planeName[p], faces, s.str());
    if (!m.hasFaceSet(alias[p])) m.addAlias(alias[p], planeName[p]);   // a surface of the mesh keeps its name
  }

  if (out.solids.size() > 1) {
    std::vector<std::vector<Face>> bySolid(out.solids.size());
    for (const Face& f : exterior) bySolid[out.solidOf[f.elem]].push_back(f);
    for (size_t i = 0; i < out.solids.size(); ++i)
      if (!bySolid[i].empty() && !m.hasFaceSet(out.solids[i]))
        m.addFaceSet(out.solids[i], bySolid[i], "all exterior faces of the solid '" + out.solids[i] + "'");
  }
  return out;
}

}  // namespace fem3d

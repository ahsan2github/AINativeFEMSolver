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
  std::string text;
  for (char character : raw) {
    if (character >= 'A' && character <= 'Z') character = static_cast<char>(character - 'A' + 'a');
    text += (character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') ? character : '_';
  }
  if (text.empty() || text[0] < 'a' || text[0] > 'z') text = prefix + text;
  return text;
}

using Key = std::array<Index, 4>;
Key faceKey(const Mesh& mesh, const Face& face) {
  Key key{-1, -1, -1, -1};
  const std::vector<int>& fn = mesh.elem(face.m_elem).faceNodes(face.m_local);
  for (int a = 0; a < mesh.elem(face.m_elem).faceCorners(face.m_local); ++a) key[a] = mesh.elemNodes(face.m_elem)[fn[a]];
  std::sort(key.begin(), key.end());
  return key;
}

}  // namespace

ImportedMesh importMesh(const MeshData& data) {
  ImportedMesh out;
  out.m_source = data.m_source;
  Mesh& mesh = out.m_mesh;

  // Elements; nodes are numbered in order of first use, which drops unused ones (they would leave empty rows).
  std::vector<Index> newId(data.m_nodes.size(), -1);
  std::vector<Index> nodes;
  for (const CellBlock& block : data.m_cells) {
    const Element& type = elementType(block.m_type);
    const size_t nen = static_cast<size_t>(type.numNodes());
    if (block.m_nodes.size() % nen != 0)
      fail("a block of " + block.m_type + " elements has " + std::to_string(block.m_nodes.size()) + " node ids, not a multiple of " +
           std::to_string(nen));
    if (block.m_nodes.empty()) continue;
    const std::string solid = cleanName(block.m_solid, "solid_");
    const auto it = std::find(out.m_solids.begin(), out.m_solids.end(), solid);
    const int id = static_cast<int>(it - out.m_solids.begin());
    if (it == out.m_solids.end()) out.m_solids.push_back(solid);
    for (size_t i = 0; i < block.m_nodes.size(); i += nen) {
      nodes.assign(block.m_nodes.begin() + i, block.m_nodes.begin() + i + nen);
      for (Index& node : nodes) {
        if (node < 0 || node >= static_cast<Index>(data.m_nodes.size())) fail("node id " + std::to_string(node) + " does not exist");
        if (newId[node] < 0) {
          newId[node] = mesh.numNodes();
          mesh.m_nodes.emplace_back(data.m_nodes[node][0], data.m_nodes[node][1], data.m_nodes[node][2]);
        }
        node = newId[node];
      }
      mesh.addElement(type, nodes.data());
      out.m_solidOf.push_back(id);
    }
  }
  if (mesh.numElems() == 0) fail("there are no volume elements");

  Vec3 lo = Vec3::Constant(std::numeric_limits<Real>::infinity()), hi = -lo;
  for (const Vec3& x : mesh.m_nodes) {
    if (!x.allFinite()) fail("a node coordinate is not finite");
    lo = lo.cwiseMin(x);
    hi = hi.cwiseMax(x);
  }
  const Real tol = 1e-6 * (hi - lo).norm();

  // Volumes, and elements that are inverted or folded.
  out.m_solidVolume.assign(out.m_solids.size(), 0);
  Index bad = 0, firstBad = -1;
  ElemVec N;
  ShapeGrad dN;
  ElemCoords Xe;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const QuadRule& rule = mesh.elem(e).volumeRule();
    mesh.elementCoords(e, Xe);
    bool ok = true;
    for (int g = 0; g < rule.size(); ++g) {
      mesh.elem(e).shape(rule.m_points[g], N, dN);
      const Real detJ = (dN.transpose() * Xe).determinant();
      ok = ok && detJ > 0;
      out.m_solidVolume[out.m_solidOf[e]] += detJ * rule.m_weights[g];
    }
    if (!ok && ++bad == 1) firstBad = e;
  }
  if (bad > 0)
    fail(std::to_string(bad) + " of " + std::to_string(mesh.numElems()) + " elements are inverted or folded (first: element " +
         std::to_string(firstBad) + ", " + mesh.elem(firstBad).name() + "). Try a smaller element size or linear elements");

  // ---- surfaces ----
  const std::vector<Face> exterior = mesh.exteriorFaces();
  std::map<Key, Face> faceOf;
  for (const Face& face : exterior) faceOf[faceKey(mesh, face)] = face;
  mesh.addFaceSet("exterior", exterior, "all exterior faces of the part");

  std::map<std::string, std::vector<Face>> given;   // sets with the same name are merged
  constexpr const char* kCadFacePrefix = "__cad_face_";
  constexpr size_t kCadFacePrefixLen = 11;
  for (const FacetSet& surface : data.m_surfaces) {
    const bool isCadFace = surface.m_name.rfind(kCadFacePrefix, 0) == 0;
    int cadFaceId = 0;
    if (isCadFace) {
      try {
        cadFaceId = std::stoi(surface.m_name.substr(kCadFacePrefixLen));
      } catch (const std::exception&) {
        cadFaceId = 0;
      }
    }
    const std::string name = isCadFace ? surface.m_name : cleanName(surface.m_name, "surface_");
    size_t inside = 0;
    for (const std::vector<Index>& facet : surface.m_facets) {
      if (facet.size() != 3 && facet.size() != 4) fail("surface '" + name + "': a face needs its 3 or 4 corner nodes");
      Key key{-1, -1, -1, -1};
      for (size_t a = 0; a < facet.size(); ++a) {
        if (facet[a] < 0 || facet[a] >= static_cast<Index>(newId.size())) fail("surface '" + name + "' uses a node that does not exist");
        key[a] = newId[facet[a]];
      }
      std::sort(key.begin(), key.end());
      const auto it = faceOf.find(key);
      if (it == faceOf.end()) ++inside;
      else if (cadFaceId > 0) out.m_cadFaces[cadFaceId].push_back(it->second);
      else given[name].push_back(it->second);
    }
    if (inside > 0 && cadFaceId <= 0)
      out.m_warnings.push_back("surface '" + name + "': " + std::to_string(inside) + " of " + std::to_string(surface.m_facets.size()) +
                               " faces are not on the exterior and were ignored");
  }
  for (const auto& [name, faces] : given) {
    if (mesh.hasFaceSet(name)) out.m_warnings.push_back("a second surface named '" + name + "' was ignored");
    else mesh.addFaceSet(name, faces, "surface '" + name + "' of the mesh");
  }

  static const char* planeName[6] = {"xmin", "xmax", "ymin", "ymax", "zmin", "zmax"};
  static const char* alias[6] = {"left", "right", "front", "back", "bottom", "top"};
  for (int p = 0; p < 6; ++p) {
    const int d = p / 2;
    const Real pos = p % 2 == 0 ? lo[d] : hi[d];
    std::vector<Face> faces;
    for (const Face& face : exterior) {
      const std::vector<int>& fn = mesh.elem(face.m_elem).faceNodes(face.m_local);
      if (std::all_of(fn.begin(), fn.end(), [&](int a) { return std::abs(mesh.m_nodes[mesh.elemNodes(face.m_elem)[a]][d] - pos) <= tol; }))
        faces.push_back(face);
    }
    if (faces.empty()) continue;   // e.g. a cylinder touches its bounding box only along a line
    std::ostringstream text;
    text << "outer face on the bounding-box plane " << "xyz"[d] << " = " << pos << ", normal " << (p % 2 == 0 ? '-' : '+') << "xyz"[d];
    if (!mesh.hasFaceSet(planeName[p])) mesh.addFaceSet(planeName[p], faces, text.str());
    if (!mesh.hasFaceSet(alias[p])) mesh.addAlias(alias[p], planeName[p]);   // a surface of the mesh keeps its name
  }

  if (out.m_solids.size() > 1) {
    std::vector<std::vector<Face>> bySolid(out.m_solids.size());
    for (const Face& face : exterior) bySolid[out.m_solidOf[face.m_elem]].push_back(face);
    for (size_t i = 0; i < out.m_solids.size(); ++i)
      if (!bySolid[i].empty() && !mesh.hasFaceSet(out.m_solids[i]))
        mesh.addFaceSet(out.m_solids[i], bySolid[i], "all exterior faces of the solid '" + out.m_solids[i] + "'");
  }
  return out;
}

}  // namespace fem3d

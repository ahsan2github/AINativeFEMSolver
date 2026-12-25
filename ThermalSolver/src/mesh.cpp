#include "mesh.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <stdexcept>

namespace fem3d {

Index Mesh::addElement(const Element& type, const Index* nodeIds, int materialId) {
  const int n = type.numNodes();
  if (n > kMaxNen)
    throw std::invalid_argument(std::string("Mesh: ") + type.name() + " has more nodes than kMaxNen (types.h)");
  const auto it = std::find(types_.begin(), types_.end(), &type);
  typeOf_.push_back(static_cast<unsigned char>(it - types_.begin()));
  if (it == types_.end()) types_.push_back(&type);
  conn_.insert(conn_.end(), nodeIds, nodeIds + n);
  offset_.push_back(static_cast<Index>(conn_.size()));
  material.push_back(materialId);
  return numElems() - 1;
}

std::vector<Face> Mesh::exteriorFaces() const {
  struct Shared {
    Face first;
    int count = 0;
  };
  std::map<std::array<Index, 4>, Shared> faces;   // key: sorted corner nodes (-1 pads triangles)
  for (Index e = 0; e < numElems(); ++e)
    for (int f = 0; f < elem(e).numFaces(); ++f) {
      const std::vector<int>& fn = elem(e).faceNodes(f);
      std::array<Index, 4> key{-1, -1, -1, -1};
      for (int a = 0; a < elem(e).faceCorners(f); ++a) key[a] = elemNodes(e)[fn[a]];
      std::sort(key.begin(), key.end());
      Shared& shared = faces[key];
      if (shared.count == 0) shared.first = {e, f};
      else if (elem(shared.first.elem).faceNodes(shared.first.local).size() != fn.size())
        throw std::invalid_argument("Mesh: elements " + std::to_string(shared.first.elem) + " (" + elem(shared.first.elem).name() +
                                    ") and " + std::to_string(e) + " (" + elem(e).name() +
                                    ") share a face with different numbers of nodes; do not mix linear and quadratic elements");
      if (++shared.count > 2)
        throw std::invalid_argument("Mesh: a face of element " + std::to_string(e) + " is shared by more than two elements");
    }
  std::vector<Face> out;
  for (const auto& [key, shared] : faces)
    if (shared.count == 1) {
      out.push_back(shared.first);
      if (key[0] < 0) continue;   // triangle
      for (int skip = 0; skip < 4; ++skip) {   // a quadrilateral against triangles on the same nodes
        std::array<Index, 4> tri{-1, -1, -1, -1};
        for (int i = 0, k = 1; i < 4; ++i)
          if (i != skip) tri[k++] = key[i];
        const auto it = faces.find(tri);
        if (it == faces.end() || it->second.count != 1) continue;
        const Index quad = shared.first.elem, other = it->second.first.elem;
        throw std::invalid_argument("Mesh: a quadrilateral face of element " + std::to_string(quad) + " (" + elem(quad).name() +
                                    ") meets a triangular face of element " + std::to_string(other) + " (" + elem(other).name() +
                                    "); put pyramids between them");
      }
    }
  std::sort(out.begin(), out.end(), [](const Face& left, const Face& right) {
    return left.elem != right.elem ? left.elem < right.elem : left.local < right.local;
  });
  return out;
}

void Mesh::elementCoords(Index e, ElemCoords& Xe) const {
  const int n = nen(e);
  Xe.resize(n, 3);
  const Index* nodeIds = elemNodes(e);
  for (int a = 0; a < n; ++a) Xe.row(a) = nodes[nodeIds[a]].transpose();
}

void Mesh::addFaceSet(const std::string& name, std::vector<Face> faces, const std::string& description) {
  faceSets_[name] = std::move(faces);
  descriptions_[name] = description;
}

void Mesh::addAlias(const std::string& alias, const std::string& target) {
  if (!faceSets_.count(target)) throw std::invalid_argument("addAlias: unknown face set '" + target + "'");
  aliases_[alias] = target;
}

std::string Mesh::resolve(const std::string& name) const {
  auto found = aliases_.find(name);
  return found == aliases_.end() ? name : found->second;
}

bool Mesh::hasFaceSet(const std::string& name) const { return faceSets_.count(resolve(name)) > 0; }

const std::vector<Face>& Mesh::faceSet(const std::string& name) const {
  auto it = faceSets_.find(resolve(name));
  if (it != faceSets_.end()) return it->second;
  std::ostringstream text;
  text << "Unknown surface '" << name << "'. Available:";
  for (const auto& [surface, info] : faceSets_) {
    text << ' ' << surface;
    const auto al = aliasesOf(surface);
    if (!al.empty()) {
      text << " (";
      for (size_t i = 0; i < al.size(); ++i) text << (i ? ", " : "") << al[i];
      text << ')';
    }
    text << ';';
  }
  throw std::invalid_argument(text.str());
}

std::vector<std::string> Mesh::faceSetNames() const {
  std::vector<std::string> out;
  for (const auto& [surface, info] : faceSets_) out.push_back(surface);
  return out;
}

std::vector<std::string> Mesh::aliasesOf(const std::string& name) const {
  std::vector<std::string> out;
  for (const auto& [alias, target] : aliases_)
    if (target == name) out.push_back(alias);
  return out;
}

std::vector<Index> Mesh::faceSetNodes(const std::string& name) const {
  std::vector<Index> out;
  for (const Face& face : faceSet(name)) {
    const Index* nodes = elemNodes(face.elem);
    for (int a : elem(face.elem).faceNodes(face.local)) out.push_back(nodes[a]);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

namespace {
// dx/ds x dx/dt at face point st.
Vec3 faceCross(const Mesh& mesh, const Face& face, const Vec2& st) {
  ElemVec N;
  FaceGrad dN;
  mesh.elem(face.elem).faceShape(face.local, st, N, dN);
  const auto& fn = mesh.elem(face.elem).faceNodes(face.local);
  const Index* nodes = mesh.elemNodes(face.elem);
  Vec3 ds = Vec3::Zero(), dt = Vec3::Zero();
  for (size_t a = 0; a < fn.size(); ++a) {
    ds += dN(a, 0) * mesh.nodes[nodes[fn[a]]];
    dt += dN(a, 1) * mesh.nodes[nodes[fn[a]]];
  }
  return ds.cross(dt);
}
}  // namespace

Real Mesh::faceArea(const Face& face) const {
  const QuadRule& rule = elem(face.elem).faceRule(face.local);
  Real A = 0;
  for (int g = 0; g < rule.size(); ++g) A += faceCross(*this, face, rule.points[g].head<2>()).norm() * rule.weights[g];
  return A;
}

Vec3 Mesh::faceCenter(const Face& face) const {
  Vec3 c = Vec3::Zero();
  const auto& fn = elem(face.elem).faceNodes(face.local);
  for (int a : fn) c += nodes[elemNodes(face.elem)[a]];
  return c / static_cast<Real>(fn.size());
}

Vec3 Mesh::faceNormal(const Face& face) const { 
  return faceCross(*this, face, elem(face.elem).faceCenter(face.local)).normalized();
 }

FaceSetInfo Mesh::faceSetInfo(const std::string& name) const {
  FaceSetInfo info;
  info.name = resolve(name);
  const auto& faces = faceSet(name);
  info.description = descriptions_.at(info.name);
  info.numFaces = static_cast<Index>(faces.size());
  for (const Face& face : faces) {
    const Real A = faceArea(face);
    info.area += A;
    info.centroid += A * faceCenter(face);
    info.meanNormal += A * faceNormal(face);
  }
  if (info.area > 0) {
    info.centroid /= info.area;
    info.meanNormal /= info.area;
  }
  return info;
}

}  // namespace fem3d

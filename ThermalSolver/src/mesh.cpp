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
      Shared& s = faces[key];
      if (s.count == 0) s.first = {e, f};
      else if (elem(s.first.elem).faceNodes(s.first.local).size() != fn.size())
        throw std::invalid_argument("Mesh: elements " + std::to_string(s.first.elem) + " (" + elem(s.first.elem).name() +
                                    ") and " + std::to_string(e) + " (" + elem(e).name() +
                                    ") share a face with different numbers of nodes; do not mix linear and quadratic elements");
      if (++s.count > 2)
        throw std::invalid_argument("Mesh: a face of element " + std::to_string(e) + " is shared by more than two elements");
    }
  std::vector<Face> out;
  for (const auto& [key, s] : faces)
    if (s.count == 1) {
      out.push_back(s.first);
      if (key[0] < 0) continue;   // triangle
      for (int skip = 0; skip < 4; ++skip) {   // a quadrilateral against triangles on the same nodes
        std::array<Index, 4> tri{-1, -1, -1, -1};
        for (int i = 0, k = 1; i < 4; ++i)
          if (i != skip) tri[k++] = key[i];
        const auto it = faces.find(tri);
        if (it == faces.end() || it->second.count != 1) continue;
        const Index e = s.first.elem, t = it->second.first.elem;
        throw std::invalid_argument("Mesh: a quadrilateral face of element " + std::to_string(e) + " (" + elem(e).name() +
                                    ") meets a triangular face of element " + std::to_string(t) + " (" + elem(t).name() +
                                    "); put pyramids between them");
      }
    }
  std::sort(out.begin(), out.end(), [](const Face& a, const Face& b) {
    return a.elem != b.elem ? a.elem < b.elem : a.local < b.local;
  });
  return out;
}

void Mesh::elementCoords(Index e, ElemCoords& Xe) const {
  const int n = nen(e);
  Xe.resize(n, 3);
  const Index* c = elemNodes(e);
  for (int a = 0; a < n; ++a) Xe.row(a) = nodes[c[a]].transpose();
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
  auto a = aliases_.find(name);
  return a == aliases_.end() ? name : a->second;
}

bool Mesh::hasFaceSet(const std::string& name) const { return faceSets_.count(resolve(name)) > 0; }

const std::vector<Face>& Mesh::faceSet(const std::string& name) const {
  auto it = faceSets_.find(resolve(name));
  if (it != faceSets_.end()) return it->second;
  std::ostringstream s;
  s << "Unknown surface '" << name << "'. Available:";
  for (const auto& [n, f] : faceSets_) {
    s << ' ' << n;
    const auto al = aliasesOf(n);
    if (!al.empty()) {
      s << " (";
      for (size_t i = 0; i < al.size(); ++i) s << (i ? ", " : "") << al[i];
      s << ')';
    }
    s << ';';
  }
  throw std::invalid_argument(s.str());
}

std::vector<std::string> Mesh::faceSetNames() const {
  std::vector<std::string> out;
  for (const auto& [n, f] : faceSets_) out.push_back(n);
  return out;
}

std::vector<std::string> Mesh::aliasesOf(const std::string& name) const {
  std::vector<std::string> out;
  for (const auto& [a, t] : aliases_)
    if (t == name) out.push_back(a);
  return out;
}

std::vector<Index> Mesh::faceSetNodes(const std::string& name) const {
  std::vector<Index> out;
  for (const Face& f : faceSet(name)) {
    const Index* c = elemNodes(f.elem);
    for (int a : elem(f.elem).faceNodes(f.local)) out.push_back(c[a]);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

namespace {
// dx/ds x dx/dt at face point st.
Vec3 faceCross(const Mesh& m, const Face& f, const Vec2& st) {
  ElemVec N;
  FaceGrad dN;
  m.elem(f.elem).faceShape(f.local, st, N, dN);
  const auto& fn = m.elem(f.elem).faceNodes(f.local);
  const Index* c = m.elemNodes(f.elem);
  Vec3 ds = Vec3::Zero(), dt = Vec3::Zero();
  for (size_t a = 0; a < fn.size(); ++a) {
    ds += dN(a, 0) * m.nodes[c[fn[a]]];
    dt += dN(a, 1) * m.nodes[c[fn[a]]];
  }
  return ds.cross(dt);
}
}  // namespace

Real Mesh::faceArea(const Face& f) const {
  const QuadRule& r = elem(f.elem).faceRule(f.local);
  Real A = 0;
  for (int g = 0; g < r.size(); ++g) A += faceCross(*this, f, r.points[g].head<2>()).norm() * r.weights[g];
  return A;
}

Vec3 Mesh::faceCenter(const Face& f) const {
  Vec3 c = Vec3::Zero();
  const auto& fn = elem(f.elem).faceNodes(f.local);
  for (int a : fn) c += nodes[elemNodes(f.elem)[a]];
  return c / static_cast<Real>(fn.size());
}

Vec3 Mesh::faceNormal(const Face& f) const { 
  return faceCross(*this, f, elem(f.elem).faceCenter(f.local)).normalized();
 }

FaceSetInfo Mesh::faceSetInfo(const std::string& name) const {
  FaceSetInfo info;
  info.name = resolve(name);
  const auto& faces = faceSet(name);
  info.description = descriptions_.at(info.name);
  info.numFaces = static_cast<Index>(faces.size());
  for (const Face& f : faces) {
    const Real A = faceArea(f);
    info.area += A;
    info.centroid += A * faceCenter(f);
    info.meanNormal += A * faceNormal(f);
  }
  if (info.area > 0) {
    info.centroid /= info.area;
    info.meanNormal /= info.area;
  }
  return info;
}

}  // namespace fem3d

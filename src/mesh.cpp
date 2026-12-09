#include "mesh.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace fem3d {

void Mesh::elementCoords(Index e, ElemCoords& Xe) const {
  const int n = nen();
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
    for (int a : type->faceNodes(f.local)) out.push_back(c[a]);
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
  m.type->faceShape(f.local, st, N, dN);
  const auto& fn = m.type->faceNodes(f.local);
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
  const QuadRule& r = type->faceRule(f.local);
  Real A = 0;
  for (int g = 0; g < r.size(); ++g) A += faceCross(*this, f, r.points[g].head<2>()).norm() * r.weights[g];
  return A;
}

Vec3 Mesh::faceCenter(const Face& f) const {
  Vec3 c = Vec3::Zero();
  const auto& fn = type->faceNodes(f.local);
  for (int a : fn) c += nodes[elemNodes(f.elem)[a]];
  return c / static_cast<Real>(fn.size());
}

Vec3 Mesh::faceNormal(const Face& f) const { return faceCross(*this, f, Vec2::Zero()).normalized(); }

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

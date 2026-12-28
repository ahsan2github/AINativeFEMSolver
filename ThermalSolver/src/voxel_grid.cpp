#include "voxel_grid.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

#include "hex8.h"

namespace fem3d {

VoxelGrid::VoxelGrid(int nx, int ny, int nz, const Vec3& spacing, const Vec3& origin)
    : m_n{nx, ny, nz}, m_h(spacing), m_o(origin) {
  if (nx < 1 || ny < 1 || nz < 1) throw std::invalid_argument("VoxelGrid: nx, ny, nz must be >= 1");
  if ((spacing.array() <= 0).any()) throw std::invalid_argument("VoxelGrid: voxel spacing must be positive");
  const size_t n = static_cast<size_t>(nx) * ny * nz;
  m_active.assign(n, 1);
  m_cutBy.assign(n, -1);
  m_material.assign(n, 0);
}

Vec3 VoxelGrid::voxelCenter(int i, int j, int k) const {
  return m_o + Vec3((i + 0.5) * m_h[0], (j + 0.5) * m_h[1], (k + 0.5) * m_h[2]);
}

Index VoxelGrid::numActive() const { return static_cast<Index>(std::count(m_active.begin(), m_active.end(), 1)); }

void VoxelGrid::fillAll(bool active) {
  std::fill(m_active.begin(), m_active.end(), active ? 1 : 0);
  std::fill(m_cutBy.begin(), m_cutBy.end(), -1);
}

void VoxelGrid::addBox(const Vec3& lo, const Vec3& hi) {
  for (int k = 0; k < m_n[2]; ++k)
    for (int j = 0; j < m_n[1]; ++j)
      for (int i = 0; i < m_n[0]; ++i) {
        const Vec3 c = voxelCenter(i, j, k);
        if ((c.array() >= lo.array()).all() && (c.array() <= hi.array()).all()) {
          m_active[id(i, j, k)] = 1;
          m_cutBy[id(i, j, k)] = -1;
        }
      }
}

void VoxelGrid::subtract(const std::string& name, const std::function<bool(const Vec3&)>& inside) {
  if (name.empty()) throw std::invalid_argument("subtract: a cut needs a name");
  auto it = std::find(m_cutNames.begin(), m_cutNames.end(), name);
  const int label = static_cast<int>(it - m_cutNames.begin());
  if (it == m_cutNames.end()) m_cutNames.push_back(name);
  for (int k = 0; k < m_n[2]; ++k)
    for (int j = 0; j < m_n[1]; ++j)
      for (int i = 0; i < m_n[0]; ++i)
        if (m_active[id(i, j, k)] && inside(voxelCenter(i, j, k))) {
          m_active[id(i, j, k)] = 0;
          m_cutBy[id(i, j, k)] = label;
        }
}

void VoxelGrid::subtractBox(const std::string& name, const Vec3& lo, const Vec3& hi) {
  subtract(name, [&](const Vec3& c) { return (c.array() >= lo.array()).all() && (c.array() <= hi.array()).all(); });
}

void VoxelGrid::subtractCylinder(const std::string& name, const Vec3& center, int axis, Real radius) {
  if (axis < 0 || axis > 2) throw std::invalid_argument("subtractCylinder: axis must be 0 (x), 1 (y) or 2 (z)");
  subtract(name, [&](const Vec3& c) {
    Vec3 d = c - center;
    d[axis] = 0;
    return d.norm() <= radius;
  });
}

void VoxelGrid::subtractSphere(const std::string& name, const Vec3& center, Real radius) {
  subtract(name, [&](const Vec3& c) { return (c - center).norm() <= radius; });
}

void VoxelGrid::setMaterial(int idm, const Vec3& lo, const Vec3& hi) {
  for (int k = 0; k < m_n[2]; ++k)
    for (int j = 0; j < m_n[1]; ++j)
      for (int i = 0; i < m_n[0]; ++i) {
        const Vec3 c = voxelCenter(i, j, k);
        if ((c.array() >= lo.array()).all() && (c.array() <= hi.array()).all()) m_material[id(i, j, k)] = idm;
      }
}

Mesh VoxelGrid::buildMesh() const {
  if (numActive() == 0) throw std::invalid_argument("VoxelGrid::buildMesh: no active voxels");
  static const int off[8][3] = {{0, 0, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {0, 0, 1}, {1, 0, 1}, {1, 1, 1}, {0, 1, 1}};
  const int Nx = m_n[0] + 1, Ny = m_n[1] + 1, Nz = m_n[2] + 1;
  auto nodeKey = [&](int i, int j, int k) { return (static_cast<size_t>(k) * Ny + j) * Nx + i; };

  Mesh mesh;
  std::vector<Index> nodeId(static_cast<size_t>(Nx) * Ny * Nz, -1);
  std::vector<Index> elemOf(m_active.size(), -1);
  int lo[3] = {m_n[0], m_n[1], m_n[2]}, hi[3] = {-1, -1, -1};

  for (int k = 0; k < m_n[2]; ++k)
    for (int j = 0; j < m_n[1]; ++j)
      for (int i = 0; i < m_n[0]; ++i) {
        if (!m_active[id(i, j, k)]) continue;
        elemOf[id(i, j, k)] = mesh.numElems();
        Index corners[8];
        for (int a = 0; a < 8; ++a) {
          const int ii = i + off[a][0], jj = j + off[a][1], kk = k + off[a][2];
          Index& nid = nodeId[nodeKey(ii, jj, kk)];
          if (nid < 0) {
            nid = mesh.numNodes();
            mesh.m_nodes.push_back(m_o + Vec3(ii * m_h[0], jj * m_h[1], kk * m_h[2]));
          }
          corners[a] = nid;
        }
        mesh.addElement(hex8(), corners, m_material[id(i, j, k)]);
        const int ijk[3] = {i, j, k};
        for (int d = 0; d < 3; ++d) {
          lo[d] = std::min(lo[d], ijk[d]);
          hi[d] = std::max(hi[d], ijk[d]);
        }
      }

  // Exterior faces. Face f of Hex8: 0:-x 1:+x 2:-y 3:+y 4:-z 5:+z.
  static const int dir[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
  static const char* planeName[6] = {"xmin", "xmax", "ymin", "ymax", "zmin", "zmax"};
  std::vector<Face> exterior, plane[6];
  std::vector<std::vector<Face>> cut(m_cutNames.size());
  for (int k = 0; k < m_n[2]; ++k)
    for (int j = 0; j < m_n[1]; ++j)
      for (int i = 0; i < m_n[0]; ++i) {
        const Index e = elemOf[id(i, j, k)];
        if (e < 0) continue;
        const int ijk[3] = {i, j, k};
        for (int f = 0; f < 6; ++f) {
          const int ni = i + dir[f][0], nj = j + dir[f][1], nk = k + dir[f][2];
          const bool inGrid = ni >= 0 && nj >= 0 && nk >= 0 && ni < m_n[0] && nj < m_n[1] && nk < m_n[2];
          if (inGrid && m_active[id(ni, nj, nk)]) continue;
          const Face face{e, f};
          exterior.push_back(face);
          const int d = f / 2;
          if ((f % 2 == 0 && ijk[d] == lo[d]) || (f % 2 == 1 && ijk[d] == hi[d])) plane[f].push_back(face);
          if (inGrid && m_cutBy[id(ni, nj, nk)] >= 0) cut[m_cutBy[id(ni, nj, nk)]].push_back(face);
        }
      }

  mesh.addFaceSet("exterior", exterior, "all exterior faces of the part");
  static const char* axisName = "xyz";
  for (int f = 0; f < 6; ++f) {
    if (plane[f].empty()) continue;
    const int d = f / 2;
    const Real pos = m_o[d] + (f % 2 == 0 ? lo[d] : hi[d] + 1) * m_h[d];
    std::ostringstream text;
    text << "outer face on the bounding-box plane " << axisName[d] << " = " << pos << ", normal "
      << (f % 2 == 0 ? '-' : '+') << axisName[d];
    mesh.addFaceSet(planeName[f], plane[f], text.str());
  }
  for (size_t c = 0; c < m_cutNames.size(); ++c)
    if (!cut[c].empty()) mesh.addFaceSet(m_cutNames[c], cut[c], "surface exposed by the cut '" + m_cutNames[c] + "'");

  static const char* alias[6][2] = {{"left", "xmin"}, {"right", "xmax"}, {"front", "ymin"},
                                    {"back", "ymax"}, {"bottom", "zmin"}, {"top", "zmax"}};
  for (auto& name : alias)
    if (mesh.hasFaceSet(name[1])) mesh.addAlias(name[0], name[1]);
  return mesh;
}

}  // namespace fem3d

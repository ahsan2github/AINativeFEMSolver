#pragma once
// Builds a Hex8 mesh from a structured voxel grid with an active mask.
// Geometry is made by filling boxes and subtracting named shapes; the exterior faces created by a
// named cut get that name as a face set, so boundary conditions can refer to "bolt_hole" directly.
#include <functional>
#include <string>
#include <vector>

#include "mesh.h"

namespace fem3d {

class VoxelGrid {
 public:
  // nx*ny*nz voxels of size (hx, hy, hz) with the minimum corner at origin. All voxels start active.
  VoxelGrid(int nx, int ny, int nz, const Vec3& spacing, const Vec3& origin = Vec3::Zero());

  // A voxel belongs to a region when its center lies inside it.
  void fillAll(bool active);
  void addBox(const Vec3& lo, const Vec3& hi);
  void subtractBox(const std::string& name, const Vec3& lo, const Vec3& hi);
  // Cylinder with axis direction 0/1/2 (x/y/z) through point 'center', radius r, full length.
  void subtractCylinder(const std::string& name, const Vec3& center, int axis, Real radius);
  void subtractSphere(const std::string& name, const Vec3& center, Real radius);
  // Generic cut by predicate on the voxel center.
  void subtract(const std::string& name, const std::function<bool(const Vec3&)>& inside);
  // Material id for active voxels whose center is inside [lo, hi] (default material is 0).
  void setMaterial(int id, const Vec3& lo, const Vec3& hi);

  int nx() const { return m_n[0]; }
  int ny() const { return m_n[1]; }
  int nz() const { return m_n[2]; }
  Vec3 spacing() const { return m_h; }
  Vec3 origin() const { return m_o; }
  bool active(int i, int j, int k) const { return m_active[id(i, j, k)] != 0; }
  Index numActive() const;
  Vec3 voxelCenter(int i, int j, int k) const;

  // Mesh of active voxels with face sets:
  //   "exterior"            every exterior face
  //   "xmin" ... "zmax"     exterior faces on the bounding-box planes of the part
  //                         (aliases: left/right = x, front/back = y, bottom/top = z)
  //   <cut name>            exterior faces exposed by that named cut
  Mesh buildMesh() const;

 private:
  size_t id(int i, int j, int k) const { return (static_cast<size_t>(k) * m_n[1] + j) * m_n[0] + i; }
  int m_n[3];
  Vec3 m_h, m_o;
  std::vector<char> m_active;
  std::vector<int> m_cutBy;     // index into m_cutNames of the cut that removed the voxel, or -1
  std::vector<int> m_material;
  std::vector<std::string> m_cutNames;
};

}  // namespace fem3d

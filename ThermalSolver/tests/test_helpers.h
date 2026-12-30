#pragma once
// Small builders shared by the test files.
#include <memory>
#include <string>
#include <vector>

#include "boundary_kernels.h"
#include "heat_solver.h"
#include "mesh_data.h"
#include "postprocess.h"

namespace fem3d::test {

inline std::shared_ptr<const Property> constant(Real v) { return std::make_shared<ConstantProperty>(v); }
inline SpaceTimeFunction value(Real v) { return [v](const Vec3&, Real) { return v; }; }

// Structured Hex8 mesh data for an nx x ny x nz box with cell sizes (dx, dy, dz), used by solver unit tests.
inline MeshData boxMeshData(int nx, int ny, int nz, Real dx, Real dy, Real dz, Point origin = {0, 0, 0},
                            const std::string& solid = "part") {
  MeshData data;
  data.m_source = "test";
  const int sx = nx + 1, sy = ny + 1;
  auto id = [sx, sy](int i, int j, int k) -> Index { return (k * sy + j) * sx + i; };
  data.m_nodes.reserve(static_cast<size_t>((nx + 1) * (ny + 1) * (nz + 1)));
  for (int k = 0; k <= nz; ++k)
    for (int j = 0; j <= ny; ++j)
      for (int i = 0; i <= nx; ++i)
        data.m_nodes.push_back({origin[0] + i * dx, origin[1] + j * dy, origin[2] + k * dz});
  CellBlock block{"hex8", solid, {}};
  block.m_nodes.reserve(static_cast<size_t>(nx * ny * nz * 8));
  for (int k = 0; k < nz; ++k)
    for (int j = 0; j < ny; ++j)
      for (int i = 0; i < nx; ++i) {
        const Index corners[8] = {id(i, j, k),     id(i + 1, j, k),     id(i + 1, j + 1, k),     id(i, j + 1, k),
                                  id(i, j, k + 1), id(i + 1, j, k + 1), id(i + 1, j + 1, k + 1), id(i, j + 1, k + 1)};
        block.m_nodes.insert(block.m_nodes.end(), corners, corners + 8);
      }
  data.m_cells.push_back(std::move(block));
  return data;
}

inline Mesh boxMesh(int nx, int ny, int nz, Real dx, Real dy, Real dz, Point origin = {0, 0, 0}) {
  return importMesh(boxMeshData(nx, ny, nz, dx, dy, dz, origin)).m_mesh;
}

// Bar of length L along x: nx Hex8 cells, one cell of size a x a across.
inline Problem bar(int nx, Real L, std::shared_ptr<const Property> conductivity, Real a = 0.01, Real rho = 1,
                   std::shared_ptr<const Property> specificHeat = nullptr) {
  Problem problem;
  problem.m_mesh = boxMesh(nx, 1, 1, L / nx, a, a);
  problem.m_materials = {makeMaterial("test", std::move(conductivity), rho, std::move(specificHeat))};
  problem.addHeatKernels();
  return problem;
}

}  // namespace fem3d::test

#pragma once
// Small builders shared by the test files.
#include <memory>

#include "boundary_kernels.h"
#include "heat_solver.h"
#include "postprocess.h"
#include "voxel_grid.h"

namespace fem3d::test {

inline std::shared_ptr<const Property> constant(Real v) { return std::make_shared<ConstantProperty>(v); }
inline SpaceTimeFunction value(Real v) { return [v](const Vec3&, Real) { return v; }; }

// Bar of length L along x: nx voxels, one voxel of size a x a across.
inline Problem bar(int nx, Real L, std::shared_ptr<const Property> conductivity, Real a = 0.01, Real rho = 1,
                   std::shared_ptr<const Property> specificHeat = nullptr) {
  VoxelGrid grid(nx, 1, 1, Vec3(L / nx, a, a));
  Problem problem;
  problem.m_mesh = grid.buildMesh();
  problem.m_materials = {makeMaterial("test", std::move(conductivity), rho, std::move(specificHeat))};
  problem.addHeatKernels();
  return problem;
}

}  // namespace fem3d::test

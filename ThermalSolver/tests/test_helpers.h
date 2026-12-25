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
inline Problem bar(int nx, Real L, std::shared_ptr<const Property> k, Real a = 0.01, Real rho = 1,
                   std::shared_ptr<const Property> c = nullptr) {
  VoxelGrid g(nx, 1, 1, Vec3(L / nx, a, a));
  Problem p;
  p.mesh = g.buildMesh();
  p.materials = {makeMaterial("test", std::move(k), rho, std::move(c))};
  p.addHeatKernels();
  return p;
}

}  // namespace fem3d::test

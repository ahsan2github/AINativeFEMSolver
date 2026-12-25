#pragma once
// A complete heat-conduction problem: mesh, materials, volume kernels, boundary conditions.
#include <memory>
#include <string>
#include <vector>

#include "heat_kernels.h"
#include "kernel.h"
#include "material.h"
#include "mesh.h"

namespace fem3d {

struct BoundaryCondition {
  std::string faceSet;
  std::shared_ptr<const BoundaryKernel> kernel;
};

struct DirichletCondition {
  std::string faceSet;
  SpaceTimeFunction value;   // prescribed temperature T(x, t)
};

struct Problem {
  Mesh mesh;
  std::vector<Material> materials;   // indexed by mesh.material[e]
  std::vector<std::shared_ptr<const Kernel>> kernels;
  std::vector<BoundaryCondition> boundary;
  std::vector<DirichletCondition> dirichlet;
  SpaceTimeFunction initialTemperature = [](const Vec3&, Real) { return 0.0; };

  // Adds Diffusion and (backward Euler) Capacity kernels.
  void addHeatKernels(bool lumpedCapacity = false);
  void validate() const;   // throws std::invalid_argument with a readable message
};

}  // namespace fem3d

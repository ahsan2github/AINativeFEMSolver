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
  std::string m_faceSet;
  std::shared_ptr<const BoundaryKernel> m_kernel;
};

struct DirichletCondition {
  std::string m_faceSet;
  SpaceTimeFunction m_value;  // prescribed temperature T(x, t)
};

struct Problem {
  Mesh m_mesh;
  std::vector<Material> m_materials;  // indexed by mesh.material[e]
  std::vector<std::shared_ptr<const Kernel>> m_kernels;
  std::vector<BoundaryCondition> m_boundary;
  std::vector<DirichletCondition> m_dirichlet;
  SpaceTimeFunction m_initialTemperature = [](const Vec3&, Real) { return 0.0; };

  // Adds Diffusion and (backward Euler) Capacity kernels.
  void addHeatKernels(bool lumpedCapacity = false);
  void validate() const;   // throws std::invalid_argument with a readable message
};

}  // namespace fem3d

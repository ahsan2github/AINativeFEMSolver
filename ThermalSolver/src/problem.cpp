#include "problem.h"

#include <stdexcept>

namespace fem3d {

void Problem::addHeatKernels(bool lumpedCapacity) {
  kernels.push_back(std::make_shared<DiffusionKernel>());
  kernels.push_back(std::make_shared<CapacityKernel>(lumpedCapacity));
}

void Problem::validate() const {
  if (mesh.numElems() == 0) throw std::invalid_argument("Problem: the mesh is empty");
  if (materials.empty()) throw std::invalid_argument("Problem: no material defined");
  for (const auto& material : materials)
    if (!material.conductivity) throw std::invalid_argument("Problem: material '" + material.name + "' has no conductivity");
  for (Index e = 0; e < mesh.numElems(); ++e)
    if (mesh.material[e] < 0 || mesh.material[e] >= static_cast<int>(materials.size()))
      throw std::invalid_argument("Problem: element " + std::to_string(e) + " uses an undefined material id " +
                                  std::to_string(mesh.material[e]));
  if (kernels.empty()) throw std::invalid_argument("Problem: no kernels (call addHeatKernels)");
  for (const auto& kernel : kernels)
    for (const Element* element : mesh.types())
      if (kernel->rowSumLumped() && !element->rowSumLumpingOk())
        throw std::invalid_argument(std::string("Problem: lumped capacity gives negative nodal capacities with ") +
                                    element->name() + " elements; use the consistent capacity (lumped_capacity = false)");
  for (const auto& bc : boundary) {
    mesh.faceSet(bc.faceSet);   // throws with the available names
    if (!bc.kernel) throw std::invalid_argument("Problem: boundary condition on '" + bc.faceSet + "' has no kernel");
  }
  for (const auto& condition : dirichlet) {
    mesh.faceSet(condition.faceSet);
    if (!condition.value) throw std::invalid_argument("Problem: fixed temperature on '" + condition.faceSet + "' has no value");
  }
}

}  // namespace fem3d

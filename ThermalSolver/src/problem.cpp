#include "problem.h"

#include <stdexcept>

namespace fem3d {

void Problem::addHeatKernels(bool lumpedCapacity) {
  m_kernels.push_back(std::make_shared<DiffusionKernel>());
  m_kernels.push_back(std::make_shared<CapacityKernel>(lumpedCapacity));
}

void Problem::validate() const {
  if (m_mesh.numElems() == 0) throw std::invalid_argument("Problem: the mesh is empty");
  if (m_materials.empty()) throw std::invalid_argument("Problem: no material defined");
  for (const auto& material : m_materials)
    if (!material.m_conductivity) throw std::invalid_argument("Problem: material '" + material.m_name + "' has no conductivity");
  for (Index e = 0; e < m_mesh.numElems(); ++e)
    if (m_mesh.m_material[e] < 0 || m_mesh.m_material[e] >= static_cast<int>(m_materials.size()))
      throw std::invalid_argument("Problem: element " + std::to_string(e) + " uses an undefined material id " +
                                  std::to_string(m_mesh.m_material[e]));
  if (m_kernels.empty()) throw std::invalid_argument("Problem: no kernels (call addHeatKernels)");
  for (const auto& kernel : m_kernels)
    for (const Element* element : m_mesh.types())
      if (kernel->rowSumLumped() && !element->rowSumLumpingOk())
        throw std::invalid_argument(std::string("Problem: lumped capacity gives negative nodal capacities with ") +
                                    element->name() + " elements; use the consistent capacity (lumped_capacity = false)");
  for (const auto& bc : m_boundary) {
    m_mesh.faceSet(bc.m_faceSet);  // throws with the available names
    if (!bc.m_kernel) throw std::invalid_argument("Problem: boundary condition on '" + bc.m_faceSet + "' has no kernel");
  }
  for (const auto& condition : m_dirichlet) {
    m_mesh.faceSet(condition.m_faceSet);
    if (!condition.m_value) throw std::invalid_argument("Problem: fixed temperature on '" + condition.m_faceSet + "' has no value");
  }
}

}  // namespace fem3d

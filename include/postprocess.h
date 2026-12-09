#pragma once
// Derived quantities: heat flux, nodal capacity, VTK output.
#include <map>
#include <string>

#include "problem.h"

namespace fem3d {

// Heat flux q = -k(T) grad T at each element center (numElems x 3).
MatX elementHeatFlux(const Problem& problem, const VecX& T);
// Nodal capacity C_a = integral of rho c(T) N_a: sum_a C_a (T_a - T_old_a) is the stored-energy change.
VecX nodalCapacity(const Problem& problem, const VecX& T);
// Values interpolated at a point (throws if the point is outside the mesh).
Real interpolateAt(const Mesh& mesh, const VecX& nodal, const Vec3& x);

// ASCII .vtu (VTK unstructured grid). Point fields have numNodes rows, cell fields numElems rows;
// each may have 1 or 3 columns.
void writeVtu(const std::string& path, const Mesh& mesh,
              const std::map<std::string, MatX>& pointFields,
              const std::map<std::string, MatX>& cellFields = {});

}  // namespace fem3d

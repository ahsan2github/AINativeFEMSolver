// Demo: steady heat conduction on an imported .msh mesh, format 4.1.
//   fem3d_exe <mesh.msh> [scale]
// Writes output/result.vtu for ParaView.
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <string>

#include "boundary_kernels.h"
#include "heat_solver.h"
#include "mesh_data.h"
#include "postprocess.h"

using namespace fem3d;

int main(int argc, char* argv[]) {
  if (argc < 2 || argc > 3) {
    std::fprintf(stderr, "Usage: %s <mesh.msh> [scale]\n", argv[0]);
    return 1;
  }
  try {
    const Real scale = argc == 3 ? std::stod(argv[2]) : 1.0;
    ImportedMesh imported = importMesh(readMsh(argv[1], scale));
    Problem problem;
    problem.m_mesh = std::move(imported.m_mesh);
    std::printf("Mesh: %d nodes, %d elements\n\nSurfaces:\n", problem.m_mesh.numNodes(), problem.m_mesh.numElems());
    for (const auto& name : problem.m_mesh.faceSetNames()) {
      const FaceSetInfo info = problem.m_mesh.faceSetInfo(name);
      std::string aka;
      for (const auto& alias : problem.m_mesh.aliasesOf(name)) aka += (aka.empty() ? " (" : ", ") + alias;
      if (!aka.empty()) aka += ")";
      std::printf("  %-18s %-66s area %6.2f mm^2\n", (name + aka).c_str(), info.m_description.c_str(), info.m_area * 1e6);
    }

    problem.m_materials = {makeMaterial("steel", std::make_shared<LinearProperty>(14.0, 1.2e-3, 293.15), 7900.0,
                                        std::make_shared<LinearProperty>(480.0, 4e-4, 293.15))};
    problem.addHeatKernels();
    problem.m_initialTemperature = [](const Vec3&, Real) { return 293.15; };
    problem.m_dirichlet.push_back({"zmin", [](const Vec3&, Real) { return 293.15; }});
    problem.m_boundary.push_back({"zmax", std::make_shared<ConvectionBC>(20.0, 350.0)});

    const HeatResult res = HeatSolver(problem).solveSteady();
    std::filesystem::create_directories("output");
    writeVtu("output/result.vtu", problem.m_mesh, {{"T", res.m_T}}, {{"heat_flux", elementHeatFlux(problem, res.m_T)}});
    std::printf("\nDone: %d Newton iterations, T in [%.2f, %.2f] K. VTK file in ./output/result.vtu\n",
                res.totalIterations(), res.m_T.minCoeff(), res.m_T.maxCoeff());
    return 0;
  } catch (const std::exception& error) {
    std::fprintf(stderr, "Error: %s\n", error.what());
    return 1;
  }
}

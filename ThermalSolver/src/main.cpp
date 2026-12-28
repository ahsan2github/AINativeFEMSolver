// Demo: transient heating of a voxel plate with a bolt hole by a moving heat source
// (a simplified laser scan track), with temperature-dependent conductivity and specific heat.
// Writes output/plate_####.vtu for ParaView.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <string>

#include "boundary_kernels.h"
#include "heat_solver.h"
#include "postprocess.h"
#include "voxel_grid.h"

using namespace fem3d;

int main() {
  // 20 x 10 x 3 mm plate, 0.5 mm voxels, through hole of radius 2.5 mm near the x = 20 mm end.
  const Real h = 0.5e-3;
  VoxelGrid grid(40, 20, 6, Vec3(h, h, h));
  grid.subtractCylinder("bolt_hole", Vec3(17e-3, 5e-3, 0), 2, 2.5e-3);
  Problem problem;
  problem.m_mesh = grid.buildMesh();
  std::printf("Mesh: %d nodes, %d Hex8 voxels\n\nSurfaces (what the LLM sees):\n", problem.m_mesh.numNodes(), problem.m_mesh.numElems());
  for (const auto& name : problem.m_mesh.faceSetNames()) {
    const FaceSetInfo info = problem.m_mesh.faceSetInfo(name);
    std::string aka;
    for (const auto& alias : problem.m_mesh.aliasesOf(name)) aka += (aka.empty() ? " (" : ", ") + alias;
    if (!aka.empty()) aka += ")";
    std::printf("  %-18s %-66s area %6.2f mm^2\n", (name + aka).c_str(), info.m_description.c_str(), info.m_area * 1e6);
  }

  // Stainless-steel-like properties, k and c rising with temperature.
  problem.m_materials = {makeMaterial("steel", std::make_shared<LinearProperty>(14.0, 1.2e-3, 293.0), 7900.0,
                              std::make_shared<LinearProperty>(480.0, 4e-4, 293.0))};
  problem.addHeatKernels();
  problem.m_initialTemperature = [](const Vec3&, Real) { return 293.0; };

  // Gaussian volumetric source in the top 0.5 mm, moving along x from 2 to 14 mm at 6 mm/s (about 50 W).
  const Real Q0 = 3e10, r = 1e-3, v = 6e-3, y0 = 5e-3, zTop = 3e-3, tScan = 2.0;
  problem.m_kernels.push_back(std::make_shared<SourceKernel>([=](const Vec3& x, Real t) {
    if (t > tScan || x.z() < zTop - 0.5e-3) return 0.0;
    const Real xs = 2e-3 + v * t;
    const Real d2 = (x.x() - xs) * (x.x() - xs) + (x.y() - y0) * (x.y() - y0);
    return Q0 * std::exp(-2 * d2 / (r * r));
  }));
  problem.m_dirichlet.push_back({"bottom", [](const Vec3&, Real) { return 293.0; }});  // clamped to the build plate
  problem.m_boundary.push_back({"top", std::make_shared<ConvectionBC>(20.0, 293.0)});
  problem.m_boundary.push_back({"bolt_hole", std::make_shared<ConvectionBC>(10.0, 293.0)});

  std::filesystem::create_directories("output");
  HeatSolver solver(problem);
  TransientOptions opt;
  opt.m_dt = 0.05;
  opt.m_tEnd = 4.0;
  opt.m_outputEvery = 4;
  std::printf("\n  step     t [s]   Newton its   max T [K]   heat to build plate [W]\n");
  opt.m_onStep = [&](const StepInfo& step) {
    std::printf("  %4d   %7.3f   %10d   %9.1f   %18.3f\n", step.m_step, step.m_t, step.m_stats.m_iterations, step.m_T.maxCoeff(),
                -step.m_reaction.sum());
    char path[64];
    std::snprintf(path, sizeof path, "output/plate_%04d.vtu", step.m_step);
    writeVtu(path, problem.m_mesh, {{"T", step.m_T}}, {{"heat_flux", elementHeatFlux(problem, step.m_T)}});
  };
  const HeatResult res = solver.solveTransient(opt);
  std::printf("\nDone: %zu steps, %d Newton iterations in total. VTK files in ./output\n", res.m_steps.size(),
              res.totalIterations());
  return 0;
}

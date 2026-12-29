// Session API (the functions the LLM calls): results against hand solutions, energy balance,
// surface selection, and the error messages the model uses to correct itself.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <filesystem>

#include "session.h"

using namespace fem3d;

namespace {

// Expects 'call' to throw std::invalid_argument whose message contains 'text'.
template <class F>
void expectError(F&& call, const std::string& text) {
  try {
    call();
    ADD_FAILURE() << "no exception; expected one containing '" << text << "'";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find(text), std::string::npos) << "message was: " << error.what();
  }
}

// 0.2 m bar along x, 1 cm x 1 cm cross-section, 1 cm voxels.
Session bar(Real k = 4) {
  Session session;
  session.create_voxel_grid({0.2, 0.01, 0.01}, 0.01);
  session.set_material("m", k, 1000.0, 500.0);
  return session;
}

}  // namespace

TEST(Session, ConvectionBarMatchesThermalResistance) {
  const Real L = 0.2, k = 4, h = 25, T0 = 400, Tinf = 300, A = 1e-4;
  Session session = bar(k);
  session.fix_temperature("left", T0);
  session.add_convection("right", h, Tinf);
  EXPECT_TRUE(session.solve_steady().m_converged);
  const Real q = (T0 - Tinf) / (L / k + 1 / h);   // W/m^2
  EXPECT_NEAR(session.query_heat_flow("left").m_heatFlow, q * A, 1e-10);
  EXPECT_NEAR(session.query_heat_flow("xmax").m_heatFlow, -q * A, 1e-10);
  // Side faces touch the fixed nodes at x = 0 but are insulated: no heat through them.
  EXPECT_NEAR(session.query_heat_flow("front").m_heatFlow, 0, 1e-12);
  EXPECT_NEAR(*session.query_temperature("at_point", {}, Point{L, 0.005, 0.005}).m_value, Tinf + q / h, 1e-8);
  EXPECT_NEAR(*session.query_temperature("max").m_value, T0, 1e-9);
  EXPECT_LT(session.query_energy_balance().m_relativeImbalance, 1e-10);
}

TEST(Session, TwoMaterialSlabInSeries) {
  // k1 = 10 for x < 0.1, k2 = 1 beyond: q = dT / (L1/k1 + L2/k2).
  Session session;
  session.create_voxel_grid({0.2, 0.01, 0.01}, 0.01);
  session.set_material("steel", 10);
  const MaterialResult result = session.set_material("plastic", 1, {}, {}, 0, 0, 293.15, Point{0.1, -1, -1}, Point{1, 1, 1});
  EXPECT_EQ(result.m_elementsAssigned, 10);
  session.fix_temperature("left", 500);
  session.fix_temperature("right", 300);
  session.solve_steady();
  const Real q = 200 / (0.1 / 10 + 0.1 / 1);
  EXPECT_NEAR(session.query_heat_flow("left").m_heatFlow, q * 1e-4, 1e-10);
  EXPECT_NEAR(*session.query_temperature("at_point", {}, Point{0.1, 0.005, 0.005}).m_value, 500 - q * 0.1 / 10, 1e-8);
}

TEST(Session, FluxGivenAsPowerIsSpreadOverTheSurface) {
  Session session;
  session.create_voxel_grid({0.02, 0.01, 0.004}, 0.001);
  session.set_material("al", 200);
  const BoundaryResult boundary = session.add_heat_flux("top", {}, 5.0);
  EXPECT_NEAR(boundary.m_area, 2e-4, 1e-15);
  EXPECT_NEAR(*boundary.m_flux, 5.0 / 2e-4, 1e-8);
  session.fix_temperature("bottom", 300);
  session.solve_steady();
  EXPECT_NEAR(session.query_heat_flow("top").m_heatFlow, 5.0, 1e-10);
  EXPECT_NEAR(session.query_heat_flow("bottom").m_heatFlow, -5.0, 1e-9);
  // 1D conduction through the thickness: dT = q t / k.
  EXPECT_NEAR(*session.query_temperature("mean", std::string("top")).m_value, 300 + 5.0 / 2e-4 * 0.004 / 200, 1e-8);
}

TEST(Session, VolumeSourceAndEnergyBalanceSteady) {
  Session session;
  session.create_voxel_grid({0.01, 0.01, 0.01}, 0.001);
  session.set_material("cu", 400);
  const SourceResult src = session.add_volume_heat_source("chip", {}, 10.0, Point{0.004, 0.004, 0.008}, Point{0.006, 0.006, 0.01});
  EXPECT_NEAR(*src.m_volume, 8e-9, 1e-20);  // centres inside the box: 2 x 2 x 2 voxels
  session.add_convection("exterior", 50, 293.15);
  session.fix_temperature("bottom", 293.15);
  session.solve_steady();
  const EnergyBalanceResult balance = session.query_energy_balance();
  EXPECT_NEAR(balance.m_generated, 10.0, 1e-9);
  EXPECT_LT(balance.m_relativeImbalance, 1e-9);
  EXPECT_NEAR(session.query_heat_flow("exterior").m_heatFlow, -10.0, 1e-8);
}

TEST(Session, UniformHeatingOfInsulatedBlockIsExact) {
  // Insulated block with uniform source: T(t) = T0 + P t / (rho c V), uniform in space.
  const Real P = 2, rho = 1000, c = 500, V = 1e-6;
  for (bool lumped : {false, true}) {
    Session session;
    session.create_voxel_grid({0.01, 0.01, 0.01}, 0.0025);
    session.set_material("m", 10, rho, c);
    session.add_volume_heat_source("q", {}, P);
    session.set_initial_temperature(300);
    session.set_solver_options("newton", "auto", 1e-10, 30, lumped);
    const SolveResult result = session.solve_transient(10, 1, 5);
    EXPECT_EQ(result.m_steps, 10);
    EXPECT_EQ(result.m_savedSteps, 3);  // t = 0, 5, 10
    const Real Texp = 300 + P * 10 / (rho * c * V);
    EXPECT_NEAR(*session.query_temperature("min").m_value, Texp, 1e-8);
    EXPECT_NEAR(*session.query_temperature("max").m_value, Texp, 1e-8);
    EXPECT_NEAR(result.m_timeOfMaxTemperature, 10, 1e-12);
    const EnergyBalanceResult balance = session.query_energy_balance();
    EXPECT_NEAR(balance.m_stored, P, 1e-9);
    EXPECT_LT(balance.m_relativeImbalance, 1e-9);
    const TemperatureResult history = session.query_temperature("mean", {}, {}, {}, true);
    ASSERT_EQ(history.m_history.size(), 3u);
    EXPECT_NEAR(history.m_history[1][0], 5, 1e-12);
    EXPECT_NEAR(history.m_history[1][1], 300 + P * 5 / (rho * c * V), 1e-8);
    EXPECT_NEAR(*session.query_temperature("mean", {}, {}, Real(4.6)).m_time, 5, 1e-12);  // nearest saved step
  }
}

TEST(Session, MovingSourceDepositsItsPowerAndBalances) {
  Session session;
  session.create_voxel_grid({0.02, 0.01, 0.003}, 0.0005);
  session.subtract_cylinder("bolt_hole", {0.017, 0.005, 0}, "z", 0.0025);
  session.set_material("steel", 14, 7900.0, 480.0, 1.2e-3, 4e-4, 293.15);
  const SourceResult src = session.add_moving_heat_source("laser", 50, {0.004, 0.005, 0.003}, {0.006, 0, 0}, 0.001, 0.0005,
                                                    "-z", 0, Real(1.5));
  EXPECT_NEAR(src.m_discretePower, 50, 2.5);  // within 5 % on this voxel size
  ASSERT_TRUE(src.m_pathEnd.has_value());
  EXPECT_NEAR((*src.m_pathEnd)[0], 0.013, 1e-12);
  session.fix_temperature("bottom", 293.15);
  session.add_convection("top", 20, 293.15);
  session.add_convection("bolt_hole", 10, 293.15);
  const SolveResult result = session.solve_transient(2, 0.05, 10);
  EXPECT_GT(result.m_maxTemperature, 400);
  EXPECT_LE(result.m_timeOfMaxTemperature, 1.5 + 1e-12);
  const EnergyBalanceResult mid = session.query_energy_balance(Real(1.0));
  EXPECT_NEAR(mid.m_generated, src.m_discretePower, 1.0);  // source has moved; still about the same power
  EXPECT_LT(mid.m_relativeImbalance, 1e-6);
  EXPECT_LT(session.query_energy_balance().m_relativeImbalance, 1e-6);
  EXPECT_EQ(session.query_energy_balance().m_generated, 0);        // source off after 1.5 s
}

TEST(Session, MovingSourceOffThePartWarns) {
  Session session;
  session.create_voxel_grid({0.01, 0.01, 0.003}, 0.0005);
  session.set_material("m", 14);
  // start_point 3 mm below the top while heating downwards: most of the layer lies outside.
  const SourceResult src = session.add_moving_heat_source("laser", 50, {0.005, 0.005, 0.0}, {0.001, 0, 0}, 0.001, 0.0005);
  ASSERT_FALSE(src.m_warnings.empty());
  EXPECT_NE(src.m_warnings.back().find("depth_direction"), std::string::npos);
}

TEST(Session, DefineSurfaceSelections) {
  Session session;
  session.create_voxel_grid({0.02, 0.01, 0.002}, 0.001);
  session.set_material("m", 100);
  const SurfaceResult pad = session.define_surface("pad", "box", "top", Point{0, 0, 0}, Point{0.005, 0.01, 0.01});
  EXPECT_NEAR(pad.m_area, 5e-5, 1e-15);
  EXPECT_NEAR(pad.m_normal[2], 1, 1e-12);
  const SurfaceResult mid = session.define_surface("mid_plane", "plane", "exterior", {}, {}, std::string("x"), Real(0.02));
  EXPECT_NEAR(mid.m_area, 2e-5, 1e-15);  // the x = 0.02 end face
  const SurfaceResult up = session.define_surface("upward", "normal", "exterior", {}, {}, {}, {}, Point{0, 0, 1});
  EXPECT_NEAR(up.m_area, 2e-4, 1e-15);
  const SurfaceResult spot = session.define_surface("spot", "near_point", "top", {}, {}, {}, {}, {}, 1, Point{0.01, 0.005, 0.002},
                                              Real(0.0011));
  EXPECT_EQ(spot.m_faces, 4);
  // Conditions on a user surface, and the surface survives a geometry change.
  session.fix_temperature("pad", 350);
  session.fix_temperature("right", 300);
  session.subtract_box("notch", {0.012, 0.0, 0.0}, {0.013, 0.003, 0.002});
  session.solve_steady();
  EXPECT_NEAR(*session.query_temperature("max").m_value, 350, 1e-9);
  EXPECT_NEAR(session.query_heat_flow("pad").m_heatFlow, -session.query_heat_flow("right").m_heatFlow, 1e-9);
}

TEST(Session, DescribeModelListsSurfacesAndConditions) {
  Session session;
  session.create_voxel_grid({0.02, 0.01, 0.003}, 0.0005);
  const CutResult cut = session.subtract_cylinder("bolt_hole", {0.017, 0.005, 0}, "z", 0.0025);
  session.set_material("steel", 14);
  session.add_convection("top", 20, 293.15);
  const ModelDescription description = session.describe_model();
  EXPECT_EQ(description.m_elements, 40 * 20 * 6 - cut.m_removedVoxels);
  EXPECT_EQ(cut.m_removedVoxels % 6, 0);  // a through hole removes the same voxels in every layer
  auto find = [&](const std::string& name) {
    return std::find_if(description.m_surfaces.begin(), description.m_surfaces.end(), [&](const SurfaceResult& result) { return result.m_name == name; });
  };
  ASSERT_NE(find("bolt_hole"), description.m_surfaces.end());
  ASSERT_NE(find("zmax"), description.m_surfaces.end());
  EXPECT_EQ(find("zmax")->m_aliases, std::vector<std::string>{"top"});
  ASSERT_EQ(description.m_boundaryConditions.size(), 1u);
  EXPECT_NE(description.m_boundaryConditions[0].find("convection"), std::string::npos);
  EXPECT_EQ(description.m_results, "none");
}

TEST(Session, ErrorsTellTheModelWhatToDo) {
  Session session;
  expectError([&] { session.fix_temperature("top", 300); }, "call create_voxel_grid or create_part first");
  expectError([&] { session.create_voxel_grid({20, 10, 3}, 0.01); }, "Lengths are in metres");
  session.create_voxel_grid({0.02, 0.01, 0.003}, 0.001);
  expectError([&] { session.fix_temperature("topp", 300); }, "Unknown surface 'topp'. Available:");
  expectError([&] { session.fix_temperature("top", -20); }, "kelvin");
  EXPECT_FALSE(session.fix_temperature("top", 20).m_warnings.empty());  // plausible Celsius mix-up
  expectError([&] { session.solve_steady(); }, "no material defined");
  session.set_material("m", 10);
  session.remove_condition("top");
  expectError([&] { session.solve_steady(); }, "needs at least one fix_temperature or add_convection");
  expectError([&] { session.solve_transient(1, 0.1); }, "needs density and specific_heat");
  expectError([&] { session.add_heat_flux("top", Real(1), Real(2)); }, "exactly one of flux");
  expectError([&] { session.subtract_box("all", {-1, -1, -1}, {1, 1, 1}); }, "remove the whole part");
  expectError([&] { session.subtract_box("top", {0, 0, 0}, {0.001, 0.001, 0.001}); }, "built-in surface name");
  expectError([&] { session.query_temperature("max"); }, "no results");
  expectError([&] { session.query_temperature("peak"); }, "stat must be");
  expectError([&] { session.remove_condition("nothing"); }, "nothing named 'nothing'");
  expectError([&] { session.define_surface("p", "box", "top", Point{1, 1, 1}, Point{2, 2, 2}); }, "no faces of 'zmax' match");
  expectError([&] { session.define_surface("p", "circle"); }, "by must be");
  expectError([&] { session.set_solver_options("gauss"); }, "method must be");
}

TEST(Session, ChangingTheModelDiscardsResults) {
  Session session = bar();
  session.fix_temperature("left", 400);
  session.fix_temperature("right", 300);
  session.solve_steady();
  EXPECT_NO_THROW(session.query_temperature("max"));
  session.define_surface("middle", "box", "exterior", Point{0.09, -1, -1}, Point{0.11, 1, 1});   // does not change the solution
  EXPECT_NO_THROW(session.query_heat_flow("middle"));
  session.add_convection("middle", 10, 300);
  expectError([&] { session.query_temperature("max"); }, "no results");
}

TEST(Session, ReportsProgressOfSolves) {
  Session session = bar();
  session.fix_temperature("left", 400);
  std::vector<SolveProgress> reports;
  session.set_progress([&](const SolveProgress& progress) { reports.push_back(progress); });
  session.solve_steady();
  ASSERT_GE(reports.size(), 2u);                 // before the first linear solve, and converged
  EXPECT_EQ(reports.front().m_step, 0);
  EXPECT_LT(reports.back().m_residual, 1e-6 * reports.front().m_residual);
  reports.clear();
  session.solve_transient(10, 1);
  EXPECT_EQ(reports.front().m_step, 1);
  EXPECT_EQ(reports.back().m_step, 10);
  EXPECT_NEAR(reports.back().m_time, 10, 1e-9);
  EXPECT_NEAR(reports.back().m_endTime, 10, 1e-9);
}

TEST(Session, CancelStopsASolveAndKeepsTheModel) {
  Session session = bar();
  session.fix_temperature("left", 400);
  session.solve_steady();
  int lastStep = 0;
  session.set_progress([&](const SolveProgress& progress) {
    lastStep = progress.m_step;
    if (progress.m_step == 3) session.cancel();
  });
  EXPECT_THROW(session.solve_transient(1000, 1), SolveCancelled);
  EXPECT_EQ(lastStep, 3);
  EXPECT_NEAR(*session.query_temperature("max").m_value, 400, 1e-9);   // the earlier steady result
  EXPECT_THROW(session.solve_steady(), SolveCancelled);                // until it is cleared
  session.clear_cancel();
  session.set_progress({});
  EXPECT_EQ(session.solve_transient(5, 1).m_steps, 5);
}

TEST(Session, WarnsWhenASolveLeavesAMaterialTable) {
  Session session = bar();
  session.fix_temperature("left", 900);
  session.fix_temperature("right", 300);
  session.set_material_table("steel", {293.15, 400}, {14, 16});
  const SolveResult outside = session.solve_steady();
  ASSERT_EQ(outside.m_warnings.size(), 1u);
  EXPECT_NE(outside.m_warnings[0].find("table of material 'steel'"), std::string::npos);
  session.set_material_table("steel", {293.15, 1000}, {14, 16});
  EXPECT_TRUE(session.solve_steady().m_warnings.empty());
  session.set_material_table("steel", {293.15, 400}, {14, 16});
  session.set_material("other", 5);                                    // now no element uses the table
  EXPECT_TRUE(session.solve_steady().m_warnings.empty());
}

TEST(Session, ExportWritesStepsAndCollection) {
  Session session = bar();
  session.fix_temperature("left", 400);
  session.set_initial_temperature(300);
  session.solve_transient(1, 0.25, 2);
  const auto dir = std::filesystem::temp_directory_path() / "fem3d_session_test";
  std::filesystem::remove_all(dir);
  const ExportResult result = session.export_vtk((dir / "bar").string());
  ASSERT_EQ(result.m_files.size(), 4u);  // t = 0, 0.5, 1 and the .pvd
  for (const auto& file : result.m_files) EXPECT_TRUE(std::filesystem::exists(file)) << file;
  std::filesystem::remove_all(dir);
}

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
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find(text), std::string::npos) << "message was: " << e.what();
  }
}

// 0.2 m bar along x, 1 cm x 1 cm cross-section, 1 cm voxels.
Session bar(Real k = 4) {
  Session s;
  s.create_voxel_grid({0.2, 0.01, 0.01}, 0.01);
  s.set_material("m", k, 1000.0, 500.0);
  return s;
}

}  // namespace

TEST(Session, ConvectionBarMatchesThermalResistance) {
  const Real L = 0.2, k = 4, h = 25, T0 = 400, Tinf = 300, A = 1e-4;
  Session s = bar(k);
  s.fix_temperature("left", T0);
  s.add_convection("right", h, Tinf);
  EXPECT_TRUE(s.solve_steady().converged);
  const Real q = (T0 - Tinf) / (L / k + 1 / h);   // W/m^2
  EXPECT_NEAR(s.query_heat_flow("left").heat_flow, q * A, 1e-10);
  EXPECT_NEAR(s.query_heat_flow("xmax").heat_flow, -q * A, 1e-10);
  // Side faces touch the fixed nodes at x = 0 but are insulated: no heat through them.
  EXPECT_NEAR(s.query_heat_flow("front").heat_flow, 0, 1e-12);
  EXPECT_NEAR(*s.query_temperature("at_point", {}, Point{L, 0.005, 0.005}).value, Tinf + q / h, 1e-8);
  EXPECT_NEAR(*s.query_temperature("max").value, T0, 1e-9);
  EXPECT_LT(s.query_energy_balance().relative_imbalance, 1e-10);
}

TEST(Session, TwoMaterialSlabInSeries) {
  // k1 = 10 for x < 0.1, k2 = 1 beyond: q = dT / (L1/k1 + L2/k2).
  Session s;
  s.create_voxel_grid({0.2, 0.01, 0.01}, 0.01);
  s.set_material("steel", 10);
  const MaterialResult r = s.set_material("plastic", 1, {}, {}, 0, 0, 293.15, Point{0.1, -1, -1}, Point{1, 1, 1});
  EXPECT_EQ(r.elements_assigned, 10);
  s.fix_temperature("left", 500);
  s.fix_temperature("right", 300);
  s.solve_steady();
  const Real q = 200 / (0.1 / 10 + 0.1 / 1);
  EXPECT_NEAR(s.query_heat_flow("left").heat_flow, q * 1e-4, 1e-10);
  EXPECT_NEAR(*s.query_temperature("at_point", {}, Point{0.1, 0.005, 0.005}).value, 500 - q * 0.1 / 10, 1e-8);
}

TEST(Session, FluxGivenAsPowerIsSpreadOverTheSurface) {
  Session s;
  s.create_voxel_grid({0.02, 0.01, 0.004}, 0.001);
  s.set_material("al", 200);
  const BoundaryResult b = s.add_heat_flux("top", {}, 5.0);
  EXPECT_NEAR(b.area, 2e-4, 1e-15);
  EXPECT_NEAR(*b.flux, 5.0 / 2e-4, 1e-8);
  s.fix_temperature("bottom", 300);
  s.solve_steady();
  EXPECT_NEAR(s.query_heat_flow("top").heat_flow, 5.0, 1e-10);
  EXPECT_NEAR(s.query_heat_flow("bottom").heat_flow, -5.0, 1e-9);
  // 1D conduction through the thickness: dT = q t / k.
  EXPECT_NEAR(*s.query_temperature("mean", std::string("top")).value, 300 + 5.0 / 2e-4 * 0.004 / 200, 1e-8);
}

TEST(Session, VolumeSourceAndEnergyBalanceSteady) {
  Session s;
  s.create_voxel_grid({0.01, 0.01, 0.01}, 0.001);
  s.set_material("cu", 400);
  const SourceResult src = s.add_volume_heat_source("chip", {}, 10.0, Point{0.004, 0.004, 0.008}, Point{0.006, 0.006, 0.01});
  EXPECT_NEAR(*src.volume, 8e-9, 1e-20);   // centres inside the box: 2 x 2 x 2 voxels
  s.add_convection("exterior", 50, 293.15);
  s.fix_temperature("bottom", 293.15);
  s.solve_steady();
  const EnergyBalanceResult e = s.query_energy_balance();
  EXPECT_NEAR(e.generated, 10.0, 1e-9);
  EXPECT_LT(e.relative_imbalance, 1e-9);
  EXPECT_NEAR(s.query_heat_flow("exterior").heat_flow, -10.0, 1e-8);
}

TEST(Session, UniformHeatingOfInsulatedBlockIsExact) {
  // Insulated block with uniform source: T(t) = T0 + P t / (rho c V), uniform in space.
  const Real P = 2, rho = 1000, c = 500, V = 1e-6;
  for (bool lumped : {false, true}) {
    Session s;
    s.create_voxel_grid({0.01, 0.01, 0.01}, 0.0025);
    s.set_material("m", 10, rho, c);
    s.add_volume_heat_source("q", {}, P);
    s.set_initial_temperature(300);
    s.set_solver_options("newton", "auto", 1e-10, 30, lumped);
    const SolveResult r = s.solve_transient(10, 1, 5);
    EXPECT_EQ(r.steps, 10);
    EXPECT_EQ(r.saved_steps, 3);   // t = 0, 5, 10
    const Real Texp = 300 + P * 10 / (rho * c * V);
    EXPECT_NEAR(*s.query_temperature("min").value, Texp, 1e-8);
    EXPECT_NEAR(*s.query_temperature("max").value, Texp, 1e-8);
    EXPECT_NEAR(r.time_of_max_temperature, 10, 1e-12);
    const EnergyBalanceResult e = s.query_energy_balance();
    EXPECT_NEAR(e.stored, P, 1e-9);
    EXPECT_LT(e.relative_imbalance, 1e-9);
    const TemperatureResult h = s.query_temperature("mean", {}, {}, {}, true);
    ASSERT_EQ(h.history.size(), 3u);
    EXPECT_NEAR(h.history[1][0], 5, 1e-12);
    EXPECT_NEAR(h.history[1][1], 300 + P * 5 / (rho * c * V), 1e-8);
    EXPECT_NEAR(*s.query_temperature("mean", {}, {}, Real(4.6)).time, 5, 1e-12);   // nearest saved step
  }
}

TEST(Session, MovingSourceDepositsItsPowerAndBalances) {
  Session s;
  s.create_voxel_grid({0.02, 0.01, 0.003}, 0.0005);
  s.subtract_cylinder("bolt_hole", {0.017, 0.005, 0}, "z", 0.0025);
  s.set_material("steel", 14, 7900.0, 480.0, 1.2e-3, 4e-4, 293.15);
  const SourceResult src = s.add_moving_heat_source("laser", 50, {0.004, 0.005, 0.003}, {0.006, 0, 0}, 0.001, 0.0005,
                                                    "-z", 0, Real(1.5));
  EXPECT_NEAR(src.discrete_power, 50, 2.5);   // within 5 % on this voxel size
  ASSERT_TRUE(src.path_end.has_value());
  EXPECT_NEAR((*src.path_end)[0], 0.013, 1e-12);
  s.fix_temperature("bottom", 293.15);
  s.add_convection("top", 20, 293.15);
  s.add_convection("bolt_hole", 10, 293.15);
  const SolveResult r = s.solve_transient(2, 0.05, 10);
  EXPECT_GT(r.max_temperature, 400);
  EXPECT_LE(r.time_of_max_temperature, 1.5 + 1e-12);
  const EnergyBalanceResult mid = s.query_energy_balance(Real(1.0));
  EXPECT_NEAR(mid.generated, src.discrete_power, 1.0);   // source has moved; still about the same power
  EXPECT_LT(mid.relative_imbalance, 1e-6);
  EXPECT_LT(s.query_energy_balance().relative_imbalance, 1e-6);
  EXPECT_EQ(s.query_energy_balance().generated, 0);          // source off after 1.5 s
}

TEST(Session, MovingSourceOffThePartWarns) {
  Session s;
  s.create_voxel_grid({0.01, 0.01, 0.003}, 0.0005);
  s.set_material("m", 14);
  // start_point 3 mm below the top while heating downwards: most of the layer lies outside.
  const SourceResult src = s.add_moving_heat_source("laser", 50, {0.005, 0.005, 0.0}, {0.001, 0, 0}, 0.001, 0.0005);
  ASSERT_FALSE(src.warnings.empty());
  EXPECT_NE(src.warnings.back().find("depth_direction"), std::string::npos);
}

TEST(Session, DefineSurfaceSelections) {
  Session s;
  s.create_voxel_grid({0.02, 0.01, 0.002}, 0.001);
  s.set_material("m", 100);
  const SurfaceResult pad = s.define_surface("pad", "box", "top", Point{0, 0, 0}, Point{0.005, 0.01, 0.01});
  EXPECT_NEAR(pad.area, 5e-5, 1e-15);
  EXPECT_NEAR(pad.normal[2], 1, 1e-12);
  const SurfaceResult mid = s.define_surface("mid_plane", "plane", "exterior", {}, {}, std::string("x"), Real(0.02));
  EXPECT_NEAR(mid.area, 2e-5, 1e-15);   // the x = 0.02 end face
  const SurfaceResult up = s.define_surface("upward", "normal", "exterior", {}, {}, {}, {}, Point{0, 0, 1});
  EXPECT_NEAR(up.area, 2e-4, 1e-15);
  const SurfaceResult spot = s.define_surface("spot", "near_point", "top", {}, {}, {}, {}, {}, 1, Point{0.01, 0.005, 0.002},
                                              Real(0.0011));
  EXPECT_EQ(spot.faces, 4);
  // Conditions on a user surface, and the surface survives a geometry change.
  s.fix_temperature("pad", 350);
  s.fix_temperature("right", 300);
  s.subtract_box("notch", {0.012, 0.0, 0.0}, {0.013, 0.003, 0.002});
  s.solve_steady();
  EXPECT_NEAR(*s.query_temperature("max").value, 350, 1e-9);
  EXPECT_NEAR(s.query_heat_flow("pad").heat_flow, -s.query_heat_flow("right").heat_flow, 1e-9);
}

TEST(Session, DescribeModelListsSurfacesAndConditions) {
  Session s;
  s.create_voxel_grid({0.02, 0.01, 0.003}, 0.0005);
  const CutResult cut = s.subtract_cylinder("bolt_hole", {0.017, 0.005, 0}, "z", 0.0025);
  s.set_material("steel", 14);
  s.add_convection("top", 20, 293.15);
  const ModelDescription d = s.describe_model();
  EXPECT_EQ(d.elements, 40 * 20 * 6 - cut.removed_voxels);
  EXPECT_EQ(cut.removed_voxels % 6, 0);   // a through hole removes the same voxels in every layer
  auto find = [&](const std::string& n) {
    return std::find_if(d.surfaces.begin(), d.surfaces.end(), [&](const SurfaceResult& r) { return r.name == n; });
  };
  ASSERT_NE(find("bolt_hole"), d.surfaces.end());
  ASSERT_NE(find("zmax"), d.surfaces.end());
  EXPECT_EQ(find("zmax")->aliases, std::vector<std::string>{"top"});
  ASSERT_EQ(d.boundary_conditions.size(), 1u);
  EXPECT_NE(d.boundary_conditions[0].find("convection"), std::string::npos);
  EXPECT_EQ(d.results, "none");
}

TEST(Session, ErrorsTellTheModelWhatToDo) {
  Session s;
  expectError([&] { s.fix_temperature("top", 300); }, "call create_voxel_grid or create_part first");
  expectError([&] { s.create_voxel_grid({20, 10, 3}, 0.01); }, "Lengths are in metres");
  s.create_voxel_grid({0.02, 0.01, 0.003}, 0.001);
  expectError([&] { s.fix_temperature("topp", 300); }, "Unknown surface 'topp'. Available:");
  expectError([&] { s.fix_temperature("top", -20); }, "kelvin");
  EXPECT_FALSE(s.fix_temperature("top", 20).warnings.empty());   // plausible Celsius mix-up
  expectError([&] { s.solve_steady(); }, "no material defined");
  s.set_material("m", 10);
  s.remove_condition("top");
  expectError([&] { s.solve_steady(); }, "needs at least one fix_temperature or add_convection");
  expectError([&] { s.solve_transient(1, 0.1); }, "needs density and specific_heat");
  expectError([&] { s.add_heat_flux("top", Real(1), Real(2)); }, "exactly one of flux");
  expectError([&] { s.subtract_box("all", {-1, -1, -1}, {1, 1, 1}); }, "remove the whole part");
  expectError([&] { s.subtract_box("top", {0, 0, 0}, {0.001, 0.001, 0.001}); }, "built-in surface name");
  expectError([&] { s.query_temperature("max"); }, "no results");
  expectError([&] { s.query_temperature("peak"); }, "stat must be");
  expectError([&] { s.remove_condition("nothing"); }, "nothing named 'nothing'");
  expectError([&] { s.define_surface("p", "box", "top", Point{1, 1, 1}, Point{2, 2, 2}); }, "no faces of 'zmax' match");
  expectError([&] { s.define_surface("p", "circle"); }, "by must be");
  expectError([&] { s.set_solver_options("gauss"); }, "method must be");
}

TEST(Session, ChangingTheModelDiscardsResults) {
  Session s = bar();
  s.fix_temperature("left", 400);
  s.fix_temperature("right", 300);
  s.solve_steady();
  EXPECT_NO_THROW(s.query_temperature("max"));
  s.define_surface("middle", "box", "exterior", Point{0.09, -1, -1}, Point{0.11, 1, 1});   // does not change the solution
  EXPECT_NO_THROW(s.query_heat_flow("middle"));
  s.add_convection("middle", 10, 300);
  expectError([&] { s.query_temperature("max"); }, "no results");
}

TEST(Session, ExportWritesStepsAndCollection) {
  Session s = bar();
  s.fix_temperature("left", 400);
  s.set_initial_temperature(300);
  s.solve_transient(1, 0.25, 2);
  const auto dir = std::filesystem::temp_directory_path() / "fem3d_session_test";
  std::filesystem::remove_all(dir);
  const ExportResult r = s.export_vtk((dir / "bar").string());
  ASSERT_EQ(r.files.size(), 4u);   // t = 0, 0.5, 1 and the .pvd
  for (const auto& f : r.files) EXPECT_TRUE(std::filesystem::exists(f)) << f;
  std::filesystem::remove_all(dir);
}

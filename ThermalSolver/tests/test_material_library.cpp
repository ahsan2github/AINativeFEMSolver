// Material library: the three property forms, the errors for bad files, and use through Session.
#include <gtest/gtest.h>

#include "session.h"

using namespace fem3d;

namespace {

MaterialLibrary lib(const std::string& entries) {
  return MaterialLibrary::fromJson("{\"materials\": [" + entries + "]}", "test.json");
}

void expectBad(const std::string& entries, const std::string& text) {
  try {
    lib(entries);
    ADD_FAILURE() << "no exception; expected one containing '" << text << "'";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find(text), std::string::npos) << "message was: " << e.what();
    EXPECT_NE(std::string(e.what()).find("test.json"), std::string::npos) << "message was: " << e.what();
  }
}

}  // namespace

TEST(MaterialLibrary, ReadsConstantLinearAndTable) {
  const MaterialLibrary l = lib(R"(
    {"name": "a", "aliases": ["a_alias"], "conductivity": 5},
    {"name": "b", "density": 100, "conductivity": {"value": 10, "temperature_coefficient": 0.01, "reference_temperature": 300},
     "specific_heat": {"temperatures": [300, 400], "values": [500, 700]}})");
  EXPECT_EQ(l.get("a_alias").material.name, "a");
  EXPECT_FALSE(l.get("a").hasDensity);
  EXPECT_FALSE(l.get("a").material.specificHeat);
  EXPECT_DOUBLE_EQ(l.get("a").material.conductivity->value(1000), 5);
  const Material& b = l.get("b").material;
  EXPECT_DOUBLE_EQ(b.conductivity->value(350), 15);
  EXPECT_DOUBLE_EQ(b.conductivity->deriv(350), 0.1);
  EXPECT_DOUBLE_EQ(b.specificHeat->value(350), 600);
  EXPECT_DOUBLE_EQ(b.density, 100);
}

TEST(MaterialLibrary, BadDataNamesTheFieldAndTheMaterial) {
  expectBad(R"({"name": "a", "conductivty": 5})", "unknown field 'conductivty'");
  expectBad(R"({"name": "a"})", "material 'a': needs 'conductivity'");
  expectBad(R"({"name": "a", "conductivity": -1})", "material 'a'.conductivity: must be a positive number");
  expectBad(R"({"name": "a", "conductivity": "5"})", "conductivity: must be a number");
  expectBad(R"({"name": "a", "conductivity": {"temperatures": [300, 300], "values": [1, 2]}})", "strictly increasing");
  expectBad(R"({"name": "a", "conductivity": {"temperatures": [300, 400], "values": [1]}})", "2 temperatures but 1 values");
  expectBad(R"({"name": "a", "conductivity": {"value": 1, "temperature_coefficient": 0.1}})", "reference_temperature");
  expectBad(R"({"name": "Steel 304", "conductivity": 1})", "a-z, 0-9 and _");
  expectBad(R"({"name": "a", "conductivity": 1}, {"name": "b", "aliases": ["a"], "conductivity": 1})", "already used by 'a'");
  expectBad(R"({"name": "a", "conductivity": 1},)", "not valid JSON");
  EXPECT_THROW(MaterialLibrary::fromJson(R"({"units": {"temperature": "C"}, "materials": []})"), std::invalid_argument);
  EXPECT_THROW(MaterialLibrary::fromFile("no_such_file.json"), std::invalid_argument);
}

TEST(MaterialLibrary, AssignedMaterialIsUsedInTheSolve) {
  // Two library materials in series: q = dT / (L1/k1 + L2/k2).
  Session s;
  s.setMaterialLibrary(lib(R"({"name": "steel", "conductivity": 10}, {"name": "plastic", "conductivity": 1})"));
  s.create_voxel_grid({0.2, 0.01, 0.01}, 0.01);
  EXPECT_EQ(s.assign_material("steel").elements_assigned, 20);
  EXPECT_EQ(s.assign_material("plastic", Point{0.1, -1, -1}, Point{1, 1, 1}).elements_assigned, 10);
  s.fix_temperature("left", 500);
  s.fix_temperature("right", 300);
  s.solve_steady();
  EXPECT_NEAR(s.query_heat_flow("left").heat_flow, 200 / (0.1 / 10 + 0.1 / 1) * 1e-4, 1e-9);
  try {
    s.assign_material("unobtainium");
    FAIL() << "expected an exception";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find("Available: steel, plastic"), std::string::npos) << e.what();
  }
  try {
    s.solve_transient(1, 0.5);
    FAIL() << "expected an exception";
  } catch (const std::invalid_argument& e) {
    EXPECT_NE(std::string(e.what()).find("needs density and specific_heat"), std::string::npos) << e.what();
  }
}

TEST(MaterialLibrary, NegativeCoefficientWarnsWhenAssigned) {
  Session s;
  s.setMaterialLibrary(lib(R"({"name": "a", "conductivity":
      {"value": 10, "temperature_coefficient": -0.001, "reference_temperature": 300}})"));
  s.create_voxel_grid({0.02, 0.02, 0.02}, 0.01);
  ASSERT_EQ(s.assign_material("a").warnings.size(), 1u);
  EXPECT_NE(s.assign_material("a").warnings[0].find("1300 K"), std::string::npos);
}

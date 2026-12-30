// Material library: the three property forms, the errors for bad files, and use through Session.
#include <gtest/gtest.h>

#include "session.h"
#include "test_helpers.h"

using namespace fem3d;

namespace {

MaterialLibrary lib(const std::string& entries) {
  return MaterialLibrary::fromJson("{\"materials\": [" + entries + "]}", "test.json");
}

void expectBad(const std::string& entries, const std::string& text) {
  try {
    lib(entries);
    ADD_FAILURE() << "no exception; expected one containing '" << text << "'";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find(text), std::string::npos) << "message was: " << error.what();
    EXPECT_NE(std::string(error.what()).find("test.json"), std::string::npos) << "message was: " << error.what();
  }
}

}  // namespace

TEST(MaterialLibrary, ReadsConstantLinearAndTable) {
  const MaterialLibrary library = lib(R"(
    {"name": "a", "aliases": ["a_alias"], "conductivity": 5},
    {"name": "b", "density": 100, "conductivity": {"value": 10, "temperature_coefficient": 0.01, "reference_temperature": 300},
     "specific_heat": {"temperatures": [300, 400], "values": [500, 700]}})");
  EXPECT_EQ(library.get("a_alias").m_material.m_name, "a");
  EXPECT_FALSE(library.get("a").m_hasDensity);
  EXPECT_FALSE(library.get("a").m_material.m_specificHeat);
  EXPECT_DOUBLE_EQ(library.get("a").m_material.m_conductivity->value(1000), 5);
  const Material& material = library.get("b").m_material;
  EXPECT_DOUBLE_EQ(material.m_conductivity->value(350), 15);
  EXPECT_DOUBLE_EQ(material.m_conductivity->deriv(350), 0.1);
  EXPECT_DOUBLE_EQ(material.m_specificHeat->value(350), 600);
  EXPECT_DOUBLE_EQ(material.m_density, 100);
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
  Session session;
  session.setMaterialLibrary(lib(R"({"name": "steel", "conductivity": 10}, {"name": "plastic", "conductivity": 1})"));
  session.set_mesh(test::boxMeshData(20, 1, 1, 0.01, 0.01, 0.01));
  EXPECT_EQ(session.assign_material("steel").m_elementsAssigned, 20);
  EXPECT_EQ(session.assign_material("plastic", Point{0.1, -1, -1}, Point{1, 1, 1}).m_elementsAssigned, 10);
  session.fix_temperature("left", 500);
  session.fix_temperature("right", 300);
  session.solve_steady();
  EXPECT_NEAR(session.query_heat_flow("left").m_heatFlow, 200 / (0.1 / 10 + 0.1 / 1) * 1e-4, 1e-9);
  try {
    session.assign_material("unobtainium");
    FAIL() << "expected an exception";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find("Available: steel, plastic"), std::string::npos) << error.what();
  }
  try {
    session.solve_transient(1, 0.5);
    FAIL() << "expected an exception";
  } catch (const std::invalid_argument& error) {
    EXPECT_NE(std::string(error.what()).find("needs density and specific_heat"), std::string::npos) << error.what();
  }
}

TEST(MaterialLibrary, NegativeCoefficientWarnsWhenAssigned) {
  Session session;
  session.setMaterialLibrary(lib(R"({"name": "a", "conductivity":
      {"value": 10, "temperature_coefficient": -0.001, "reference_temperature": 300}})"));
  session.set_mesh(test::boxMeshData(2, 2, 2, 0.01, 0.01, 0.01));
  ASSERT_EQ(session.assign_material("a").m_warnings.size(), 1u);
  EXPECT_NE(session.assign_material("a").m_warnings[0].find("1300 K"), std::string::npos);
}

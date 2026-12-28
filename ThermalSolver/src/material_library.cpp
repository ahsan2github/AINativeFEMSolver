#include "material_library.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <nlohmann/json.hpp>
#include <sstream>
#include <stdexcept>

namespace fem3d {
namespace {

using Json = nlohmann::json;

[[noreturn]] void fail(const std::string& where, const std::string& msg) {
  throw std::invalid_argument(where + ": " + msg);
}

// Rejects misspelled keys, which would otherwise be ignored silently.
void checkKeys(const Json& json, const std::string& where, std::initializer_list<const char*> allowed) {
  if (!json.is_object()) fail(where, "must be a JSON object");
  for (const auto& item : json.items()) {
    bool known = false;
    std::string names;
    for (const char* key : allowed) {
      known = known || item.key() == key;
      names += (names.empty() ? "" : ", ") + std::string(key);
    }
    if (!known) fail(where, "unknown field '" + item.key() + "'. Allowed: " + names);
  }
}

Real number(const Json& json, const std::string& where, bool positive = true) {
  if (!json.is_number()) fail(where, "must be a number");
  const Real v = json.get<Real>();
  if (!std::isfinite(v) || (positive && v <= 0)) fail(where, positive ? "must be a positive number" : "must be finite");
  return v;
}

std::vector<Real> numbers(const Json& json, const std::string& where) {
  if (!json.is_array()) fail(where, "must be an array of numbers");
  std::vector<Real> values;
  for (size_t i = 0; i < json.size(); ++i) values.push_back(number(json[i], where + "[" + std::to_string(i) + "]"));
  return values;
}

std::string text(const Json& json, const char* key, const std::string& where) {
  if (!json.contains(key)) return "";
  if (!json[key].is_string()) fail(where + "." + key, "must be a string");
  return json[key].get<std::string>();
}

void checkName(const std::string& name, const std::string& where) {
  bool ok = !name.empty();
  for (char character : name) ok = ok && ((character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '_');
  if (!ok) fail(where, "name '" + name + "' must use only a-z, 0-9 and _");
}

std::shared_ptr<const Property> parseProperty(const Json& json, const std::string& where, const std::string& what,
                                              std::vector<std::string>& warnings) {
  if (json.is_number()) return std::make_shared<ConstantProperty>(number(json, where));
  if (!json.is_object())
    fail(where, "must be a number, {\"value\", \"temperature_coefficient\", \"reference_temperature\"} or "
                "{\"temperatures\", \"values\"}");
  if (json.contains("temperatures") || json.contains("values")) {
    checkKeys(json, where, {"temperatures", "values"});
    if (!json.contains("temperatures") || !json.contains("values")) fail(where, "a table needs both 'temperatures' and 'values'");
    std::vector<Real> temperatures = numbers(json["temperatures"], where + ".temperatures");
    std::vector<Real> values = numbers(json["values"], where + ".values");
    if (temperatures.size() < 2) fail(where, "a table needs at least 2 temperatures");
    if (temperatures.size() != values.size())
      fail(where, std::to_string(temperatures.size()) + " temperatures but " + std::to_string(values.size()) + " values");
    for (size_t i = 1; i < temperatures.size(); ++i)
      if (temperatures[i] <= temperatures[i - 1]) fail(where + ".temperatures", "must be strictly increasing");
    return std::make_shared<TableProperty>(std::move(temperatures), std::move(values));
  }
  checkKeys(json, where, {"value", "temperature_coefficient", "reference_temperature"});
  if (!json.contains("value")) fail(where, "needs 'value' (or 'temperatures' and 'values')");
  const Real v0 = number(json["value"], where + ".value");
  if (!json.contains("temperature_coefficient")) return std::make_shared<ConstantProperty>(v0);
  const Real beta = number(json["temperature_coefficient"], where + ".temperature_coefficient", false);
  // Required, not defaulted: the coefficient means nothing without it.
  if (!json.contains("reference_temperature")) fail(where, "'temperature_coefficient' needs 'reference_temperature' (K)");
  const Real Tref = number(json["reference_temperature"], where + ".reference_temperature");
  if (beta == 0) return std::make_shared<ConstantProperty>(v0);
  const std::string warning = linearPropertyWarning(what, beta, Tref);
  if (!warning.empty()) warnings.push_back(warning);
  return std::make_shared<LinearProperty>(v0, beta, Tref);
}

MaterialRecord parseMaterial(const Json& json, const std::string& origin, size_t index) {
  std::string where = origin + ": material #" + std::to_string(index + 1);
  if (!json.is_object()) fail(where, "must be a JSON object");
  const std::string name = text(json, "name", where);
  checkName(name, where);
  where = origin + ": material '" + name + "'";
  checkKeys(json, where, {"name", "aliases", "description", "source", "density", "conductivity", "specific_heat"});

  MaterialRecord record;
  record.m_description = text(json, "description", where);
  record.m_source = text(json, "source", where);
  if (json.contains("aliases")) {
    if (!json["aliases"].is_array()) fail(where + ".aliases", "must be an array of strings");
    for (const Json& alias : json["aliases"]) {
      if (!alias.is_string()) fail(where + ".aliases", "must be an array of strings");
      record.m_aliases.push_back(alias.get<std::string>());
      checkName(record.m_aliases.back(), where + ".aliases");
    }
  }
  if (!json.contains("conductivity")) fail(where, "needs 'conductivity'");
  auto conductivity = parseProperty(json["conductivity"], where + ".conductivity", "conductivity", record.m_warnings);
  std::shared_ptr<const Property> specificHeat;
  if (json.contains("specific_heat"))
    specificHeat = parseProperty(json["specific_heat"], where + ".specific_heat", "specific heat", record.m_warnings);
  record.m_hasDensity = json.contains("density");
  record.m_material = makeMaterial(name, conductivity, record.m_hasDensity ? number(json["density"], where + ".density") : 1.0, specificHeat);
  return record;
}

}  // namespace

std::string linearPropertyWarning(const std::string& what, Real beta, Real Tref) {
  if (beta >= 0) return "";
  std::ostringstream text;
  text << what << " drops to zero at T = " << Tref - 1 / beta << " K; the solver fails if temperatures get close to it";
  return text.str();
}

std::string MaterialRecord::text() const {
  std::ostringstream text;
  text << "k: " << m_material.m_conductivity->describe();
  if (m_hasDensity) text << "; rho = " << m_material.m_density << " kg/m^3";
  if (m_material.m_specificHeat) text << "; c: " << m_material.m_specificHeat->describe();
  return text.str();
}

MaterialLibrary MaterialLibrary::fromFile(const std::string& path) {
  std::ifstream is(std::filesystem::u8path(path), std::ios::binary);
  if (!is) throw std::invalid_argument("material library: cannot open '" + path + "'");
  const std::string content{std::istreambuf_iterator<char>(is), std::istreambuf_iterator<char>()};
  return fromJson(content, path);
}

MaterialLibrary MaterialLibrary::fromJson(const std::string& json, const std::string& origin) {
  Json root;
  try {
    root = Json::parse(json);
  } catch (const Json::exception& error) {   // the message has the line and column
    fail(origin, std::string("not valid JSON: ") + error.what());
  }
  checkKeys(root, origin, {"units", "materials"});
  // "units" documents the file; anything other than SI would be silently wrong, so it is checked.
  static const Json si = {{"temperature", "K"}, {"conductivity", "W/(m K)"}, {"specific_heat", "J/(kg K)"}, {"density", "kg/m^3"}};
  if (root.contains("units") && root["units"] != si) fail(origin, "'units' must be " + si.dump() + "; convert the data to SI");
  if (!root.contains("materials") || !root["materials"].is_array()) fail(origin, "needs an array 'materials'");

  MaterialLibrary lib;
  const Json& list = root["materials"];
  for (size_t i = 0; i < list.size(); ++i) {
    MaterialRecord record = parseMaterial(list[i], origin, i);
    std::vector<std::string> names = record.m_aliases;
    names.push_back(record.m_material.m_name);
    for (const std::string& name : names)
      if (const MaterialRecord* other = lib.find(name))
        fail(origin, "material '" + record.m_material.m_name + "': the name '" + name + "' is already used by '" + other->m_material.m_name + "'");
    lib.m_records.push_back(std::move(record));
  }
  return lib;
}

const MaterialRecord* MaterialLibrary::find(const std::string& name) const {
  for (const MaterialRecord& record : m_records) {
    if (record.m_material.m_name == name) return &record;
    for (const std::string& alias : record.m_aliases)
      if (alias == name) return &record;
  }
  return nullptr;
}

const MaterialRecord& MaterialLibrary::get(const std::string& name) const {
  if (const MaterialRecord* record = find(name)) return *record;
  std::string names;
  for (const MaterialRecord& record : m_records) names += (names.empty() ? "" : ", ") + record.m_material.m_name;
  throw std::invalid_argument("the material library has no '" + name + "'. Available: " + (names.empty() ? "none" : names));
}

}  // namespace fem3d

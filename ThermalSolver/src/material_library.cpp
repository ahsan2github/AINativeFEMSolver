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
void checkKeys(const Json& j, const std::string& where, std::initializer_list<const char*> allowed) {
  if (!j.is_object()) fail(where, "must be a JSON object");
  for (const auto& item : j.items()) {
    bool known = false;
    std::string names;
    for (const char* a : allowed) {
      known = known || item.key() == a;
      names += (names.empty() ? "" : ", ") + std::string(a);
    }
    if (!known) fail(where, "unknown field '" + item.key() + "'. Allowed: " + names);
  }
}

Real number(const Json& j, const std::string& where, bool positive = true) {
  if (!j.is_number()) fail(where, "must be a number");
  const Real v = j.get<Real>();
  if (!std::isfinite(v) || (positive && v <= 0)) fail(where, positive ? "must be a positive number" : "must be finite");
  return v;
}

std::vector<Real> numbers(const Json& j, const std::string& where) {
  if (!j.is_array()) fail(where, "must be an array of numbers");
  std::vector<Real> v;
  for (size_t i = 0; i < j.size(); ++i) v.push_back(number(j[i], where + "[" + std::to_string(i) + "]"));
  return v;
}

std::string text(const Json& j, const char* key, const std::string& where) {
  if (!j.contains(key)) return "";
  if (!j[key].is_string()) fail(where + "." + key, "must be a string");
  return j[key].get<std::string>();
}

void checkName(const std::string& name, const std::string& where) {
  bool ok = !name.empty();
  for (char c : name) ok = ok && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_');
  if (!ok) fail(where, "name '" + name + "' must use only a-z, 0-9 and _");
}

std::shared_ptr<const Property> parseProperty(const Json& j, const std::string& where, const std::string& what,
                                              std::vector<std::string>& warnings) {
  if (j.is_number()) return std::make_shared<ConstantProperty>(number(j, where));
  if (!j.is_object())
    fail(where, "must be a number, {\"value\", \"temperature_coefficient\", \"reference_temperature\"} or "
                "{\"temperatures\", \"values\"}");
  if (j.contains("temperatures") || j.contains("values")) {
    checkKeys(j, where, {"temperatures", "values"});
    if (!j.contains("temperatures") || !j.contains("values")) fail(where, "a table needs both 'temperatures' and 'values'");
    std::vector<Real> T = numbers(j["temperatures"], where + ".temperatures");
    std::vector<Real> v = numbers(j["values"], where + ".values");
    if (T.size() < 2) fail(where, "a table needs at least 2 temperatures");
    if (T.size() != v.size())
      fail(where, std::to_string(T.size()) + " temperatures but " + std::to_string(v.size()) + " values");
    for (size_t i = 1; i < T.size(); ++i)
      if (T[i] <= T[i - 1]) fail(where + ".temperatures", "must be strictly increasing");
    return std::make_shared<TableProperty>(std::move(T), std::move(v));
  }
  checkKeys(j, where, {"value", "temperature_coefficient", "reference_temperature"});
  if (!j.contains("value")) fail(where, "needs 'value' (or 'temperatures' and 'values')");
  const Real v0 = number(j["value"], where + ".value");
  if (!j.contains("temperature_coefficient")) return std::make_shared<ConstantProperty>(v0);
  const Real beta = number(j["temperature_coefficient"], where + ".temperature_coefficient", false);
  // Required, not defaulted: the coefficient means nothing without it.
  if (!j.contains("reference_temperature")) fail(where, "'temperature_coefficient' needs 'reference_temperature' (K)");
  const Real Tref = number(j["reference_temperature"], where + ".reference_temperature");
  if (beta == 0) return std::make_shared<ConstantProperty>(v0);
  const std::string w = linearPropertyWarning(what, beta, Tref);
  if (!w.empty()) warnings.push_back(w);
  return std::make_shared<LinearProperty>(v0, beta, Tref);
}

MaterialRecord parseMaterial(const Json& j, const std::string& origin, size_t index) {
  std::string where = origin + ": material #" + std::to_string(index + 1);
  if (!j.is_object()) fail(where, "must be a JSON object");
  const std::string name = text(j, "name", where);
  checkName(name, where);
  where = origin + ": material '" + name + "'";
  checkKeys(j, where, {"name", "aliases", "description", "source", "density", "conductivity", "specific_heat"});

  MaterialRecord r;
  r.description = text(j, "description", where);
  r.source = text(j, "source", where);
  if (j.contains("aliases")) {
    if (!j["aliases"].is_array()) fail(where + ".aliases", "must be an array of strings");
    for (const Json& a : j["aliases"]) {
      if (!a.is_string()) fail(where + ".aliases", "must be an array of strings");
      r.aliases.push_back(a.get<std::string>());
      checkName(r.aliases.back(), where + ".aliases");
    }
  }
  if (!j.contains("conductivity")) fail(where, "needs 'conductivity'");
  auto k = parseProperty(j["conductivity"], where + ".conductivity", "conductivity", r.warnings);
  std::shared_ptr<const Property> c;
  if (j.contains("specific_heat"))
    c = parseProperty(j["specific_heat"], where + ".specific_heat", "specific heat", r.warnings);
  r.hasDensity = j.contains("density");
  r.material = makeMaterial(name, k, r.hasDensity ? number(j["density"], where + ".density") : 1.0, c);
  return r;
}

}  // namespace

std::string linearPropertyWarning(const std::string& what, Real beta, Real Tref) {
  if (beta >= 0) return "";
  std::ostringstream s;
  s << what << " drops to zero at T = " << Tref - 1 / beta << " K; the solver fails if temperatures get close to it";
  return s.str();
}

std::string MaterialRecord::text() const {
  std::ostringstream s;
  s << "k: " << material.conductivity->describe();
  if (hasDensity) s << "; rho = " << material.density << " kg/m^3";
  if (material.specificHeat) s << "; c: " << material.specificHeat->describe();
  return s.str();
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
  } catch (const Json::exception& e) {   // the message has the line and column
    fail(origin, std::string("not valid JSON: ") + e.what());
  }
  checkKeys(root, origin, {"units", "materials"});
  // "units" documents the file; anything other than SI would be silently wrong, so it is checked.
  static const Json si = {{"temperature", "K"}, {"conductivity", "W/(m K)"}, {"specific_heat", "J/(kg K)"}, {"density", "kg/m^3"}};
  if (root.contains("units") && root["units"] != si) fail(origin, "'units' must be " + si.dump() + "; convert the data to SI");
  if (!root.contains("materials") || !root["materials"].is_array()) fail(origin, "needs an array 'materials'");

  MaterialLibrary lib;
  const Json& list = root["materials"];
  for (size_t i = 0; i < list.size(); ++i) {
    MaterialRecord r = parseMaterial(list[i], origin, i);
    std::vector<std::string> names = r.aliases;
    names.push_back(r.material.name);
    for (const std::string& n : names)
      if (const MaterialRecord* other = lib.find(n))
        fail(origin, "material '" + r.material.name + "': the name '" + n + "' is already used by '" + other->material.name + "'");
    lib.records_.push_back(std::move(r));
  }
  return lib;
}

const MaterialRecord* MaterialLibrary::find(const std::string& name) const {
  for (const MaterialRecord& r : records_) {
    if (r.material.name == name) return &r;
    for (const std::string& a : r.aliases)
      if (a == name) return &r;
  }
  return nullptr;
}

const MaterialRecord& MaterialLibrary::get(const std::string& name) const {
  if (const MaterialRecord* r = find(name)) return *r;
  std::string names;
  for (const MaterialRecord& r : records_) names += (names.empty() ? "" : ", ") + r.material.name;
  throw std::invalid_argument("the material library has no '" + name + "'. Available: " + (names.empty() ? "none" : names));
}

}  // namespace fem3d

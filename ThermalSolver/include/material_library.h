#pragma once
// Materials defined in a JSON file (materials/materials.json), looked up by name or alias.
// Adding a material means adding an entry to that file; no code changes. Format of one entry:
//   {"name": "aisi_304", "conductivity": <property>, "specific_heat": <property>, "density": 7900,
//    "aliases": [...], "description": "...", "source": "..."}       (only name and conductivity are required)
// <property> is one of the Property classes of material.h, in SI units and kelvin:
//   14.9                                                                                constant
//   {"value": 14, "temperature_coefficient": 0.0012, "reference_temperature": 293.15}   linear in T
//   {"temperatures": [300, 400], "values": [14.9, 16.6]}                                table
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "material.h"

namespace fem3d {

struct MaterialRecord {
  Material m_material;
  bool m_hasDensity = false;             // material.density is a placeholder when false
  std::vector<std::string> m_aliases;
  std::string m_description, m_source;
  std::vector<std::string> m_warnings;   // plausible but suspicious data, passed on when it is used
  std::optional<std::array<Real, 2>> m_tableRange;   // temperatures covered by a table the user typed in, K
  std::string text() const;              // one-line summary of the properties
};

// Warning for a linear property that reaches zero at some temperature; empty if it never does on heating.
std::string linearPropertyWarning(const std::string& what, Real beta, Real Tref);

class MaterialLibrary {
 public:
  // Both throw std::invalid_argument naming the origin, the material and the field that is wrong.
  static MaterialLibrary fromFile(const std::string& path);   // UTF-8 path
  static MaterialLibrary fromJson(const std::string& json, const std::string& origin = "materials");

  const std::vector<MaterialRecord>& records() const { return m_records; }  // in file order
  const MaterialRecord* find(const std::string& nameOrAlias) const;         // nullptr if unknown
  // Throws with the list of available names if unknown.
  const MaterialRecord& get(const std::string& nameOrAlias) const;

 private:
  std::vector<MaterialRecord> m_records;
};

}  // namespace fem3d

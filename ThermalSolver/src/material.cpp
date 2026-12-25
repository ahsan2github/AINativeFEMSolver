#include "material.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace fem3d {

std::string ConstantProperty::describe() const {
  std::ostringstream text;
  text << "constant " << v_;
  return text.str();
}

std::string LinearProperty::describe() const {
  std::ostringstream text;
  text << v0_ << " * (1 + " << beta_ << " * (T - " << Tref_ << "))";
  return text.str();
}

TableProperty::TableProperty(std::vector<Real> temperatures, std::vector<Real> values) : T_(std::move(temperatures)), v_(std::move(values)) {
  if (T_.size() != v_.size() || T_.empty()) throw std::invalid_argument("TableProperty: T and value tables must be non-empty and equally long");
  for (size_t i = 1; i < T_.size(); ++i)
    if (!(T_[i] > T_[i - 1])) throw std::invalid_argument("TableProperty: temperatures must be strictly increasing");
}

Real TableProperty::value(Real T) const {
  if (T <= T_.front()) return v_.front();
  if (T >= T_.back()) return v_.back();
  const size_t i = std::upper_bound(T_.begin(), T_.end(), T) - T_.begin();
  const Real w = (T - T_[i - 1]) / (T_[i] - T_[i - 1]);
  return (1 - w) * v_[i - 1] + w * v_[i];
}

Real TableProperty::deriv(Real T) const {
  if (T <= T_.front() || T >= T_.back()) return 0;
  const size_t i = std::upper_bound(T_.begin(), T_.end(), T) - T_.begin();
  return (v_[i] - v_[i - 1]) / (T_[i] - T_[i - 1]);
}

std::string TableProperty::describe() const {
  std::ostringstream text;
  text << "table of " << T_.size() << " points from T = " << T_.front() << " to " << T_.back();
  return text.str();
}

Material makeMaterial(const std::string& name, std::shared_ptr<const Property> conductivity, Real density,
                      std::shared_ptr<const Property> specificHeat) {
  Material material;
  material.name = name;
  material.conductivity = std::move(conductivity);
  material.density = density;
  material.specificHeat = std::move(specificHeat);
  return material;
}

}  // namespace fem3d

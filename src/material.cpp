#include "material.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace fem3d {

std::string ConstantProperty::describe() const {
  std::ostringstream s;
  s << "constant " << v_;
  return s.str();
}

std::string LinearProperty::describe() const {
  std::ostringstream s;
  s << v0_ << " * (1 + " << beta_ << " * (T - " << Tref_ << "))";
  return s.str();
}

TableProperty::TableProperty(std::vector<Real> T, std::vector<Real> v) : T_(std::move(T)), v_(std::move(v)) {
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
  std::ostringstream s;
  s << "table of " << T_.size() << " points from T = " << T_.front() << " to " << T_.back();
  return s.str();
}

Material makeMaterial(const std::string& name, std::shared_ptr<const Property> k, Real density,
                      std::shared_ptr<const Property> c) {
  Material m;
  m.name = name;
  m.conductivity = std::move(k);
  m.density = density;
  m.specificHeat = std::move(c);
  return m;
}

}  // namespace fem3d

#include "material.h"

#include <algorithm>
#include <sstream>
#include <stdexcept>

namespace fem3d {

std::string ConstantProperty::describe() const {
  std::ostringstream text;
  text << "constant " << m_v;
  return text.str();
}

std::string LinearProperty::describe() const {
  std::ostringstream text;
  text << m_v0 << " * (1 + " << m_beta << " * (T - " << m_Tref << "))";
  return text.str();
}

TableProperty::TableProperty(std::vector<Real> temperatures, std::vector<Real> values) : m_T(std::move(temperatures)), m_v(std::move(values)) {
  if (m_T.size() != m_v.size() || m_T.empty()) throw std::invalid_argument("TableProperty: T and value tables must be non-empty and equally long");
  for (size_t i = 1; i < m_T.size(); ++i)
    if (!(m_T[i] > m_T[i - 1])) throw std::invalid_argument("TableProperty: temperatures must be strictly increasing");
}

Real TableProperty::value(Real T) const {
  if (T <= m_T.front()) return m_v.front();
  if (T >= m_T.back()) return m_v.back();
  const size_t i = std::upper_bound(m_T.begin(), m_T.end(), T) - m_T.begin();
  const Real w = (T - m_T[i - 1]) / (m_T[i] - m_T[i - 1]);
  return (1 - w) * m_v[i - 1] + w * m_v[i];
}

Real TableProperty::deriv(Real T) const {
  if (T <= m_T.front() || T >= m_T.back()) return 0;
  const size_t i = std::upper_bound(m_T.begin(), m_T.end(), T) - m_T.begin();
  return (m_v[i] - m_v[i - 1]) / (m_T[i] - m_T[i - 1]);
}

std::string TableProperty::describe() const {
  std::ostringstream text;
  text << "table of " << m_T.size() << " points from T = " << m_T.front() << " to " << m_T.back();
  return text.str();
}

Material makeMaterial(const std::string& name, std::shared_ptr<const Property> conductivity, Real density,
                      std::shared_ptr<const Property> specificHeat) {
  Material material;
  material.m_name = name;
  material.m_conductivity = std::move(conductivity);
  material.m_density = density;
  material.m_specificHeat = std::move(specificHeat);
  return material;
}

}  // namespace fem3d

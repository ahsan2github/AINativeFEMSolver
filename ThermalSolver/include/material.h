#pragma once
// Temperature-dependent material properties. A Property returns value(T) and dvalue/dT;
// the Newton tangent needs the derivative.
#include <memory>
#include <string>
#include <vector>

#include "types.h"

namespace fem3d {

class Property {
 public:
  virtual ~Property() = default;
  virtual Real value(Real T) const = 0;
  virtual Real deriv(Real T) const = 0;
  virtual std::string describe() const = 0;
};

class ConstantProperty final : public Property {
 public:
  explicit ConstantProperty(Real v) : m_v(v) {}
  Real value(Real) const override { return m_v; }
  Real deriv(Real) const override { return 0; }
  std::string describe() const override;
 private:
  Real m_v;
};

// v0 * (1 + beta * (T - Tref))
class LinearProperty final : public Property {
 public:
  LinearProperty(Real v0, Real beta, Real Tref = 0) : m_v0(v0), m_beta(beta), m_Tref(Tref) {}
  Real value(Real T) const override { return m_v0 * (1 + m_beta * (T - m_Tref)); }
  Real deriv(Real) const override { return m_v0 * m_beta; }
  std::string describe() const override;
 private:
  Real m_v0, m_beta, m_Tref;
};

// Piecewise-linear interpolation of (T_i, v_i), constant extrapolation outside the table.
class TableProperty final : public Property {
 public:
  TableProperty(std::vector<Real> temperatures, std::vector<Real> values);
  Real value(Real T) const override;
  Real deriv(Real T) const override;
  std::string describe() const override;
 private:
  std::vector<Real> m_T, m_v;
};

struct Material {
  std::string m_name = "default";
  std::shared_ptr<const Property> m_conductivity;  // k(T)   [W/(m K)]
  std::shared_ptr<const Property> m_specificHeat;  // c(T)   [J/(kg K)], needed for transient
  Real m_density = 1;                             // rho    [kg/m^3]
};

Material makeMaterial(const std::string& name, std::shared_ptr<const Property> conductivity,
                      Real density = 1, std::shared_ptr<const Property> specificHeat = nullptr);

}  // namespace fem3d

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
  explicit ConstantProperty(Real v) : v_(v) {}
  Real value(Real) const override { return v_; }
  Real deriv(Real) const override { return 0; }
  std::string describe() const override;
 private:
  Real v_;
};

// v0 * (1 + beta * (T - Tref))
class LinearProperty final : public Property {
 public:
  LinearProperty(Real v0, Real beta, Real Tref = 0) : v0_(v0), beta_(beta), Tref_(Tref) {}
  Real value(Real T) const override { return v0_ * (1 + beta_ * (T - Tref_)); }
  Real deriv(Real) const override { return v0_ * beta_; }
  std::string describe() const override;
 private:
  Real v0_, beta_, Tref_;
};

// Piecewise-linear interpolation of (T_i, v_i), constant extrapolation outside the table.
class TableProperty final : public Property {
 public:
  TableProperty(std::vector<Real> temperatures, std::vector<Real> values);
  Real value(Real T) const override;
  Real deriv(Real T) const override;
  std::string describe() const override;
 private:
  std::vector<Real> T_, v_;
};

struct Material {
  std::string name = "default";
  std::shared_ptr<const Property> conductivity;   // k(T)   [W/(m K)]
  std::shared_ptr<const Property> specificHeat;   // c(T)   [J/(kg K)], needed for transient
  Real density = 1;                               // rho    [kg/m^3]
};

Material makeMaterial(const std::string& name, std::shared_ptr<const Property> conductivity,
                      Real density = 1, std::shared_ptr<const Property> specificHeat = nullptr);

}  // namespace fem3d

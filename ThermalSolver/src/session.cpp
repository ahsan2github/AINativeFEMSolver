#include "session.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>

#include "boundary_kernels.h"
#include "postprocess.h"

namespace fem3d {
namespace {

constexpr Real kInf = std::numeric_limits<Real>::infinity();
constexpr Index kMaxVoxels = 2000000;

Vec3 vec(const Point& p) { return Vec3(p[0], p[1], p[2]); }
Point pt(const Vec3& v) { return {v[0], v[1], v[2]}; }

std::string fmt(Real v) {
  std::ostringstream s;
  s << std::setprecision(6) << v;
  return s.str();
}
std::string fmt(const Point& p) { return "[" + fmt(p[0]) + ", " + fmt(p[1]) + ", " + fmt(p[2]) + "]"; }

[[noreturn]] void fail(const std::string& fn, const std::string& msg) { throw std::invalid_argument(fn + ": " + msg); }

int axisIndex(const std::string& fn, const std::string& axis) {
  if (axis == "x") return 0;
  if (axis == "y") return 1;
  if (axis == "z") return 2;
  fail(fn, "axis must be 'x', 'y' or 'z', got '" + axis + "'");
}

void checkName(const std::string& fn, const std::string& name) {
  bool ok = !name.empty() && name[0] >= 'a' && name[0] <= 'z';
  for (char c : name) ok = ok && ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_');
  if (!ok) fail(fn, "name '" + name + "' must start with a lowercase letter and use only a-z, 0-9 and _");
}

bool isBuiltInSurface(const std::string& n) {
  static const std::set<std::string> names = {"exterior", "xmin", "xmax", "ymin", "ymax", "zmin", "zmax",
                                              "left", "right", "front", "back", "bottom", "top"};
  return names.count(n) > 0;
}

void checkPositive(const std::string& fn, const char* what, Real v) {
  if (!std::isfinite(v) || v <= 0) fail(fn, std::string(what) + " must be a positive number, got " + fmt(v));
}

void checkTemperature(const std::string& fn, const char* what, Real T, std::vector<std::string>& warnings) {
  if (!std::isfinite(T) || T <= 0)
    fail(fn, std::string(what) + " must be in kelvin (> 0), got " + fmt(T) + ". Convert: T[K] = T[C] + 273.15");
  if (T < 150)
    warnings.push_back(std::string(what) + " = " + fmt(T) + " K is very low; temperatures are in kelvin (20 C = 293.15 K)");
}

bool inBox(const Vec3& x, const Vec3& lo, const Vec3& hi, Real tol = 0) {
  return ((x.array() >= lo.array() - tol).all() && (x.array() <= hi.array() + tol).all());
}

std::pair<Vec3, Vec3> region(const std::string& fn, const std::optional<Point>& lo, const std::optional<Point>& hi) {
  if (lo.has_value() != hi.has_value()) fail(fn, "give both region_min and region_max, or neither for the whole part");
  if (!lo) return {Vec3::Constant(-kInf), Vec3::Constant(kInf)};
  const Vec3 a = vec(*lo), b = vec(*hi);
  if ((a.array() > b.array()).any()) fail(fn, "region_min " + fmt(*lo) + " must be <= region_max " + fmt(*hi) + " in every component");
  return {a, b};
}

Vec3 elementCenter(const Mesh& m, Index e) {
  Vec3 c = Vec3::Zero();
  for (int a = 0; a < m.nen(e); ++a) c += m.nodes[m.elemNodes(e)[a]];
  return c / m.nen(e);
}

std::pair<Vec3, Vec3> boundingBox(const Mesh& m) {
  Vec3 lo = Vec3::Constant(kInf), hi = Vec3::Constant(-kInf);
  for (const Vec3& x : m.nodes) {
    lo = lo.cwiseMin(x);
    hi = hi.cwiseMax(x);
  }
  return {lo, hi};
}

// "Hex8: 16, Tet4: 256"
std::string elementTypes(const Mesh& m) {
  std::vector<Index> count(m.types().size(), 0);
  for (Index e = 0; e < m.numElems(); ++e) ++count[m.typeIndex(e)];
  std::string s;
  for (size_t t = 0; t < count.size(); ++t)
    s += (t ? ", " : "") + std::string(m.types()[t]->name()) + ": " + std::to_string(count[t]);
  return s;
}

std::vector<SolidInfo> solidInfo(const ImportedMesh& im) {
  std::vector<SolidInfo> out;
  for (size_t i = 0; i < im.solids.size(); ++i) out.push_back({im.solids[i], 0, im.solidVolume[i]});
  for (int i : im.solidOf) ++out[i].elements;
  return out;
}

// Calls f(e, N, x, JxW) at every volume quadrature point.
template <class F>
void forEachVolumeQp(const Mesh& m, F&& f) {
  struct Table {   // shape functions of one element type
    std::vector<ElemVec> N;
    std::vector<ShapeGrad> dN;
  };
  std::vector<Table> tables;
  for (const Element* el : m.types()) {
    const QuadRule& rule = el->volumeRule();
    Table t;
    t.N.resize(rule.size());
    t.dN.resize(rule.size());
    for (int g = 0; g < rule.size(); ++g) el->shape(rule.points[g], t.N[g], t.dN[g]);
    tables.push_back(std::move(t));
  }
  ElemCoords Xe;
  for (Index e = 0; e < m.numElems(); ++e) {
    const QuadRule& rule = m.elem(e).volumeRule();
    const std::vector<ElemVec>& N = tables[m.typeIndex(e)].N;
    const std::vector<ShapeGrad>& dN = tables[m.typeIndex(e)].dN;
    m.elementCoords(e, Xe);
    for (int g = 0; g < rule.size(); ++g) {
      const Real JxW = (dN[g].transpose() * Xe).determinant() * rule.weights[g];
      const Vec3 x = Xe.transpose() * N[g];
      f(e, N[g], x, JxW);
    }
  }
}

// Calls f(face nodes (global), N, x, JxW) at every face quadrature point of the given faces.
template <class F>
void forEachFaceQp(const Mesh& m, const std::vector<Face>& faces, F&& f) {
  ElemVec N;
  FaceGrad dN;
  std::vector<Index> nodes;
  for (const Face& fc : faces) {
    const Element& el = m.elem(fc.elem);
    const auto& fn = el.faceNodes(fc.local);
    const Index* c = m.elemNodes(fc.elem);
    nodes.resize(fn.size());
    for (size_t a = 0; a < fn.size(); ++a) nodes[a] = c[fn[a]];
    const QuadRule& r = el.faceRule(fc.local);
    for (int g = 0; g < r.size(); ++g) {
      el.faceShape(fc.local, r.points[g].head<2>(), N, dN);
      Vec3 x = Vec3::Zero(), ds = Vec3::Zero(), dt = Vec3::Zero();
      for (size_t a = 0; a < nodes.size(); ++a) {
        x += N[a] * m.nodes[nodes[a]];
        ds += dN(a, 0) * m.nodes[nodes[a]];
        dt += dN(a, 1) * m.nodes[nodes[a]];
      }
      f(nodes, N, x, ds.cross(dt).norm() * r.weights[g]);
    }
  }
}

long long faceKey(const Face& f) { return static_cast<long long>(f.elem) * 8 + f.local; }

Real interpolate(const std::vector<Index>& nodes, const ElemVec& N, const VecX& T) {
  Real v = 0;
  for (size_t a = 0; a < nodes.size(); ++a) v += N[a] * T[nodes[a]];
  return v;
}

}  // namespace

// ============================================================================ labels
std::string Session::BcSpec::label() const {
  switch (kind) {
    case BcKind::Fixed: return "fixed temperature " + fmt(a) + " K on '" + surface + "'";
    case BcKind::Flux:
      return usePower ? "heat flux, total " + fmt(a) + " W, on '" + surface + "'"
                      : "heat flux " + fmt(a) + " W/m^2 on '" + surface + "'";
    case BcKind::Convection:
      return "convection h = " + fmt(a) + " W/(m^2 K) to " + fmt(b) + " K on '" + surface + "'";
  }
  return "";
}

std::string Session::SourceSpec::label() const {
  std::string s;
  if (moving) {
    s = "'" + name + "': moving Gaussian source " + fmt(power) + " W, beam radius " + fmt(radius) + " m, depth " +
        fmt(depth) + " m, from " + fmt(start) + " with velocity " + fmt(velocity) + " m/s";
  } else {
    s = "'" + name + "': volume source " + (usePower ? fmt(power) + " W" : fmt(density) + " W/m^3") +
        (!solid.empty() ? " in the solid '" + solid + "'" : region ? "" : " in the whole part") +
        (region ? " in box " + fmt(lo) + " - " + fmt(hi) : "");
  }
  if (t0 > 0 || t1) s += ", active from t = " + fmt(t0) + " s" + (t1 ? " to " + fmt(*t1) + " s" : "");
  return s;
}

// ============================================================================ construction / geometry
// Material id 0 is a placeholder for "no material assigned". checkSolvable() refuses to solve while any
// voxel uses it; it carries dummy properties only so that the core's own validation of the material list passes.
Session::Session() {
  const auto one = std::make_shared<ConstantProperty>(1.0);
  materials_.emplace_back();
  materials_[0].material = makeMaterial("(none)", one, 1.0, one);
}

void Session::requireModel(const std::string& fn) const {
  if (!grid_ && !imported_) fail(fn, nextStep_);
}

void Session::clear_model(const std::string& next_step) {
  discard_mesh(next_step);
  materials_.resize(1);
  assignments_.clear();
  surfaces_.clear();
  bcs_.clear();
  sources_.clear();
  initialT_ = 293.15;
}

void Session::discard_mesh(const std::string& next_step) {
  grid_.reset();
  imported_.reset();
  nextStep_ = next_step;
  meshValid_ = false;
  modelChanged();
}

MeshResult Session::set_mesh(const MeshData& data, bool keep_conditions) {
  auto imported = std::make_unique<ImportedMesh>(importMesh(data));   // may throw: keep the old model then
  if (keep_conditions) discard_mesh(nextStep_);
  else clear_model(nextStep_);
  imported_ = std::move(imported);

  MeshResult r;
  r.warnings = imported_->warnings;
  for (const MaterialAssignment& a : assignments_)
    if (applyAssignment(a) == 0)
      r.warnings.push_back("material '" + materials_[a.material].material.name + "' no longer covers any element; assign it again");
  ensureMesh();
  const Mesh& m = problem_.mesh;
  for (const BcSpec& b : bcs_)
    if (!m.hasFaceSet(b.surface) || m.faceSet(b.surface).empty())
      r.warnings.push_back("the condition on '" + b.surface + "' has no surface on the new mesh; remove_condition('" + b.surface + "')");
  r.source = imported_->source;
  r.element_types = elementTypes(m);
  r.elements = m.numElems();
  r.nodes = m.numNodes();
  r.solids = solidInfo(*imported_);
  r.surfaces = m.faceSetNames();
  const auto [lo, hi] = boundingBox(m);
  const Vec3 size = hi - lo;
  if (LinearSolver::hasPardiso() ? m.numNodes() > 60000 : m.numNodes() > 20000)
    r.warnings.push_back(std::string("large mesh: a transient run with many steps may take many minutes") +
                         (LinearSolver::hasPardiso() ? "" : "; set_solver_options with linear_solver 'bicgstab' is faster here"));
  if (size.maxCoeff() > 5) r.warnings.push_back("the part is " + fmt(size.maxCoeff()) + " m long; lengths are in metres (a mesh in mm needs scale 0.001)");
  return r;
}

std::vector<std::string> Session::solid_names() const {
  return imported_ ? imported_->solids : std::vector<std::string>{};
}

int Session::solidIndex(const std::string& fn, const std::string& name) const {
  if (!imported_) fail(fn, "a voxel grid has no named solids; use region_min and region_max");
  std::string names;
  for (size_t i = 0; i < imported_->solids.size(); ++i) {
    if (imported_->solids[i] == name) return static_cast<int>(i);
    names += (i ? ", " : "") + imported_->solids[i];
  }
  fail(fn, "there is no solid '" + name + "'. Available: " + names);
}

Index Session::applyAssignment(const MaterialAssignment& a) {
  Mesh& m = imported_->mesh;
  Index n = 0;
  for (Index e = 0; e < m.numElems(); ++e) {
    if (!a.solid.empty() && imported_->solids[imported_->solidOf[e]] != a.solid) continue;
    if (!inBox(elementCenter(m, e), a.lo, a.hi)) continue;
    m.material[e] = a.material;
    ++n;
  }
  return n;
}

Real Session::nodeSpacing(const Vec3& x) const {
  if (grid_) return voxelSize_;
  const Mesh& m = imported_->mesh;
  Index best = 0;
  Real d = kInf;
  for (Index e = 0; e < m.numElems(); ++e) {
    const Real de = (elementCenter(m, e) - x).squaredNorm();
    if (de < d) {
      d = de;
      best = e;
    }
  }
  Real length = 0;   // mean edge of the element's first face
  const std::vector<int>& fn = m.elem(best).faceNodes(0);
  const int corners = m.elem(best).faceCorners(0);
  for (int a = 0; a < corners; ++a)
    length += (m.nodes[m.elemNodes(best)[fn[a]]] - m.nodes[m.elemNodes(best)[fn[(a + 1) % corners]]]).norm() / corners;
  return static_cast<int>(fn.size()) > corners ? length / 2 : length;   // quadratic: nodes at the midsides too
}

GridResult Session::create_voxel_grid(const Point& size, Real voxel_size, const Point& origin) {
  const std::string fn = "create_voxel_grid";
  checkPositive(fn, "voxel_size", voxel_size);
  for (int d = 0; d < 3; ++d) checkPositive(fn, "size components", size[d]);
  GridResult r;
  long long total = 1;
  for (int d = 0; d < 3; ++d) {
    r.voxels[d] = std::max(1, static_cast<int>(std::lround(size[d] / voxel_size)));
    r.actual_size[d] = r.voxels[d] * voxel_size;
    total *= r.voxels[d];
  }
  if (total > kMaxVoxels)
    fail(fn, "this needs " + std::to_string(total) + " voxels (" + std::to_string(r.voxels[0]) + " x " +
                 std::to_string(r.voxels[1]) + " x " + std::to_string(r.voxels[2]) + "), more than the limit of " +
                 std::to_string(kMaxVoxels) + ". Use a larger voxel_size. Lengths are in metres (3 mm = 0.003).");
  for (int d = 0; d < 3; ++d)
    if (std::abs(r.actual_size[d] - size[d]) > 1e-6 * size[d])
      r.warnings.push_back("size " + fmt(size[d]) + " m in " + "xyz"[d] + " is not a multiple of voxel_size; rounded to " +
                           fmt(r.actual_size[d]) + " m");
  if (*std::max_element(size.begin(), size.end()) > 5)
    r.warnings.push_back("the part is larger than 5 m; lengths are in metres (20 mm = 0.02)");
  if (std::min({r.voxels[0], r.voxels[1], r.voxels[2]}) < 2)
    r.warnings.push_back("only one voxel across some direction; the temperature cannot vary through that thickness");

  clear_model(nextStep_);
  grid_ = std::make_unique<VoxelGrid>(r.voxels[0], r.voxels[1], r.voxels[2], Vec3::Constant(voxel_size), vec(origin));
  voxelSize_ = voxel_size;
  return r;
}

CutResult Session::applyCut(const std::string& fn, const std::string& name,
                            const std::function<bool(const Vec3&)>& inside) {
  requireModel(fn);
  if (!grid_) fail(fn, "this model is a finished mesh and cannot be cut; start again with create_part or create_voxel_grid");
  checkName(fn, name);
  if (isBuiltInSurface(name)) fail(fn, "'" + name + "' is a built-in surface name; choose another name");
  for (const auto& s : surfaces_)
    if (s.name == name) fail(fn, "'" + name + "' is already a surface made with define_surface; choose another name");
  Index hit = 0;
  const VoxelGrid& g = *grid_;
  for (int k = 0; k < g.nz(); ++k)
    for (int j = 0; j < g.ny(); ++j)
      for (int i = 0; i < g.nx(); ++i)
        if (g.active(i, j, k) && inside(g.voxelCenter(i, j, k))) ++hit;
  CutResult r;
  if (hit == g.numActive()) fail(fn, "this cut would remove the whole part; check the position and size (in metres)");
  grid_->subtract(name, inside);
  r.removed_voxels = hit;
  r.remaining_voxels = grid_->numActive();
  if (hit == 0)
    r.warnings.push_back("the cut removed no voxels: it lies outside the part or is thinner than one voxel (" +
                         fmt(voxelSize_) + " m)");
  meshValid_ = false;
  modelChanged();
  return r;
}

CutResult Session::subtract_box(const std::string& name, const Point& min, const Point& max) {
  const Vec3 lo = vec(min), hi = vec(max);
  if ((lo.array() > hi.array()).any()) fail("subtract_box", "min " + fmt(min) + " must be <= max " + fmt(max) + " in every component");
  return applyCut("subtract_box", name, [lo, hi](const Vec3& c) { return inBox(c, lo, hi); });
}

CutResult Session::subtract_cylinder(const std::string& name, const Point& center, const std::string& axis, Real radius) {
  const std::string fn = "subtract_cylinder";
  const int ax = axisIndex(fn, axis);
  checkPositive(fn, "radius", radius);
  const Vec3 c0 = vec(center);
  return applyCut(fn, name, [c0, ax, radius](const Vec3& c) {
    Vec3 d = c - c0;
    d[ax] = 0;
    return d.norm() <= radius;
  });
}

CutResult Session::subtract_sphere(const std::string& name, const Point& center, Real radius) {
  checkPositive("subtract_sphere", "radius", radius);
  const Vec3 c0 = vec(center);
  return applyCut("subtract_sphere", name, [c0, radius](const Vec3& c) { return (c - c0).norm() <= radius; });
}

// ============================================================================ materials
MaterialResult Session::addMaterial(const std::string& fn, const std::string& name, MaterialRecord record,
                                    const std::optional<Point>& lo, const std::optional<Point>& hi,
                                    const std::optional<std::string>& solid) {
  requireModel(fn);
  if (solid) solidIndex(fn, *solid);   // throws with the available names
  if (name.empty()) fail(fn, "a material needs a name");
  const auto [a, b] = region(fn, lo, hi);
  size_t id = 1;
  while (id < materials_.size() && materials_[id].material.name != name) ++id;
  record.material.name = name;
  MaterialResult r;
  r.name = name;
  r.warnings = record.warnings;
  if (id == materials_.size()) materials_.emplace_back();
  materials_[id] = std::move(record);
  if (grid_) {
    grid_->setMaterial(static_cast<int>(id), a, b);
    const VoxelGrid& g = *grid_;
    for (int k = 0; k < g.nz(); ++k)
      for (int j = 0; j < g.ny(); ++j)
        for (int i = 0; i < g.nx(); ++i)
          if (g.active(i, j, k) && inBox(g.voxelCenter(i, j, k), a, b)) ++r.elements_assigned;
  } else {
    assignments_.push_back({static_cast<int>(id), a, b, solid.value_or("")});
    r.elements_assigned = applyAssignment(assignments_.back());
  }
  if (r.elements_assigned == 0) r.warnings.push_back("the region contains no element centers; nothing got this material");
  meshValid_ = false;
  modelChanged();
  return r;
}

MaterialListResult Session::list_materials() const {
  constexpr Real kRoom = 293.15;
  MaterialListResult r;
  for (const MaterialRecord& rec : library_.records()) {
    LibraryMaterial m;
    m.name = rec.material.name;
    m.aliases = rec.aliases;
    m.description = rec.description;
    const Property& k = *rec.material.conductivity;
    m.conductivity = k.value(kRoom);
    m.temperature_dependent = !dynamic_cast<const ConstantProperty*>(&k);
    if (rec.hasDensity) m.density = rec.material.density;
    if (const Property* c = rec.material.specificHeat.get()) {
      m.specific_heat = c->value(kRoom);
      m.temperature_dependent = m.temperature_dependent || !dynamic_cast<const ConstantProperty*>(c);
    }
    r.materials.push_back(std::move(m));
  }
  return r;
}

MaterialResult Session::assign_material(const std::string& name, std::optional<Point> region_min,
                                        std::optional<Point> region_max, std::optional<std::string> solid) {
  const std::string fn = "assign_material";
  const MaterialRecord* record = library_.find(name);
  if (!record) {
    try {
      library_.get(name);   // throws with the available names
    } catch (const std::invalid_argument& e) {
      fail(fn, std::string(e.what()) + ". If the user gave property values, call set_material or set_material_table instead.");
    }
  }
  return addMaterial(fn, record->material.name, *record, region_min, region_max, solid);
}

MaterialResult Session::set_material(const std::string& name, Real conductivity, std::optional<Real> density,
                                     std::optional<Real> specific_heat, Real conductivity_temperature_coefficient,
                                     Real specific_heat_temperature_coefficient, Real reference_temperature,
                                     std::optional<Point> region_min, std::optional<Point> region_max,
                                     std::optional<std::string> solid) {
  const std::string fn = "set_material";
  std::vector<std::string> warn;
  checkPositive(fn, "conductivity", conductivity);
  if (density) checkPositive(fn, "density", *density);
  if (specific_heat) checkPositive(fn, "specific_heat", *specific_heat);
  checkTemperature(fn, "reference_temperature", reference_temperature, warn);
  auto prop = [&](Real v, Real beta, const char* what) -> std::shared_ptr<const Property> {
    const std::string w = linearPropertyWarning(what, beta, reference_temperature);
    if (!w.empty()) warn.push_back(w);
    if (beta == 0) return std::make_shared<ConstantProperty>(v);
    return std::make_shared<LinearProperty>(v, beta, reference_temperature);
  };
  auto k = prop(conductivity, conductivity_temperature_coefficient, "conductivity");
  std::shared_ptr<const Property> c;
  if (specific_heat) c = prop(*specific_heat, specific_heat_temperature_coefficient, "specific heat");
  MaterialRecord record;
  record.material = makeMaterial(name, k, density.value_or(1.0), c);
  record.hasDensity = density.has_value();
  record.warnings = std::move(warn);
  return addMaterial(fn, name, std::move(record), region_min, region_max, solid);
}

MaterialResult Session::set_material_table(const std::string& name, const std::vector<Real>& temperatures,
                                           const std::vector<Real>& conductivity,
                                           const std::vector<Real>& specific_heat, std::optional<Real> density,
                                           std::optional<Point> region_min, std::optional<Point> region_max,
                                           std::optional<std::string> solid) {
  const std::string fn = "set_material_table";
  std::vector<std::string> warn;
  if (temperatures.size() < 2) fail(fn, "temperatures needs at least 2 values");
  if (conductivity.size() != temperatures.size())
    fail(fn, "conductivity has " + std::to_string(conductivity.size()) + " values but temperatures has " +
                 std::to_string(temperatures.size()));
  if (!specific_heat.empty() && specific_heat.size() != temperatures.size())
    fail(fn, "specific_heat has " + std::to_string(specific_heat.size()) + " values but temperatures has " +
                 std::to_string(temperatures.size()));
  for (size_t i = 0; i < temperatures.size(); ++i) {
    checkTemperature(fn, "table temperature", temperatures[i], warn);
    if (i && temperatures[i] <= temperatures[i - 1]) fail(fn, "temperatures must be strictly increasing");
    checkPositive(fn, "conductivity values", conductivity[i]);
    if (!specific_heat.empty()) checkPositive(fn, "specific_heat values", specific_heat[i]);
  }
  if (density) checkPositive(fn, "density", *density);
  auto k = std::make_shared<TableProperty>(temperatures, conductivity);
  std::shared_ptr<const Property> c;
  if (!specific_heat.empty()) c = std::make_shared<TableProperty>(temperatures, specific_heat);
  MaterialRecord record;
  record.material = makeMaterial(name, k, density.value_or(1.0), c);
  record.hasDensity = density.has_value();
  record.warnings = std::move(warn);
  return addMaterial(fn, name, std::move(record), region_min, region_max, solid);
}

// ============================================================================ mesh and surfaces
void Session::ensureMesh() {
  requireModel("model");
  if (meshValid_) return;
  problem_ = Problem{};
  problem_.mesh = grid_ ? grid_->buildMesh() : imported_->mesh;
  for (const SurfaceSpec& s : surfaces_)
    if (problem_.mesh.hasFaceSet(s.from) && !problem_.mesh.hasFaceSet(s.name)) problem_.mesh.addFaceSet(s.name, selectFaces(s), s.description);
  meshValid_ = true;
  problemValid_ = false;
}

std::string Session::canonicalSurface(const std::string& name) {
  ensureMesh();
  return problem_.mesh.faceSetInfo(name).name;   // throws with the available names
}

std::vector<Face> Session::selectFaces(const SurfaceSpec& s) const {
  const Mesh& m = problem_.mesh;
  std::vector<Face> out;
  // Voxel faces sit on multiples of the voxel size, so a plane may be up to half a voxel off. Faces of a
  // mesh lie on the geometry, where another plane can be close.
  const auto [lo, hi] = boundingBox(m);
  const Real tol = 1e-6 * (hi - lo).norm();
  const Real planeTol = grid_ ? 0.5 * voxelSize_ : 1e-3 * (hi - lo).norm();
  const Vec3 dir = vec(s.direction).normalized();
  const Real cosTol = std::cos(s.angle * kPi / 180) - 1e-12;
  for (const Face& f : m.faceSet(s.from)) {
    const Vec3 c = m.faceCenter(f);
    bool take = false;
    if (s.by == "box") take = inBox(c, vec(s.min), vec(s.max), tol);
    else if (s.by == "plane") take = std::abs(m.faceNormal(f)[s.axis]) > 0.99 && std::abs(c[s.axis] - s.coordinate) < planeTol;
    else if (s.by == "normal") take = m.faceNormal(f).dot(dir) >= cosTol;
    else if (s.by == "near_point") take = (c - vec(s.point)).norm() <= s.radius + tol;
    if (take) out.push_back(f);
  }
  return out;
}

SurfaceResult Session::summarize(const std::string& name) const {
  const Mesh& m = problem_.mesh;
  const FaceSetInfo info = m.faceSetInfo(name);
  SurfaceResult r;
  r.name = info.name;
  r.aliases = m.aliasesOf(info.name);
  r.description = info.description;
  r.faces = info.numFaces;
  r.area = info.area;
  r.center = pt(info.centroid);
  r.normal = pt(info.meanNormal);
  return r;
}

ModelDescription Session::describe_model() {
  requireModel("describe_model");
  ensureMesh();
  const Mesh& m = problem_.mesh;
  ModelDescription d;
  const auto [lo, hi] = boundingBox(m);
  d.bounding_box_min = pt(lo);
  d.bounding_box_max = pt(hi);
  d.mesh = (grid_ ? "voxel grid" : imported_->source) + ", " + elementTypes(m);
  if (grid_) d.voxel_size = voxelSize_;
  else d.solids = solidInfo(*imported_);
  d.elements = m.numElems();
  d.nodes = m.numNodes();
  std::vector<Index> count(materials_.size(), 0);
  for (int id : m.material) ++count[id];
  if (count[0] > 0) d.materials.push_back("(no material): " + std::to_string(count[0]) + " elements - call assign_material or set_material");
  for (size_t id = 1; id < materials_.size(); ++id)
    if (count[id] > 0)
      d.materials.push_back(materials_[id].material.name + ": " + std::to_string(count[id]) + " elements; " + materials_[id].text());
  for (const auto& n : m.faceSetNames()) d.surfaces.push_back(summarize(n));
  for (const auto& b : bcs_) d.boundary_conditions.push_back(b.label());
  if (d.boundary_conditions.empty()) d.boundary_conditions.push_back("none (all surfaces insulated)");
  for (const auto& s : sources_) d.heat_sources.push_back(s.label());
  d.initial_temperature = initialT_;
  if (results_.empty()) d.results = "none";
  else if (!transientResults_) d.results = "steady";
  else d.results = "transient, " + std::to_string(results_.size()) + " saved steps from t = 0 to " + fmt(results_.back().t) + " s";
  return d;
}

SurfaceResult Session::define_surface(const std::string& name, const std::string& by, const std::string& from_surface,
                                      std::optional<Point> min, std::optional<Point> max,
                                      std::optional<std::string> axis, std::optional<Real> coordinate,
                                      std::optional<Point> direction, Real angle_tolerance,
                                      std::optional<Point> point, std::optional<Real> radius) {
  const std::string fn = "define_surface";
  requireModel(fn);
  checkName(fn, name);
  ensureMesh();
  if (problem_.mesh.hasFaceSet(name) || isBuiltInSurface(name))
    fail(fn, "a surface named '" + name + "' already exists; choose another name");
  SurfaceSpec s;
  s.name = name;
  s.by = by;
  s.from = canonicalSurface(from_surface);
  auto need = [&](bool has, const char* what) {
    if (!has) fail(fn, "by='" + by + "' needs " + what);
  };
  std::ostringstream desc;
  desc << "user surface: faces of '" << s.from << "' ";
  if (by == "box") {
    need(min && max, "min and max");
    s.min = *min;
    s.max = *max;
    desc << "with centers in box " << fmt(*min) << " - " << fmt(*max);
  } else if (by == "plane") {
    need(axis && coordinate, "axis and coordinate");
    s.axis = axisIndex(fn, *axis);
    s.coordinate = *coordinate;
    desc << "on the plane " << *axis << " = " << fmt(*coordinate);
  } else if (by == "normal") {
    need(direction.has_value(), "direction");
    if (vec(*direction).norm() == 0) fail(fn, "direction must not be [0, 0, 0]");
    checkPositive(fn, "angle_tolerance", angle_tolerance);
    s.direction = *direction;
    s.angle = angle_tolerance;
    desc << "facing " << fmt(*direction) << " within " << fmt(angle_tolerance) << " deg";
  } else if (by == "near_point") {
    need(point && radius, "point and radius");
    checkPositive(fn, "radius", *radius);
    s.point = *point;
    s.radius = *radius;
    desc << "within " << fmt(*radius) << " m of " << fmt(*point);
  } else {
    fail(fn, "by must be 'box', 'plane', 'normal' or 'near_point', got '" + by + "'");
  }
  s.description = desc.str();
  std::vector<Face> faces = selectFaces(s);
  if (faces.empty()) {
    const SurfaceResult from = summarize(s.from);
    fail(fn, "no faces of '" + s.from + "' match; that surface has " + std::to_string(from.faces) +
                 " faces centered at " + fmt(from.center) + ". Call describe_model to see the geometry (lengths in metres).");
  }
  surfaces_.push_back(s);
  problem_.mesh.addFaceSet(name, std::move(faces), s.description);
  // Adding a surface does not change the solution, so results stay valid (queries can use it).
  return summarize(name);
}

// ============================================================================ boundary conditions
BoundaryResult Session::fix_temperature(const std::string& surface, Real temperature) {
  const std::string fn = "fix_temperature";
  requireModel(fn);
  BoundaryResult r;
  checkTemperature(fn, "temperature", temperature, r.warnings);
  r.surface = canonicalSurface(surface);
  r.area = problem_.mesh.faceSetInfo(r.surface).area;
  r.nodes = static_cast<Index>(problem_.mesh.faceSetNodes(r.surface).size());
  bcs_.push_back({BcKind::Fixed, r.surface, temperature, 0, false});
  modelChanged();
  return r;
}

BoundaryResult Session::add_heat_flux(const std::string& surface, std::optional<Real> flux, std::optional<Real> power) {
  const std::string fn = "add_heat_flux";
  requireModel(fn);
  if (flux.has_value() == power.has_value()) fail(fn, "give exactly one of flux (W/m^2) or power (W)");
  const Real v = flux ? *flux : *power;
  if (!std::isfinite(v)) fail(fn, "the value must be a finite number");
  BoundaryResult r;
  r.surface = canonicalSurface(surface);
  r.area = problem_.mesh.faceSetInfo(r.surface).area;
  if (r.area <= 0) fail(fn, "surface '" + r.surface + "' has no area");
  r.flux = flux ? *flux : *power / r.area;
  r.power = *r.flux * r.area;
  bcs_.push_back({BcKind::Flux, r.surface, v, 0, power.has_value()});
  modelChanged();
  return r;
}

BoundaryResult Session::add_convection(const std::string& surface, Real h, Real ambient_temperature) {
  const std::string fn = "add_convection";
  requireModel(fn);
  BoundaryResult r;
  checkPositive(fn, "h", h);
  checkTemperature(fn, "ambient_temperature", ambient_temperature, r.warnings);
  if (h > 1e5) r.warnings.push_back("h = " + fmt(h) + " W/(m^2 K) is unusually high (boiling water is about 1e4)");
  r.surface = canonicalSurface(surface);
  r.area = problem_.mesh.faceSetInfo(r.surface).area;
  bcs_.push_back({BcKind::Convection, r.surface, h, ambient_temperature, false});
  modelChanged();
  return r;
}

Ack Session::set_initial_temperature(Real temperature) {
  Ack a;
  checkTemperature("set_initial_temperature", "temperature", temperature, a.warnings);
  initialT_ = temperature;
  a.message = "initial temperature set to " + fmt(temperature) + " K";
  modelChanged();
  return a;
}

RemoveResult Session::remove_condition(const std::string& target) {
  const std::string fn = "remove_condition";
  requireModel(fn);
  RemoveResult r;
  const size_t ns = sources_.size();
  sources_.erase(std::remove_if(sources_.begin(), sources_.end(), [&](const SourceSpec& s) { return s.name == target; }),
                 sources_.end());
  r.removed = static_cast<Index>(ns - sources_.size());
  ensureMesh();
  if (r.removed == 0 && problem_.mesh.hasFaceSet(target)) {
    const std::string s = canonicalSurface(target);
    const size_t nb = bcs_.size();
    bcs_.erase(std::remove_if(bcs_.begin(), bcs_.end(), [&](const BcSpec& b) { return b.surface == s; }), bcs_.end());
    r.removed = static_cast<Index>(nb - bcs_.size());
  }
  if (r.removed == 0) {
    std::string have;
    for (const auto& b : bcs_) have += " " + b.surface + ";";
    for (const auto& s : sources_) have += " " + s.name + " (source);";
    fail(fn, "nothing named '" + target + "' to remove. Surfaces with conditions and sources:" +
                 (have.empty() ? std::string(" none") : have));
  }
  r.message = "removed " + std::to_string(r.removed) + " condition(s) on '" + target + "'";
  modelChanged();
  return r;
}

// ============================================================================ heat sources
std::vector<char> Session::sourceMask(const SourceSpec& s) const {
  if (s.moving || (!s.region && s.solid.empty())) return {};
  const Mesh& m = problem_.mesh;
  std::vector<char> mask(m.numElems(), 0);
  for (Index e = 0; e < m.numElems(); ++e)
    mask[e] = (!s.region || inBox(elementCenter(m, e), vec(s.lo), vec(s.hi))) &&
              (s.solid.empty() || (imported_ && imported_->solids[imported_->solidOf[e]] == s.solid));
  return mask;
}

Real Session::sourceVolume(const SourceSpec& s) const {
  const std::vector<char> mask = sourceMask(s);
  Real V = 0;
  forEachVolumeQp(problem_.mesh, [&](Index e, const ElemVec&, const Vec3&, Real JxW) {
    if (mask.empty() || mask[e]) V += JxW;
  });
  return V;
}

SpaceTimeFunction Session::sourceFunction(const SourceSpec& s) const {
  const Real t0 = s.t0, t1 = s.t1.value_or(kInf);
  const Real eps = 1e-12 * std::max<Real>(1, std::abs(t1 < kInf ? t1 : t0));
  if (!s.moving) {
    const Real q = s.usePower ? s.power / sourceVolume(s) : s.density;
    return [=](const Vec3&, Real t) { return (t >= t0 - eps && t <= t1 + eps) ? q : 0.0; };
  }
  // Gaussian in the plane normal to the depth direction, uniform over 'depth' into the part:
  // Q = Q0 exp(-2 rho^2 / R^2),  Q0 = 2 P / (pi R^2 depth)  so that the integral is P.
  Vec3 d = Vec3::Zero();
  d[s.depthAxis] = s.depthSign;
  const Vec3 p0 = vec(s.start), v = vec(s.velocity);
  const Real R = s.radius, depth = s.depth;
  const Real Q0 = 2 * s.power / (kPi * R * R * depth);
  return [=](const Vec3& x, Real t) {
    if (t < t0 - eps || t > t1 + eps) return 0.0;
    const Vec3 r = x - (p0 + v * (t - t0));
    const Real z = r.dot(d);
    if (z < 0 || z > depth) return 0.0;
    const Real rho2 = r.squaredNorm() - z * z;
    return Q0 * std::exp(-2 * rho2 / (R * R));
  };
}

Real Session::integrateSource(const SpaceTimeFunction& Q, const std::vector<char>& mask, Real t) const {
  Real P = 0;
  forEachVolumeQp(problem_.mesh, [&](Index e, const ElemVec&, const Vec3& x, Real JxW) {
    if (mask.empty() || mask[e]) P += Q(x, t) * JxW;
  });
  return P;
}

SourceResult Session::add_volume_heat_source(const std::string& name, std::optional<Real> power_density,
                                             std::optional<Real> power, std::optional<Point> region_min,
                                             std::optional<Point> region_max, Real start_time,
                                             std::optional<Real> end_time, std::optional<std::string> solid) {
  const std::string fn = "add_volume_heat_source";
  requireModel(fn);
  if (solid) solidIndex(fn, *solid);   // throws with the available names
  if (name.empty()) fail(fn, "a heat source needs a name");
  for (const auto& s : sources_)
    if (s.name == name) fail(fn, "a heat source named '" + name + "' already exists; use another name or remove_condition");
  if (power_density.has_value() == power.has_value()) fail(fn, "give exactly one of power_density (W/m^3) or power (W)");
  if (end_time && *end_time <= start_time) fail(fn, "end_time must be greater than start_time");
  const auto [a, b] = region(fn, region_min, region_max);
  SourceSpec s;
  s.name = name;
  s.usePower = power.has_value();
  s.power = power.value_or(0);
  s.density = power_density.value_or(0);
  s.solid = solid.value_or("");
  s.region = region_min.has_value();
  if (s.region) {
    s.lo = *region_min;
    s.hi = *region_max;
  }
  s.t0 = start_time;
  s.t1 = end_time;
  ensureMesh();
  SourceResult r;
  r.name = name;
  r.volume = sourceVolume(s);
  if (*r.volume <= 0) fail(fn, "the region contains no element centers; check region_min/region_max (in metres)");
  r.power = s.usePower ? s.power : s.density * *r.volume;
  r.discrete_power = r.power;
  sources_.push_back(s);
  modelChanged();
  return r;
}

SourceResult Session::add_moving_heat_source(const std::string& name, Real power, const Point& start_point,
                                             const Point& velocity, Real beam_radius, Real depth,
                                             const std::string& depth_direction, Real start_time,
                                             std::optional<Real> end_time) {
  const std::string fn = "add_moving_heat_source";
  requireModel(fn);
  if (name.empty()) fail(fn, "a heat source needs a name");
  for (const auto& s : sources_)
    if (s.name == name) fail(fn, "a heat source named '" + name + "' already exists; use another name or remove_condition");
  checkPositive(fn, "power", power);
  checkPositive(fn, "beam_radius", beam_radius);
  checkPositive(fn, "depth", depth);
  if (end_time && *end_time <= start_time) fail(fn, "end_time must be greater than start_time");
  if (depth_direction.size() != 2 || (depth_direction[0] != '-' && depth_direction[0] != '+'))
    fail(fn, "depth_direction must be one of -x, +x, -y, +y, -z, +z, got '" + depth_direction + "'");
  SourceSpec s;
  s.name = name;
  s.moving = true;
  s.power = power;
  s.start = start_point;
  s.velocity = velocity;
  s.radius = beam_radius;
  s.depth = depth;
  s.depthAxis = axisIndex(fn, depth_direction.substr(1));
  s.depthSign = depth_direction[0] == '-' ? -1 : 1;
  s.t0 = start_time;
  s.t1 = end_time;
  ensureMesh();
  SourceResult r;
  r.name = name;
  r.power = power;
  r.discrete_power = integrateSource(sourceFunction(s), {}, start_time);
  if (end_time) {
    Point e;
    for (int i = 0; i < 3; ++i) e[i] = start_point[i] + velocity[i] * (*end_time - start_time);
    r.path_end = e;
  }
  const Real spacing = nodeSpacing(vec(start_point));
  const std::string finer = grid_ ? "use a smaller voxel_size" : "use a smaller element_size, or fine_size around the path";
  if (beam_radius < 2 * spacing)
    r.warnings.push_back("beam_radius spans fewer than 2 node spacings (" + fmt(spacing) + " m); the heating is poorly resolved (" + finer + ")");
  if (depth < spacing) r.warnings.push_back("depth is less than one node spacing; the deposited power will be inaccurate (" + finer + ")");
  if (r.discrete_power < 0.5 * power)
    r.warnings.push_back("only " + fmt(r.discrete_power) + " W of " + fmt(power) +
                         " W lands in the part at start_time: check that start_point lies on the heated surface and "
                         "depth_direction points into the part");
  sources_.push_back(s);
  modelChanged();
  return r;
}

// ============================================================================ solving
Ack Session::set_solver_options(const std::string& method, const std::string& linear_solver, Real relative_tolerance,
                                int max_iterations, bool lumped_capacity) {
  const std::string fn = "set_solver_options";
  static const std::map<std::string, NonlinearMethod> methods = {{"newton", NonlinearMethod::Newton},
                                                                 {"picard", NonlinearMethod::Picard}};
  static const std::map<std::string, LinearSolverType> linear = {
      {"auto", LinearSolverType::Auto}, {"sparse_lu", LinearSolverType::SparseLU}, {"ldlt", LinearSolverType::LDLT},
      {"pardiso", LinearSolverType::Pardiso},
      {"bicgstab", LinearSolverType::BiCGSTAB}, {"cg", LinearSolverType::CG}};
  if (!methods.count(method)) fail(fn, "method must be 'newton' or 'picard', got '" + method + "'");
  if (!linear.count(linear_solver))
    fail(fn, "linear_solver must be one of auto, pardiso, sparse_lu, ldlt, bicgstab, cg, got '" + linear_solver + "'");
  if (linear_solver == "pardiso" && !LinearSolver::hasPardiso())
    fail(fn, "this build has no PARDISO; use linear_solver 'auto', or 'bicgstab' for large meshes");
  checkPositive(fn, "relative_tolerance", relative_tolerance);
  if (max_iterations < 1) fail(fn, "max_iterations must be >= 1");
  solverOpt_.method = methods.at(method);
  solverOpt_.linearSolver = linear.at(linear_solver);
  solverOpt_.relTolerance = relative_tolerance;
  solverOpt_.maxIterations = max_iterations;
  lumped_ = lumped_capacity;
  modelChanged();
  Ack a;
  a.message = "solver: " + method + ", linear solver " + linear_solver + (lumped_capacity ? ", lumped capacity" : "");
  return a;
}

void Session::buildProblem() {
  ensureMesh();
  if (problemValid_) return;
  Problem& p = problem_;
  p.materials.clear();
  for (const auto& m : materials_) p.materials.push_back(m.material);
  p.kernels.clear();
  p.addHeatKernels(lumped_);
  for (const SourceSpec& s : sources_)
    p.kernels.push_back(std::make_shared<SourceKernel>(sourceFunction(s), sourceMask(s)));
  p.boundary.clear();
  p.dirichlet.clear();
  for (const BcSpec& b : bcs_) {
    switch (b.kind) {
      case BcKind::Fixed: {
        const Real T = b.a;
        p.dirichlet.push_back({b.surface, [T](const Vec3&, Real) { return T; }});
        break;
      }
      case BcKind::Flux: {
        const Real q = b.usePower ? b.a / p.mesh.faceSetInfo(b.surface).area : b.a;
        p.boundary.push_back({b.surface, std::make_shared<FluxBC>([q](const Vec3&, Real) { return q; }, b.label())});
        break;
      }
      case BcKind::Convection:
        p.boundary.push_back({b.surface, std::make_shared<ConvectionBC>(b.a, b.b)});
        break;
    }
  }
  const Real T0 = initialT_;
  p.initialTemperature = [T0](const Vec3&, Real) { return T0; };
  problemValid_ = true;
}

void Session::checkSolvable(const std::string& fn, bool transient) {
  requireModel(fn);
  ensureMesh();
  const Mesh& m = problem_.mesh;
  if (materials_.size() == 1) fail(fn, "no material defined; call assign_material or set_material first");
  std::vector<Index> count(materials_.size(), 0);
  for (int id : m.material) ++count[id];
  if (count[0] > 0)
    fail(fn, std::to_string(count[0]) + " elements have no material; call assign_material or set_material without a region to cover the whole part");
  for (const auto& b : bcs_)
    if (!m.hasFaceSet(b.surface))
      fail(fn, "surface '" + b.surface + "' no longer exists after the geometry changed; remove_condition('" + b.surface + "')");
    else if (m.faceSet(b.surface).empty())
      fail(fn, "surface '" + b.surface + "' has no faces after the geometry changed; remove_condition('" + b.surface + "')");
  if (transient) {
    for (size_t id = 1; id < materials_.size(); ++id) {
      if (!count[id]) continue;
      const auto& ms = materials_[id];
      if (!ms.material.specificHeat || !ms.hasDensity)
        fail(fn, "material '" + ms.material.name +
                     "' needs density and specific_heat for a transient solve; call set_material again with them "
                     "(or add them to the material library)");
    }
  } else {
    const bool anchored = std::any_of(bcs_.begin(), bcs_.end(), [](const BcSpec& b) { return b.kind != BcKind::Flux; });
    if (!anchored)
      fail(fn, "a steady solve needs at least one fix_temperature or add_convection; with only insulated and flux "
               "surfaces the temperature has no steady state");
  }
}

SolveResult Session::solve_steady() {
  const std::string fn = "solve_steady";
  checkSolvable(fn, false);
  buildProblem();
  const auto t0 = std::chrono::steady_clock::now();
  HeatSolver solver(problem_, solverOpt_);
  const HeatResult res = solver.solveSteady();   // throws std::runtime_error if not converged
  results_.clear();
  results_.push_back({0, 0, res.T, res.T, res.reaction});
  transientResults_ = false;
  SolveResult r;
  r.converged = true;
  r.steps = 1;
  r.saved_steps = 1;
  r.iterations = res.totalIterations();
  r.min_temperature = res.T.minCoeff();
  r.max_temperature = res.T.maxCoeff();
  r.wall_time = std::chrono::duration<Real>(std::chrono::steady_clock::now() - t0).count();
  return r;
}

SolveResult Session::solve_transient(Real end_time, Real time_step, int save_every) {
  const std::string fn = "solve_transient";
  checkPositive(fn, "end_time", end_time);
  checkPositive(fn, "time_step", time_step);
  if (save_every < 1) fail(fn, "save_every must be >= 1");
  if (end_time / time_step > 1e5) fail(fn, "more than 100000 time steps; use a larger time_step");
  checkSolvable(fn, true);
  buildProblem();
  const auto clock0 = std::chrono::steady_clock::now();
  HeatSolver solver(problem_, solverOpt_);

  std::vector<Snapshot> saved;
  SolveResult r;
  r.min_temperature = kInf;
  r.max_temperature = -kInf;
  VecX prev;
  const Real eps = 1e-12 * end_time;
  TransientOptions opt;
  opt.dt = time_step;
  opt.tEnd = end_time;
  opt.outputEvery = 1;
  opt.onStep = [&](const StepInfo& s) {
    if (s.step == 0) prev = s.T;
    const Real mx = s.T.maxCoeff();
    if (mx > r.max_temperature) {
      r.max_temperature = mx;
      r.time_of_max_temperature = s.t;
    }
    r.min_temperature = std::min(r.min_temperature, s.T.minCoeff());
    if (s.step % save_every == 0 || s.t >= end_time - eps) saved.push_back({s.t, s.dt, s.T, prev, s.reaction});
    prev = s.T;
  };
  const HeatResult res = solver.solveTransient(opt);   // throws std::runtime_error on failure
  results_ = std::move(saved);
  transientResults_ = true;
  r.converged = true;
  r.steps = static_cast<int>(res.steps.size());
  r.saved_steps = static_cast<int>(results_.size());
  r.iterations = res.totalIterations();
  r.final_time = res.time;
  r.wall_time = std::chrono::duration<Real>(std::chrono::steady_clock::now() - clock0).count();
  return r;
}

// ============================================================================ results
const Session::Snapshot& Session::snapshotAt(const std::string& fn, std::optional<Real> time) const {
  if (results_.empty()) fail(fn, "there are no results; call solve_steady or solve_transient first");
  if (!time) return results_.back();
  size_t best = 0;
  for (size_t i = 1; i < results_.size(); ++i)
    if (std::abs(results_[i].t - *time) < std::abs(results_[best].t - *time)) best = i;
  return results_[best];
}

TemperatureResult Session::query_temperature(const std::string& stat, std::optional<std::string> surface,
                                             std::optional<Point> point, std::optional<Real> time, bool over_time) {
  const std::string fn = "query_temperature";
  if (stat != "max" && stat != "min" && stat != "mean" && stat != "at_point")
    fail(fn, "stat must be 'max', 'min', 'mean' or 'at_point', got '" + stat + "'");
  snapshotAt(fn, {});   // checks that results exist
  const Mesh& m = problem_.mesh;
  TemperatureResult r;
  r.stat = stat;
  std::string surf;
  if (stat == "at_point") {
    if (!point) fail(fn, "stat='at_point' needs point");
    if (surface) fail(fn, "surface is used with max/min/mean, not with at_point");
  } else if (surface) {
    surf = canonicalSurface(*surface);
  }
  const std::vector<Index> surfNodes = surf.empty() ? std::vector<Index>{} : m.faceSetNodes(surf);

  auto evaluate = [&](const VecX& T, std::optional<Point>* where) -> Real {
    if (stat == "at_point") {
      try {
        return interpolateAt(m, T, vec(*point));
      } catch (const std::invalid_argument&) {
        Vec3 lo = Vec3::Constant(kInf), hi = Vec3::Constant(-kInf);
        for (const Vec3& x : m.nodes) {
          lo = lo.cwiseMin(x);
          hi = hi.cwiseMax(x);
        }
        fail(fn, "point " + fmt(*point) + " is not inside the part (bounding box " + fmt(pt(lo)) + " - " + fmt(pt(hi)) +
                     " m; it may be in a hole)");
      }
    }
    if (stat == "mean") {
      Real s = 0, w = 0;
      if (surf.empty()) {
        forEachVolumeQp(m, [&](Index e, const ElemVec& N, const Vec3&, Real JxW) {
          Real Tq = 0;
          for (int a = 0; a < m.nen(e); ++a) Tq += N[a] * T[m.elemNodes(e)[a]];
          s += Tq * JxW;
          w += JxW;
        });
      } else {
        forEachFaceQp(m, m.faceSet(surf), [&](const std::vector<Index>& nodes, const ElemVec& N, const Vec3&, Real JxW) {
          s += interpolate(nodes, N, T) * JxW;
          w += JxW;
        });
      }
      return s / w;
    }
    Index best = -1;
    auto consider = [&](Index i) {
      if (best < 0 || (stat == "max" ? T[i] > T[best] : T[i] < T[best])) best = i;
    };
    if (surf.empty())
      for (Index i = 0; i < T.size(); ++i) consider(i);
    else
      for (Index i : surfNodes) consider(i);
    if (where) *where = pt(m.nodes[best]);
    return T[best];
  };

  if (over_time) {
    if (!transientResults_) fail(fn, "over_time needs transient results (solve_transient)");
    for (const auto& s : results_) r.history.push_back({s.t, evaluate(s.T, nullptr)});
    return r;
  }
  const Snapshot& s = snapshotAt(fn, time);
  r.value = evaluate(s.T, &r.location);
  if (transientResults_) r.time = s.t;
  return r;
}

std::vector<std::pair<std::string, Real>> Session::heatFlows(const Snapshot& s,
                                                             const std::vector<Face>* restrictTo) const {
  // Heat flow INTO the part for each condition, W. Natural conditions are integrated over their faces;
  // fixed temperatures use the nodal reactions (each node belongs to the last condition fixing it, as in
  // buildDirichlet). With restrictTo, natural conditions count only faces in that list and fixed
  // temperatures are scaled by the fraction of their area inside it.
  const Mesh& m = problem_.mesh;
  std::set<long long> keep;
  if (restrictTo)
    for (const Face& f : *restrictTo) keep.insert(faceKey(f));
  std::vector<Index> owner(m.numNodes(), -1);
  for (size_t k = 0; k < bcs_.size(); ++k)
    if (bcs_[k].kind == BcKind::Fixed)
      for (Index i : m.faceSetNodes(bcs_[k].surface)) owner[i] = static_cast<Index>(k);

  std::vector<std::pair<std::string, Real>> out;
  for (size_t k = 0; k < bcs_.size(); ++k) {
    const BcSpec& b = bcs_[k];
    const std::vector<Face>& all = m.faceSet(b.surface);
    std::vector<Face> faces;
    for (const Face& f : all)
      if (!restrictTo || keep.count(faceKey(f))) faces.push_back(f);
    Real Q = 0;
    if (b.kind == BcKind::Fixed) {
      if (faces.empty()) continue;
      for (Index i = 0; i < m.numNodes(); ++i)
        if (owner[i] == static_cast<Index>(k)) Q += s.reaction[i];
      if (restrictTo) {
        Real Ain = 0, Aall = 0;
        for (const Face& f : faces) Ain += m.faceArea(f);
        for (const Face& f : all) Aall += m.faceArea(f);
        Q *= Ain / Aall;
      }
    } else {
      const Real q = b.kind == BcKind::Flux && b.usePower ? b.a / m.faceSetInfo(b.surface).area : b.a;
      forEachFaceQp(m, faces, [&](const std::vector<Index>& nodes, const ElemVec& N, const Vec3&, Real JxW) {
        if (b.kind == BcKind::Flux) Q += q * JxW;
        else Q -= b.a * (interpolate(nodes, N, s.T) - b.b) * JxW;
      });
      if (faces.empty()) continue;
    }
    out.push_back({b.label(), Q});
  }
  return out;
}

HeatFlowResult Session::query_heat_flow(const std::string& surface, std::optional<Real> time) {
  const std::string fn = "query_heat_flow";
  const Snapshot& s = snapshotAt(fn, time);
  HeatFlowResult r;
  r.surface = canonicalSurface(surface);
  r.time = s.t;
  for (const auto& flow : heatFlows(s, &problem_.mesh.faceSet(r.surface))) r.heat_flow += flow.second;
  return r;
}

EnergyBalanceResult Session::query_energy_balance(std::optional<Real> time) {
  const std::string fn = "query_energy_balance";
  const Snapshot& s = snapshotAt(fn, time);
  const Mesh& m = problem_.mesh;
  EnergyBalanceResult r;
  r.time = s.t;
  Real scale = 0, in = 0;
  for (const auto& [label, Q] : heatFlows(s, nullptr)) {
    std::string key = label;
    for (int n = 2; r.surfaces.count(key); ++n) key = label + " #" + std::to_string(n);
    r.surfaces[key] = Q;
    in += Q;
    scale += std::abs(Q);
  }
  for (const SourceSpec& src : sources_) r.generated += integrateSource(sourceFunction(src), sourceMask(src), s.t);
  if (s.dt > 0) {
    // Same integrand as CapacityKernel, summed over all nodes (sum_a N_a = 1).
    forEachVolumeQp(m, [&](Index e, const ElemVec& N, const Vec3&, Real JxW) {
      const Material& mat = problem_.materials[m.material[e]];
      const Index* c = m.elemNodes(e);
      Real Tq = 0, Tq0 = 0;
      for (int a = 0; a < m.nen(e); ++a) {
        Tq += N[a] * s.T[c[a]];
        Tq0 += N[a] * s.Told[c[a]];
      }
      const Real rc = mat.density * mat.specificHeat->value(Tq);
      if (!lumped_) r.stored += rc * (Tq - Tq0) / s.dt * JxW;
      else
        for (int a = 0; a < m.nen(e); ++a) r.stored += rc * N[a] * (s.T[c[a]] - s.Told[c[a]]) / s.dt * JxW;
    });
  }
  r.imbalance = in + r.generated - r.stored;
  scale += std::abs(r.generated) + std::abs(r.stored);
  r.relative_imbalance = scale > 0 ? std::abs(r.imbalance) / scale : 0;
  return r;
}

ExportResult Session::export_vtk(const std::string& path) {
  const std::string fn = "export_vtk";
  snapshotAt(fn, {});
  if (path.empty()) fail(fn, "path must not be empty");
  namespace fs = std::filesystem;
  const fs::path base(path);
  if (base.has_parent_path()) fs::create_directories(base.parent_path());
  const Mesh& m = problem_.mesh;
  MatX matId(m.numElems(), 1);
  for (Index e = 0; e < m.numElems(); ++e) matId(e, 0) = m.material[e];
  ExportResult r;
  std::ostringstream pvd;
  pvd << "<?xml version=\"1.0\"?>\n<VTKFile type=\"Collection\" version=\"0.1\">\n<Collection>\n";
  for (size_t i = 0; i < results_.size(); ++i) {
    std::ostringstream name;
    name << base.filename().string() << '_' << std::setw(4) << std::setfill('0') << i << ".vtu";
    const fs::path file = base.parent_path() / name.str();
    writeVtu(file.string(), m, {{"temperature", results_[i].T}},
             {{"heat_flux", elementHeatFlux(problem_, results_[i].T)}, {"material", matId}});
    r.files.push_back(file.string());
    pvd << "<DataSet timestep=\"" << std::setprecision(10) << results_[i].t << "\" file=\"" << name.str() << "\"/>\n";
  }
  pvd << "</Collection>\n</VTKFile>\n";
  const std::string pvdPath = path + ".pvd";
  std::ofstream os(pvdPath);
  if (!os) fail(fn, "cannot write '" + pvdPath + "'");
  os << pvd.str();
  r.files.push_back(pvdPath);
  return r;
}

// ============================================================================ C++ access
void Session::write_surface(const std::string& path, Real scale) {
  const std::string fn = "write_surface";
  requireModel(fn);
  ensureMesh();
  const Mesh& m = problem_.mesh;
  std::ofstream os(std::filesystem::u8path(path));
  if (!os) fail(fn, "cannot write '" + path + "'");
  os << std::setprecision(9);
  std::map<Index, Index> number;   // node -> OBJ vertex, counted from 1
  std::ostringstream faces;
  for (const Face& f : m.faceSet("exterior")) {
    const std::vector<int>& local = m.elem(f.elem).faceNodes(f.local);
    std::vector<Index> v;
    for (int a : local) {
      const Index node = m.elemNodes(f.elem)[a];
      const auto [it, isNew] = number.try_emplace(node, static_cast<Index>(number.size()) + 1);
      if (isNew) {
        const Vec3 x = m.nodes[node] * scale;
        os << "v " << x[0] << ' ' << x[1] << ' ' << x[2] << '\n';
      }
      v.push_back(it->second);
    }
    // Corners first, then midsides: walk around the face, so that curved edges stay curved.
    const int corners = m.elem(f.elem).faceCorners(f.local);
    const bool midsides = static_cast<int>(v.size()) >= 2 * corners;
    faces << 'f';
    for (int a = 0; a < corners; ++a) {
      faces << ' ' << v[a];
      if (midsides) faces << ' ' << v[corners + a];
    }
    faces << '\n';
  }
  os << faces.str();
  if (!os.flush()) fail(fn, "cannot write '" + path + "'");
}

const Problem& Session::problem() {
  buildProblem();
  return problem_;
}

const VecX& Session::temperature() const {
  if (results_.empty()) throw std::invalid_argument("temperature: there are no results");
  return results_.back().T;
}

}  // namespace fem3d

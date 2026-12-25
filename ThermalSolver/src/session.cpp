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

Vec3 vec(const Point& point) { return Vec3(point[0], point[1], point[2]); }
Point pt(const Vec3& v) { return {v[0], v[1], v[2]}; }

std::string fmt(Real v) {
  std::ostringstream text;
  text << std::setprecision(6) << v;
  return text.str();
}
std::string fmt(const Point& point) { return "[" + fmt(point[0]) + ", " + fmt(point[1]) + ", " + fmt(point[2]) + "]"; }

[[noreturn]] void fail(const std::string& fn, const std::string& msg) { throw std::invalid_argument(fn + ": " + msg); }

int axisIndex(const std::string& fn, const std::string& axis) {
  if (axis == "x") return 0;
  if (axis == "y") return 1;
  if (axis == "z") return 2;
  fail(fn, "axis must be 'x', 'y' or 'z', got '" + axis + "'");
}

void checkName(const std::string& fn, const std::string& name) {
  bool ok = !name.empty() && name[0] >= 'a' && name[0] <= 'z';
  for (char character : name) ok = ok && ((character >= 'a' && character <= 'z') || (character >= '0' && character <= '9') || character == '_');
  if (!ok) fail(fn, "name '" + name + "' must start with a lowercase letter and use only a-z, 0-9 and _");
}

bool isBuiltInSurface(const std::string& name) {
  static const std::set<std::string> names = {"exterior", "xmin", "xmax", "ymin", "ymax", "zmin", "zmax",
                                              "left", "right", "front", "back", "bottom", "top"};
  return names.count(name) > 0;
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

Vec3 elementCenter(const Mesh& mesh, Index e) {
  Vec3 c = Vec3::Zero();
  for (int a = 0; a < mesh.nen(e); ++a) c += mesh.nodes[mesh.elemNodes(e)[a]];
  return c / mesh.nen(e);
}

std::pair<Vec3, Vec3> boundingBox(const Mesh& mesh) {
  Vec3 lo = Vec3::Constant(kInf), hi = Vec3::Constant(-kInf);
  for (const Vec3& x : mesh.nodes) {
    lo = lo.cwiseMin(x);
    hi = hi.cwiseMax(x);
  }
  return {lo, hi};
}

// "Hex8: 16, Tet4: 256"
std::string elementTypes(const Mesh& mesh) {
  std::vector<Index> count(mesh.types().size(), 0);
  for (Index e = 0; e < mesh.numElems(); ++e) ++count[mesh.typeIndex(e)];
  std::string text;
  for (size_t t = 0; t < count.size(); ++t)
    text += (t ? ", " : "") + std::string(mesh.types()[t]->name()) + ": " + std::to_string(count[t]);
  return text;
}

std::vector<SolidInfo> solidInfo(const ImportedMesh& im) {
  std::vector<SolidInfo> out;
  for (size_t i = 0; i < im.solids.size(); ++i) out.push_back({im.solids[i], 0, im.solidVolume[i]});
  for (int i : im.solidOf) ++out[i].elements;
  return out;
}

// Calls f(e, N, x, JxW) at every volume quadrature point.
template <class F>
void forEachVolumeQp(const Mesh& mesh, F&& function) {
  struct Table {   // shape functions of one element type
    std::vector<ElemVec> N;
    std::vector<ShapeGrad> dN;
  };
  std::vector<Table> tables;
  for (const Element* el : mesh.types()) {
    const QuadRule& rule = el->volumeRule();
    Table table;
    table.N.resize(rule.size());
    table.dN.resize(rule.size());
    for (int g = 0; g < rule.size(); ++g) el->shape(rule.points[g], table.N[g], table.dN[g]);
    tables.push_back(std::move(table));
  }
  ElemCoords Xe;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const QuadRule& rule = mesh.elem(e).volumeRule();
    const std::vector<ElemVec>& N = tables[mesh.typeIndex(e)].N;
    const std::vector<ShapeGrad>& dN = tables[mesh.typeIndex(e)].dN;
    mesh.elementCoords(e, Xe);
    for (int g = 0; g < rule.size(); ++g) {
      const Real JxW = (dN[g].transpose() * Xe).determinant() * rule.weights[g];
      const Vec3 x = Xe.transpose() * N[g];
      function(e, N[g], x, JxW);
    }
  }
}

// Calls f(face nodes (global), N, x, JxW) at every face quadrature point of the given faces.
template <class F>
void forEachFaceQp(const Mesh& mesh, const std::vector<Face>& faces, F&& function) {
  ElemVec N;
  FaceGrad dN;
  std::vector<Index> nodes;
  for (const Face& fc : faces) {
    const Element& el = mesh.elem(fc.elem);
    const auto& fn = el.faceNodes(fc.local);
    const Index* elemNodes = mesh.elemNodes(fc.elem);
    nodes.resize(fn.size());
    for (size_t a = 0; a < fn.size(); ++a) nodes[a] = elemNodes[fn[a]];
    const QuadRule& rule = el.faceRule(fc.local);
    for (int g = 0; g < rule.size(); ++g) {
      el.faceShape(fc.local, rule.points[g].head<2>(), N, dN);
      Vec3 x = Vec3::Zero(), ds = Vec3::Zero(), dt = Vec3::Zero();
      for (size_t a = 0; a < nodes.size(); ++a) {
        x += N[a] * mesh.nodes[nodes[a]];
        ds += dN(a, 0) * mesh.nodes[nodes[a]];
        dt += dN(a, 1) * mesh.nodes[nodes[a]];
      }
      function(nodes, N, x, ds.cross(dt).norm() * rule.weights[g]);
    }
  }
}

long long faceKey(const Face& face) { return static_cast<long long>(face.elem) * 8 + face.local; }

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
  std::string text;
  if (moving) {
    text = "'" + name + "': moving Gaussian source " + fmt(power) + " W, beam radius " + fmt(radius) + " m, depth " +
        fmt(depth) + " m, from " + fmt(start) + " with velocity " + fmt(velocity) + " m/s";
  } else {
    text = "'" + name + "': volume source " + (usePower ? fmt(power) + " W" : fmt(density) + " W/m^3") +
        (!solid.empty() ? " in the solid '" + solid + "'" : region ? "" : " in the whole part") +
        (region ? " in box " + fmt(lo) + " - " + fmt(hi) : "");
  }
  if (t0 > 0 || t1) text += ", active from t = " + fmt(t0) + " s" + (t1 ? " to " + fmt(*t1) + " s" : "");
  return text;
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

  MeshResult result;
  result.warnings = imported_->warnings;
  for (const MaterialAssignment& assignment : assignments_)
    if (applyAssignment(assignment) == 0)
      result.warnings.push_back("material '" + materials_[assignment.material].material.name + "' no longer covers any element; assign it again");
  ensureMesh();
  const Mesh& mesh = problem_.mesh;
  for (const BcSpec& condition : bcs_)
    if (!mesh.hasFaceSet(condition.surface) || mesh.faceSet(condition.surface).empty())
      result.warnings.push_back("the condition on '" + condition.surface + "' has no surface on the new mesh; remove_condition('" + condition.surface + "')");
  result.source = imported_->source;
  result.element_types = elementTypes(mesh);
  result.elements = mesh.numElems();
  result.nodes = mesh.numNodes();
  result.solids = solidInfo(*imported_);
  result.surfaces = mesh.faceSetNames();
  const auto [lo, hi] = boundingBox(mesh);
  const Vec3 size = hi - lo;
  if (LinearSolver::hasPardiso() ? mesh.numNodes() > 60000 : mesh.numNodes() > 20000)
    result.warnings.push_back(std::string("large mesh: a transient run with many steps may take many minutes") +
                         (LinearSolver::hasPardiso() ? "" : "; set_solver_options with linear_solver 'bicgstab' is faster here"));
  if (size.maxCoeff() > 5) result.warnings.push_back("the part is " + fmt(size.maxCoeff()) + " m long; lengths are in metres (a mesh in mm needs scale 0.001)");
  return result;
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

Index Session::applyAssignment(const MaterialAssignment& assignment) {
  Mesh& mesh = imported_->mesh;
  Index n = 0;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    if (!assignment.solid.empty() && imported_->solids[imported_->solidOf[e]] != assignment.solid) continue;
    if (!inBox(elementCenter(mesh, e), assignment.lo, assignment.hi)) continue;
    mesh.material[e] = assignment.material;
    ++n;
  }
  return n;
}

Real Session::nodeSpacing(const Vec3& x) const {
  if (grid_) return voxelSize_;
  const Mesh& mesh = imported_->mesh;
  Index best = 0;
  Real d = kInf;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const Real de = (elementCenter(mesh, e) - x).squaredNorm();
    if (de < d) {
      d = de;
      best = e;
    }
  }
  Real length = 0;   // mean edge of the element's first face
  const std::vector<int>& fn = mesh.elem(best).faceNodes(0);
  const int corners = mesh.elem(best).faceCorners(0);
  for (int a = 0; a < corners; ++a)
    length += (mesh.nodes[mesh.elemNodes(best)[fn[a]]] - mesh.nodes[mesh.elemNodes(best)[fn[(a + 1) % corners]]]).norm() / corners;
  return static_cast<int>(fn.size()) > corners ? length / 2 : length;   // quadratic: nodes at the midsides too
}

GridResult Session::create_voxel_grid(const Point& size, Real voxel_size, const Point& origin) {
  const std::string fn = "create_voxel_grid";
  checkPositive(fn, "voxel_size", voxel_size);
  for (int d = 0; d < 3; ++d) checkPositive(fn, "size components", size[d]);
  GridResult result;
  long long total = 1;
  for (int d = 0; d < 3; ++d) {
    result.voxels[d] = std::max(1, static_cast<int>(std::lround(size[d] / voxel_size)));
    result.actual_size[d] = result.voxels[d] * voxel_size;
    total *= result.voxels[d];
  }
  if (total > kMaxVoxels)
    fail(fn, "this needs " + std::to_string(total) + " voxels (" + std::to_string(result.voxels[0]) + " x " +
                 std::to_string(result.voxels[1]) + " x " + std::to_string(result.voxels[2]) + "), more than the limit of " +
                 std::to_string(kMaxVoxels) + ". Use a larger voxel_size. Lengths are in metres (3 mm = 0.003).");
  for (int d = 0; d < 3; ++d)
    if (std::abs(result.actual_size[d] - size[d]) > 1e-6 * size[d])
      result.warnings.push_back("size " + fmt(size[d]) + " m in " + "xyz"[d] + " is not a multiple of voxel_size; rounded to " +
                           fmt(result.actual_size[d]) + " m");
  if (*std::max_element(size.begin(), size.end()) > 5)
    result.warnings.push_back("the part is larger than 5 m; lengths are in metres (20 mm = 0.02)");
  if (std::min({result.voxels[0], result.voxels[1], result.voxels[2]}) < 2)
    result.warnings.push_back("only one voxel across some direction; the temperature cannot vary through that thickness");

  clear_model(nextStep_);
  grid_ = std::make_unique<VoxelGrid>(result.voxels[0], result.voxels[1], result.voxels[2], Vec3::Constant(voxel_size), vec(origin));
  voxelSize_ = voxel_size;
  return result;
}

CutResult Session::applyCut(const std::string& fn, const std::string& name,
                            const std::function<bool(const Vec3&)>& inside) {
  requireModel(fn);
  if (!grid_) fail(fn, "this model is a finished mesh and cannot be cut; start again with create_part or create_voxel_grid");
  checkName(fn, name);
  if (isBuiltInSurface(name)) fail(fn, "'" + name + "' is a built-in surface name; choose another name");
  for (const auto& surface : surfaces_)
    if (surface.name == name) fail(fn, "'" + name + "' is already a surface made with define_surface; choose another name");
  Index hit = 0;
  const VoxelGrid& grid = *grid_;
  for (int k = 0; k < grid.nz(); ++k)
    for (int j = 0; j < grid.ny(); ++j)
      for (int i = 0; i < grid.nx(); ++i)
        if (grid.active(i, j, k) && inside(grid.voxelCenter(i, j, k))) ++hit;
  CutResult result;
  if (hit == grid.numActive()) fail(fn, "this cut would remove the whole part; check the position and size (in metres)");
  grid_->subtract(name, inside);
  result.removed_voxels = hit;
  result.remaining_voxels = grid_->numActive();
  if (hit == 0)
    result.warnings.push_back("the cut removed no voxels: it lies outside the part or is thinner than one voxel (" +
                         fmt(voxelSize_) + " m)");
  meshValid_ = false;
  modelChanged();
  return result;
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
  MaterialResult result;
  result.name = name;
  result.warnings = record.warnings;
  if (id == materials_.size()) materials_.emplace_back();
  materials_[id] = std::move(record);
  if (grid_) {
    grid_->setMaterial(static_cast<int>(id), a, b);
    const VoxelGrid& grid = *grid_;
    for (int k = 0; k < grid.nz(); ++k)
      for (int j = 0; j < grid.ny(); ++j)
        for (int i = 0; i < grid.nx(); ++i)
          if (grid.active(i, j, k) && inBox(grid.voxelCenter(i, j, k), a, b)) ++result.elements_assigned;
  } else {
    assignments_.push_back({static_cast<int>(id), a, b, solid.value_or("")});
    result.elements_assigned = applyAssignment(assignments_.back());
  }
  if (result.elements_assigned == 0) result.warnings.push_back("the region contains no element centers; nothing got this material");
  meshValid_ = false;
  modelChanged();
  return result;
}

MaterialListResult Session::list_materials() const {
  constexpr Real kRoom = 293.15;
  MaterialListResult result;
  for (const MaterialRecord& rec : library_.records()) {
    LibraryMaterial entry;
    entry.name = rec.material.name;
    entry.aliases = rec.aliases;
    entry.description = rec.description;
    const Property& conductivity = *rec.material.conductivity;
    entry.conductivity = conductivity.value(kRoom);
    entry.temperature_dependent = !dynamic_cast<const ConstantProperty*>(&conductivity);
    if (rec.hasDensity) entry.density = rec.material.density;
    if (const Property* specificHeat = rec.material.specificHeat.get()) {
      entry.specific_heat = specificHeat->value(kRoom);
      entry.temperature_dependent = entry.temperature_dependent || !dynamic_cast<const ConstantProperty*>(specificHeat);
    }
    result.materials.push_back(std::move(entry));
  }
  return result;
}

MaterialResult Session::assign_material(const std::string& name, std::optional<Point> region_min,
                                        std::optional<Point> region_max, std::optional<std::string> solid) {
  const std::string fn = "assign_material";
  const MaterialRecord* record = library_.find(name);
  if (!record) {
    try {
      library_.get(name);   // throws with the available names
    } catch (const std::invalid_argument& error) {
      fail(fn, std::string(error.what()) + ". If the user gave property values, call set_material or set_material_table instead.");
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
    const std::string warning = linearPropertyWarning(what, beta, reference_temperature);
    if (!warning.empty()) warn.push_back(warning);
    if (beta == 0) return std::make_shared<ConstantProperty>(v);
    return std::make_shared<LinearProperty>(v, beta, reference_temperature);
  };
  auto conductivityProperty = prop(conductivity, conductivity_temperature_coefficient, "conductivity");
  std::shared_ptr<const Property> specificHeat;
  if (specific_heat) specificHeat = prop(*specific_heat, specific_heat_temperature_coefficient, "specific heat");
  MaterialRecord record;
  record.material = makeMaterial(name, conductivityProperty, density.value_or(1.0), specificHeat);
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
  auto conductivityTable = std::make_shared<TableProperty>(temperatures, conductivity);
  std::shared_ptr<const Property> specificHeat;
  if (!specific_heat.empty()) specificHeat = std::make_shared<TableProperty>(temperatures, specific_heat);
  MaterialRecord record;
  record.material = makeMaterial(name, conductivityTable, density.value_or(1.0), specificHeat);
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
  for (const SurfaceSpec& spec : surfaces_)
    if (problem_.mesh.hasFaceSet(spec.from) && !problem_.mesh.hasFaceSet(spec.name)) problem_.mesh.addFaceSet(spec.name, selectFaces(spec), spec.description);
  meshValid_ = true;
  problemValid_ = false;
}

std::string Session::canonicalSurface(const std::string& name) {
  ensureMesh();
  return problem_.mesh.faceSetInfo(name).name;   // throws with the available names
}

std::vector<Face> Session::selectFaces(const SurfaceSpec& spec) const {
  const Mesh& mesh = problem_.mesh;
  std::vector<Face> out;
  // Voxel faces sit on multiples of the voxel size, so a plane may be up to half a voxel off. Faces of a
  // mesh lie on the geometry, where another plane can be close.
  const auto [lo, hi] = boundingBox(mesh);
  const Real tol = 1e-6 * (hi - lo).norm();
  const Real planeTol = grid_ ? 0.5 * voxelSize_ : 1e-3 * (hi - lo).norm();
  const Vec3 dir = vec(spec.direction).normalized();
  const Real cosTol = std::cos(spec.angle * kPi / 180) - 1e-12;
  for (const Face& face : mesh.faceSet(spec.from)) {
    const Vec3 c = mesh.faceCenter(face);
    bool take = false;
    if (spec.by == "box") take = inBox(c, vec(spec.min), vec(spec.max), tol);
    else if (spec.by == "plane") take = std::abs(mesh.faceNormal(face)[spec.axis]) > 0.99 && std::abs(c[spec.axis] - spec.coordinate) < planeTol;
    else if (spec.by == "normal") take = mesh.faceNormal(face).dot(dir) >= cosTol;
    else if (spec.by == "near_point") take = (c - vec(spec.point)).norm() <= spec.radius + tol;
    if (take) out.push_back(face);
  }
  return out;
}

SurfaceResult Session::summarize(const std::string& name) const {
  const Mesh& mesh = problem_.mesh;
  const FaceSetInfo info = mesh.faceSetInfo(name);
  SurfaceResult result;
  result.name = info.name;
  result.aliases = mesh.aliasesOf(info.name);
  result.description = info.description;
  result.faces = info.numFaces;
  result.area = info.area;
  result.center = pt(info.centroid);
  result.normal = pt(info.meanNormal);
  return result;
}

ModelDescription Session::describe_model() {
  requireModel("describe_model");
  ensureMesh();
  const Mesh& mesh = problem_.mesh;
  ModelDescription description;
  const auto [lo, hi] = boundingBox(mesh);
  description.bounding_box_min = pt(lo);
  description.bounding_box_max = pt(hi);
  description.mesh = (grid_ ? "voxel grid" : imported_->source) + ", " + elementTypes(mesh);
  if (grid_) description.voxel_size = voxelSize_;
  else description.solids = solidInfo(*imported_);
  description.elements = mesh.numElems();
  description.nodes = mesh.numNodes();
  std::vector<Index> count(materials_.size(), 0);
  for (int id : mesh.material) ++count[id];
  if (count[0] > 0) description.materials.push_back("(no material): " + std::to_string(count[0]) + " elements - call assign_material or set_material");
  for (size_t id = 1; id < materials_.size(); ++id)
    if (count[id] > 0)
      description.materials.push_back(materials_[id].material.name + ": " + std::to_string(count[id]) + " elements; " + materials_[id].text());
  for (const auto& name : mesh.faceSetNames()) description.surfaces.push_back(summarize(name));
  for (const auto& condition : bcs_) description.boundary_conditions.push_back(condition.label());
  if (description.boundary_conditions.empty()) description.boundary_conditions.push_back("none (all surfaces insulated)");
  for (const auto& source : sources_) description.heat_sources.push_back(source.label());
  description.initial_temperature = initialT_;
  if (results_.empty()) description.results = "none";
  else if (!transientResults_) description.results = "steady";
  else description.results = "transient, " + std::to_string(results_.size()) + " saved steps from t = 0 to " + fmt(results_.back().t) + " s";
  return description;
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
  SurfaceSpec spec;
  spec.name = name;
  spec.by = by;
  spec.from = canonicalSurface(from_surface);
  auto need = [&](bool has, const char* what) {
    if (!has) fail(fn, "by='" + by + "' needs " + what);
  };
  std::ostringstream desc;
  desc << "user surface: faces of '" << spec.from << "' ";
  if (by == "box") {
    need(min && max, "min and max");
    spec.min = *min;
    spec.max = *max;
    desc << "with centers in box " << fmt(*min) << " - " << fmt(*max);
  } else if (by == "plane") {
    need(axis && coordinate, "axis and coordinate");
    spec.axis = axisIndex(fn, *axis);
    spec.coordinate = *coordinate;
    desc << "on the plane " << *axis << " = " << fmt(*coordinate);
  } else if (by == "normal") {
    need(direction.has_value(), "direction");
    if (vec(*direction).norm() == 0) fail(fn, "direction must not be [0, 0, 0]");
    checkPositive(fn, "angle_tolerance", angle_tolerance);
    spec.direction = *direction;
    spec.angle = angle_tolerance;
    desc << "facing " << fmt(*direction) << " within " << fmt(angle_tolerance) << " deg";
  } else if (by == "near_point") {
    need(point && radius, "point and radius");
    checkPositive(fn, "radius", *radius);
    spec.point = *point;
    spec.radius = *radius;
    desc << "within " << fmt(*radius) << " m of " << fmt(*point);
  } else {
    fail(fn, "by must be 'box', 'plane', 'normal' or 'near_point', got '" + by + "'");
  }
  spec.description = desc.str();
  std::vector<Face> faces = selectFaces(spec);
  if (faces.empty()) {
    const SurfaceResult from = summarize(spec.from);
    fail(fn, "no faces of '" + spec.from + "' match; that surface has " + std::to_string(from.faces) +
                 " faces centered at " + fmt(from.center) + ". Call describe_model to see the geometry (lengths in metres).");
  }
  surfaces_.push_back(spec);
  problem_.mesh.addFaceSet(name, std::move(faces), spec.description);
  // Adding a surface does not change the solution, so results stay valid (queries can use it).
  return summarize(name);
}

// ============================================================================ boundary conditions
BoundaryResult Session::fix_temperature(const std::string& surface, Real temperature) {
  const std::string fn = "fix_temperature";
  requireModel(fn);
  BoundaryResult result;
  checkTemperature(fn, "temperature", temperature, result.warnings);
  result.surface = canonicalSurface(surface);
  result.area = problem_.mesh.faceSetInfo(result.surface).area;
  result.nodes = static_cast<Index>(problem_.mesh.faceSetNodes(result.surface).size());
  bcs_.push_back({BcKind::Fixed, result.surface, temperature, 0, false});
  modelChanged();
  return result;
}

BoundaryResult Session::add_heat_flux(const std::string& surface, std::optional<Real> flux, std::optional<Real> power) {
  const std::string fn = "add_heat_flux";
  requireModel(fn);
  if (flux.has_value() == power.has_value()) fail(fn, "give exactly one of flux (W/m^2) or power (W)");
  const Real v = flux ? *flux : *power;
  if (!std::isfinite(v)) fail(fn, "the value must be a finite number");
  BoundaryResult result;
  result.surface = canonicalSurface(surface);
  result.area = problem_.mesh.faceSetInfo(result.surface).area;
  if (result.area <= 0) fail(fn, "surface '" + result.surface + "' has no area");
  result.flux = flux ? *flux : *power / result.area;
  result.power = *result.flux * result.area;
  bcs_.push_back({BcKind::Flux, result.surface, v, 0, power.has_value()});
  modelChanged();
  return result;
}

BoundaryResult Session::add_convection(const std::string& surface, Real h, Real ambient_temperature) {
  const std::string fn = "add_convection";
  requireModel(fn);
  BoundaryResult result;
  checkPositive(fn, "h", h);
  checkTemperature(fn, "ambient_temperature", ambient_temperature, result.warnings);
  if (h > 1e5) result.warnings.push_back("h = " + fmt(h) + " W/(m^2 K) is unusually high (boiling water is about 1e4)");
  result.surface = canonicalSurface(surface);
  result.area = problem_.mesh.faceSetInfo(result.surface).area;
  bcs_.push_back({BcKind::Convection, result.surface, h, ambient_temperature, false});
  modelChanged();
  return result;
}

Ack Session::set_initial_temperature(Real temperature) {
  Ack ack;
  checkTemperature("set_initial_temperature", "temperature", temperature, ack.warnings);
  initialT_ = temperature;
  ack.message = "initial temperature set to " + fmt(temperature) + " K";
  modelChanged();
  return ack;
}

RemoveResult Session::remove_condition(const std::string& target) {
  const std::string fn = "remove_condition";
  requireModel(fn);
  RemoveResult result;
  const size_t ns = sources_.size();
  sources_.erase(std::remove_if(sources_.begin(), sources_.end(), [&](const SourceSpec& source) { return source.name == target; }),
                 sources_.end());
  result.removed = static_cast<Index>(ns - sources_.size());
  ensureMesh();
  if (result.removed == 0 && problem_.mesh.hasFaceSet(target)) {
    const std::string text = canonicalSurface(target);
    const size_t nb = bcs_.size();
    bcs_.erase(std::remove_if(bcs_.begin(), bcs_.end(), [&](const BcSpec& condition) { return condition.surface == text; }), bcs_.end());
    result.removed = static_cast<Index>(nb - bcs_.size());
  }
  if (result.removed == 0) {
    std::string have;
    for (const auto& condition : bcs_) have += " " + condition.surface + ";";
    for (const auto& source : sources_) have += " " + source.name + " (source);";
    fail(fn, "nothing named '" + target + "' to remove. Surfaces with conditions and sources:" +
                 (have.empty() ? std::string(" none") : have));
  }
  result.message = "removed " + std::to_string(result.removed) + " condition(s) on '" + target + "'";
  modelChanged();
  return result;
}

// ============================================================================ heat sources
std::vector<char> Session::sourceMask(const SourceSpec& source) const {
  if (source.moving || (!source.region && source.solid.empty())) return {};
  const Mesh& mesh = problem_.mesh;
  std::vector<char> mask(mesh.numElems(), 0);
  for (Index e = 0; e < mesh.numElems(); ++e)
    mask[e] = (!source.region || inBox(elementCenter(mesh, e), vec(source.lo), vec(source.hi))) &&
              (source.solid.empty() || (imported_ && imported_->solids[imported_->solidOf[e]] == source.solid));
  return mask;
}

Real Session::sourceVolume(const SourceSpec& source) const {
  const std::vector<char> mask = sourceMask(source);
  Real V = 0;
  forEachVolumeQp(problem_.mesh, [&](Index e, const ElemVec&, const Vec3&, Real JxW) {
    if (mask.empty() || mask[e]) V += JxW;
  });
  return V;
}

SpaceTimeFunction Session::sourceFunction(const SourceSpec& source) const {
  const Real t0 = source.t0, t1 = source.t1.value_or(kInf);
  const Real eps = 1e-12 * std::max<Real>(1, std::abs(t1 < kInf ? t1 : t0));
  if (!source.moving) {
    const Real q = source.usePower ? source.power / sourceVolume(source) : source.density;
    return [=](const Vec3&, Real t) { return (t >= t0 - eps && t <= t1 + eps) ? q : 0.0; };
  }
  // Gaussian in the plane normal to the depth direction, uniform over 'depth' into the part:
  // Q = Q0 exp(-2 rho^2 / R^2),  Q0 = 2 P / (pi R^2 depth)  so that the integral is P.
  Vec3 d = Vec3::Zero();
  d[source.depthAxis] = source.depthSign;
  const Vec3 p0 = vec(source.start), v = vec(source.velocity);
  const Real R = source.radius, depth = source.depth;
  const Real Q0 = 2 * source.power / (kPi * R * R * depth);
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
  for (const auto& source : sources_)
    if (source.name == name) fail(fn, "a heat source named '" + name + "' already exists; use another name or remove_condition");
  if (power_density.has_value() == power.has_value()) fail(fn, "give exactly one of power_density (W/m^3) or power (W)");
  if (end_time && *end_time <= start_time) fail(fn, "end_time must be greater than start_time");
  const auto [a, b] = region(fn, region_min, region_max);
  SourceSpec source;
  source.name = name;
  source.usePower = power.has_value();
  source.power = power.value_or(0);
  source.density = power_density.value_or(0);
  source.solid = solid.value_or("");
  source.region = region_min.has_value();
  if (source.region) {
    source.lo = *region_min;
    source.hi = *region_max;
  }
  source.t0 = start_time;
  source.t1 = end_time;
  ensureMesh();
  SourceResult result;
  result.name = name;
  result.volume = sourceVolume(source);
  if (*result.volume <= 0) fail(fn, "the region contains no element centers; check region_min/region_max (in metres)");
  result.power = source.usePower ? source.power : source.density * *result.volume;
  result.discrete_power = result.power;
  sources_.push_back(source);
  modelChanged();
  return result;
}

SourceResult Session::add_moving_heat_source(const std::string& name, Real power, const Point& start_point,
                                             const Point& velocity, Real beam_radius, Real depth,
                                             const std::string& depth_direction, Real start_time,
                                             std::optional<Real> end_time) {
  const std::string fn = "add_moving_heat_source";
  requireModel(fn);
  if (name.empty()) fail(fn, "a heat source needs a name");
  for (const auto& source : sources_)
    if (source.name == name) fail(fn, "a heat source named '" + name + "' already exists; use another name or remove_condition");
  checkPositive(fn, "power", power);
  checkPositive(fn, "beam_radius", beam_radius);
  checkPositive(fn, "depth", depth);
  if (end_time && *end_time <= start_time) fail(fn, "end_time must be greater than start_time");
  if (depth_direction.size() != 2 || (depth_direction[0] != '-' && depth_direction[0] != '+'))
    fail(fn, "depth_direction must be one of -x, +x, -y, +y, -z, +z, got '" + depth_direction + "'");
  SourceSpec source;
  source.name = name;
  source.moving = true;
  source.power = power;
  source.start = start_point;
  source.velocity = velocity;
  source.radius = beam_radius;
  source.depth = depth;
  source.depthAxis = axisIndex(fn, depth_direction.substr(1));
  source.depthSign = depth_direction[0] == '-' ? -1 : 1;
  source.t0 = start_time;
  source.t1 = end_time;
  ensureMesh();
  SourceResult result;
  result.name = name;
  result.power = power;
  result.discrete_power = integrateSource(sourceFunction(source), {}, start_time);
  if (end_time) {
    Point end;
    for (int i = 0; i < 3; ++i) end[i] = start_point[i] + velocity[i] * (*end_time - start_time);
    result.path_end = end;
  }
  const Real spacing = nodeSpacing(vec(start_point));
  const std::string finer = grid_ ? "use a smaller voxel_size" : "use a smaller element_size, or fine_size around the path";
  if (beam_radius < 2 * spacing)
    result.warnings.push_back("beam_radius spans fewer than 2 node spacings (" + fmt(spacing) + " m); the heating is poorly resolved (" + finer + ")");
  if (depth < spacing) result.warnings.push_back("depth is less than one node spacing; the deposited power will be inaccurate (" + finer + ")");
  if (result.discrete_power < 0.5 * power)
    result.warnings.push_back("only " + fmt(result.discrete_power) + " W of " + fmt(power) +
                         " W lands in the part at start_time: check that start_point lies on the heated surface and "
                         "depth_direction points into the part");
  sources_.push_back(source);
  modelChanged();
  return result;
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
  Ack ack;
  ack.message = "solver: " + method + ", linear solver " + linear_solver + (lumped_capacity ? ", lumped capacity" : "");
  return ack;
}

void Session::buildProblem() {
  ensureMesh();
  if (problemValid_) return;
  Problem& problem = problem_;
  problem.materials.clear();
  for (const auto& assignment : materials_) problem.materials.push_back(assignment.material);
  problem.kernels.clear();
  problem.addHeatKernels(lumped_);
  for (const SourceSpec& source : sources_)
    problem.kernels.push_back(std::make_shared<SourceKernel>(sourceFunction(source), sourceMask(source)));
  problem.boundary.clear();
  problem.dirichlet.clear();
  for (const BcSpec& condition : bcs_) {
    switch (condition.kind) {
      case BcKind::Fixed: {
        const Real T = condition.a;
        problem.dirichlet.push_back({condition.surface, [T](const Vec3&, Real) { return T; }});
        break;
      }
      case BcKind::Flux: {
        const Real q = condition.usePower ? condition.a / problem.mesh.faceSetInfo(condition.surface).area : condition.a;
        problem.boundary.push_back({condition.surface, std::make_shared<FluxBC>([q](const Vec3&, Real) { return q; }, condition.label())});
        break;
      }
      case BcKind::Convection:
        problem.boundary.push_back({condition.surface, std::make_shared<ConvectionBC>(condition.a, condition.b)});
        break;
    }
  }
  const Real T0 = initialT_;
  problem.initialTemperature = [T0](const Vec3&, Real) { return T0; };
  problemValid_ = true;
}

void Session::checkSolvable(const std::string& fn, bool transient) {
  requireModel(fn);
  ensureMesh();
  const Mesh& mesh = problem_.mesh;
  if (materials_.size() == 1) fail(fn, "no material defined; call assign_material or set_material first");
  std::vector<Index> count(materials_.size(), 0);
  for (int id : mesh.material) ++count[id];
  if (count[0] > 0)
    fail(fn, std::to_string(count[0]) + " elements have no material; call assign_material or set_material without a region to cover the whole part");
  for (const auto& condition : bcs_)
    if (!mesh.hasFaceSet(condition.surface))
      fail(fn, "surface '" + condition.surface + "' no longer exists after the geometry changed; remove_condition('" + condition.surface + "')");
    else if (mesh.faceSet(condition.surface).empty())
      fail(fn, "surface '" + condition.surface + "' has no faces after the geometry changed; remove_condition('" + condition.surface + "')");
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
    const bool anchored = std::any_of(bcs_.begin(), bcs_.end(), [](const BcSpec& condition) { return condition.kind != BcKind::Flux; });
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
  SolveResult result;
  result.converged = true;
  result.steps = 1;
  result.saved_steps = 1;
  result.iterations = res.totalIterations();
  result.min_temperature = res.T.minCoeff();
  result.max_temperature = res.T.maxCoeff();
  result.wall_time = std::chrono::duration<Real>(std::chrono::steady_clock::now() - t0).count();
  return result;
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
  SolveResult result;
  result.min_temperature = kInf;
  result.max_temperature = -kInf;
  VecX prev;
  const Real eps = 1e-12 * end_time;
  TransientOptions opt;
  opt.dt = time_step;
  opt.tEnd = end_time;
  opt.outputEvery = 1;
  opt.onStep = [&](const StepInfo& step) {
    if (step.step == 0) prev = step.T;
    const Real mx = step.T.maxCoeff();
    if (mx > result.max_temperature) {
      result.max_temperature = mx;
      result.time_of_max_temperature = step.t;
    }
    result.min_temperature = std::min(result.min_temperature, step.T.minCoeff());
    if (step.step % save_every == 0 || step.t >= end_time - eps) saved.push_back({step.t, step.dt, step.T, prev, step.reaction});
    prev = step.T;
  };
  const HeatResult res = solver.solveTransient(opt);   // throws std::runtime_error on failure
  results_ = std::move(saved);
  transientResults_ = true;
  result.converged = true;
  result.steps = static_cast<int>(res.steps.size());
  result.saved_steps = static_cast<int>(results_.size());
  result.iterations = res.totalIterations();
  result.final_time = res.time;
  result.wall_time = std::chrono::duration<Real>(std::chrono::steady_clock::now() - clock0).count();
  return result;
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
  const Mesh& mesh = problem_.mesh;
  TemperatureResult result;
  result.stat = stat;
  std::string surf;
  if (stat == "at_point") {
    if (!point) fail(fn, "stat='at_point' needs point");
    if (surface) fail(fn, "surface is used with max/min/mean, not with at_point");
  } else if (surface) {
    surf = canonicalSurface(*surface);
  }
  const std::vector<Index> surfNodes = surf.empty() ? std::vector<Index>{} : mesh.faceSetNodes(surf);

  auto evaluate = [&](const VecX& T, std::optional<Point>* where) -> Real {
    if (stat == "at_point") {
      try {
        return interpolateAt(mesh, T, vec(*point));
      } catch (const std::invalid_argument&) {
        Vec3 lo = Vec3::Constant(kInf), hi = Vec3::Constant(-kInf);
        for (const Vec3& x : mesh.nodes) {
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
        forEachVolumeQp(mesh, [&](Index e, const ElemVec& N, const Vec3&, Real JxW) {
          Real Tq = 0;
          for (int a = 0; a < mesh.nen(e); ++a) Tq += N[a] * T[mesh.elemNodes(e)[a]];
          s += Tq * JxW;
          w += JxW;
        });
      } else {
        forEachFaceQp(mesh, mesh.faceSet(surf), [&](const std::vector<Index>& nodes, const ElemVec& N, const Vec3&, Real JxW) {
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
    if (where) *where = pt(mesh.nodes[best]);
    return T[best];
  };

  if (over_time) {
    if (!transientResults_) fail(fn, "over_time needs transient results (solve_transient)");
    for (const auto& snapshot : results_) result.history.push_back({snapshot.t, evaluate(snapshot.T, nullptr)});
    return result;
  }
  const Snapshot& snapshot = snapshotAt(fn, time);
  result.value = evaluate(snapshot.T, &result.location);
  if (transientResults_) result.time = snapshot.t;
  return result;
}

std::vector<std::pair<std::string, Real>> Session::heatFlows(const Snapshot& snapshot,
                                                             const std::vector<Face>* restrictTo) const {
  // Heat flow INTO the part for each condition, W. Natural conditions are integrated over their faces;
  // fixed temperatures use the nodal reactions (each node belongs to the last condition fixing it, as in
  // buildDirichlet). With restrictTo, natural conditions count only faces in that list and fixed
  // temperatures are scaled by the fraction of their area inside it.
  const Mesh& mesh = problem_.mesh;
  std::set<long long> keep;
  if (restrictTo)
    for (const Face& face : *restrictTo) keep.insert(faceKey(face));
  std::vector<Index> owner(mesh.numNodes(), -1);
  for (size_t k = 0; k < bcs_.size(); ++k)
    if (bcs_[k].kind == BcKind::Fixed)
      for (Index i : mesh.faceSetNodes(bcs_[k].surface)) owner[i] = static_cast<Index>(k);

  std::vector<std::pair<std::string, Real>> out;
  for (size_t k = 0; k < bcs_.size(); ++k) {
    const BcSpec& condition = bcs_[k];
    const std::vector<Face>& all = mesh.faceSet(condition.surface);
    std::vector<Face> faces;
    for (const Face& face : all)
      if (!restrictTo || keep.count(faceKey(face))) faces.push_back(face);
    Real Q = 0;
    if (condition.kind == BcKind::Fixed) {
      if (faces.empty()) continue;
      for (Index i = 0; i < mesh.numNodes(); ++i)
        if (owner[i] == static_cast<Index>(k)) Q += snapshot.reaction[i];
      if (restrictTo) {
        Real Ain = 0, Aall = 0;
        for (const Face& face : faces) Ain += mesh.faceArea(face);
        for (const Face& face : all) Aall += mesh.faceArea(face);
        Q *= Ain / Aall;
      }
    } else {
      const Real q = condition.kind == BcKind::Flux && condition.usePower ? condition.a / mesh.faceSetInfo(condition.surface).area : condition.a;
      forEachFaceQp(mesh, faces, [&](const std::vector<Index>& nodes, const ElemVec& N, const Vec3&, Real JxW) {
        if (condition.kind == BcKind::Flux) Q += q * JxW;
        else Q -= condition.a * (interpolate(nodes, N, snapshot.T) - condition.b) * JxW;
      });
      if (faces.empty()) continue;
    }
    out.push_back({condition.label(), Q});
  }
  return out;
}

HeatFlowResult Session::query_heat_flow(const std::string& surface, std::optional<Real> time) {
  const std::string fn = "query_heat_flow";
  const Snapshot& snapshot = snapshotAt(fn, time);
  HeatFlowResult result;
  result.surface = canonicalSurface(surface);
  result.time = snapshot.t;
  for (const auto& flow : heatFlows(snapshot, &problem_.mesh.faceSet(result.surface))) result.heat_flow += flow.second;
  return result;
}

EnergyBalanceResult Session::query_energy_balance(std::optional<Real> time) {
  const std::string fn = "query_energy_balance";
  const Snapshot& snapshot = snapshotAt(fn, time);
  const Mesh& mesh = problem_.mesh;
  EnergyBalanceResult result;
  result.time = snapshot.t;
  Real scale = 0, in = 0;
  for (const auto& [label, Q] : heatFlows(snapshot, nullptr)) {
    std::string key = label;
    for (int n = 2; result.surfaces.count(key); ++n) key = label + " #" + std::to_string(n);
    result.surfaces[key] = Q;
    in += Q;
    scale += std::abs(Q);
  }
  for (const SourceSpec& src : sources_) result.generated += integrateSource(sourceFunction(src), sourceMask(src), snapshot.t);
  if (snapshot.dt > 0) {
    // Same integrand as CapacityKernel, summed over all nodes (sum_a N_a = 1).
    forEachVolumeQp(mesh, [&](Index e, const ElemVec& N, const Vec3&, Real JxW) {
      const Material& mat = problem_.materials[mesh.material[e]];
      const Index* nodes = mesh.elemNodes(e);
      Real Tq = 0, Tq0 = 0;
      for (int a = 0; a < mesh.nen(e); ++a) {
        Tq += N[a] * snapshot.T[nodes[a]];
        Tq0 += N[a] * snapshot.Told[nodes[a]];
      }
      const Real rc = mat.density * mat.specificHeat->value(Tq);
      if (!lumped_) result.stored += rc * (Tq - Tq0) / snapshot.dt * JxW;
      else
        for (int a = 0; a < mesh.nen(e); ++a) result.stored += rc * N[a] * (snapshot.T[nodes[a]] - snapshot.Told[nodes[a]]) / snapshot.dt * JxW;
    });
  }
  result.imbalance = in + result.generated - result.stored;
  scale += std::abs(result.generated) + std::abs(result.stored);
  result.relative_imbalance = scale > 0 ? std::abs(result.imbalance) / scale : 0;
  return result;
}

ExportResult Session::export_vtk(const std::string& path) {
  const std::string fn = "export_vtk";
  snapshotAt(fn, {});
  if (path.empty()) fail(fn, "path must not be empty");
  namespace fs = std::filesystem;
  const fs::path base(path);
  if (base.has_parent_path()) fs::create_directories(base.parent_path());
  const Mesh& mesh = problem_.mesh;
  MatX matId(mesh.numElems(), 1);
  for (Index e = 0; e < mesh.numElems(); ++e) matId(e, 0) = mesh.material[e];
  ExportResult result;
  std::ostringstream pvd;
  pvd << "<?xml version=\"1.0\"?>\n<VTKFile type=\"Collection\" version=\"0.1\">\n<Collection>\n";
  for (size_t i = 0; i < results_.size(); ++i) {
    std::ostringstream name;
    name << base.filename().string() << '_' << std::setw(4) << std::setfill('0') << i << ".vtu";
    const fs::path file = base.parent_path() / name.str();
    writeVtu(file.string(), mesh, {{"temperature", results_[i].T}},
             {{"heat_flux", elementHeatFlux(problem_, results_[i].T)}, {"material", matId}});
    result.files.push_back(file.string());
    pvd << "<DataSet timestep=\"" << std::setprecision(10) << results_[i].t << "\" file=\"" << name.str() << "\"/>\n";
  }
  pvd << "</Collection>\n</VTKFile>\n";
  const std::string pvdPath = path + ".pvd";
  std::ofstream os(pvdPath);
  if (!os) fail(fn, "cannot write '" + pvdPath + "'");
  os << pvd.str();
  result.files.push_back(pvdPath);
  return result;
}

// ============================================================================ C++ access
void Session::write_surface(const std::string& path, Real scale) {
  const std::string fn = "write_surface";
  requireModel(fn);
  ensureMesh();
  const Mesh& mesh = problem_.mesh;
  std::ofstream os(std::filesystem::u8path(path));
  if (!os) fail(fn, "cannot write '" + path + "'");
  os << std::setprecision(9);
  std::map<Index, Index> number;   // node -> OBJ vertex, counted from 1
  std::ostringstream faces;
  for (const Face& face : mesh.faceSet("exterior")) {
    const std::vector<int>& local = mesh.elem(face.elem).faceNodes(face.local);
    std::vector<Index> nodes;
    for (int a : local) {
      const Index node = mesh.elemNodes(face.elem)[a];
      const auto [it, isNew] = number.try_emplace(node, static_cast<Index>(number.size()) + 1);
      if (isNew) {
        const Vec3 x = mesh.nodes[node] * scale;
        os << "v " << x[0] << ' ' << x[1] << ' ' << x[2] << '\n';
      }
      nodes.push_back(it->second);
    }
    // Corners first, then midsides: walk around the face, so that curved edges stay curved.
    const int corners = mesh.elem(face.elem).faceCorners(face.local);
    const bool midsides = static_cast<int>(nodes.size()) >= 2 * corners;
    faces << 'f';
    for (int a = 0; a < corners; ++a) {
      faces << ' ' << nodes[a];
      if (midsides) faces << ' ' << nodes[corners + a];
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

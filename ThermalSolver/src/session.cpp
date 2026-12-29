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
  for (int a = 0; a < mesh.nen(e); ++a) c += mesh.m_nodes[mesh.elemNodes(e)[a]];
  return c / mesh.nen(e);
}

std::pair<Vec3, Vec3> boundingBox(const Mesh& mesh) {
  Vec3 lo = Vec3::Constant(kInf), hi = Vec3::Constant(-kInf);
  for (const Vec3& x : mesh.m_nodes) {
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
  for (size_t i = 0; i < im.m_solids.size(); ++i) out.push_back({im.m_solids[i], 0, im.m_solidVolume[i]});
  for (int i : im.m_solidOf) ++out[i].m_elements;
  return out;
}

// Calls f(e, N, x, JxW) at every volume quadrature point.
template <class F>
void forEachVolumeQp(const Mesh& mesh, F&& function) {
  struct Table {   // shape functions of one element type
    std::vector<ElemVec> m_N;
    std::vector<ShapeGrad> m_dN;
  };
  std::vector<Table> tables;
  for (const Element* el : mesh.types()) {
    const QuadRule& rule = el->volumeRule();
    Table table;
    table.m_N.resize(rule.size());
    table.m_dN.resize(rule.size());
    for (int g = 0; g < rule.size(); ++g) el->shape(rule.m_points[g], table.m_N[g], table.m_dN[g]);
    tables.push_back(std::move(table));
  }
  ElemCoords Xe;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    const QuadRule& rule = mesh.elem(e).volumeRule();
    const std::vector<ElemVec>& N = tables[mesh.typeIndex(e)].m_N;
    const std::vector<ShapeGrad>& dN = tables[mesh.typeIndex(e)].m_dN;
    mesh.elementCoords(e, Xe);
    for (int g = 0; g < rule.size(); ++g) {
      const Real JxW = (dN[g].transpose() * Xe).determinant() * rule.m_weights[g];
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
    const Element& el = mesh.elem(fc.m_elem);
    const auto& fn = el.faceNodes(fc.m_local);
    const Index* elemNodes = mesh.elemNodes(fc.m_elem);
    nodes.resize(fn.size());
    for (size_t a = 0; a < fn.size(); ++a) nodes[a] = elemNodes[fn[a]];
    const QuadRule& rule = el.faceRule(fc.m_local);
    for (int g = 0; g < rule.size(); ++g) {
      el.faceShape(fc.m_local, rule.m_points[g].head<2>(), N, dN);
      Vec3 x = Vec3::Zero(), ds = Vec3::Zero(), dt = Vec3::Zero();
      for (size_t a = 0; a < nodes.size(); ++a) {
        x += N[a] * mesh.m_nodes[nodes[a]];
        ds += dN(a, 0) * mesh.m_nodes[nodes[a]];
        dt += dN(a, 1) * mesh.m_nodes[nodes[a]];
      }
      function(nodes, N, x, ds.cross(dt).norm() * rule.m_weights[g]);
    }
  }
}

long long faceKey(const Face& face) { return static_cast<long long>(face.m_elem) * 8 + face.m_local; }

Real interpolate(const std::vector<Index>& nodes, const ElemVec& N, const VecX& T) {
  Real v = 0;
  for (size_t a = 0; a < nodes.size(); ++a) v += N[a] * T[nodes[a]];
  return v;
}

}  // namespace

// ============================================================================ labels
std::string Session::BcSpec::label() const {
  switch (m_kind) {
    case BcKind::Fixed: return "fixed temperature " + fmt(m_a) + " K on '" + m_surface + "'";
    case BcKind::Flux:
      return m_usePower ? "heat flux, total " + fmt(m_a) + " W, on '" + m_surface + "'"
                      : "heat flux " + fmt(m_a) + " W/m^2 on '" + m_surface + "'";
    case BcKind::Convection:
      return "convection h = " + fmt(m_a) + " W/(m^2 K) to " + fmt(m_b) + " K on '" + m_surface + "'";
  }
  return "";
}

std::string Session::SourceSpec::label() const {
  std::string text;
  if (m_moving) {
    text = "'" + m_name + "': moving Gaussian source " + fmt(m_power) + " W, beam radius " + fmt(m_radius) + " m, depth " +
        fmt(m_depth) + " m, from " + fmt(m_start) + " with velocity " + fmt(m_velocity) + " m/s";
  } else {
    text = "'" + m_name + "': volume source " + (m_usePower ? fmt(m_power) + " W" : fmt(m_density) + " W/m^3") +
        (!m_solid.empty() ? " in the solid '" + m_solid + "'" : m_region ? "" : " in the whole part") +
        (m_region ? " in box " + fmt(m_lo) + " - " + fmt(m_hi) : "");
  }
  if (m_t0 > 0 || m_t1) text += ", active from t = " + fmt(m_t0) + " s" + (m_t1 ? " to " + fmt(*m_t1) + " s" : "");
  return text;
}

// ============================================================================ construction / geometry
// Material id 0 is a placeholder for "no material assigned". checkSolvable() refuses to solve while any
// voxel uses it; it carries dummy properties only so that the core's own validation of the material list passes.
Session::Session() {
  const auto one = std::make_shared<ConstantProperty>(1.0);
  m_materials.emplace_back();
  m_materials[0].m_material = makeMaterial("(none)", one, 1.0, one);
}

void Session::requireModel(const std::string& fn) const {
  if (!m_grid && !m_imported) fail(fn, m_nextStep);
}

void Session::clear_model(const std::string& next_step) {
  discard_mesh(next_step);
  m_materials.resize(1);
  m_assignments.clear();
  m_surfaces.clear();
  m_bcs.clear();
  m_sources.clear();
  m_initialT = 293.15;
}

void Session::discard_mesh(const std::string& next_step) {
  m_grid.reset();
  m_imported.reset();
  m_nextStep = next_step;
  m_meshValid = false;
  modelChanged();
}

MeshResult Session::set_mesh(const MeshData& data, bool keep_conditions) {
  auto imported = std::make_unique<ImportedMesh>(importMesh(data));   // may throw: keep the old model then
  if (keep_conditions) discard_mesh(m_nextStep);
  else clear_model(m_nextStep);
  m_imported = std::move(imported);

  MeshResult result;
  result.m_warnings = m_imported->m_warnings;
  for (const MaterialAssignment& assignment : m_assignments)
    if (applyAssignment(assignment) == 0)
      result.m_warnings.push_back("material '" + m_materials[assignment.m_material].m_material.m_name + "' no longer covers any element; assign it again");
  ensureMesh();
  const Mesh& mesh = m_problem.m_mesh;
  for (const BcSpec& condition : m_bcs)
    if (!mesh.hasFaceSet(condition.m_surface) || mesh.faceSet(condition.m_surface).empty())
      result.m_warnings.push_back("the condition on '" + condition.m_surface + "' has no surface on the new mesh; remove_condition('" + condition.m_surface + "')");
  result.m_source = m_imported->m_source;
  result.m_elementTypes = elementTypes(mesh);
  result.m_elements = mesh.numElems();
  result.m_nodes = mesh.numNodes();
  result.m_solids = solidInfo(*m_imported);
  result.m_surfaces = mesh.faceSetNames();
  const auto [lo, hi] = boundingBox(mesh);
  const Vec3 size = hi - lo;
  if (LinearSolver::hasPardiso() ? mesh.numNodes() > 60000 : mesh.numNodes() > 20000)
    result.m_warnings.push_back(std::string("large mesh: a transient run with many steps may take many minutes") +
                         (LinearSolver::hasPardiso() ? "" : "; set_solver_options with linear_solver 'bicgstab' is faster here"));
  if (size.maxCoeff() > 5) result.m_warnings.push_back("the part is " + fmt(size.maxCoeff()) + " m long; lengths are in metres (a mesh in mm needs scale 0.001)");
  return result;
}

std::vector<std::string> Session::solid_names() const {
  return m_imported ? m_imported->m_solids : std::vector<std::string>{};
}

int Session::solidIndex(const std::string& fn, const std::string& name) const {
  if (!m_imported) fail(fn, "a voxel grid has no named solids; use region_min and region_max");
  std::string names;
  for (size_t i = 0; i < m_imported->m_solids.size(); ++i) {
    if (m_imported->m_solids[i] == name) return static_cast<int>(i);
    names += (i ? ", " : "") + m_imported->m_solids[i];
  }
  fail(fn, "there is no solid '" + name + "'. Available: " + names);
}

Index Session::applyAssignment(const MaterialAssignment& assignment) {
  Mesh& mesh = m_imported->m_mesh;
  Index n = 0;
  for (Index e = 0; e < mesh.numElems(); ++e) {
    if (!assignment.m_solid.empty() && m_imported->m_solids[m_imported->m_solidOf[e]] != assignment.m_solid) continue;
    if (!inBox(elementCenter(mesh, e), assignment.m_lo, assignment.m_hi)) continue;
    mesh.m_material[e] = assignment.m_material;
    ++n;
  }
  return n;
}

Real Session::nodeSpacing(const Vec3& x) const {
  if (m_grid) return m_voxelSize;
  const Mesh& mesh = m_imported->m_mesh;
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
    length += (mesh.m_nodes[mesh.elemNodes(best)[fn[a]]] - mesh.m_nodes[mesh.elemNodes(best)[fn[(a + 1) % corners]]]).norm() / corners;
  return static_cast<int>(fn.size()) > corners ? length / 2 : length;   // quadratic: nodes at the midsides too
}

GridResult Session::create_voxel_grid(const Point& size, Real voxel_size, const Point& origin) {
  const std::string fn = "create_voxel_grid";
  checkPositive(fn, "voxel_size", voxel_size);
  for (int d = 0; d < 3; ++d) checkPositive(fn, "size components", size[d]);
  GridResult result;
  long long total = 1;
  for (int d = 0; d < 3; ++d) {
    result.m_voxels[d] = std::max(1, static_cast<int>(std::lround(size[d] / voxel_size)));
    result.m_actualSize[d] = result.m_voxels[d] * voxel_size;
    total *= result.m_voxels[d];
  }
  if (total > kMaxVoxels)
    fail(fn, "this needs " + std::to_string(total) + " voxels (" + std::to_string(result.m_voxels[0]) + " x " +
                 std::to_string(result.m_voxels[1]) + " x " + std::to_string(result.m_voxels[2]) + "), more than the limit of " +
                 std::to_string(kMaxVoxels) + ". Use a larger voxel_size. Lengths are in metres (3 mm = 0.003).");
  for (int d = 0; d < 3; ++d)
    if (std::abs(result.m_actualSize[d] - size[d]) > 1e-6 * size[d])
      result.m_warnings.push_back("size " + fmt(size[d]) + " m in " + "xyz"[d] + " is not a multiple of voxel_size; rounded to " +
                           fmt(result.m_actualSize[d]) + " m");
  if (*std::max_element(size.begin(), size.end()) > 5)
    result.m_warnings.push_back("the part is larger than 5 m; lengths are in metres (20 mm = 0.02)");
  if (std::min({result.m_voxels[0], result.m_voxels[1], result.m_voxels[2]}) < 2)
    result.m_warnings.push_back("only one voxel across some direction; the temperature cannot vary through that thickness");

  clear_model(m_nextStep);
  m_grid = std::make_unique<VoxelGrid>(result.m_voxels[0], result.m_voxels[1], result.m_voxels[2], Vec3::Constant(voxel_size), vec(origin));
  m_voxelSize = voxel_size;
  return result;
}

CutResult Session::applyCut(const std::string& fn, const std::string& name,
                            const std::function<bool(const Vec3&)>& inside) {
  requireModel(fn);
  if (!m_grid) fail(fn, "this model is a finished mesh and cannot be cut; start again with create_part or create_voxel_grid");
  checkName(fn, name);
  if (isBuiltInSurface(name)) fail(fn, "'" + name + "' is a built-in surface name; choose another name");
  for (const auto& surface : m_surfaces)
    if (surface.m_name == name) fail(fn, "'" + name + "' is already a surface made with define_surface; choose another name");
  Index hit = 0;
  const VoxelGrid& grid = *m_grid;
  for (int k = 0; k < grid.nz(); ++k)
    for (int j = 0; j < grid.ny(); ++j)
      for (int i = 0; i < grid.nx(); ++i)
        if (grid.active(i, j, k) && inside(grid.voxelCenter(i, j, k))) ++hit;
  CutResult result;
  if (hit == grid.numActive()) fail(fn, "this cut would remove the whole part; check the position and size (in metres)");
  m_grid->subtract(name, inside);
  result.m_removedVoxels = hit;
  result.m_remainingVoxels = m_grid->numActive();
  if (hit == 0)
    result.m_warnings.push_back("the cut removed no voxels: it lies outside the part or is thinner than one voxel (" +
                         fmt(m_voxelSize) + " m)");
  m_meshValid = false;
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
  while (id < m_materials.size() && m_materials[id].m_material.m_name != name) ++id;
  record.m_material.m_name = name;
  MaterialResult result;
  result.m_name = name;
  result.m_warnings = record.m_warnings;
  if (id == m_materials.size()) m_materials.emplace_back();
  m_materials[id] = std::move(record);
  if (m_grid) {
    m_grid->setMaterial(static_cast<int>(id), a, b);
    const VoxelGrid& grid = *m_grid;
    for (int k = 0; k < grid.nz(); ++k)
      for (int j = 0; j < grid.ny(); ++j)
        for (int i = 0; i < grid.nx(); ++i)
          if (grid.active(i, j, k) && inBox(grid.voxelCenter(i, j, k), a, b)) ++result.m_elementsAssigned;
  } else {
    m_assignments.push_back({static_cast<int>(id), a, b, solid.value_or("")});
    result.m_elementsAssigned = applyAssignment(m_assignments.back());
  }
  if (result.m_elementsAssigned == 0) result.m_warnings.push_back("the region contains no element centers; nothing got this material");
  m_meshValid = false;
  modelChanged();
  return result;
}

MaterialListResult Session::list_materials() const {
  constexpr Real kRoom = 293.15;
  MaterialListResult result;
  for (const MaterialRecord& rec : m_library.records()) {
    LibraryMaterial entry;
    entry.m_name = rec.m_material.m_name;
    entry.m_aliases = rec.m_aliases;
    entry.m_description = rec.m_description;
    const Property& conductivity = *rec.m_material.m_conductivity;
    entry.m_conductivity = conductivity.value(kRoom);
    entry.m_temperatureDependent = !dynamic_cast<const ConstantProperty*>(&conductivity);
    if (rec.m_hasDensity) entry.m_density = rec.m_material.m_density;
    if (const Property* specificHeat = rec.m_material.m_specificHeat.get()) {
      entry.m_specificHeat = specificHeat->value(kRoom);
      entry.m_temperatureDependent = entry.m_temperatureDependent || !dynamic_cast<const ConstantProperty*>(specificHeat);
    }
    result.m_materials.push_back(std::move(entry));
  }
  return result;
}

MaterialResult Session::assign_material(const std::string& name, std::optional<Point> region_min,
                                        std::optional<Point> region_max, std::optional<std::string> solid) {
  const std::string fn = "assign_material";
  const MaterialRecord* record = m_library.find(name);
  if (!record) {
    try {
      m_library.get(name);  // throws with the available names
    } catch (const std::invalid_argument& error) {
      fail(fn, std::string(error.what()) + ". If the user gave property values, call set_material or set_material_table instead.");
    }
  }
  return addMaterial(fn, record->m_material.m_name, *record, region_min, region_max, solid);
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
  record.m_material = makeMaterial(name, conductivityProperty, density.value_or(1.0), specificHeat);
  record.m_hasDensity = density.has_value();
  record.m_warnings = std::move(warn);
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
  record.m_material = makeMaterial(name, conductivityTable, density.value_or(1.0), specificHeat);
  record.m_tableRange = {temperatures.front(), temperatures.back()};
  record.m_hasDensity = density.has_value();
  record.m_warnings = std::move(warn);
  return addMaterial(fn, name, std::move(record), region_min, region_max, solid);
}

// ============================================================================ mesh and surfaces
void Session::ensureMesh() {
  requireModel("model");
  if (m_meshValid) return;
  m_problem = Problem{};
  m_problem.m_mesh = m_grid ? m_grid->buildMesh() : m_imported->m_mesh;
  for (const SurfaceSpec& spec : m_surfaces)
    if (m_problem.m_mesh.hasFaceSet(spec.m_from) && !m_problem.m_mesh.hasFaceSet(spec.m_name)) m_problem.m_mesh.addFaceSet(spec.m_name, selectFaces(spec), spec.m_description);
  m_meshValid = true;
  m_problemValid = false;
}

std::string Session::canonicalSurface(const std::string& name) {
  ensureMesh();
  return m_problem.m_mesh.faceSetInfo(name).m_name;  // throws with the available names
}

std::vector<Face> Session::selectFaces(const SurfaceSpec& spec) const {
  const Mesh& mesh = m_problem.m_mesh;
  std::vector<Face> out;
  // Voxel faces sit on multiples of the voxel size, so a plane may be up to half a voxel off. Faces of a
  // mesh lie on the geometry, where another plane can be close.
  const auto [lo, hi] = boundingBox(mesh);
  const Real tol = 1e-6 * (hi - lo).norm();
  const Real planeTol = m_grid ? 0.5 * m_voxelSize : 1e-3 * (hi - lo).norm();
  const Vec3 dir = vec(spec.m_direction).normalized();
  const Real cosTol = std::cos(spec.m_angle * kPi / 180) - 1e-12;
  for (const Face& face : mesh.faceSet(spec.m_from)) {
    const Vec3 c = mesh.faceCenter(face);
    bool take = false;
    if (spec.m_by == "box") take = inBox(c, vec(spec.m_min), vec(spec.m_max), tol);
    else if (spec.m_by == "plane") take = std::abs(mesh.faceNormal(face)[spec.m_axis]) > 0.99 && std::abs(c[spec.m_axis] - spec.m_coordinate) < planeTol;
    else if (spec.m_by == "normal") take = mesh.faceNormal(face).dot(dir) >= cosTol;
    else if (spec.m_by == "near_point") take = (c - vec(spec.m_point)).norm() <= spec.m_radius + tol;
    if (take) out.push_back(face);
  }
  return out;
}

SurfaceResult Session::summarize(const std::string& name) const {
  const Mesh& mesh = m_problem.m_mesh;
  const FaceSetInfo info = mesh.faceSetInfo(name);
  SurfaceResult result;
  result.m_name = info.m_name;
  result.m_aliases = mesh.aliasesOf(info.m_name);
  result.m_description = info.m_description;
  result.m_faces = info.m_numFaces;
  result.m_area = info.m_area;
  result.m_center = pt(info.m_centroid);
  result.m_normal = pt(info.m_meanNormal);
  return result;
}

ModelDescription Session::describe_model() {
  requireModel("describe_model");
  ensureMesh();
  const Mesh& mesh = m_problem.m_mesh;
  ModelDescription description;
  const auto [lo, hi] = boundingBox(mesh);
  description.m_boundingBoxMin = pt(lo);
  description.m_boundingBoxMax = pt(hi);
  description.m_mesh = (m_grid ? "voxel grid" : m_imported->m_source) + ", " + elementTypes(mesh);
  if (m_grid) description.m_voxelSize = m_voxelSize;
  else description.m_solids = solidInfo(*m_imported);
  description.m_elements = mesh.numElems();
  description.m_nodes = mesh.numNodes();
  std::vector<Index> count(m_materials.size(), 0);
  for (int id : mesh.m_material) ++count[id];
  if (count[0] > 0) description.m_materials.push_back("(no material): " + std::to_string(count[0]) + " elements - call assign_material or set_material");
  for (size_t id = 1; id < m_materials.size(); ++id)
    if (count[id] > 0)
      description.m_materials.push_back(m_materials[id].m_material.m_name + ": " + std::to_string(count[id]) + " elements; " + m_materials[id].text());
  for (const auto& name : mesh.faceSetNames()) description.m_surfaces.push_back(summarize(name));
  for (const auto& condition : m_bcs) description.m_boundaryConditions.push_back(condition.label());
  if (description.m_boundaryConditions.empty()) description.m_boundaryConditions.push_back("none (all surfaces insulated)");
  for (const auto& source : m_sources) description.m_heatSources.push_back(source.label());
  description.m_initialTemperature = m_initialT;
  if (m_results.empty()) description.m_results = "none";
  else if (!m_transientResults) description.m_results = "steady";
  else description.m_results = "transient, " + std::to_string(m_results.size()) + " saved steps from t = 0 to " + fmt(m_results.back().m_t) + " s";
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
  if (m_problem.m_mesh.hasFaceSet(name) || isBuiltInSurface(name))
    fail(fn, "a surface named '" + name + "' already exists; choose another name");
  SurfaceSpec spec;
  spec.m_name = name;
  spec.m_by = by;
  spec.m_from = canonicalSurface(from_surface);
  auto need = [&](bool has, const char* what) {
    if (!has) fail(fn, "by='" + by + "' needs " + what);
  };
  std::ostringstream desc;
  desc << "user surface: faces of '" << spec.m_from << "' ";
  if (by == "box") {
    need(min && max, "min and max");
    spec.m_min = *min;
    spec.m_max = *max;
    desc << "with centers in box " << fmt(*min) << " - " << fmt(*max);
  } else if (by == "plane") {
    need(axis && coordinate, "axis and coordinate");
    spec.m_axis = axisIndex(fn, *axis);
    spec.m_coordinate = *coordinate;
    desc << "on the plane " << *axis << " = " << fmt(*coordinate);
  } else if (by == "normal") {
    need(direction.has_value(), "direction");
    if (vec(*direction).norm() == 0) fail(fn, "direction must not be [0, 0, 0]");
    checkPositive(fn, "angle_tolerance", angle_tolerance);
    spec.m_direction = *direction;
    spec.m_angle = angle_tolerance;
    desc << "facing " << fmt(*direction) << " within " << fmt(angle_tolerance) << " deg";
  } else if (by == "near_point") {
    need(point && radius, "point and radius");
    checkPositive(fn, "radius", *radius);
    spec.m_point = *point;
    spec.m_radius = *radius;
    desc << "within " << fmt(*radius) << " m of " << fmt(*point);
  } else {
    fail(fn, "by must be 'box', 'plane', 'normal' or 'near_point', got '" + by + "'");
  }
  spec.m_description = desc.str();
  std::vector<Face> faces = selectFaces(spec);
  if (faces.empty()) {
    const SurfaceResult from = summarize(spec.m_from);
    fail(fn, "no faces of '" + spec.m_from + "' match; that surface has " + std::to_string(from.m_faces) +
                 " faces centered at " + fmt(from.m_center) + ". Call describe_model to see the geometry (lengths in metres).");
  }
  m_surfaces.push_back(spec);
  m_problem.m_mesh.addFaceSet(name, std::move(faces), spec.m_description);
  // Adding a surface does not change the solution, so results stay valid (queries can use it).
  return summarize(name);
}

// ============================================================================ boundary conditions
BoundaryResult Session::fix_temperature(const std::string& surface, Real temperature) {
  const std::string fn = "fix_temperature";
  requireModel(fn);
  BoundaryResult result;
  checkTemperature(fn, "temperature", temperature, result.m_warnings);
  result.m_surface = canonicalSurface(surface);
  result.m_area = m_problem.m_mesh.faceSetInfo(result.m_surface).m_area;
  result.m_nodes = static_cast<Index>(m_problem.m_mesh.faceSetNodes(result.m_surface).size());
  m_bcs.push_back({BcKind::Fixed, result.m_surface, temperature, 0, false});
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
  result.m_surface = canonicalSurface(surface);
  result.m_area = m_problem.m_mesh.faceSetInfo(result.m_surface).m_area;
  if (result.m_area <= 0) fail(fn, "surface '" + result.m_surface + "' has no area");
  result.m_flux = flux ? *flux : *power / result.m_area;
  result.m_power = *result.m_flux * result.m_area;
  m_bcs.push_back({BcKind::Flux, result.m_surface, v, 0, power.has_value()});
  modelChanged();
  return result;
}

BoundaryResult Session::add_convection(const std::string& surface, Real h, Real ambient_temperature) {
  const std::string fn = "add_convection";
  requireModel(fn);
  BoundaryResult result;
  checkPositive(fn, "h", h);
  checkTemperature(fn, "ambient_temperature", ambient_temperature, result.m_warnings);
  if (h > 1e5) result.m_warnings.push_back("h = " + fmt(h) + " W/(m^2 K) is unusually high (boiling water is about 1e4)");
  result.m_surface = canonicalSurface(surface);
  result.m_area = m_problem.m_mesh.faceSetInfo(result.m_surface).m_area;
  m_bcs.push_back({BcKind::Convection, result.m_surface, h, ambient_temperature, false});
  modelChanged();
  return result;
}

Ack Session::set_initial_temperature(Real temperature) {
  Ack ack;
  checkTemperature("set_initial_temperature", "temperature", temperature, ack.m_warnings);
  m_initialT = temperature;
  ack.m_message = "initial temperature set to " + fmt(temperature) + " K";
  modelChanged();
  return ack;
}

RemoveResult Session::remove_condition(const std::string& target) {
  const std::string fn = "remove_condition";
  requireModel(fn);
  RemoveResult result;
  const size_t ns = m_sources.size();
  m_sources.erase(std::remove_if(m_sources.begin(), m_sources.end(), [&](const SourceSpec& source) { return source.m_name == target; }),
                  m_sources.end());
  result.m_removed = static_cast<Index>(ns - m_sources.size());
  ensureMesh();
  if (result.m_removed == 0 && m_problem.m_mesh.hasFaceSet(target)) {
    const std::string text = canonicalSurface(target);
    const size_t nb = m_bcs.size();
    m_bcs.erase(std::remove_if(m_bcs.begin(), m_bcs.end(), [&](const BcSpec& condition) { return condition.m_surface == text; }), m_bcs.end());
    result.m_removed = static_cast<Index>(nb - m_bcs.size());
  }
  if (result.m_removed == 0) {
    std::string have;
    for (const auto& condition : m_bcs) have += " " + condition.m_surface + ";";
    for (const auto& source : m_sources) have += " " + source.m_name + " (source);";
    fail(fn, "nothing named '" + target + "' to remove. Surfaces with conditions and sources:" +
                 (have.empty() ? std::string(" none") : have));
  }
  result.m_message = "removed " + std::to_string(result.m_removed) + " condition(s) on '" + target + "'";
  modelChanged();
  return result;
}

// ============================================================================ heat sources
std::vector<char> Session::sourceMask(const SourceSpec& source) const {
  if (source.m_moving || (!source.m_region && source.m_solid.empty())) return {};
  const Mesh& mesh = m_problem.m_mesh;
  std::vector<char> mask(mesh.numElems(), 0);
  for (Index e = 0; e < mesh.numElems(); ++e)
    mask[e] = (!source.m_region || inBox(elementCenter(mesh, e), vec(source.m_lo), vec(source.m_hi))) &&
              (source.m_solid.empty() || (m_imported && m_imported->m_solids[m_imported->m_solidOf[e]] == source.m_solid));
  return mask;
}

Real Session::sourceVolume(const SourceSpec& source) const {
  const std::vector<char> mask = sourceMask(source);
  Real V = 0;
  forEachVolumeQp(m_problem.m_mesh, [&](Index e, const ElemVec&, const Vec3&, Real JxW) {
    if (mask.empty() || mask[e]) V += JxW;
  });
  return V;
}

SpaceTimeFunction Session::sourceFunction(const SourceSpec& source) const {
  const Real t0 = source.m_t0, t1 = source.m_t1.value_or(kInf);
  const Real eps = 1e-12 * std::max<Real>(1, std::abs(t1 < kInf ? t1 : t0));
  if (!source.m_moving) {
    const Real q = source.m_usePower ? source.m_power / sourceVolume(source) : source.m_density;
    return [=](const Vec3&, Real t) { return (t >= t0 - eps && t <= t1 + eps) ? q : 0.0; };
  }
  // Gaussian in the plane normal to the depth direction, uniform over 'depth' into the part:
  // Q = Q0 exp(-2 rho^2 / R^2),  Q0 = 2 P / (pi R^2 depth)  so that the integral is P.
  Vec3 d = Vec3::Zero();
  d[source.m_depthAxis] = source.m_depthSign;
  const Vec3 p0 = vec(source.m_start), v = vec(source.m_velocity);
  const Real R = source.m_radius, depth = source.m_depth;
  const Real Q0 = 2 * source.m_power / (kPi * R * R * depth);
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
  forEachVolumeQp(m_problem.m_mesh, [&](Index e, const ElemVec&, const Vec3& x, Real JxW) {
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
  for (const auto& source : m_sources)
    if (source.m_name == name) fail(fn, "a heat source named '" + name + "' already exists; use another name or remove_condition");
  if (power_density.has_value() == power.has_value()) fail(fn, "give exactly one of power_density (W/m^3) or power (W)");
  if (end_time && *end_time <= start_time) fail(fn, "end_time must be greater than start_time");
  const auto [a, b] = region(fn, region_min, region_max);
  SourceSpec source;
  source.m_name = name;
  source.m_usePower = power.has_value();
  source.m_power = power.value_or(0);
  source.m_density = power_density.value_or(0);
  source.m_solid = solid.value_or("");
  source.m_region = region_min.has_value();
  if (source.m_region) {
    source.m_lo = *region_min;
    source.m_hi = *region_max;
  }
  source.m_t0 = start_time;
  source.m_t1 = end_time;
  ensureMesh();
  SourceResult result;
  result.m_name = name;
  result.m_volume = sourceVolume(source);
  if (*result.m_volume <= 0) fail(fn, "the region contains no element centers; check region_min/region_max (in metres)");
  result.m_power = source.m_usePower ? source.m_power : source.m_density * *result.m_volume;
  result.m_discretePower = result.m_power;
  m_sources.push_back(source);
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
  for (const auto& source : m_sources)
    if (source.m_name == name) fail(fn, "a heat source named '" + name + "' already exists; use another name or remove_condition");
  checkPositive(fn, "power", power);
  checkPositive(fn, "beam_radius", beam_radius);
  checkPositive(fn, "depth", depth);
  if (end_time && *end_time <= start_time) fail(fn, "end_time must be greater than start_time");
  if (depth_direction.size() != 2 || (depth_direction[0] != '-' && depth_direction[0] != '+'))
    fail(fn, "depth_direction must be one of -x, +x, -y, +y, -z, +z, got '" + depth_direction + "'");
  SourceSpec source;
  source.m_name = name;
  source.m_moving = true;
  source.m_power = power;
  source.m_start = start_point;
  source.m_velocity = velocity;
  source.m_radius = beam_radius;
  source.m_depth = depth;
  source.m_depthAxis = axisIndex(fn, depth_direction.substr(1));
  source.m_depthSign = depth_direction[0] == '-' ? -1 : 1;
  source.m_t0 = start_time;
  source.m_t1 = end_time;
  ensureMesh();
  SourceResult result;
  result.m_name = name;
  result.m_power = power;
  result.m_discretePower = integrateSource(sourceFunction(source), {}, start_time);
  if (end_time) {
    Point end;
    for (int i = 0; i < 3; ++i) end[i] = start_point[i] + velocity[i] * (*end_time - start_time);
    result.m_pathEnd = end;
  }
  const Real spacing = nodeSpacing(vec(start_point));
  const std::string finer = m_grid ? "use a smaller voxel_size" : "use a smaller element_size, or fine_size around the path";
  if (beam_radius < 2 * spacing)
    result.m_warnings.push_back("beam_radius spans fewer than 2 node spacings (" + fmt(spacing) + " m); the heating is poorly resolved (" + finer + ")");
  if (depth < spacing) result.m_warnings.push_back("depth is less than one node spacing; the deposited power will be inaccurate (" + finer + ")");
  if (result.m_discretePower < 0.5 * power)
    result.m_warnings.push_back("only " + fmt(result.m_discretePower) + " W of " + fmt(power) +
                         " W lands in the part at start_time: check that start_point lies on the heated surface and "
                         "depth_direction points into the part");
  m_sources.push_back(source);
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
  m_solverOpt.m_method = methods.at(method);
  m_solverOpt.m_linearSolver = linear.at(linear_solver);
  m_solverOpt.m_relTolerance = relative_tolerance;
  m_solverOpt.m_maxIterations = max_iterations;
  m_lumped = lumped_capacity;
  modelChanged();
  Ack ack;
  ack.m_message = "solver: " + method + ", linear solver " + linear_solver + (lumped_capacity ? ", lumped capacity" : "");
  return ack;
}

void Session::buildProblem() {
  ensureMesh();
  if (m_problemValid) return;
  Problem& problem = m_problem;
  problem.m_materials.clear();
  for (const auto& assignment : m_materials) problem.m_materials.push_back(assignment.m_material);
  problem.m_kernels.clear();
  problem.addHeatKernels(m_lumped);
  for (const SourceSpec& source : m_sources)
    problem.m_kernels.push_back(std::make_shared<SourceKernel>(sourceFunction(source), sourceMask(source)));
  problem.m_boundary.clear();
  problem.m_dirichlet.clear();
  for (const BcSpec& condition : m_bcs) {
    switch (condition.m_kind) {
      case BcKind::Fixed: {
        const Real T = condition.m_a;
        problem.m_dirichlet.push_back({condition.m_surface, [T](const Vec3&, Real) { return T; }});
        break;
      }
      case BcKind::Flux: {
        const Real q = condition.m_usePower ? condition.m_a / problem.m_mesh.faceSetInfo(condition.m_surface).m_area : condition.m_a;
        problem.m_boundary.push_back({condition.m_surface, std::make_shared<FluxBC>([q](const Vec3&, Real) { return q; }, condition.label())});
        break;
      }
      case BcKind::Convection:
        problem.m_boundary.push_back({condition.m_surface, std::make_shared<ConvectionBC>(condition.m_a, condition.m_b)});
        break;
    }
  }
  const Real T0 = m_initialT;
  problem.m_initialTemperature = [T0](const Vec3&, Real) { return T0; };
  m_problemValid = true;
}

void Session::checkSolvable(const std::string& fn, bool transient) {
  requireModel(fn);
  ensureMesh();
  const Mesh& mesh = m_problem.m_mesh;
  if (m_materials.size() == 1) fail(fn, "no material defined; call assign_material or set_material first");
  std::vector<Index> count(m_materials.size(), 0);
  for (int id : mesh.m_material) ++count[id];
  if (count[0] > 0)
    fail(fn, std::to_string(count[0]) + " elements have no material; call assign_material or set_material without a region to cover the whole part");
  for (const auto& condition : m_bcs)
    if (!mesh.hasFaceSet(condition.m_surface))
      fail(fn, "surface '" + condition.m_surface + "' no longer exists after the geometry changed; remove_condition('" + condition.m_surface + "')");
    else if (mesh.faceSet(condition.m_surface).empty())
      fail(fn, "surface '" + condition.m_surface + "' has no faces after the geometry changed; remove_condition('" + condition.m_surface + "')");
  if (transient) {
    for (size_t id = 1; id < m_materials.size(); ++id) {
      if (!count[id]) continue;
      const auto& ms = m_materials[id];
      if (!ms.m_material.m_specificHeat || !ms.m_hasDensity)
        fail(fn, "material '" + ms.m_material.m_name +
                     "' needs density and specific_heat for a transient solve; call set_material again with them "
                     "(or add them to the material library)");
    }
  } else {
    const bool anchored = std::any_of(m_bcs.begin(), m_bcs.end(), [](const BcSpec& condition) { return condition.m_kind != BcKind::Flux; });
    if (!anchored)
      fail(fn, "a steady solve needs at least one fix_temperature or add_convection; with only insulated and flux "
               "surfaces the temperature has no steady state");
  }
}

// A table holds its end value outside its range, which would otherwise go unnoticed.
void Session::warnOutsideTables(SolveResult& result) const {
  const std::vector<int>& used = m_problem.m_mesh.m_material;
  for (size_t id = 1; id < m_materials.size(); ++id) {
    const auto& range = m_materials[id].m_tableRange;
    if (!range || std::find(used.begin(), used.end(), static_cast<int>(id)) == used.end()) continue;
    const auto [first, last] = *range;
    if (result.m_minTemperature >= first - 0.5 && result.m_maxTemperature <= last + 0.5) continue;
    result.m_warnings.push_back(
        "temperatures reach " + fmt(result.m_minTemperature) + " to " + fmt(result.m_maxTemperature) + " K but the table of material '" +
        m_materials[id].m_material.m_name + "' only covers " + fmt(first) + " to " + fmt(last) +
        " K; its end values were used beyond that, so the result may be wrong. If the user gave a linear law, use "
        "set_material with its temperature coefficients.");
  }
}

SolveResult Session::solve_steady() {
  const std::string fn = "solve_steady";
  checkSolvable(fn, false);
  buildProblem();
  const auto t0 = std::chrono::steady_clock::now();
  HeatSolver solver(m_problem, m_solverOpt, monitor());
  const HeatResult res = solver.solveSteady();   // throws std::runtime_error if not converged
  m_results.clear();
  m_results.push_back({0, 0, res.m_T, res.m_T, res.m_reaction});
  m_transientResults = false;
  SolveResult result;
  result.m_converged = true;
  result.m_steps = 1;
  result.m_savedSteps = 1;
  result.m_iterations = res.totalIterations();
  result.m_minTemperature = res.m_T.minCoeff();
  result.m_maxTemperature = res.m_T.maxCoeff();
  result.m_wallTime = std::chrono::duration<Real>(std::chrono::steady_clock::now() - t0).count();
  warnOutsideTables(result);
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
  HeatSolver solver(m_problem, m_solverOpt, monitor());

  std::vector<Snapshot> saved;
  SolveResult result;
  result.m_minTemperature = kInf;
  result.m_maxTemperature = -kInf;
  VecX prev;
  const Real eps = 1e-12 * end_time;
  TransientOptions opt;
  opt.m_dt = time_step;
  opt.m_tEnd = end_time;
  opt.m_outputEvery = 1;
  opt.m_onStep = [&](const StepInfo& step) {
    if (step.m_step == 0) prev = step.m_T;
    const Real mx = step.m_T.maxCoeff();
    if (mx > result.m_maxTemperature) {
      result.m_maxTemperature = mx;
      result.m_timeOfMaxTemperature = step.m_t;
    }
    result.m_minTemperature = std::min(result.m_minTemperature, step.m_T.minCoeff());
    if (step.m_step % save_every == 0 || step.m_t >= end_time - eps) saved.push_back({step.m_t, step.m_dt, step.m_T, prev, step.m_reaction});
    prev = step.m_T;
  };
  const HeatResult res = solver.solveTransient(opt);   // throws std::runtime_error on failure
  m_results = std::move(saved);
  m_transientResults = true;
  result.m_converged = true;
  result.m_steps = static_cast<int>(res.m_steps.size());
  result.m_savedSteps = static_cast<int>(m_results.size());
  result.m_iterations = res.totalIterations();
  result.m_finalTime = res.m_time;
  result.m_wallTime = std::chrono::duration<Real>(std::chrono::steady_clock::now() - clock0).count();
  warnOutsideTables(result);
  return result;
}

// ============================================================================ results
const Session::Snapshot& Session::snapshotAt(const std::string& fn, std::optional<Real> time) const {
  if (m_results.empty()) fail(fn, "there are no results; call solve_steady or solve_transient first");
  if (!time) return m_results.back();
  size_t best = 0;
  for (size_t i = 1; i < m_results.size(); ++i)
    if (std::abs(m_results[i].m_t - *time) < std::abs(m_results[best].m_t - *time)) best = i;
  return m_results[best];
}

TemperatureResult Session::query_temperature(const std::string& stat, std::optional<std::string> surface,
                                             std::optional<Point> point, std::optional<Real> time, bool over_time) {
  const std::string fn = "query_temperature";
  if (stat != "max" && stat != "min" && stat != "mean" && stat != "at_point")
    fail(fn, "stat must be 'max', 'min', 'mean' or 'at_point', got '" + stat + "'");
  snapshotAt(fn, {});   // checks that results exist
  const Mesh& mesh = m_problem.m_mesh;
  TemperatureResult result;
  result.m_stat = stat;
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
        for (const Vec3& x : mesh.m_nodes) {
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
    if (where) *where = pt(mesh.m_nodes[best]);
    return T[best];
  };

  if (over_time) {
    if (!m_transientResults) fail(fn, "over_time needs transient results (solve_transient)");
    for (const auto& snapshot : m_results) result.m_history.push_back({snapshot.m_t, evaluate(snapshot.m_T, nullptr)});
    return result;
  }
  const Snapshot& snapshot = snapshotAt(fn, time);
  result.m_value = evaluate(snapshot.m_T, &result.m_location);
  if (m_transientResults) result.m_time = snapshot.m_t;
  return result;
}

std::vector<std::pair<std::string, Real>> Session::heatFlows(const Snapshot& snapshot,
                                                             const std::vector<Face>* restrictTo) const {
  // Heat flow INTO the part for each condition, W. Natural conditions are integrated over their faces;
  // fixed temperatures use the nodal reactions (each node belongs to the last condition fixing it, as in
  // buildDirichlet). With restrictTo, natural conditions count only faces in that list and fixed
  // temperatures are scaled by the fraction of their area inside it.
  const Mesh& mesh = m_problem.m_mesh;
  std::set<long long> keep;
  if (restrictTo)
    for (const Face& face : *restrictTo) keep.insert(faceKey(face));
  std::vector<Index> owner(mesh.numNodes(), -1);
  for (size_t k = 0; k < m_bcs.size(); ++k)
    if (m_bcs[k].m_kind == BcKind::Fixed)
      for (Index i : mesh.faceSetNodes(m_bcs[k].m_surface)) owner[i] = static_cast<Index>(k);

  std::vector<std::pair<std::string, Real>> out;
  for (size_t k = 0; k < m_bcs.size(); ++k) {
    const BcSpec& condition = m_bcs[k];
    const std::vector<Face>& all = mesh.faceSet(condition.m_surface);
    std::vector<Face> faces;
    for (const Face& face : all)
      if (!restrictTo || keep.count(faceKey(face))) faces.push_back(face);
    Real Q = 0;
    if (condition.m_kind == BcKind::Fixed) {
      if (faces.empty()) continue;
      for (Index i = 0; i < mesh.numNodes(); ++i)
        if (owner[i] == static_cast<Index>(k)) Q += snapshot.m_reaction[i];
      if (restrictTo) {
        Real Ain = 0, Aall = 0;
        for (const Face& face : faces) Ain += mesh.faceArea(face);
        for (const Face& face : all) Aall += mesh.faceArea(face);
        Q *= Ain / Aall;
      }
    } else {
      const Real q = condition.m_kind == BcKind::Flux && condition.m_usePower ? condition.m_a / mesh.faceSetInfo(condition.m_surface).m_area : condition.m_a;
      forEachFaceQp(mesh, faces, [&](const std::vector<Index>& nodes, const ElemVec& N, const Vec3&, Real JxW) {
        if (condition.m_kind == BcKind::Flux) Q += q * JxW;
        else Q -= condition.m_a * (interpolate(nodes, N, snapshot.m_T) - condition.m_b) * JxW;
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
  result.m_surface = canonicalSurface(surface);
  result.m_time = snapshot.m_t;
  for (const auto& flow : heatFlows(snapshot, &m_problem.m_mesh.faceSet(result.m_surface))) result.m_heatFlow += flow.second;
  return result;
}

EnergyBalanceResult Session::query_energy_balance(std::optional<Real> time) {
  const std::string fn = "query_energy_balance";
  const Snapshot& snapshot = snapshotAt(fn, time);
  const Mesh& mesh = m_problem.m_mesh;
  EnergyBalanceResult result;
  result.m_time = snapshot.m_t;
  Real scale = 0, in = 0;
  for (const auto& [label, Q] : heatFlows(snapshot, nullptr)) {
    std::string key = label;
    for (int n = 2; result.m_surfaces.count(key); ++n) key = label + " #" + std::to_string(n);
    result.m_surfaces[key] = Q;
    in += Q;
    scale += std::abs(Q);
  }
  for (const SourceSpec& src : m_sources) result.m_generated += integrateSource(sourceFunction(src), sourceMask(src), snapshot.m_t);
  if (snapshot.m_dt > 0) {
    // Same integrand as CapacityKernel, summed over all nodes (sum_a N_a = 1).
    forEachVolumeQp(mesh, [&](Index e, const ElemVec& N, const Vec3&, Real JxW) {
      const Material& mat = m_problem.m_materials[mesh.m_material[e]];
      const Index* nodes = mesh.elemNodes(e);
      Real Tq = 0, Tq0 = 0;
      for (int a = 0; a < mesh.nen(e); ++a) {
        Tq += N[a] * snapshot.m_T[nodes[a]];
        Tq0 += N[a] * snapshot.m_Told[nodes[a]];
      }
      const Real rc = mat.m_density * mat.m_specificHeat->value(Tq);
      if (!m_lumped) result.m_stored += rc * (Tq - Tq0) / snapshot.m_dt * JxW;
      else
        for (int a = 0; a < mesh.nen(e); ++a) result.m_stored += rc * N[a] * (snapshot.m_T[nodes[a]] - snapshot.m_Told[nodes[a]]) / snapshot.m_dt * JxW;
    });
  }
  result.m_imbalance = in + result.m_generated - result.m_stored;
  scale += std::abs(result.m_generated) + std::abs(result.m_stored);
  result.m_relativeImbalance = scale > 0 ? std::abs(result.m_imbalance) / scale : 0;
  return result;
}

ExportResult Session::export_vtk(const std::string& path) {
  const std::string fn = "export_vtk";
  snapshotAt(fn, {});
  if (path.empty()) fail(fn, "path must not be empty");
  namespace fs = std::filesystem;
  const fs::path base(path);
  if (base.has_parent_path()) fs::create_directories(base.parent_path());
  const Mesh& mesh = m_problem.m_mesh;
  MatX matId(mesh.numElems(), 1);
  for (Index e = 0; e < mesh.numElems(); ++e) matId(e, 0) = mesh.m_material[e];
  ExportResult result;
  std::ostringstream pvd;
  pvd << "<?xml version=\"1.0\"?>\n<VTKFile type=\"Collection\" version=\"0.1\">\n<Collection>\n";
  for (size_t i = 0; i < m_results.size(); ++i) {
    std::ostringstream name;
    name << base.filename().string() << '_' << std::setw(4) << std::setfill('0') << i << ".vtu";
    const fs::path file = base.parent_path() / name.str();
    writeVtu(file.string(), mesh, {{"temperature", m_results[i].m_T}},
             {{"heat_flux", elementHeatFlux(m_problem, m_results[i].m_T)}, {"material", matId}});
    result.m_files.push_back(file.string());
    pvd << "<DataSet timestep=\"" << std::setprecision(10) << m_results[i].m_t << "\" file=\"" << name.str() << "\"/>\n";
  }
  pvd << "</Collection>\n</VTKFile>\n";
  const std::string pvdPath = path + ".pvd";
  std::ofstream os(pvdPath);
  if (!os) fail(fn, "cannot write '" + pvdPath + "'");
  os << pvd.str();
  result.m_files.push_back(pvdPath);
  return result;
}

// ============================================================================ C++ access
void Session::write_surface(const std::string& path, Real scale) {
  const std::string fn = "write_surface";
  requireModel(fn);
  ensureMesh();
  const Mesh& mesh = m_problem.m_mesh;
  std::ofstream os(std::filesystem::u8path(path));
  if (!os) fail(fn, "cannot write '" + path + "'");
  os << std::setprecision(9);
  std::map<Index, Index> number;   // node -> OBJ vertex, counted from 1
  std::ostringstream faces;
  for (const Face& face : mesh.faceSet("exterior")) {
    const std::vector<int>& local = mesh.elem(face.m_elem).faceNodes(face.m_local);
    std::vector<Index> nodes;
    for (int a : local) {
      const Index node = mesh.elemNodes(face.m_elem)[a];
      const auto [it, isNew] = number.try_emplace(node, static_cast<Index>(number.size()) + 1);
      if (isNew) {
        const Vec3 x = mesh.m_nodes[node] * scale;
        os << "v " << x[0] << ' ' << x[1] << ' ' << x[2] << '\n';
      }
      nodes.push_back(it->second);
    }
    // Corners first, then midsides: walk around the face, so that curved edges stay curved.
    const int corners = mesh.elem(face.m_elem).faceCorners(face.m_local);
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
  return m_problem;
}

const VecX& Session::temperature() const {
  if (m_results.empty()) throw std::invalid_argument("temperature: there are no results");
  return m_results.back().m_T;
}

}  // namespace fem3d

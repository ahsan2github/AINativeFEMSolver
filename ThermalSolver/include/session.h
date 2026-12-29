#pragma once
// Session: the stateful, flat API that the LLM tools call. One public method per function in
// schemas/api.json, with the same name and argument names, so a JSON tool call maps 1:1 onto a
// method call (directly from Python through pybind11).
//
// Design:
//  * Only plain arguments (numbers, strings, 3-arrays, optionals); SI units throughout.
//  * Each method returns a small result struct and throws std::invalid_argument with a message
//    that says what is wrong and what is allowed (std::runtime_error for solver failures).
//  * The session stores SPECIFICATIONS (cuts, materials, surfaces, conditions, sources), not
//    solver objects. The Problem is rebuilt from them before each solve, so calls may come in any
//    order and geometry can change after conditions were added.
//  * Any call that changes the model discards previous results.
#include <array>
#include <atomic>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "heat_solver.h"
#include "material_library.h"
#include "mesh_data.h"
#include "problem.h"
#include "voxel_grid.h"

namespace fem3d {

// ---- result structs (bindings.cpp gives each field its JSON key) ----
struct GridResult {
  std::array<int, 3> m_voxels{};
  Point m_actualSize{};
  std::vector<std::string> m_warnings;
};
struct CutResult {
  Index m_removedVoxels = 0;
  Index m_remainingVoxels = 0;
  std::vector<std::string> m_warnings;
};
struct SolidInfo {
  std::string m_name;
  Index m_elements = 0;
  Real m_volume = 0;                             // m^3
};
struct MeshResult {
  std::string m_source;                          // which mesher or file
  std::string m_elementTypes;                    // "Tet10: 2857"
  Index m_elements = 0;
  Index m_nodes = 0;
  std::vector<SolidInfo> m_solids;
  std::vector<std::string> m_surfaces;
  std::vector<std::string> m_warnings;
};
struct MaterialResult {
  std::string m_name;
  Index m_elementsAssigned = 0;
  std::vector<std::string> m_warnings;
};
struct LibraryMaterial {
  std::string m_name;
  std::vector<std::string> m_aliases;
  std::string m_description;
  Real m_conductivity = 0;                       // at 293.15 K
  std::optional<Real> m_density;
  std::optional<Real> m_specificHeat;            // at 293.15 K
  bool m_temperatureDependent = false;
};
struct MaterialListResult {
  std::vector<LibraryMaterial> m_materials;
};
struct SurfaceResult {
  std::string m_name;
  std::vector<std::string> m_aliases;
  std::string m_description;
  Index m_faces = 0;
  Real m_area = 0;
  Point m_center{};
  Point m_normal{};      // area-weighted mean outward normal; length < 1 means curved or mixed
};
struct ModelDescription {
  Point m_boundingBoxMin{}, m_boundingBoxMax{};
  std::string m_mesh;                            // "voxel grid" or the mesher, with the element types
  std::optional<Real> m_voxelSize;               // voxel grids only
  Index m_elements = 0;
  Index m_nodes = 0;
  std::vector<SolidInfo> m_solids;               // meshed parts only
  std::vector<std::string> m_materials;          // "steel: 2384 elements, k = ..., ..."
  std::vector<SurfaceResult> m_surfaces;
  std::vector<std::string> m_boundaryConditions;
  std::vector<std::string> m_heatSources;
  Real m_initialTemperature = 0;
  std::string m_results;                         // "none", "steady" or "transient, N saved steps to t = ..."
};
struct BoundaryResult {
  std::string m_surface;                         // canonical surface name
  Real m_area = 0;
  std::optional<Index> m_nodes;
  std::optional<Real> m_flux;
  std::optional<Real> m_power;
  std::vector<std::string> m_warnings;
};
struct SourceResult {
  std::string m_name;
  std::optional<Real> m_volume;                  // m^3 of the source region (volume sources only)
  Real m_power = 0;                              // nominal power, W
  Real m_discretePower = 0;                      // power integrated on the mesh at start_time, W
  std::optional<Point> m_pathEnd;
  std::vector<std::string> m_warnings;
};
struct Ack {
  std::string m_message;
  std::vector<std::string> m_warnings;
};
struct RemoveResult {
  Index m_removed = 0;
  std::string m_message;
};
struct SolveResult {
  bool m_converged = false;
  int m_steps = 0;
  int m_savedSteps = 0;
  int m_iterations = 0;                          // total nonlinear iterations
  Real m_finalTime = 0;
  Real m_minTemperature = 0;
  Real m_maxTemperature = 0;                     // over all steps for transient runs
  Real m_timeOfMaxTemperature = 0;
  Real m_wallTime = 0;
  std::vector<std::string> m_warnings;
};
struct TemperatureResult {
  std::string m_stat;
  std::optional<Real> m_value;
  std::optional<Point> m_location;
  std::optional<Real> m_time;
  std::vector<std::array<Real, 2>> m_history;    // [t, value] when over_time
};
struct HeatFlowResult {
  std::string m_surface;
  Real m_heatFlow = 0;                           // W, positive into the part
  Real m_time = 0;
};
struct EnergyBalanceResult {
  Real m_time = 0;
  std::map<std::string, Real> m_surfaces;        // heat flow into the part per condition, W
  Real m_generated = 0;                          // W
  Real m_stored = 0;                             // rate of change of stored heat, W
  Real m_imbalance = 0;                          // in + generated - stored, W
  Real m_relativeImbalance = 0;
};
struct ExportResult {
  std::vector<std::string> m_files;
};

class Session {
 public:
  Session();

  // ---- geometry ----
  GridResult create_voxel_grid(const Point& size, Real voxel_size, const Point& origin = {0, 0, 0});
  CutResult subtract_box(const std::string& name, const Point& min, const Point& max);
  CutResult subtract_cylinder(const std::string& name, const Point& center, const std::string& axis, Real radius);
  CutResult subtract_sphere(const std::string& name, const Point& center, Real radius);

  // ---- geometry from a mesher or mesh file ----
  // Uses this mesh instead of a voxel grid. With keep_conditions, materials, surfaces, conditions and
  // sources carry over to the new mesh (remeshing the same part); otherwise a new model starts.
  MeshResult set_mesh(const MeshData& data, bool keep_conditions = false);
  // Forgets the model. 'next_step' is the error message until there is geometry again.
  void clear_model(const std::string& next_step);
  // Forgets only the mesh (the part changed); materials, conditions and sources stay.
  void discard_mesh(const std::string& next_step);
  std::vector<std::string> solid_names() const;   // empty for voxel grids

  // ---- material ----
  // Materials of the loaded library (JSON file, see material_library.h).
  MaterialListResult list_materials() const;
  MaterialResult assign_material(const std::string& name, std::optional<Point> region_min = {},
                                 std::optional<Point> region_max = {}, std::optional<std::string> solid = {});
  // Materials whose property values are given in the call.
  MaterialResult set_material(const std::string& name, Real conductivity, std::optional<Real> density = {},
                              std::optional<Real> specific_heat = {}, Real conductivity_temperature_coefficient = 0,
                              Real specific_heat_temperature_coefficient = 0, Real reference_temperature = 293.15,
                              std::optional<Point> region_min = {}, std::optional<Point> region_max = {},
                              std::optional<std::string> solid = {});
  MaterialResult set_material_table(const std::string& name, const std::vector<Real>& temperatures,
                                    const std::vector<Real>& conductivity,
                                    const std::vector<Real>& specific_heat = {}, std::optional<Real> density = {},
                                    std::optional<Point> region_min = {}, std::optional<Point> region_max = {},
                                    std::optional<std::string> solid = {});

  // ---- inspection ----
  ModelDescription describe_model();
  SurfaceResult define_surface(const std::string& name, const std::string& by,
                               const std::string& from_surface = "exterior", std::optional<Point> min = {},
                               std::optional<Point> max = {}, std::optional<std::string> axis = {},
                               std::optional<Real> coordinate = {}, std::optional<Point> direction = {},
                               Real angle_tolerance = 1, std::optional<Point> point = {},
                               std::optional<Real> radius = {});

  // ---- boundary conditions ----
  BoundaryResult fix_temperature(const std::string& surface, Real temperature);
  BoundaryResult add_heat_flux(const std::string& surface, std::optional<Real> flux = {}, std::optional<Real> power = {});
  BoundaryResult add_convection(const std::string& surface, Real h, Real ambient_temperature);
  Ack set_initial_temperature(Real temperature);
  RemoveResult remove_condition(const std::string& target);

  // ---- heat sources ----
  SourceResult add_volume_heat_source(const std::string& name, std::optional<Real> power_density = {},
                                      std::optional<Real> power = {}, std::optional<Point> region_min = {},
                                      std::optional<Point> region_max = {}, Real start_time = 0,
                                      std::optional<Real> end_time = {}, std::optional<std::string> solid = {});
  SourceResult add_moving_heat_source(const std::string& name, Real power, const Point& start_point,
                                      const Point& velocity, Real beam_radius, Real depth,
                                      const std::string& depth_direction = "-z", Real start_time = 0,
                                      std::optional<Real> end_time = {});

  // ---- solve ----
  Ack set_solver_options(const std::string& method = "newton", const std::string& linear_solver = "auto",
                         Real relative_tolerance = 1e-10, int max_iterations = 30, bool lumped_capacity = false);
  SolveResult solve_steady();
  SolveResult solve_transient(Real end_time, Real time_step, int save_every = 1);

  // ---- results ----
  TemperatureResult query_temperature(const std::string& stat, std::optional<std::string> surface = {},
                                      std::optional<Point> point = {}, std::optional<Real> time = {},
                                      bool over_time = false);
  HeatFlowResult query_heat_flow(const std::string& surface, std::optional<Real> time = {});
  EnergyBalanceResult query_energy_balance(std::optional<Real> time = {});
  ExportResult export_vtk(const std::string& path);

  // ---- for the application, C++ users and tests (not tools) ----
  // Called during a solve, on the thread that solves.
  void set_progress(std::function<void(const SolveProgress&)> report) { m_onProgress = std::move(report); }
  // Stops the running solve with SolveCancelled; the model and earlier results stay. The only function that another
  // thread may call during a solve. Without a running solve it stops the next one, unless clear_cancel() is called.
  void cancel() { m_cancel->store(true); }
  void clear_cancel() { m_cancel->store(false); }
  // Replaces the library. Materials already assigned to the model keep their data.
  void load_material_library(const std::string& path) { m_library = MaterialLibrary::fromFile(path); }
  void setMaterialLibrary(MaterialLibrary library) { m_library = std::move(library); }
  // The outer surface as a Wavefront OBJ file, for display. Quadratic triangles become hexagons.
  void write_surface(const std::string& path, Real scale = 1);
  const Problem& problem();            // the problem as it will be solved (rebuilt if needed)
  const VecX& temperature() const;     // last saved temperature field

 private:
  struct SurfaceSpec {
    std::string m_name, m_by, m_from, m_description;
    Point m_min{}, m_max{}, m_direction{}, m_point{};
    int m_axis = 0;
    Real m_coordinate = 0, m_angle = 1, m_radius = 0;
  };
  enum class BcKind { Fixed, Flux, Convection };
  struct BcSpec {
    BcKind m_kind;
    std::string m_surface;        // canonical name
    Real m_a = 0, m_b = 0;        // Fixed: T; Flux: flux (or power if m_usePower); Convection: h, T_inf
    bool m_usePower = false;
    std::string label() const;
  };
  struct SourceSpec {
    std::string m_name;
    bool m_moving = false;
    Real m_power = 0, m_density = 0;  // volume: density, or power if m_usePower
    bool m_usePower = false;
    bool m_region = false;
    Point m_lo{}, m_hi{};
    std::string m_solid;          // empty: not restricted to a solid
    Point m_start{}, m_velocity{};
    Real m_radius = 0, m_depth = 0;
    int m_depthAxis = 2;
    Real m_depthSign = -1;
    Real m_t0 = 0;
    std::optional<Real> m_t1;
    std::string label() const;
  };
  struct Snapshot {
    Real m_t = 0, m_dt = 0;
    VecX m_T, m_Told, m_reaction;
  };

  struct MaterialAssignment {     // for a mesh; a voxel grid stores material ids itself
    int m_material;
    Vec3 m_lo, m_hi;
    std::string m_solid;
  };

  void requireModel(const std::string& fn) const;
  Index applyAssignment(const MaterialAssignment& assignment);    // to m_imported; returns the number of elements
  int solidIndex(const std::string& fn, const std::string& name) const;
  // Distance between nodes near x: what the resolution warnings compare with.
  Real nodeSpacing(const Vec3& x) const;
  void ensureMesh();
  void modelChanged() { m_results.clear(); m_problemValid = false; }
  std::string canonicalSurface(const std::string& name);
  std::vector<Face> selectFaces(const SurfaceSpec& spec) const;
  SurfaceResult summarize(const std::string& name) const;
  CutResult applyCut(const std::string& fn, const std::string& name, const std::function<bool(const Vec3&)>& inside);
  MaterialResult addMaterial(const std::string& fn, const std::string& name, MaterialRecord record,
                             const std::optional<Point>& lo, const std::optional<Point>& hi,
                             const std::optional<std::string>& solid);
  SpaceTimeFunction sourceFunction(const SourceSpec& source) const;
  std::vector<char> sourceMask(const SourceSpec& source) const;
  Real sourceVolume(const SourceSpec& source) const;
  Real integrateSource(const SpaceTimeFunction& Q, const std::vector<char>& mask, Real t) const;
  void buildProblem();
  SolveMonitor monitor() const { return {m_onProgress, m_cancel.get()}; }
  void warnOutsideTables(SolveResult& result) const;
  void checkSolvable(const std::string& fn, bool transient);
  const Snapshot& snapshotAt(const std::string& fn, std::optional<Real> time) const;
  std::vector<std::pair<std::string, Real>> heatFlows(const Snapshot& snapshot, const std::vector<Face>* restrictTo) const;

  // model specification
  std::unique_ptr<VoxelGrid> m_grid;       // the geometry is either a voxel grid ...
  Real m_voxelSize = 0;
  std::unique_ptr<ImportedMesh> m_imported; // ... or a mesh; its elements carry the material ids
  std::vector<MaterialAssignment> m_assignments;
  std::string m_nextStep = "there is no model yet; call create_voxel_grid or create_part first";
  MaterialLibrary m_library;               // materials available to assign_material
  std::vector<MaterialRecord> m_materials;  // index = material id; 0 is "no material"
  std::vector<SurfaceSpec> m_surfaces;
  std::vector<BcSpec> m_bcs;
  std::vector<SourceSpec> m_sources;
  Real m_initialT = 293.15;
  SolverOptions m_solverOpt;
  bool m_lumped = false;

  std::function<void(const SolveProgress&)> m_onProgress;
  std::unique_ptr<std::atomic<bool>> m_cancel = std::make_unique<std::atomic<bool>>(false);   // a pointer keeps Session movable

  // derived state
  Problem m_problem;
  bool m_meshValid = false;
  bool m_problemValid = false;
  std::vector<Snapshot> m_results;
  bool m_transientResults = false;
};

}  // namespace fem3d

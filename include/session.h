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
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "heat_solver.h"
#include "problem.h"
#include "voxel_grid.h"

namespace fem3d {

using Point = std::array<Real, 3>;

// ---- result structs (fields become JSON keys) ----
struct GridResult {
  std::array<int, 3> voxels{};
  Point actual_size{};
  std::vector<std::string> warnings;
};
struct CutResult {
  Index removed_voxels = 0;
  Index remaining_voxels = 0;
  std::vector<std::string> warnings;
};
struct MaterialResult {
  std::string name;
  Index voxels_assigned = 0;
  std::vector<std::string> warnings;
};
struct SurfaceResult {
  std::string name;
  std::vector<std::string> aliases;
  std::string description;
  Index faces = 0;
  Real area = 0;
  Point center{};
  Point normal{};        // area-weighted mean outward normal; length < 1 means curved or mixed
};
struct ModelDescription {
  Point bounding_box_min{}, bounding_box_max{};
  Real voxel_size = 0;
  Index voxels = 0;
  Index nodes = 0;
  std::vector<std::string> materials;            // "steel: 2384 voxels, k = ..., ..."
  std::vector<SurfaceResult> surfaces;
  std::vector<std::string> boundary_conditions;
  std::vector<std::string> heat_sources;
  Real initial_temperature = 0;
  std::string results;                           // "none", "steady" or "transient, N saved steps to t = ..."
};
struct BoundaryResult {
  std::string surface;                           // canonical surface name
  Real area = 0;
  std::optional<Index> nodes;
  std::optional<Real> flux;
  std::optional<Real> power;
  std::vector<std::string> warnings;
};
struct SourceResult {
  std::string name;
  std::optional<Real> volume;                    // m^3 of the source region (volume sources only)
  Real power = 0;                                // nominal power, W
  Real discrete_power = 0;                       // power integrated on the voxel mesh at start_time, W
  std::optional<Point> path_end;
  std::vector<std::string> warnings;
};
struct Ack {
  std::string message;
  std::vector<std::string> warnings;
};
struct RemoveResult {
  Index removed = 0;
  std::string message;
};
struct SolveResult {
  bool converged = false;
  int steps = 0;
  int saved_steps = 0;
  int iterations = 0;                            // total nonlinear iterations
  Real final_time = 0;
  Real min_temperature = 0;
  Real max_temperature = 0;                      // over all steps for transient runs
  Real time_of_max_temperature = 0;
  Real wall_time = 0;
};
struct TemperatureResult {
  std::string stat;
  std::optional<Real> value;
  std::optional<Point> location;
  std::optional<Real> time;
  std::vector<std::array<Real, 2>> history;      // [t, value] when over_time
};
struct HeatFlowResult {
  std::string surface;
  Real heat_flow = 0;                            // W, positive into the part
  Real time = 0;
};
struct EnergyBalanceResult {
  Real time = 0;
  std::map<std::string, Real> surfaces;          // heat flow into the part per condition, W
  Real generated = 0;                            // W
  Real stored = 0;                               // rate of change of stored heat, W
  Real imbalance = 0;                            // in + generated - stored, W
  Real relative_imbalance = 0;
};
struct ExportResult {
  std::vector<std::string> files;
};

class Session {
 public:
  Session();

  // ---- geometry ----
  GridResult create_voxel_grid(const Point& size, Real voxel_size, const Point& origin = {0, 0, 0});
  CutResult subtract_box(const std::string& name, const Point& min, const Point& max);
  CutResult subtract_cylinder(const std::string& name, const Point& center, const std::string& axis, Real radius);
  CutResult subtract_sphere(const std::string& name, const Point& center, Real radius);

  // ---- material ----
  MaterialResult set_material(const std::string& name, Real conductivity, std::optional<Real> density = {},
                              std::optional<Real> specific_heat = {}, Real conductivity_temperature_coefficient = 0,
                              Real specific_heat_temperature_coefficient = 0, Real reference_temperature = 293.15,
                              std::optional<Point> region_min = {}, std::optional<Point> region_max = {});
  MaterialResult set_material_table(const std::string& name, const std::vector<Real>& temperatures,
                                    const std::vector<Real>& conductivity,
                                    const std::vector<Real>& specific_heat = {}, std::optional<Real> density = {},
                                    std::optional<Point> region_min = {}, std::optional<Point> region_max = {});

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
                                      std::optional<Real> end_time = {});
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

  // ---- for C++ users and tests (not tools) ----
  const Problem& problem();            // the problem as it will be solved (rebuilt if needed)
  const VecX& temperature() const;     // last saved temperature field

 private:
  struct MaterialSpec {
    Material material;
    std::string text;
    bool hasDensity = false;
  };
  struct SurfaceSpec {
    std::string name, by, from, description;
    Point min{}, max{}, direction{}, point{};
    int axis = 0;
    Real coordinate = 0, angle = 1, radius = 0;
  };
  enum class BcKind { Fixed, Flux, Convection };
  struct BcSpec {
    BcKind kind;
    std::string surface;          // canonical name
    Real a = 0, b = 0;            // Fixed: T; Flux: flux (or power if usePower); Convection: h, T_inf
    bool usePower = false;
    std::string label() const;
  };
  struct SourceSpec {
    std::string name;
    bool moving = false;
    Real power = 0, density = 0;  // volume: density, or power if usePower
    bool usePower = false;
    bool region = false;
    Point lo{}, hi{};
    Point start{}, velocity{};
    Real radius = 0, depth = 0;
    int depthAxis = 2;
    Real depthSign = -1;
    Real t0 = 0;
    std::optional<Real> t1;
    std::string label() const;
  };
  struct Snapshot {
    Real t = 0, dt = 0;
    VecX T, Told, reaction;
  };

  void requireGrid(const char* fn) const;
  void ensureMesh();
  void modelChanged() { results_.clear(); problemValid_ = false; }
  std::string canonicalSurface(const std::string& name);
  std::vector<Face> selectFaces(const SurfaceSpec& s) const;
  SurfaceResult summarize(const std::string& name) const;
  CutResult applyCut(const std::string& fn, const std::string& name, const std::function<bool(const Vec3&)>& inside);
  MaterialResult addMaterial(const std::string& fn, const std::string& name, Material m, const std::string& text,
                             bool hasDensity, const std::optional<Point>& lo, const std::optional<Point>& hi);
  SpaceTimeFunction sourceFunction(const SourceSpec& s) const;
  std::vector<char> sourceMask(const SourceSpec& s) const;
  Real sourceVolume(const SourceSpec& s) const;
  Real integrateSource(const SpaceTimeFunction& Q, const std::vector<char>& mask, Real t) const;
  void buildProblem();
  void checkSolvable(const std::string& fn, bool transient);
  const Snapshot& snapshotAt(const std::string& fn, std::optional<Real> time) const;
  std::vector<std::pair<std::string, Real>> heatFlows(const Snapshot& s, const std::vector<Face>* restrictTo) const;

  // model specification
  std::unique_ptr<VoxelGrid> grid_;
  Real voxelSize_ = 0;
  std::vector<MaterialSpec> materials_;    // index = material id; 0 is "no material"
  std::vector<SurfaceSpec> surfaces_;
  std::vector<BcSpec> bcs_;
  std::vector<SourceSpec> sources_;
  Real initialT_ = 293.15;
  SolverOptions solverOpt_;
  bool lumped_ = false;

  // derived state
  Problem problem_;
  bool meshValid_ = false;
  bool problemValid_ = false;
  std::vector<Snapshot> results_;
  bool transientResults_ = false;
};

}  // namespace fem3d

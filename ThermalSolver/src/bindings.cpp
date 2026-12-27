// Python module 'pyfem3d': a thin pybind11 wrapper of fem3d::Session.
// Method and argument names are those of schemas/api.json, so a JSON tool call
// {"name": f, "arguments": a} runs as getattr(session, f)(**a).
// C++ exceptions map to Python: std::invalid_argument -> ValueError, std::runtime_error -> RuntimeError.
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "session.h"

namespace py = pybind11;
using namespace fem3d;
using py::arg;

// Result structs are read-only attribute bags; fem3d_tools.py turns them into dicts.
#define FIELD(S, f) .def_readonly(#f, &S::f)

PYBIND11_MODULE(pyfem3d, m) {
  m.doc() = "3D voxel heat-conduction solver: the Session API behind the LLM tools (SI units)";

  py::class_<GridResult>(m, "GridResult") FIELD(GridResult, voxels) FIELD(GridResult, actual_size) FIELD(GridResult, warnings);
  py::class_<CutResult>(m, "CutResult")
      FIELD(CutResult, removed_voxels) FIELD(CutResult, remaining_voxels) FIELD(CutResult, warnings);
  py::class_<SolidInfo>(m, "SolidInfo") FIELD(SolidInfo, name) FIELD(SolidInfo, elements) FIELD(SolidInfo, volume);
  py::class_<MeshResult>(m, "MeshResult")
      FIELD(MeshResult, source) FIELD(MeshResult, element_types) FIELD(MeshResult, elements) FIELD(MeshResult, nodes)
      FIELD(MeshResult, solids) FIELD(MeshResult, surfaces) FIELD(MeshResult, warnings);
  py::class_<MaterialResult>(m, "MaterialResult")
      FIELD(MaterialResult, name) FIELD(MaterialResult, elements_assigned) FIELD(MaterialResult, warnings);
  py::class_<LibraryMaterial>(m, "LibraryMaterial")
      FIELD(LibraryMaterial, name) FIELD(LibraryMaterial, aliases) FIELD(LibraryMaterial, description)
      FIELD(LibraryMaterial, conductivity) FIELD(LibraryMaterial, density) FIELD(LibraryMaterial, specific_heat)
      FIELD(LibraryMaterial, temperature_dependent);
  py::class_<MaterialListResult>(m, "MaterialListResult") FIELD(MaterialListResult, materials);
  py::class_<SurfaceResult>(m, "SurfaceResult")
      FIELD(SurfaceResult, name) FIELD(SurfaceResult, aliases) FIELD(SurfaceResult, description) FIELD(SurfaceResult, faces)
      FIELD(SurfaceResult, area) FIELD(SurfaceResult, center) FIELD(SurfaceResult, normal);
  py::class_<ModelDescription>(m, "ModelDescription")
      FIELD(ModelDescription, bounding_box_min) FIELD(ModelDescription, bounding_box_max) FIELD(ModelDescription, mesh)
      FIELD(ModelDescription, voxel_size) FIELD(ModelDescription, elements) FIELD(ModelDescription, nodes)
      FIELD(ModelDescription, solids) FIELD(ModelDescription, materials)
      FIELD(ModelDescription, surfaces) FIELD(ModelDescription, boundary_conditions) FIELD(ModelDescription, heat_sources)
      FIELD(ModelDescription, initial_temperature) FIELD(ModelDescription, results);
  py::class_<BoundaryResult>(m, "BoundaryResult")
      FIELD(BoundaryResult, surface) FIELD(BoundaryResult, area) FIELD(BoundaryResult, nodes) FIELD(BoundaryResult, flux)
      FIELD(BoundaryResult, power) FIELD(BoundaryResult, warnings);
  py::class_<SourceResult>(m, "SourceResult")
      FIELD(SourceResult, name) FIELD(SourceResult, volume) FIELD(SourceResult, power) FIELD(SourceResult, discrete_power)
      FIELD(SourceResult, path_end) FIELD(SourceResult, warnings);
  py::class_<Ack>(m, "Ack") FIELD(Ack, message) FIELD(Ack, warnings);
  py::class_<RemoveResult>(m, "RemoveResult") FIELD(RemoveResult, removed) FIELD(RemoveResult, message);
  py::class_<SolveResult>(m, "SolveResult")
      FIELD(SolveResult, converged) FIELD(SolveResult, steps) FIELD(SolveResult, saved_steps) FIELD(SolveResult, iterations)
      FIELD(SolveResult, final_time) FIELD(SolveResult, min_temperature) FIELD(SolveResult, max_temperature)
      FIELD(SolveResult, time_of_max_temperature) FIELD(SolveResult, wall_time);
  py::class_<TemperatureResult>(m, "TemperatureResult")
      FIELD(TemperatureResult, stat) FIELD(TemperatureResult, value) FIELD(TemperatureResult, location)
      FIELD(TemperatureResult, time) FIELD(TemperatureResult, history);
  py::class_<HeatFlowResult>(m, "HeatFlowResult")
      FIELD(HeatFlowResult, surface) FIELD(HeatFlowResult, heat_flow) FIELD(HeatFlowResult, time);
  py::class_<EnergyBalanceResult>(m, "EnergyBalanceResult")
      FIELD(EnergyBalanceResult, time) FIELD(EnergyBalanceResult, surfaces) FIELD(EnergyBalanceResult, generated)
      FIELD(EnergyBalanceResult, stored) FIELD(EnergyBalanceResult, imbalance) FIELD(EnergyBalanceResult, relative_imbalance);
  py::class_<ExportResult>(m, "ExportResult") FIELD(ExportResult, files);

  // Mesh input, normally filled by read_msh from the file of a mesher (see mesh_data.h). Assign whole lists: reading an
  // attribute such as data.nodes gives a copy, so data.nodes.append(...) would change nothing.
  py::class_<CellBlock>(m, "CellBlock")
      .def(py::init([](std::string type, std::string solid, std::vector<Index> nodes) {
             return CellBlock{std::move(type), std::move(solid), std::move(nodes)};
           }), arg("type"), arg("solid"), arg("nodes"))
      FIELD(CellBlock, type) FIELD(CellBlock, solid) FIELD(CellBlock, nodes);
  py::class_<FacetSet>(m, "FacetSet")
      .def(py::init([](std::string name, std::vector<std::vector<Index>> facets) {
             return FacetSet{std::move(name), std::move(facets)};
           }), arg("name"), arg("facets"))
      FIELD(FacetSet, name) FIELD(FacetSet, facets);
  py::class_<ShapeSurface>(m, "ShapeSurface")
      .def(py::init([](std::string name, std::string kind, Point first, Point second, int axis, Real radius, Real length) {
             return ShapeSurface{std::move(name), std::move(kind), first, second, axis, radius, length};
           }), arg("name"), arg("kind"), arg("a"), arg("b") = Point{}, arg("axis") = 2, arg("radius") = 0.0, arg("length") = 0.0)
      FIELD(ShapeSurface, name) FIELD(ShapeSurface, kind);
  py::class_<MeshData>(m, "MeshData")
      .def(py::init([](std::string source, std::vector<Point> nodes, std::vector<CellBlock> cells,
                       std::vector<FacetSet> surfaces, std::vector<ShapeSurface> shapes) {
             return MeshData{std::move(source), std::move(nodes), std::move(cells), std::move(surfaces), std::move(shapes)};
           }), arg("source"), arg("nodes"), arg("cells"), arg("surfaces") = std::vector<FacetSet>{},
           arg("shapes") = std::vector<ShapeSurface>{})
      .def_readwrite("source", &MeshData::source).def_readwrite("nodes", &MeshData::nodes)
      .def_readwrite("cells", &MeshData::cells).def_readwrite("surfaces", &MeshData::surfaces)
      .def_readwrite("shapes", &MeshData::shapes);
  m.def("read_msh", &readMsh, arg("path"), arg("scale") = 1.0);

  m.def("has_pardiso", &LinearSolver::hasPardiso);

  const auto none = py::none();
  py::class_<Session>(m, "Session")
      .def(py::init<>())
      // geometry
      .def("create_voxel_grid", &Session::create_voxel_grid, arg("size"), arg("voxel_size"), arg("origin") = Point{0, 0, 0})
      .def("subtract_box", &Session::subtract_box, arg("name"), arg("min"), arg("max"))
      .def("subtract_cylinder", &Session::subtract_cylinder, arg("name"), arg("center"), arg("axis"), arg("radius"))
      .def("subtract_sphere", &Session::subtract_sphere, arg("name"), arg("center"), arg("radius"))
      // a mesh instead of voxels (called by python/part_tools.py, not tools themselves)
      .def("set_mesh", &Session::set_mesh, arg("data"), arg("keep_conditions") = false)
      .def("clear_model", &Session::clear_model, arg("next_step"))
      .def("discard_mesh", &Session::discard_mesh, arg("next_step"))
      .def("solid_names", &Session::solid_names)
      // material
      .def("load_material_library", &Session::load_material_library, arg("path"))   // for the application, not a tool
      .def("write_surface", &Session::write_surface, arg("path"), arg("scale") = 1.0)               // for the application, not a tool
      .def("list_materials", &Session::list_materials)
      .def("assign_material", &Session::assign_material, arg("name"), arg("region_min") = none, arg("region_max") = none,
           arg("solid") = none)
      .def("set_material", &Session::set_material, arg("name"), arg("conductivity"), arg("density") = none,
           arg("specific_heat") = none, arg("conductivity_temperature_coefficient") = 0.0,
           arg("specific_heat_temperature_coefficient") = 0.0, arg("reference_temperature") = 293.15,
           arg("region_min") = none, arg("region_max") = none, arg("solid") = none)
      .def("set_material_table", &Session::set_material_table, arg("name"), arg("temperatures"), arg("conductivity"),
           arg("specific_heat") = std::vector<Real>{}, arg("density") = none, arg("region_min") = none,
           arg("region_max") = none, arg("solid") = none)
      // inspection
      .def("describe_model", &Session::describe_model)
      .def("define_surface", &Session::define_surface, arg("name"), arg("by"), arg("from_surface") = "exterior",
           arg("min") = none, arg("max") = none, arg("axis") = none, arg("coordinate") = none, arg("direction") = none,
           arg("angle_tolerance") = 1.0, arg("point") = none, arg("radius") = none)
      // boundary conditions
      .def("fix_temperature", &Session::fix_temperature, arg("surface"), arg("temperature"))
      .def("add_heat_flux", &Session::add_heat_flux, arg("surface"), arg("flux") = none, arg("power") = none)
      .def("add_convection", &Session::add_convection, arg("surface"), arg("h"), arg("ambient_temperature"))
      .def("set_initial_temperature", &Session::set_initial_temperature, arg("temperature"))
      .def("remove_condition", &Session::remove_condition, arg("target"))
      // heat sources
      .def("add_volume_heat_source", &Session::add_volume_heat_source, arg("name"), arg("power_density") = none,
           arg("power") = none, arg("region_min") = none, arg("region_max") = none, arg("start_time") = 0.0,
           arg("end_time") = none, arg("solid") = none)
      .def("add_moving_heat_source", &Session::add_moving_heat_source, arg("name"), arg("power"), arg("start_point"),
           arg("velocity"), arg("beam_radius"), arg("depth"), arg("depth_direction") = "-z", arg("start_time") = 0.0,
           arg("end_time") = none)
      // solve (release the GIL so a Python UI stays responsive during long runs)
      .def("set_solver_options", &Session::set_solver_options, arg("method") = "newton", arg("linear_solver") = "auto",
           arg("relative_tolerance") = 1e-10, arg("max_iterations") = 30, arg("lumped_capacity") = false)
      .def("solve_steady", &Session::solve_steady, py::call_guard<py::gil_scoped_release>())
      .def("solve_transient", &Session::solve_transient, arg("end_time"), arg("time_step"), arg("save_every") = 1,
           py::call_guard<py::gil_scoped_release>())
      // results
      .def("query_temperature", &Session::query_temperature, arg("stat"), arg("surface") = none, arg("point") = none,
           arg("time") = none, arg("over_time") = false)
      .def("query_heat_flow", &Session::query_heat_flow, arg("surface"), arg("time") = none)
      .def("query_energy_balance", &Session::query_energy_balance, arg("time") = none)
      .def("export_vtk", &Session::export_vtk, arg("path"));
}

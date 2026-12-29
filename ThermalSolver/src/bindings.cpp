// Python module 'pyfem3d': a thin pybind11 wrapper of fem3d::Session.
// Method and argument names are those of schemas/api.json, so a JSON tool call
// {"name": f, "arguments": a} runs as getattr(session, f)(**a).
// C++ exceptions map to Python: std::invalid_argument -> ValueError, std::runtime_error -> RuntimeError,
// SolveCancelled -> pyfem3d.SolveCancelled (a RuntimeError).
#include <pybind11/functional.h>
#include <pybind11/pybind11.h>
#include <pybind11/stl.h>

#include "session.h"

namespace py = pybind11;
using namespace fem3d;
using py::arg;

// Result structs are read-only attribute bags; fem3d_tools.py turns them into dicts. The last argument is the name in
// Python and so the JSON key.
#define FIELD(S, member, name) .def_readonly(#name, &S::member)

PYBIND11_MODULE(pyfem3d, m) {
  m.doc() = "3D voxel heat-conduction solver: the Session API behind the LLM tools (SI units)";

  py::class_<GridResult>(m, "GridResult")
      FIELD(GridResult, m_voxels, voxels) FIELD(GridResult, m_actualSize, actual_size)
      FIELD(GridResult, m_warnings, warnings);
  py::class_<CutResult>(m, "CutResult")
      FIELD(CutResult, m_removedVoxels, removed_voxels) FIELD(CutResult, m_remainingVoxels, remaining_voxels)
      FIELD(CutResult, m_warnings, warnings);
  py::class_<SolidInfo>(m, "SolidInfo")
      FIELD(SolidInfo, m_name, name) FIELD(SolidInfo, m_elements, elements) FIELD(SolidInfo, m_volume, volume);
  py::class_<MeshResult>(m, "MeshResult")
      FIELD(MeshResult, m_source, source) FIELD(MeshResult, m_elementTypes, element_types)
      FIELD(MeshResult, m_elements, elements) FIELD(MeshResult, m_nodes, nodes) FIELD(MeshResult, m_solids, solids)
      FIELD(MeshResult, m_surfaces, surfaces) FIELD(MeshResult, m_warnings, warnings);
  py::class_<MaterialResult>(m, "MaterialResult")
      FIELD(MaterialResult, m_name, name) FIELD(MaterialResult, m_elementsAssigned, elements_assigned)
      FIELD(MaterialResult, m_warnings, warnings);
  py::class_<LibraryMaterial>(m, "LibraryMaterial")
      FIELD(LibraryMaterial, m_name, name) FIELD(LibraryMaterial, m_aliases, aliases)
      FIELD(LibraryMaterial, m_description, description) FIELD(LibraryMaterial, m_conductivity, conductivity)
      FIELD(LibraryMaterial, m_density, density) FIELD(LibraryMaterial, m_specificHeat, specific_heat)
      FIELD(LibraryMaterial, m_temperatureDependent, temperature_dependent);
  py::class_<MaterialListResult>(m, "MaterialListResult") FIELD(MaterialListResult, m_materials, materials);
  py::class_<SurfaceResult>(m, "SurfaceResult")
      FIELD(SurfaceResult, m_name, name) FIELD(SurfaceResult, m_aliases, aliases)
      FIELD(SurfaceResult, m_description, description) FIELD(SurfaceResult, m_faces, faces)
      FIELD(SurfaceResult, m_area, area) FIELD(SurfaceResult, m_center, center) FIELD(SurfaceResult, m_normal, normal);
  py::class_<ModelDescription>(m, "ModelDescription")
      FIELD(ModelDescription, m_boundingBoxMin, bounding_box_min)
      FIELD(ModelDescription, m_boundingBoxMax, bounding_box_max) FIELD(ModelDescription, m_mesh, mesh)
      FIELD(ModelDescription, m_voxelSize, voxel_size) FIELD(ModelDescription, m_elements, elements)
      FIELD(ModelDescription, m_nodes, nodes) FIELD(ModelDescription, m_solids, solids)
      FIELD(ModelDescription, m_materials, materials) FIELD(ModelDescription, m_surfaces, surfaces)
      FIELD(ModelDescription, m_boundaryConditions, boundary_conditions)
      FIELD(ModelDescription, m_heatSources, heat_sources)
      FIELD(ModelDescription, m_initialTemperature, initial_temperature) FIELD(ModelDescription, m_results, results);
  py::class_<BoundaryResult>(m, "BoundaryResult")
      FIELD(BoundaryResult, m_surface, surface) FIELD(BoundaryResult, m_area, area)
      FIELD(BoundaryResult, m_nodes, nodes) FIELD(BoundaryResult, m_flux, flux) FIELD(BoundaryResult, m_power, power)
      FIELD(BoundaryResult, m_warnings, warnings);
  py::class_<SourceResult>(m, "SourceResult")
      FIELD(SourceResult, m_name, name) FIELD(SourceResult, m_volume, volume) FIELD(SourceResult, m_power, power)
      FIELD(SourceResult, m_discretePower, discrete_power) FIELD(SourceResult, m_pathEnd, path_end)
      FIELD(SourceResult, m_warnings, warnings);
  py::class_<Ack>(m, "Ack") FIELD(Ack, m_message, message) FIELD(Ack, m_warnings, warnings);
  py::class_<RemoveResult>(m, "RemoveResult")
      FIELD(RemoveResult, m_removed, removed) FIELD(RemoveResult, m_message, message);
  py::class_<SolveResult>(m, "SolveResult")
      FIELD(SolveResult, m_converged, converged) FIELD(SolveResult, m_steps, steps)
      FIELD(SolveResult, m_savedSteps, saved_steps) FIELD(SolveResult, m_iterations, iterations)
      FIELD(SolveResult, m_finalTime, final_time) FIELD(SolveResult, m_minTemperature, min_temperature)
      FIELD(SolveResult, m_maxTemperature, max_temperature)
      FIELD(SolveResult, m_timeOfMaxTemperature, time_of_max_temperature) FIELD(SolveResult, m_wallTime, wall_time)
      FIELD(SolveResult, m_warnings, warnings);
  py::class_<TemperatureResult>(m, "TemperatureResult")
      FIELD(TemperatureResult, m_stat, stat) FIELD(TemperatureResult, m_value, value)
      FIELD(TemperatureResult, m_location, location) FIELD(TemperatureResult, m_time, time)
      FIELD(TemperatureResult, m_history, history);
  py::class_<HeatFlowResult>(m, "HeatFlowResult")
      FIELD(HeatFlowResult, m_surface, surface) FIELD(HeatFlowResult, m_heatFlow, heat_flow)
      FIELD(HeatFlowResult, m_time, time);
  py::class_<EnergyBalanceResult>(m, "EnergyBalanceResult")
      FIELD(EnergyBalanceResult, m_time, time) FIELD(EnergyBalanceResult, m_surfaces, surfaces)
      FIELD(EnergyBalanceResult, m_generated, generated) FIELD(EnergyBalanceResult, m_stored, stored)
      FIELD(EnergyBalanceResult, m_imbalance, imbalance)
      FIELD(EnergyBalanceResult, m_relativeImbalance, relative_imbalance);
  py::class_<SolveProgress>(m, "SolveProgress")
      FIELD(SolveProgress, m_step, step) FIELD(SolveProgress, m_iteration, iteration) FIELD(SolveProgress, m_time, time)
      FIELD(SolveProgress, m_endTime, end_time) FIELD(SolveProgress, m_residual, residual);
  py::register_exception<SolveCancelled>(m, "SolveCancelled", PyExc_RuntimeError);
  py::class_<ExportResult>(m, "ExportResult") FIELD(ExportResult, m_files, files);

  // Mesh input, normally filled by read_msh from the file of a mesher (see mesh_data.h). Assign whole lists: reading an
  // attribute such as data.nodes gives a copy, so data.nodes.append(...) would change nothing.
  py::class_<CellBlock>(m, "CellBlock")
      .def(py::init([](std::string type, std::string solid, std::vector<Index> nodes) {
             return CellBlock{std::move(type), std::move(solid), std::move(nodes)};
           }), arg("type"), arg("solid"), arg("nodes"))
      FIELD(CellBlock, m_type, type) FIELD(CellBlock, m_solid, solid) FIELD(CellBlock, m_nodes, nodes);
  py::class_<FacetSet>(m, "FacetSet")
      .def(py::init([](std::string name, std::vector<std::vector<Index>> facets) {
             return FacetSet{std::move(name), std::move(facets)};
           }), arg("name"), arg("facets"))
      FIELD(FacetSet, m_name, name) FIELD(FacetSet, m_facets, facets);
  py::class_<ShapeSurface>(m, "ShapeSurface")
      .def(py::init([](std::string name, std::string kind, Point first, Point second, int axis, Real radius, Real length) {
             return ShapeSurface{std::move(name), std::move(kind), first, second, axis, radius, length};
           }), arg("name"), arg("kind"), arg("a"), arg("b") = Point{}, arg("axis") = 2, arg("radius") = 0.0, arg("length") = 0.0)
      FIELD(ShapeSurface, m_name, name) FIELD(ShapeSurface, m_kind, kind);
  py::class_<MeshData>(m, "MeshData")
      .def(py::init([](std::string source, std::vector<Point> nodes, std::vector<CellBlock> cells,
                       std::vector<FacetSet> surfaces, std::vector<ShapeSurface> shapes) {
             return MeshData{std::move(source), std::move(nodes), std::move(cells), std::move(surfaces), std::move(shapes)};
           }), arg("source"), arg("nodes"), arg("cells"), arg("surfaces") = std::vector<FacetSet>{},
           arg("shapes") = std::vector<ShapeSurface>{})
      .def_readwrite("source", &MeshData::m_source).def_readwrite("nodes", &MeshData::m_nodes)
      .def_readwrite("cells", &MeshData::m_cells).def_readwrite("surfaces", &MeshData::m_surfaces)
      .def_readwrite("shapes", &MeshData::m_shapes);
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
      // for the application, not tools. cancel() may be called from another thread; the progress callback takes the GIL.
      .def("set_progress", &Session::set_progress, arg("report"))
      .def("cancel", &Session::cancel)
      .def("clear_cancel", &Session::clear_cancel)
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

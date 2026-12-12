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
  py::class_<MaterialResult>(m, "MaterialResult")
      FIELD(MaterialResult, name) FIELD(MaterialResult, voxels_assigned) FIELD(MaterialResult, warnings);
  py::class_<SurfaceResult>(m, "SurfaceResult")
      FIELD(SurfaceResult, name) FIELD(SurfaceResult, aliases) FIELD(SurfaceResult, description) FIELD(SurfaceResult, faces)
      FIELD(SurfaceResult, area) FIELD(SurfaceResult, center) FIELD(SurfaceResult, normal);
  py::class_<ModelDescription>(m, "ModelDescription")
      FIELD(ModelDescription, bounding_box_min) FIELD(ModelDescription, bounding_box_max) FIELD(ModelDescription, voxel_size)
      FIELD(ModelDescription, voxels) FIELD(ModelDescription, nodes) FIELD(ModelDescription, materials)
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

  const auto none = py::none();
  py::class_<Session>(m, "Session")
      .def(py::init<>())
      // geometry
      .def("create_voxel_grid", &Session::create_voxel_grid, arg("size"), arg("voxel_size"), arg("origin") = Point{0, 0, 0})
      .def("subtract_box", &Session::subtract_box, arg("name"), arg("min"), arg("max"))
      .def("subtract_cylinder", &Session::subtract_cylinder, arg("name"), arg("center"), arg("axis"), arg("radius"))
      .def("subtract_sphere", &Session::subtract_sphere, arg("name"), arg("center"), arg("radius"))
      // material
      .def("set_material", &Session::set_material, arg("name"), arg("conductivity"), arg("density") = none,
           arg("specific_heat") = none, arg("conductivity_temperature_coefficient") = 0.0,
           arg("specific_heat_temperature_coefficient") = 0.0, arg("reference_temperature") = 293.15,
           arg("region_min") = none, arg("region_max") = none)
      .def("set_material_table", &Session::set_material_table, arg("name"), arg("temperatures"), arg("conductivity"),
           arg("specific_heat") = std::vector<Real>{}, arg("density") = none, arg("region_min") = none,
           arg("region_max") = none)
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
           arg("end_time") = none)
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

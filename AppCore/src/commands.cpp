#include "workbench/commands.h"

namespace workbench {
namespace {

Command tool(std::string label, std::string name, bool picksFile = false) {
  return {std::move(label), CommandKind::Tool, std::move(name), picksFile};
}
Command page(std::string label, std::string name) { return {std::move(label), CommandKind::Page, std::move(name), false}; }
Command planned(std::string label) { return {std::move(label), CommandKind::Planned, {}, false}; }

std::vector<Menu> build() {
  return {
      {"settings", "Settings", "", {{"", {page("Language Model", "llm"), page("Solver Connection", "solver")}}}},
      {"geometry", "Geometry", "",
       {{"Start", {tool("Voxel Block", "create_voxel_grid"), tool("New Part", "create_part")}},
        {"Add", {tool("Box", "add_box"), tool("Cylinder", "add_cylinder"), tool("Sphere", "add_sphere"),
                 tool("Import CAD", "import_cad", true)}},
        {"Cut", {tool("Cut Box", "subtract_box"), tool("Cut Cylinder", "subtract_cylinder"),
                 tool("Cut Sphere", "subtract_sphere")}},
        {"Check", {tool("Check Geometry", "describe_model")}}}},
      {"meshing", "Meshing", "",
       {{"Mesh", {tool("Generate Mesh", "generate_mesh"), tool("Load Mesh", "load_mesh", true)}},
        {"Surfaces", {tool("Define Surface", "define_surface")}},
        {"Check", {tool("Check Mesh", "describe_model")}}}},
      {"thermal", "Thermal Analysis", "",
       {{"Material", {tool("Library", "list_materials"), tool("Assign", "assign_material"),
                      tool("Custom", "set_material"), tool("Table", "set_material_table")}},
        {"Conditions", {tool("Fixed Temperature", "fix_temperature"), tool("Heat Flux", "add_heat_flux"),
                        tool("Convection", "add_convection"), tool("Volume Source", "add_volume_heat_source"),
                        tool("Moving Source", "add_moving_heat_source"),
                        tool("Initial Temperature", "set_initial_temperature"), tool("Remove", "remove_condition")}},
        {"Solve", {tool("Options", "set_solver_options"), tool("Steady", "solve_steady"),
                   tool("Transient", "solve_transient")}},
        {"Results", {tool("Temperature", "query_temperature"), tool("Heat Flow", "query_heat_flow"),
                     tool("Energy Balance", "query_energy_balance"), tool("Export VTK", "export_vtk")}}}},
      {"structural", "Structural Analysis", "There is no structural solver yet. These commands are placeholders.",
       {{"", {planned("Material"), planned("Supports"), planned("Loads"), planned("Solve"), planned("Results")}}}},
      {"distortion", "Distortion Compensation",
       "Distortion compensation needs the structural solver first. These commands are placeholders.",
       {{"", {planned("Import Distortion"), planned("Compensate"), planned("Compare"), planned("Export Geometry")}}}},
  };
}

}  // namespace

const std::vector<Menu>& menus() {
  static const std::vector<Menu> all = build();
  return all;
}

}  // namespace workbench

// Reader for ASCII Gmsh files, format 4.1:  https://gmsh.info/doc/texinfo/gmsh.html#MSH-file-format
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <unordered_map>

#include "mesh_data.h"

namespace fem3d {
namespace {

struct GmshType {
  int m_dim, m_nodes;
  const char* m_name;  // CellBlock type of volume elements this solver has
};

const std::map<int, GmshType>& gmshTypes() {
  static const std::map<int, GmshType> types = {
      {1, {1, 2, ""}},  {8, {1, 3, ""}},   {15, {0, 1, ""}},                                       // line, point
      {2, {2, 3, ""}},  {3, {2, 4, ""}},   {9, {2, 6, ""}},  {10, {2, 9, ""}}, {16, {2, 8, ""}},   // faces
      {4, {3, 4, "tet4"}}, {5, {3, 8, "hex8"}}, {6, {3, 6, "prism6"}}, {7, {3, 5, "pyramid5"}}, {11, {3, 10, "tet10"}}};
  return types;
}

}  // namespace

MeshData readMsh(const std::string& path, Real scale) {
  auto fail = [&path](const std::string& msg) { throw std::invalid_argument("'" + path + "': " + msg); };
  if (!(scale > 0)) fail("scale must be positive");
  std::ifstream is(std::filesystem::u8path(path), std::ios::binary);
  if (!is) fail("cannot open the file");

  MeshData out;
  out.m_source = "mesh file " + std::filesystem::u8path(path).filename().u8string();
  std::map<std::pair<int, int>, std::string> physicalName;            // (dimension, tag) -> name
  std::map<std::pair<int, int>, std::vector<int>> physicalOf;         // (dimension, entity) -> physical tags
  std::unordered_map<long long, Index> nodeId;                        // tags may have gaps
  std::map<std::pair<std::string, std::string>, size_t> blockOf;      // (type, solid) -> index in out.cells
  std::map<std::string, size_t> surfaceOf;
  bool hasFormat = false;

  // Counts come from the file, so every loop also stops when the stream fails.
  auto check = [&](const char* section) {
    if (!is) fail(std::string("the section ") + section + " is damaged or cut off");
  };
  auto nameOf = [&](int dim, int tag, const char* prefix) {
    const auto it = physicalName.find({dim, tag});
    return it != physicalName.end() ? it->second : prefix + std::to_string(tag);
  };

  std::string word;
  while (is >> word) {
    if (word == "$MeshFormat") {
      std::string version;
      int binary = 0, size = 0;
      is >> version >> binary >> size;
      if (version != "4.1" || binary != 0)
        fail("is Gmsh format " + version + (binary ? " (binary)" : "") +
             "; this reader needs ASCII format 4.1. Convert it with: gmsh in.msh -save -format msh41 -o out.msh");
      hasFormat = true;
    } else if (word == "$PhysicalNames") {
      int n = 0;
      is >> n;
      for (int i = 0; i < n && is; ++i) {
        int dim, tag;
        std::string line;
        is >> dim >> tag;
        std::getline(is, line);
        const size_t a = line.find('"'), b = line.rfind('"');
        if (a == std::string::npos || b <= a) fail("a physical name is not in quotes");
        physicalName[{dim, tag}] = line.substr(a + 1, b - a - 1);
      }
      check("$PhysicalNames");
    } else if (word == "$Entities") {
      size_t count[4] = {};
      for (size_t& value : count) is >> value;
      for (int dim = 0; dim < 4; ++dim)
        for (size_t i = 0; i < count[dim] && is; ++i) {
          int tag, t;
          Real x;
          size_t n = 0;
          is >> tag;
          for (int k = 0; k < (dim == 0 ? 3 : 6); ++k) is >> x;   // position or bounding box
          is >> n;
          for (size_t k = 0; k < n && is >> t; ++k) physicalOf[{dim, tag}].push_back(t);
          if (dim == 0) continue;
          is >> n;
          for (size_t k = 0; k < n && is >> t; ++k) {}            // bounding entities
        }
      check("$Entities");
    } else if (word == "$Nodes") {
      size_t blocks = 0, total, lo, hi;
      is >> blocks >> total >> lo >> hi;
      for (size_t b = 0; b < blocks && is; ++b) {
        int dim, tag, parametric;
        size_t n = 0;
        is >> dim >> tag >> parametric >> n;
        const Index first = static_cast<Index>(out.m_nodes.size());
        long long id;
        for (size_t i = 0; i < n && is >> id; ++i) nodeId[id] = first + static_cast<Index>(i);
        for (size_t i = 0; i < n && is; ++i) {
          Point point;
          Real u;
          is >> point[0] >> point[1] >> point[2];
          for (int k = 0; parametric && k < dim; ++k) is >> u;
          for (Real& v : point) v *= scale;
          out.m_nodes.push_back(point);
        }
      }
      check("$Nodes");
    } else if (word == "$Elements") {
      if (!hasFormat) fail("is not a Gmsh mesh file");
      size_t blocks = 0, total, lo, hi;
      is >> blocks >> total >> lo >> hi;
      std::vector<Index> nodes;
      for (size_t b = 0; b < blocks && is; ++b) {
        int dim, tag, typeId;
        size_t n = 0;
        is >> dim >> tag >> typeId >> n;
        check("$Elements");
        const auto found = gmshTypes().find(typeId);
        if (found == gmshTypes().end())
          fail("Gmsh element type " + std::to_string(typeId) + " is not supported; use linear elements or quadratic tetrahedra");
        const std::vector<int>& groups = physicalOf[{dim, tag}];
        std::vector<Index>* cells = nullptr;
        if (dim == 3) {
          const std::string solid = groups.empty() ? "volume_" + std::to_string(tag) : nameOf(3, groups[0], "volume_");
          const auto [it, fresh] = blockOf.insert({{found->second.m_name, solid}, out.m_cells.size()});
          if (fresh) out.m_cells.push_back({found->second.m_name, solid, {}});
          cells = &out.m_cells[it->second].m_nodes;
        }
        nodes.resize(found->second.m_nodes);
        for (size_t i = 0; i < n && is; ++i) {
          long long id;
          is >> id;
          for (Index& node : nodes) {
            is >> id;
            const auto it = nodeId.find(id);
            if (it == nodeId.end()) fail("an element uses node " + std::to_string(id) + ", which is not in the file");
            node = it->second;
          }
          if (dim == 3) {
            if (typeId == 11) std::swap(nodes[8], nodes[9]);   // Tet10: Gmsh and VTK swap the last two midsides
            cells->insert(cells->end(), nodes.begin(), nodes.end());
          } else if (dim == 2) {
            const int corners = typeId == 2 || typeId == 9 ? 3 : 4;
            for (int g : groups) {
              const std::string name = nameOf(2, g, "surface_");
              const auto [it, fresh] = surfaceOf.insert({name, out.m_surfaces.size()});
              if (fresh) out.m_surfaces.push_back({name, {}});
              out.m_surfaces[it->second].m_facets.emplace_back(nodes.begin(), nodes.begin() + corners);
            }
          }
        }
      }
      check("$Elements");
    }
  }
  if (!hasFormat) fail("is not a Gmsh mesh file");
  if (out.m_cells.empty())
    fail("has no volume elements. Mesh in 3D before saving; if the model has physical groups, Gmsh saves only what is in "
         "one, so also define a physical volume");
  return out;
}

}  // namespace fem3d

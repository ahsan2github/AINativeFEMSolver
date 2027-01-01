#pragma once
// MeshData: the content of a mesh file, which is how a mesher (folder Meshing) hands over its mesh. Plain arrays,
// no solver types, so another file format can fill it too. importMesh() turns it into a Mesh: it checks the data, drops unused nodes,
// finds the exterior and names the surfaces. That work is done here once, not in every mesher.
#include <array>
#include <map>
#include <string>
#include <vector>

#include "mesh.h"

namespace fem3d {

using Point = std::array<Real, 3>;

// Elements of one type in one named solid. type: hex8, prism6, pyramid5, tet4, tet10.
// Node order is VTK's (see the element headers); nodes holds the 0-based ids of all elements in turn.
struct CellBlock {
  std::string m_type;
  std::string m_solid;
  std::vector<Index> m_nodes;
};

// A named surface given as faces: the corner nodes (3 or 4) of each face, in any order.
struct FacetSet {
  std::string m_name;
  std::vector<std::vector<Index>> m_facets;
};

struct MeshData {
  std::string m_source;       // for the model description, e.g. "netgen"
  std::vector<Point> m_nodes;  // m
  std::vector<CellBlock> m_cells;
  std::vector<FacetSet> m_surfaces;
};

struct ImportedMesh {
  Mesh m_mesh;                            // material ids are all 0
  std::string m_source;
  std::vector<std::string> m_solids;      // names, in order of first appearance
  std::vector<int> m_solidOf;             // per element: index into solids
  std::vector<Real> m_solidVolume;
  std::map<int, std::vector<Face>> m_cadFaces;   // 1-based BREP face id -> exterior faces (not shown in describe_model)
  std::vector<std::string> m_warnings;
};

// Face sets of the result: 'exterior', the bounding-box planes 'xmin' ... 'zmax' with their aliases, every
// named surface, and (with more than one solid) the exposed surface of each solid under the solid's name.
// Throws std::invalid_argument if the data is unusable.
ImportedMesh importMesh(const MeshData& data);

// Reads an ASCII .msh file, format 4.1. Physical volumes become solids, physical surfaces named surfaces.
// Coordinates are multiplied by 'scale' (0.001 for a mesh in mm).
MeshData readMsh(const std::string& path, Real scale = 1);

}  // namespace fem3d

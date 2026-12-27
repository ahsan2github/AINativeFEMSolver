#pragma once
// MeshData: the content of a mesh file, which is how a mesher (folder Meshing) hands over its mesh. Plain arrays,
// no solver types, so another file format can fill it too. importMesh() turns it into a Mesh: it checks the data, drops unused nodes,
// finds the exterior and names the surfaces. That work is done here once, not in every mesher.
#include <array>
#include <string>
#include <vector>

#include "mesh.h"

namespace fem3d {

using Point = std::array<Real, 3>;

// Elements of one type in one named solid. type: hex8, prism6, pyramid5, tet4, tet10.
// Node order is VTK's (see the element headers); nodes holds the 0-based ids of all elements in turn.
struct CellBlock {
  std::string type;
  std::string solid;
  std::vector<Index> nodes;
};

// A named surface given as faces: the corner nodes (3 or 4) of each face, in any order.
struct FacetSet {
  std::string name;
  std::vector<std::vector<Index>> facets;
};

// A named surface given as geometry: the exterior faces that lie on the boundary of this shape.
// Lets a cut keep its name whichever mesher made the mesh. axis is 0, 1 or 2.
struct ShapeSurface {
  std::string name;
  std::string kind;           // "box": a = min, b = max;  "sphere": a = centre;  "cylinder": a = base centre;
                              // "cylinder_side": the same without its flat ends
  Point a{}, b{};
  int axis = 2;
  Real radius = 0;
  Real length = 0;            // cylinder: along +axis; 0 means endless
};

struct MeshData {
  std::string source;         // for the model description, e.g. "gmsh"
  std::vector<Point> nodes;   // m
  std::vector<CellBlock> cells;
  std::vector<FacetSet> surfaces;
  std::vector<ShapeSurface> shapes;
};

struct ImportedMesh {
  Mesh mesh;                              // material ids are all 0
  std::string source;
  std::vector<std::string> solids;        // names, in order of first appearance
  std::vector<int> solidOf;               // per element: index into solids
  std::vector<Real> solidVolume;
  std::vector<std::string> warnings;
};

// Face sets of the result: 'exterior', the bounding-box planes 'xmin' ... 'zmax' with their aliases, every
// named surface, and (with more than one solid) the exposed surface of each solid under the solid's name.
// Throws std::invalid_argument if the data is unusable.
ImportedMesh importMesh(const MeshData& data);

// Reads an ASCII Gmsh file, format 4.1. Physical volumes become solids, physical surfaces named surfaces.
// Coordinates are multiplied by 'scale' (0.001 for a mesh in mm).
MeshData readMsh(const std::string& path, Real scale = 1);

}  // namespace fem3d

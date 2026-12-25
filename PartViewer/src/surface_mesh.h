#pragma once
#include <array>
#include <istream>
#include <vector>

namespace partviewer {

// Points and flat-shaded polygons, as read from an OBJ file.
struct SurfaceMesh {
  std::vector<std::array<double, 3>> points;
  std::vector<std::vector<int>> faces;            // indices of points, from 0
};

// Reads the 'v' and 'f' lines; throws std::runtime_error if the file is broken.
SurfaceMesh readObj(std::istream& in);

}  // namespace partviewer

#include "surface_mesh.h"

#include <sstream>
#include <stdexcept>
#include <string>

namespace partviewer {

SurfaceMesh readObj(std::istream& in) {
  SurfaceMesh mesh;
  int number = 0;
  for (std::string line; std::getline(in, line);) {
    ++number;
    const auto fail = [&] { throw std::runtime_error("line " + std::to_string(number) + " of the OBJ file is not valid"); };
    std::istringstream words(line);
    std::string kind;
    words >> kind;
    if (kind == "v") {
      std::array<double, 3> point{};
      if (!(words >> point[0] >> point[1] >> point[2])) fail();
      mesh.m_points.push_back(point);
    } else if (kind == "f") {
      std::vector<int> face;
      for (std::string corner; words >> corner;) {    // "7" or "7/1/2": only the point matters
        std::istringstream indices(corner);
        int i = 0;
        if (!(indices >> i) || i < 1 || i > int(mesh.m_points.size())) fail();
        face.push_back(i - 1);
      }
      if (face.size() < 3) fail();
      mesh.m_faces.push_back(std::move(face));
    }
  }
  return mesh;
}

}  // namespace partviewer

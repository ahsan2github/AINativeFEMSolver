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
    std::istringstream s(line);
    std::string kind;
    s >> kind;
    if (kind == "v") {
      std::array<double, 3> p{};
      if (!(s >> p[0] >> p[1] >> p[2])) fail();
      mesh.points.push_back(p);
    } else if (kind == "f") {
      std::vector<int> face;
      for (std::string corner; s >> corner;) {    // "7" or "7/1/2": only the point matters
        std::istringstream c(corner);
        int i = 0;
        if (!(c >> i) || i < 1 || i > int(mesh.points.size())) fail();
        face.push_back(i - 1);
      }
      if (face.size() < 3) fail();
      mesh.faces.push_back(std::move(face));
    }
  }
  return mesh;
}

}  // namespace partviewer

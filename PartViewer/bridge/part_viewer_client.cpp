// The other side of the bridge: the class PartViewer for a program that is not built with MSVC. Calls partviewer.dll.
#include <stdexcept>

#include "partviewer/part_viewer.h"
#include "partviewer_c.h"

namespace partviewer {

struct PartViewer::Impl {
  void* v = nullptr;
  char error[1024] = "";
};

PartViewer::PartViewer() : d(std::make_unique<Impl>()) {
  d->v = pv_create(d->error, sizeof d->error);
  if (!d->v) throw std::runtime_error(d->error);
}
PartViewer::~PartViewer() { pv_destroy(d->v); }
std::string PartViewer::show(const std::string& path) {
  pv_show(d->v, path.c_str(), d->error, sizeof d->error);
  return d->error;
}
void PartViewer::setColors(Color background, Color edges) {
  const double b[] = {background.r, background.g, background.b}, e[] = {edges.r, edges.g, edges.b};
  pv_set_colors(d->v, b, e);
}
void PartViewer::render(int width, int height) {
  pv_render(d->v, width, height, d->error, sizeof d->error);
  if (d->error[0]) throw std::runtime_error(d->error);
}
void PartViewer::startRotation(int x, int y) { pv_start_rotation(d->v, x, y); }
void PartViewer::rotate(int x, int y) { pv_rotate(d->v, x, y); }
void PartViewer::pan(int dx, int dy) { pv_pan(d->v, dx, dy); }
void PartViewer::zoom(int x, int y, double steps) { pv_zoom(d->v, x, y, steps); }
void PartViewer::fit() { pv_fit(d->v); }
void PartViewer::lookFromCorner() { pv_look_from_corner(d->v); }

}  // namespace partviewer

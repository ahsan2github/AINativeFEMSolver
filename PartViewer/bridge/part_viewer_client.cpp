// The other side of the bridge: the class PartViewer for a program that is not built with MSVC. Calls partviewer.dll.
#include <stdexcept>

#include "partviewer/part_viewer.h"
#include "partviewer_c.h"

namespace partviewer {

struct PartViewer::Impl {
  void* handle = nullptr;
  char error[1024] = "";
};

PartViewer::PartViewer() : impl_(std::make_unique<Impl>()) {
  impl_->handle = pv_create(impl_->error, sizeof impl_->error);
  if (!impl_->handle) throw std::runtime_error(impl_->error);
}
PartViewer::~PartViewer() { pv_destroy(impl_->handle); }
std::string PartViewer::show(const std::string& path) {
  pv_show(impl_->handle, path.c_str(), impl_->error, sizeof impl_->error);
  return impl_->error;
}
void PartViewer::setColors(Color background, Color edges) {
  const double backgroundRgb[] = {background.r, background.g, background.b}, edgesRgb[] = {edges.r, edges.g, edges.b};
  pv_set_colors(impl_->handle, backgroundRgb, edgesRgb);
}
void PartViewer::render(int width, int height) {
  pv_render(impl_->handle, width, height, impl_->error, sizeof impl_->error);
  if (impl_->error[0]) throw std::runtime_error(impl_->error);
}
void PartViewer::startRotation(int x, int y) { pv_start_rotation(impl_->handle, x, y); }
void PartViewer::rotate(int x, int y) { pv_rotate(impl_->handle, x, y); }
void PartViewer::pan(int dx, int dy) { pv_pan(impl_->handle, dx, dy); }
void PartViewer::zoom(int x, int y, double steps) { pv_zoom(impl_->handle, x, y, steps); }
void PartViewer::fit() { pv_fit(impl_->handle); }
void PartViewer::lookFromCorner() { pv_look_from_corner(impl_->handle); }

}  // namespace partviewer
